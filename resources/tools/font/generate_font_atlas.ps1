<#
.SYNOPSIS
	TTF / OTF (TrueType・CFF 両アウトライン) / TTC / OTC からビットマップフォントアトラス (PNG + JSON) を生成する。

.DESCRIPTION
	WPF (PresentationCore) の GlyphTypeface でグリフアウトラインを取得し、シェルフパッキングで詰めて描画する。
	GDI+ (System.Drawing) は CFF アウトラインの OTF を読めないため、WPF に置き換えている。
	動作環境: Windows PowerShell 5.1 / PowerShell 7 以降 (Windows のみ)。

	JSON の座標系 (y 下向き, ピクセル単位):
	  quadLeft = penX + bearingX
	  quadTop  = baselineY - bearingY
	  UV       = (x, y, width, height) / (textureWidth, textureHeight)
	  penX    += advance

.EXAMPLE
	.\generate_font_atlas.ps1 .\NotoSansJP-Regular.otf
	ASCII のみ、40px、出力はカレントに NotoSansJP-Regular_40.png / .json

.EXAMPLE
	.\generate_font_atlas.ps1 .\NotoSansJP-Regular.otf -Preset Ascii,Kana,CjkSymbols -CharsetPath .\kanji.txt -FontSize 48 -OutputPng out\ui.png

.EXAMPLE
	.\generate_font_atlas.ps1 C:\Windows\Fonts\msgothic.ttc -FaceIndex 1 -Characters "スコア0123456789"
#>
[CmdletBinding()]
param(
	[Parameter(Mandatory = $true, Position = 0)][string]$FontPath,
	[string]$CharsetPath,
	[string]$Characters,
	[ValidateSet('Ascii', 'Latin1', 'Kana', 'CjkSymbols', 'Fullwidth')][string[]]$Preset,
	[string]$OutputPng,
	[string]$OutputJson,
	[ValidateRange(1, 1024)][int]$FontSize = 40,
	[ValidateRange(0, 16384)][int]$AtlasSize = 0,
	[ValidateRange(64, 16384)][int]$MaxAtlasSize = 8192,
	[ValidateRange(0, 64)][int]$Padding = 4,
	[ValidateRange(0, 255)][int]$FaceIndex = 0,
	[switch]$FailOnMissing
)

Set-StrictMode -Version 3.0
$ErrorActionPreference = 'Stop'

if ($env:OS -ne 'Windows_NT') { throw 'WPF を使用するため Windows 専用です。' }
Add-Type -AssemblyName PresentationCore, WindowsBase
if ([System.Threading.Thread]::CurrentThread.GetApartmentState() -ne [System.Threading.ApartmentState]::STA) {
	throw 'STA スレッドで実行してください (powershell.exe / pwsh は既定で STA。-MTA を付けていないか確認)。'
}

$invariant = [System.Globalization.CultureInfo]::InvariantCulture

function Resolve-FullPath([string]$Path) {
	$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
}

function Read-U16([byte[]]$Bytes, [int]$Offset) { ([int]$Bytes[$Offset] -shl 8) -bor [int]$Bytes[$Offset + 1] }
function Read-I16([byte[]]$Bytes, [int]$Offset) { $v = Read-U16 $Bytes $Offset; if ($v -ge 0x8000) { $v - 0x10000 } else { $v } }
function Read-U32([byte[]]$Bytes, [int]$Offset) { [long](Read-U16 $Bytes $Offset) * 65536 + (Read-U16 $Bytes ($Offset + 2)) }

function Get-FontTableOffsets([byte[]]$Bytes, [int]$Face) {
	$tag = [System.Text.Encoding]::ASCII.GetString($Bytes, 0, 4)
	if ($tag -eq 'wOFF' -or $tag -eq 'wOF2') { throw 'WOFF / WOFF2 は非対応です。TTF / OTF に変換してください。' }
	$base = 0
	if ($tag -eq 'ttcf') {
		$faceCount = Read-U32 $Bytes 8
		if ($Face -ge $faceCount) { throw "FaceIndex $Face は範囲外です (フェイス数: $faceCount)。" }
		$base = [int](Read-U32 $Bytes (12 + 4 * $Face))
	}
	elseif ($Face -ne 0) { throw 'FaceIndex は TTC / OTC の場合のみ指定できます。' }

	$tables = @{}
	$tableCount = Read-U16 $Bytes ($base + 4)
	for ($i = 0; $i -lt $tableCount; ++$i) {
		$record = $base + 12 + 16 * $i
		$tables[[System.Text.Encoding]::ASCII.GetString($Bytes, $record, 4)] = [int](Read-U32 $Bytes ($record + 8))
	}
	foreach ($required in 'head', 'hhea') {
		if (-not $tables.ContainsKey($required)) { throw "フォントに $required テーブルがありません。" }
	}
	$tables
}

