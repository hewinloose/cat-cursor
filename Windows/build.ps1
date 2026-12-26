$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$out = Join-Path $root 'build\windows'
$null = New-Item -ItemType Directory -Path $out -Force
$framework = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
$csc = Join-Path $framework 'csc.exe'
if (!(Test-Path $csc)) { throw 'Windows x64 with .NET Framework 4.8 is required.' }
$common = @('/nologo','/codepage:65001','/optimize+','/warnaserror+','/platform:x64')
$resources = @(Get-ChildItem (Join-Path $root 'Sources\CatCursor\Resources\Sounds\*.mp3') | ForEach-Object { "/resource:$($_.FullName),$($_.Name)" })
if ($resources.Count -ne 14) { throw 'Expected 14 MP3 files.' }
$refs = @("/r:$framework\WPF\WindowsBase.dll", "/r:$framework\WPF\PresentationCore.dll")
$icon = Join-Path $out 'cat.ico'
$exe = Join-Path $out 'CatCursor.exe'
$check = Join-Path $out 'EarProjection.exe'
& $csc @common "/out:$check" "$PSScriptRoot\Checks\EarProjection.cs" "$PSScriptRoot\CatArt.cs" "$PSScriptRoot\Companion.cs"
if ($LASTEXITCODE) { throw 'Ear check compilation failed.' }
try {
    & $check "$out\ear-views.png"
    if ($LASTEXITCODE) { throw 'Ear projection checks failed. Inspect ear-views.png.' }
} finally { Remove-Item $check }

$tool = Join-Path $out 'ExportIcon.exe'
& $csc @common /define:EXPORT_ICON "/out:$tool" "$PSScriptRoot\Export.cs" "$PSScriptRoot\CatArt.cs" "$PSScriptRoot\Companion.cs"
if ($LASTEXITCODE) { throw 'Icon tool compilation failed.' }
& $tool $icon "$out\preview.png"
if ($LASTEXITCODE) { throw 'Icon export failed.' }
Remove-Item $tool
& $csc @common @refs @resources /target:winexe "/win32icon:$icon" "/resource:$root\LICENSE,LICENSE" "/out:$exe" "$PSScriptRoot\*.cs"
if ($LASTEXITCODE) { throw 'Build failed. Close any running copy of Cat Cursor and try again.' }
Write-Host "Built $exe"
