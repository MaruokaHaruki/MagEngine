#Requires -Version 5.1
[CmdletBinding(SupportsShouldProcess = $true)]
# 保管庫の場所は個人環境に依存するため、引数か環境変数 MAGENGINE_OBSIDIAN_VAULT で渡す。
param([string]$VaultRoot = $env:MAGENGINE_OBSIDIAN_VAULT)

$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($VaultRoot)) {
    throw 'Obsidian の保管庫を -VaultRoot か環境変数 MAGENGINE_OBSIDIAN_VAULT で指定してください。'
}
$docs = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\docs'))
$notes = Join-Path ([IO.Path]::GetFullPath($VaultRoot)) '10 プロジェクト\MagEngine'
$mirror = '参照資料\リポジトリ資料'
if (!(Test-Path -LiteralPath (Join-Path $VaultRoot '.obsidian') -PathType Container) -or
    !(Test-Path -LiteralPath (Join-Path $notes $mirror) -PathType Container)) {
    throw "MagEngineの資料フォルダーが見つかりません: $notes"
}

$obsolete = @(
    'MagEngine\MagEngine_00_索引.md'
    'MagEngine\MagEngine_03_改修仕様.md'
    'MagEngine\MagEngine_07_エディター操作ガイド.md'
    'MagEngine\MagEngine_01_改良方針.md'
    'MagEngine\MagEngine_04_仕様改修履歴.md'
    'MagEngine\MagEngine_05_制作体験改修プラン.md'
    'MagEngine\MagEngine_06_ゲーム層エンジン層分離設計.md'
    'MagEngine\MagEngine_08_開発計画表.md'
    'MagEngine\MagEngine_09_Design_Audit_2026-11-18.md'
    'MagEngine\MagEngine_10_Repair_Policy.md'
    'ANALYSIS_REPORT.md'
    'superpowers\plans\2026-11-09-editor-foundation.md'
    'superpowers\specs\2026-11-09-editor-foundation-design.md'
    'superpowers\plans\2026-11-09-editor-workspace.md'
    'superpowers\specs\2026-11-09-editor-workspace-design.md'
    'superpowers\plans\2026-11-11-engine-only-cleanup.md'
    'superpowers\specs\2026-11-11-engine-only-cleanup-design.md'
    'superpowers\plans\2026-11-11-vectorheart-resize.md'
    'superpowers\specs\2026-11-11-vectorheart-resize-design.md'
    'superpowers\specs\2026-11-13-image-object-design.md'
    'superpowers\specs\2026-11-14-object-physics-and-tags.md'
)
$pastNames = @(
    'COMMENT_RULES_FOR_CODEX.md'
    'MagEngine - ゲームエンジン資料.md'
    'MagEngine_01_改良方針.md'
    'MagEngine_02_コーディングルール.md'
    'MagEngine_03_改修仕様.md'
    'MagEngine_04_仕様改修履歴.md'
    'MagEngine_05_制作体験改修プラン.md'
    'MagEngine_06_ゲーム層エンジン層分離設計.md'
)
$remove = @('MagEngine_00_索引.md')
$remove += @($obsolete | ForEach-Object { Join-Path $mirror $_ })
$remove += @($pastNames | ForEach-Object { Join-Path '参照資料\過去の設計と計画' $_ })
$copy = @('01_現状と課題.md', '03_実装仕様.md', '04_エディター操作.md')
$overview = 'MagEngineプロジェクト概要.md'
$destinations = @($overview) + @($copy | ForEach-Object { Join-Path $mirror $_ })
$goal = [IO.File]::ReadAllText((Join-Path $docs 'README.md'))
$goal = ($goal -split '(?m)^## 制作中に参照する資料\s*$', 2)[0].TrimEnd()
$newline = [Environment]::NewLine
$goal += $newline + $newline + (@(
    '## 制作中に参照する資料'
    ''
    '- [[クラス設計 Canvas/00 MagEngine クラス設計.canvas|クラス設計 Canvas]]'
    '- [[参照資料/リポジトリ資料/01_現状と課題|現状と課題]]'
    '- [[参照資料/リポジトリ資料/04_エディター操作|エディター操作]]'
    '- [[参照資料/リポジトリ資料/03_実装仕様|実装の契約]]'
) -join $newline) + $newline
foreach ($relative in $copy) {
    if (!(Test-Path -LiteralPath (Join-Path $docs $relative) -PathType Leaf)) {
        throw "同期元が見つかりません: $relative"
    }
}

# リンク経由で別の場所を変更しないようにする。
foreach ($relative in ($destinations + $remove)) {
    $path = Join-Path $notes $relative
    while ($path) {
        if ((Test-Path -LiteralPath $path) -and
            ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "リンクを含むため中止しました: $path"
        }
        $path = Split-Path -Parent $path
    }
}
$existing = @($remove | Where-Object { Test-Path -LiteralPath (Join-Path $notes $_) -PathType Leaf })
Write-Output "制作目標を更新し、旧資料$($existing.Count)件を整理します。"
if (!$PSCmdlet.ShouldProcess($notes, '制作目標への集約と指定した旧資料の削除')) { return }

$backup = Join-Path ([IO.Path]::GetTempPath()) ('MagEngine-Obsidian-' + [guid]::NewGuid().ToString('N'))
foreach ($relative in ($destinations + $existing)) {
    $source = Join-Path $notes $relative
    if (!(Test-Path -LiteralPath $source -PathType Leaf)) { continue }
    $target = Join-Path $backup $relative
    [IO.Directory]::CreateDirectory((Split-Path -Parent $target)) | Out-Null
    Copy-Item -LiteralPath $source -Destination $target
}
Write-Output "退避先: $backup"

foreach ($relative in $copy) {
    $source = Join-Path $docs $relative
    $target = Join-Path (Join-Path $notes $mirror) $relative
    Copy-Item -LiteralPath $source -Destination $target
    if ((Get-FileHash -LiteralPath $source).Hash -ne (Get-FileHash -LiteralPath $target).Hash) {
        throw "コピー内容が一致しません: $target"
    }
}
$overviewPath = Join-Path $notes $overview
[IO.File]::WriteAllText($overviewPath, $goal, [Text.UTF8Encoding]::new($false))
if ([IO.File]::ReadAllText($overviewPath) -cne $goal) { throw "内容が一致しません: $overviewPath" }
foreach ($relative in $existing) {
    Remove-Item -LiteralPath (Join-Path $notes $relative)
}
Write-Output "Obsidianの反映を確認しました: $overviewPath"