# 縦メトリクスの選択: OS/2 の USE_TYPO_METRICS が立っていれば typo、なければ hhea (FreeType と同じ優先順)。
function Get-VerticalMetrics([byte[]]$Bytes, [hashtable]$Tables) {
	$hhea = $Tables['hhea']
	$result = [ordered]@{
		unitsPerEm = Read-U16 $Bytes ($Tables['head'] + 18)
		source     = 'hhea'
		ascender   = Read-I16 $Bytes ($hhea + 4)
		descender  = Read-I16 $Bytes ($hhea + 6)
		lineGap    = Read-I16 $Bytes ($hhea + 8)
	}
	if ($Tables.ContainsKey('OS/2')) {
		$os2 = $Tables['OS/2']
		$fsSelection = Read-U16 $Bytes ($os2 + 62)
		if (($fsSelection -band 0x80) -ne 0) {
			$result.source = 'OS/2 typo'
			$result.ascender = Read-I16 $Bytes ($os2 + 68)
			$result.descender = Read-I16 $Bytes ($os2 + 70)
			$result.lineGap = Read-I16 $Bytes ($os2 + 72)
		}
		elseif ($result.ascender -eq 0 -and $result.descender -eq 0) {
			$result.source = 'OS/2 win'
			$result.ascender = Read-U16 $Bytes ($os2 + 74)
			$result.descender = -(Read-U16 $Bytes ($os2 + 76))
			$result.lineGap = 0
		}
	}
	$result
}

function Add-CodePoints([System.Collections.Generic.List[int]]$List, [System.Collections.Generic.HashSet[int]]$Seen, [string]$Text) {
	for ($i = 0; $i -lt $Text.Length; ++$i) {
		$c = $Text[$i]
		if ([char]::IsHighSurrogate($c) -and $i + 1 -lt $Text.Length -and [char]::IsLowSurrogate($Text[$i + 1])) {
			$codePoint = [char]::ConvertToUtf32($c, $Text[$i + 1])
			++$i
		}
		elseif ([char]::IsSurrogate($c)) { continue }
		else { $codePoint = [int]$c }
		if ($codePoint -lt 0x20 -or ($codePoint -ge 0x7F -and $codePoint -lt 0xA0) -or $codePoint -eq 0xFEFF) { continue }
		if ($Seen.Add($codePoint)) { $List.Add($codePoint) }
	}
}

function Add-CodePointRange([System.Collections.Generic.List[int]]$List, [System.Collections.Generic.HashSet[int]]$Seen, [int]$First, [int]$Last) {
	for ($cp = $First; $cp -le $Last; ++$cp) { if ($Seen.Add($cp)) { $List.Add($cp) } }
}

# 高さ降順に並べた矩形を左上から行単位で詰める。戻り値は使用した高さ (幅不足なら -1)。
function Invoke-ShelfPack([object[]]$Items, [int]$Width, [int]$Pad) {
	$x = $Pad; $y = $Pad; $shelfHeight = 0
	foreach ($item in $Items) {
		if ($Pad + $item.Width + $Pad -gt $Width) { return -1 }
		if ($x + $item.Width + $Pad -gt $Width) {
			$x = $Pad
			$y += $shelfHeight + 2 * $Pad
			$shelfHeight = 0
		}
		$item.X = $x
		$item.Y = $y
		$x += $item.Width + 2 * $Pad
		if ($item.Height -gt $shelfHeight) { $shelfHeight = $item.Height }
	}
	$y + $shelfHeight + $Pad
}

function Format-Number([double]$Value) {
	$rounded = [Math]::Round($Value, 4)
	if ($rounded -eq 0) { $rounded = 0.0 }
	$rounded.ToString('0.####', $invariant)
}

