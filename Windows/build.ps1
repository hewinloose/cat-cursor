param([string]$OutputDirectory = (Join-Path $PSScriptRoot '..\build\windows'))
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$compiler = (Get-Command 'g++.exe' -CommandType Application).Source
$windres = Join-Path (Split-Path $compiler) 'windres.exe'
if ((& $compiler -dumpmachine) -ne 'x86_64-w64-mingw32' -or !(Test-Path $windres)) {
    throw 'Use the x64 MinGW-w64 toolchain with windres.'
}
$out = (New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
$work = (New-Item -ItemType Directory -Path (Join-Path $out ([guid]::NewGuid().ToString('N')))).FullName
$flags = @('-std=c++20','-O2','-Wall','-Wextra','-DUNICODE','-D_UNICODE','-DNOMINMAX','-DWIN32_LEAN_AND_MEAN','-D_WIN32_WINNT=0x0A00')
$libs = @('-ld2d1','-ldwrite','-lwindowscodecs','-lole32','-luuid','-lcomctl32','-lgdi32','-lshell32','-lshcore')
Push-Location $root
try {
    $sources = @(Get-ChildItem 'Windows\Core\*.cpp','Windows\Graphics\*.cpp','Windows\App\*.cpp','Windows\Tests\CoreTests.cpp','Windows\Tests\BlinkTests.cpp')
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
    & $windres -i Windows/App/Resources.rc -O coff -o "$work\resources.o"
    if ($LASTEXITCODE) { throw 'Resource compilation failed.' }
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
    Write-Host "Built $out\CatCursor.exe"
} finally {
    Pop-Location
    Remove-Item -LiteralPath $work -Recurse -Force
}
