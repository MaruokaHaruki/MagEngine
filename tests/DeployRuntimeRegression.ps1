[CmdletBinding()]
param([string]$MSBuild = 'msbuild.exe')

$ErrorActionPreference='Stop'

$targets = Join-Path (Split-Path -Parent $PSScriptRoot) 'msbuild/DeployRuntime.targets'
$fixture=Join-Path ([IO.Path]::GetTempPath()) ('MagDeploy-'+[guid]::NewGuid())
$source=Join-Path $fixture 'project'
$out=Join-Path $fixture 'out'
$sdk=Join-Path $fixture 'sdk'
foreach($p in "$source/resources/folder","$out/resources","$sdk/bin/test/x64"){New-Item -ItemType Directory -Path $p -Force | Out-Null}
foreach($p in "$sdk/bin/test/x64/dxcompiler.dll","$sdk/bin/test/x64/dxil.dll","$source/resources/folder/old.txt","$out/resources/local.txt"){Set-Content -LiteralPath $p -Value 'fixture'}
$recovery = Join-Path $source 'resources/folder/scene.json.1.tmp.1.recovery'
New-Item -ItemType Directory -Path $recovery | Out-Null
Set-Content -LiteralPath (Join-Path $recovery 'external.json') -Value 'private recovery fixture'
Set-Content -LiteralPath "$source/resources/folder/scene.json.1.tmp" -Value 'temporary save fixture'
function Deploy($dest) {
 & $MSBuild $targets /nologo /v:minimal /t:DeployRuntime "/p:ProjectDir=$source/" "/p:OutDir=$dest/" "/p:WindowsSdkDir=$sdk/" /p:TargetPlatformVersion=test
 if($LASTEXITCODE -ne 0){throw 'DeployRuntime failed'}
}
Deploy $out
if(!(Test-Path "$out/resources/folder/old.txt")){throw 'Initial copy failed'}
if((Test-Path "$out/resources/folder/scene.json.1.tmp.1.recovery") -or
    (Test-Path "$out/resources/folder/scene.json.1.tmp")){throw 'Private save data was deployed'}
Rename-Item -LiteralPath "$source/resources/folder/old.txt" -NewName 'new.txt'
Deploy $out
if(Test-Path "$out/resources/folder/old.txt"){throw 'STALE_ASSET'}
if(!(Test-Path "$out/resources/folder/new.txt") -or !(Test-Path "$out/resources/local.txt")){throw 'New or unrelated file missing'}
$clean=Join-Path $fixture 'clean'
Deploy $clean
$actual=@(Get-ChildItem -LiteralPath "$out/resources" -File -Recurse | Where-Object Name -ne local.txt | ForEach-Object {$_.FullName.Substring(("$out/resources").Length)})
$expected=@(Get-ChildItem -LiteralPath "$clean/resources" -File -Recurse | ForEach-Object {$_.FullName.Substring(("$clean/resources").Length)})
if(Compare-Object $actual $expected){throw 'Clean and incremental output differ'}
'Asset deployment regression PASS'