function ConvertTo-JsonString([string]$Text) {
	$escaped = $Text.Replace('\', '\\').Replace('"', '\"')
	$escaped = [regex]::Replace($escaped, '[\x00-\x1F]', { param($m) '\u{0:x4}' -f [int][char]$m.Value })
	'"' + $escaped + '"'
}

function Get-RelativePath([string]$FromDirectory, [string]$ToFile) {
	$fromUri = [Uri]::new($FromDirectory.TrimEnd('\', '/') + [System.IO.Path]::DirectorySeparatorChar)
	[Uri]::UnescapeDataString($fromUri.MakeRelativeUri([Uri]::new($ToFile)).ToString())
}

# ---- 入力 -------------------------------------------------------------------

$fontFull = Resolve-FullPath $FontPath
if (-not [System.IO.File]::Exists($fontFull)) { throw "フォントが見つかりません: $fontFull" }

$codePoints = [System.Collections.Generic.List[int]]::new()
$seen = [System.Collections.Generic.HashSet[int]]::new()

if (-not $CharsetPath -and -not $Characters -and -not $Preset) { $Preset = @('Ascii') }
foreach ($name in @($Preset | Where-Object { $_ })) {
	switch ($name) {
		'Ascii' { Add-CodePointRange $codePoints $seen 0x20 0x7E }
		'Latin1' { Add-CodePointRange $codePoints $seen 0xA0 0xFF }
		'Kana' { Add-CodePointRange $codePoints $seen 0x3041 0x3096; Add-CodePointRange $codePoints $seen 0x3099 0x30FF }
		'CjkSymbols' { Add-CodePointRange $codePoints $seen 0x3000 0x303F }
		'Fullwidth' { Add-CodePointRange $codePoints $seen 0xFF01 0xFF9F }
	}
}
if ($CharsetPath) {
	$charsetFull = Resolve-FullPath $CharsetPath
	if (-not [System.IO.File]::Exists($charsetFull)) { throw "文字セットファイルが見つかりません: $charsetFull" }
	try { $charsetText = [System.IO.File]::ReadAllText($charsetFull, [System.Text.UTF8Encoding]::new($false, $true)) }
	catch {
		if ($_.Exception.GetBaseException() -is [System.Text.DecoderFallbackException]) {
			throw "文字セットファイルが UTF-8 ではありません (Shift-JIS 等は UTF-8 で保存し直してください): $charsetFull"
		}
		throw
	}
	Add-CodePoints $codePoints $seen $charsetText
}
if ($Characters) { Add-CodePoints $codePoints $seen $Characters }

$fontBytes = [System.IO.File]::ReadAllBytes($fontFull)
$tables = Get-FontTableOffsets $fontBytes $FaceIndex
$metrics = Get-VerticalMetrics $fontBytes $tables
$outlineKind = if ($tables.ContainsKey('CFF2')) { 'CFF2' } elseif ($tables.ContainsKey('CFF ')) { 'CFF' } else { 'TrueType' }
if ($outlineKind -eq 'CFF2') { Write-Warning 'CFF2 (可変 OTF) は WPF で読めない可能性があります。静的インスタンスの OTF を推奨します。' }

$fontUri = [Uri]::new($fontFull)
if ($FaceIndex -ne 0) { $fontUri = [Uri]::new($fontUri.AbsoluteUri + '#' + $FaceIndex) }
try { $typeface = [System.Windows.Media.GlyphTypeface]::new($fontUri) }
catch { throw "フォントを読み込めません ($outlineKind): $fontFull`n$($_.Exception.Message)" }

$familyName = $null
$english = [System.Globalization.CultureInfo]::GetCultureInfo('en-us')
if ($typeface.FamilyNames.ContainsKey($english)) { $familyName = $typeface.FamilyNames[$english] }
elseif ($typeface.FamilyNames.Count -gt 0) { $familyName = @($typeface.FamilyNames.Values)[0] }

$cmap = $typeface.CharacterToGlyphMap
$replacementCodePoint = -1
foreach ($candidate in 0x3F, 0xFFFD) {
	if ($cmap.ContainsKey($candidate)) {
		$replacementCodePoint = $candidate
		if ($seen.Add($candidate)) { $codePoints.Add($candidate) }
		break
	}
}
if ($replacementCodePoint -lt 0) { Write-Warning "'?' と U+FFFD がどちらもフォントにありません。replacementCodePoint は -1 になります。" }

# ---- グリフ取得 ---------------------------------------------------------------

$glyphs = [System.Collections.Generic.List[object]]::new()
$missing = [System.Collections.Generic.List[int]]::new()
foreach ($codePoint in $codePoints) {
	if (-not $cmap.ContainsKey($codePoint) -or $cmap[$codePoint] -eq 0) { $missing.Add($codePoint); continue }
	$glyphIndex = [uint16]$cmap[$codePoint]
	$geometry = $typeface.GetGlyphOutline($glyphIndex, [double]$FontSize, [double]$FontSize)
	$bounds = $geometry.Bounds
	$left = 0; $top = 0; $width = 0; $height = 0
	if (-not $bounds.IsEmpty -and $bounds.Width -gt 0 -and $bounds.Height -gt 0) {
		# ピクセル境界にスナップして bearing を整数にし、テクセルと画面ピクセルを 1:1 に揃える。
		$left = [int][Math]::Floor($bounds.Left)
		$top = [int][Math]::Floor($bounds.Top)
		$width = [int][Math]::Ceiling($bounds.Right) - $left
		$height = [int][Math]::Ceiling($bounds.Bottom) - $top
	}
	$glyphs.Add([pscustomobject]@{
			CodePoint  = $codePoint
			GlyphIndex = $glyphIndex
			Geometry   = $geometry
			Left       = $left
			Top        = $top
			Width      = $width
			Height     = $height
			Advance    = $typeface.AdvanceWidths[$glyphIndex] * $FontSize
			X          = 0
			Y          = 0
		})
}

if ($missing.Count -gt 0) {
	$list = ($missing | Select-Object -First 20 | ForEach-Object { 'U+{0:X4}' -f $_ }) -join ' '
	if ($missing.Count -gt 20) { $list += " ... (他 $($missing.Count - 20) 件)" }
	$message = "フォントに無い文字が $($missing.Count) 件あります: $list"
	if ($FailOnMissing) { throw $message }
	Write-Warning $message
}
if ($glyphs.Count -eq 0) { throw '描画できるグリフがありません。' }

# ---- パッキング ---------------------------------------------------------------

$packItems = @($glyphs | Where-Object { $_.Width -gt 0 } |
	Sort-Object -Property @{ Expression = 'Height'; Descending = $true }, @{ Expression = 'Width'; Descending = $true })

if ($AtlasSize -gt 0) {
	$usedHeight = Invoke-ShelfPack $packItems $AtlasSize $Padding
	if ($usedHeight -lt 0 -or $usedHeight -gt $AtlasSize) {
		throw "${AtlasSize}x${AtlasSize} に入りきりません。-AtlasSize 0 (自動) にするか、FontSize / 文字数を減らしてください。"
	}
	$textureWidth = $AtlasSize
	$textureHeight = $AtlasSize
}
else {
	# 幅を 2 の累乗で広げ、高さは使用量に合う 2 の累乗 (幅以下) にする。
	$textureWidth = 0
	for ($size = 64; $size -le $MaxAtlasSize; $size *= 2) {
		$usedHeight = Invoke-ShelfPack $packItems $size $Padding
		if ($usedHeight -lt 0) { continue }
		$candidateHeight = 1
		while ($candidateHeight -lt $usedHeight) { $candidateHeight *= 2 }
		if ($candidateHeight -le $size) { $textureWidth = $size; $textureHeight = $candidateHeight; break }
	}
	if ($textureWidth -eq 0) { throw "MaxAtlasSize ($MaxAtlasSize) に入りきりません。FontSize / 文字数を減らすか MaxAtlasSize を上げてください。" }
}

# ---- 描画 -------------------------------------------------------------------

$visual = [System.Windows.Media.DrawingVisual]::new()
$context = $visual.RenderOpen()
try {
	foreach ($glyph in $packItems) {
		$context.PushTransform([System.Windows.Media.TranslateTransform]::new($glyph.X - $glyph.Left, $glyph.Y - $glyph.Top))
		$context.DrawGeometry([System.Windows.Media.Brushes]::White, $null, $glyph.Geometry)
		$context.Pop()
	}
}
finally { $context.Close() }

$target = [System.Windows.Media.Imaging.RenderTargetBitmap]::new($textureWidth, $textureHeight, 96.0, 96.0, [System.Windows.Media.PixelFormats]::Pbgra32)
$target.Render($visual)
# Pbgra32 (乗算済み) のまま保存すると半透明部の RGB が暗くなるため、ストレートアルファへ変換する。
$straight = [System.Windows.Media.Imaging.FormatConvertedBitmap]::new($target, [System.Windows.Media.PixelFormats]::Bgra32, $null, 0.0)

# ---- 出力 -------------------------------------------------------------------

if (-not $OutputPng -and -not $OutputJson) {
	$baseName = [System.IO.Path]::GetFileNameWithoutExtension($fontFull) + "_$FontSize"
	$OutputPng = "$baseName.png"
}
if (-not $OutputPng) { $OutputPng = [System.IO.Path]::ChangeExtension($OutputJson, '.png') }
if (-not $OutputJson) { $OutputJson = [System.IO.Path]::ChangeExtension($OutputPng, '.json') }
$pngFull = Resolve-FullPath $OutputPng
$jsonFull = Resolve-FullPath $OutputJson
[void][System.IO.Directory]::CreateDirectory([System.IO.Path]::GetDirectoryName($pngFull))
[void][System.IO.Directory]::CreateDirectory([System.IO.Path]::GetDirectoryName($jsonFull))

$encoder = [System.Windows.Media.Imaging.PngBitmapEncoder]::new()
$encoder.Frames.Add([System.Windows.Media.Imaging.BitmapFrame]::Create($straight))
$stream = [System.IO.File]::Create($pngFull)
try { $encoder.Save($stream) } finally { $stream.Dispose() }

$scale = $FontSize / [double]$metrics.unitsPerEm
$ascender = $metrics.ascender * $scale
$descender = $metrics.descender * $scale
$lineGap = $metrics.lineGap * $scale

$json = [System.Text.StringBuilder]::new()
[void]$json.AppendLine('{')
[void]$json.AppendLine('  "version": 2,')
[void]$json.AppendLine("  `"texture`": $(ConvertTo-JsonString (Get-RelativePath ([System.IO.Path]::GetDirectoryName($jsonFull)) $pngFull)),")
[void]$json.AppendLine("  `"textureWidth`": $textureWidth,")
[void]$json.AppendLine("  `"textureHeight`": $textureHeight,")
[void]$json.AppendLine("  `"fontFile`": $(ConvertTo-JsonString ([System.IO.Path]::GetFileName($fontFull))),")
[void]$json.AppendLine("  `"fontFamily`": $(if ($familyName) { ConvertTo-JsonString $familyName } else { 'null' }),")
[void]$json.AppendLine("  `"faceIndex`": $FaceIndex,")
[void]$json.AppendLine("  `"outline`": `"$outlineKind`",")
[void]$json.AppendLine("  `"fontSize`": $FontSize,")
[void]$json.AppendLine("  `"padding`": $Padding,")
[void]$json.AppendLine("  `"unitsPerEm`": $($metrics.unitsPerEm),")
[void]$json.AppendLine("  `"metricsSource`": `"$($metrics.source)`",")
[void]$json.AppendLine("  `"ascender`": $(Format-Number $ascender),")
[void]$json.AppendLine("  `"descender`": $(Format-Number $descender),")
[void]$json.AppendLine("  `"lineGap`": $(Format-Number $lineGap),")
[void]$json.AppendLine("  `"lineHeight`": $(Format-Number ($ascender - $descender + $lineGap)),")
[void]$json.AppendLine("  `"replacementCodePoint`": $replacementCodePoint,")
[void]$json.AppendLine('  "glyphs": [')
$sorted = @($glyphs | Sort-Object CodePoint)
for ($i = 0; $i -lt $sorted.Count; ++$i) {
	$g = $sorted[$i]
	$separator = if ($i -lt $sorted.Count - 1) { ',' } else { '' }
	[void]$json.AppendLine(('    {{ "codePoint": {0}, "glyphIndex": {1}, "x": {2}, "y": {3}, "width": {4}, "height": {5}, "bearingX": {6}, "bearingY": {7}, "advance": {8} }}{9}' -f
			$g.CodePoint, $g.GlyphIndex, $g.X, $g.Y, $g.Width, $g.Height, $g.Left, (-$g.Top), (Format-Number $g.Advance), $separator))
}
[void]$json.AppendLine('  ]')
[void]$json.AppendLine('}')
[System.IO.File]::WriteAllText($jsonFull, $json.ToString(), [System.Text.UTF8Encoding]::new($false))

Write-Host ("{0} グリフ ({1}x{2}, {3}, 欠落 {4}) -> {5} / {6}" -f $glyphs.Count, $textureWidth, $textureHeight, $outlineKind, $missing.Count, $pngFull, $jsonFull)
