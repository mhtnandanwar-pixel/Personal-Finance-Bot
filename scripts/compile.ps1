$ErrorActionPreference = "Stop"
if (-not (Test-Path "bin")) { New-Item -ItemType Directory -Path "bin" | Out-Null }

$gccCmd = Get-Command gcc -ErrorAction SilentlyContinue
$gcc = if ($gccCmd) { $gccCmd.Source } else { $null }

if (-not $gcc) {
    $winlibs = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs*\mingw64\bin\gcc.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($winlibs) {
        $env:PATH = "$($winlibs.DirectoryName);$env:PATH"
        $gcc = $winlibs.FullName
    }
}

if (-not $gcc) {
    Write-Error "No gcc compiler found. Install WinLibs via: winget install BrechtSanders.WinLibs.POSIX.UCRT"
    exit 1
}

Write-Host "Compiling C Core Engine with $gcc..."
$specs = (& $gcc -dumpspecs) | ForEach-Object { $_.Replace("%{!shared:%:if-exists(default-manifest.o%s)}", "") }
$specFile = "bin/winlibs_spec"
[IO.File]::WriteAllText($specFile, ($specs -join "`n"))

try {
    & $gcc "-specs=$specFile" -std=c99 -O2 -Wall -Wextra -Iinclude `
        src/finance_db.c src/ai_engine.c src/advisor_bot.c src/json_bridge.c src/main.c `
        -lm -o bin/finance_core.exe
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} finally {
    Remove-Item $specFile -ErrorAction SilentlyContinue
}

Write-Host "Build succeeded: bin\finance_core.exe"
