param(
    [string]$OutputDirectory = (Join-Path $PSScriptRoot '..\build\windows'),
    [string]$Version = '1.0.3'
)
$ErrorActionPreference = 'Stop'
$Version = $Version.Trim()
if ($Version -match '^[vV]') { $Version = $Version.Substring(1) }
if ($Version -notmatch '^(0|[1-9][0-9]{0,4})(\.(0|[1-9][0-9]{0,4})){2}$' -or
    ($Version.Split('.') | Where-Object { [int]$_ -gt 65535 })) {
    throw "Invalid version '$Version'. Use X.Y.Z with each component in 0..65535."
}
$fileVersion = "${Version}.0"
$root = Split-Path $PSScriptRoot -Parent
$compiler = $null
foreach ($candidate in Get-Command 'g++.exe' -CommandType Application -All) {
    try { if ((& $candidate.Source -dumpmachine) -eq 'x86_64-w64-mingw32') { $compiler = $candidate.Source; break } } catch {}
}
if (-not $compiler) { throw 'Use the x64 MinGW-w64 toolchain.' }
$windres = Join-Path (Split-Path $compiler) 'windres.exe'
if (!(Test-Path $windres)) { throw 'Use the x64 MinGW-w64 toolchain with windres.' }
$out = (New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
$work = (New-Item -ItemType Directory -Path (Join-Path $out ([guid]::NewGuid().ToString('N')))).FullName
$flags = @('-std=c++20','-O2','-Wall','-Wextra','-DUNICODE','-D_UNICODE','-DNOMINMAX','-DWIN32_LEAN_AND_MEAN','-D_WIN32_WINNT=0x0A00',('-I"' + $work + '"'))
$libs = @('-ld2d1','-ldwrite','-lwindowscodecs','-lole32','-luuid','-lcomctl32','-lgdi32','-lshell32','-lshcore','-lwinhttp','-lbcrypt')
$utf8 = New-Object System.Text.UTF8Encoding($false)
Push-Location $root
try {
    $manifest = [System.IO.File]::ReadAllText((Join-Path $root 'Windows\App\CatCursor.manifest'))
    $manifest = [regex]::Replace($manifest, '(<assemblyIdentity\s+version=")[^"]+(")', ('${1}' + $fileVersion + '${2}'))
    if ($manifest -notmatch ('version="' + [regex]::Escape($fileVersion) + '"')) {
        throw 'Unable to update the manifest version.'
    }
    $manifestPath = Join-Path $work 'CatCursor.manifest'
    [System.IO.File]::WriteAllText($manifestPath, $manifest, $utf8)
    $header = @(
        '#ifndef CATCURSOR_VERSION_H',
        '#define CATCURSOR_VERSION_H',
        ('#define CATCURSOR_VERSION "' + $Version + '"'),
        ('#define CATCURSOR_FILEVERSION ' + $Version.Replace('.', ',') + ',0'),
        ('#define CATCURSOR_MANIFEST_FILE "' + ($manifestPath -replace '\\', '/') + '"'),
        '#endif'
    ) -join "`n"
    [System.IO.File]::WriteAllText((Join-Path $work 'CatCursorVersion.h'), $header + "`n", $utf8)

    $sources = @(Get-ChildItem 'Windows\Core\*.cpp','Windows\Graphics\*.cpp','Windows\App\*.cpp','Windows\Tests\CoreTests.cpp','Windows\Tests\BlinkTests.cpp','Windows\Tests\PreferencesTests.cpp')
    $objects = @{}
    # Bound compiler concurrency on low-memory machines. Each unit has its own log.
    $jobs = [Math]::Min(6,[Environment]::ProcessorCount)
    for ($i=0; $i -lt $sources.Count; $i+=$jobs) {
        $batch = foreach ($src in ($sources | Select-Object -Skip $i -First $jobs)) {
            $name = $src.BaseName
            $objects[$name] = Join-Path $work "$name.o"
            $argv = $flags + @('-c', ('"' + $src.FullName + '"'), '-o', ('"' + $objects[$name] + '"'))
            $proc = Start-Process $compiler -ArgumentList $argv -NoNewWindow -PassThru -RedirectStandardError "$work\$name.log"
            # Windows PowerShell 5.1 needs an open handle to retain ExitCode after WaitForExit.
            $null = $proc.Handle
            $proc
        }
        $failed = $false
        foreach ($process in $batch) {
            $process.WaitForExit()
            if ($process.ExitCode -ne 0) { $failed = $true }
        }
        if ($failed) { Get-Content "$work\*.log"; throw 'C++ compilation failed.' }
    }
    Get-Content "$work\*.log"
    $tests = 'CatTypes','CatSkeleton','CatAnimations','CatStateMachine','RigWorkspace','CoreTests' | ForEach-Object { $objects[$_] }
    & $compiler -static @tests -o "$work\CoreTests.exe"
    if ($LASTEXITCODE) { throw 'Test link failed.' }
    & "$work\CoreTests.exe"
    if ($LASTEXITCODE) { throw 'Core regression failed.' }
    $blink = Get-ChildItem 'Windows\Core\*.cpp','Windows\Graphics\*.cpp','Windows\Tests\BlinkTests.cpp' | ForEach-Object { $objects[$_.BaseName] }
    & $compiler -static @blink @libs -o "$work\BlinkTests.exe"
    if ($LASTEXITCODE) { throw 'Blink test link failed.' }
    & "$work\BlinkTests.exe"
    if ($LASTEXITCODE) { throw 'Blink regression failed.' }
    $objects.Remove('BlinkTests')
    & $windres -i Windows/App/Resources.rc -O coff -o "$work\resources.o" -I "$work"
    if ($LASTEXITCODE) { throw 'Resource compilation failed.' }
    $prefs = @($objects.Keys | Where-Object { $_ -notin 'Main','CoreTests' } | ForEach-Object { $objects[$_] })
    & $compiler -static @prefs "$work\resources.o" @libs -o "$work\PreferencesTests.exe"
    if ($LASTEXITCODE) { throw 'Preferences test link failed.' }
    & "$work\PreferencesTests.exe"
    if ($LASTEXITCODE) { throw 'Preferences regression failed.' }
    $objects.Remove('PreferencesTests')
    $objects.Remove('CoreTests')
    $app = @($objects.Values)
    & $compiler -static -municode -mwindows -s @app "$work\resources.o" @libs -o "$work\CatCursor.exe"
    if ($LASTEXITCODE) { throw 'Application link failed.' }
    foreach ($command in '--render-qa-sheet preview.png','--render-ear-sheet ear-views.png','--render-coat-sheet coats.png','--verify-audio') {
        $check = Start-Process "$work\CatCursor.exe" -WorkingDirectory $work -ArgumentList $command -Wait -PassThru
        if ($check.ExitCode -eq 3) { Write-Warning 'Not all MP3 files decoded. Check Windows Media Feature Pack.' }
        elseif ($check.ExitCode) { throw "Native check failed: $command ($($check.ExitCode))" }
    }
    & "$PSScriptRoot\Tests\EarRootCheck.ps1" -Sheet "$work\coats.png"
    foreach ($file in 'CatCursor.exe','preview.png','ear-views.png','coats.png') {
        Copy-Item "$work\$file" "$out\$file" -Force
    }
    Write-Host "Built $out\CatCursor.exe (version $Version)"
} finally {
    Pop-Location
    Remove-Item -LiteralPath $work -Recurse -Force
}
