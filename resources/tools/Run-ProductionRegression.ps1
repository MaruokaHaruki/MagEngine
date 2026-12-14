[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string[]]$Configuration = @('Debug', 'Release'),
    [string]$MSBuild = 'msbuild.exe',
    # CI のビルドと同じツールセット・SDK を渡すための追加プロパティ（例：'/p:PlatformToolset=v145'）。
    [string[]]$MSBuildArgument = @(),
    [int]$TimeoutSeconds = 60
)

$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$generated = Join-Path (Split-Path -Parent $project) 'Generated'
foreach ($config in $Configuration) {
    & $MSBuild (Join-Path $project 'MagEngine.sln') /m /v:minimal "/p:Configuration=$config" /p:Platform=x64 /p:MagEngineRegression=true @MSBuildArgument
    if ($LASTEXITCODE -ne 0) { throw "Regression build failed ($config)" }

    $output = Join-Path $generated $config
    $fixture = Join-Path $generated ('ProductionRegression-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $fixture | Out-Null
    Copy-Item -LiteralPath (Join-Path $output 'resources') -Destination $fixture -Recurse
    $texture = Join-Path $fixture 'resources/texture'
    # 2×2の24bit BMP。WICの正常系と同一キャッシュキーでの再試行に使う。
    $bitmap = [Convert]::FromBase64String('Qk1GAAAAAAAAADYAAAAoAAAAAgAAAAIAAAABABgAAAAAABAAAAAAAAAAAAAAAAAAAAAAAAAA/wAAAP8AAAAA/wAAAP8AAAA=')
    [IO.File]::WriteAllBytes((Join-Path $texture 'RegressionValid.bmp'), $bitmap)
    foreach ($name in @('RegressionCorrupt.png', 'RegressionCorrupt.dds')) {
        [IO.File]::WriteAllText((Join-Path $texture $name), 'Corrupt texture fixture')
    }
    $log = Join-Path $fixture 'regression.log'
    $process = Start-Process -FilePath (Join-Path $output 'MagEngineRegression.exe') -WorkingDirectory $fixture -RedirectStandardOutput $log -WindowStyle Hidden -PassThru
    if (!$process.WaitForExit($TimeoutSeconds * 1000)) {
        $process.Kill()
        throw "Regression timed out ($config). Fixture: $fixture"
    }
    if ($process.ExitCode -ne 0) {
        Get-Content -LiteralPath $log -Tail 20
        throw "Regression failed ($config), exit $($process.ExitCode). Fixture: $fixture"
    }
    # 失敗時の調査用にだけ残す。合格した検証データは毎回削除して蓄積させない。
    Remove-Item -LiteralPath $fixture -Recurse -Force
    Write-Output "Production regression PASS ($config)"
}
