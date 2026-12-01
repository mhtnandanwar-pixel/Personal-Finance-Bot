$ErrorActionPreference = "Stop"
if (-not (Test-Path "docs")) { New-Item -ItemType Directory -Path "docs" | Out-Null }

$emsdkDir = Join-Path $env:LOCALAPPDATA "emsdk"
if (Test-Path (Join-Path $emsdkDir "emsdk_env.ps1")) {
    $env:EMSDK_QUIET = "1"
    $prevEAP = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    & (Join-Path $emsdkDir "emsdk_env.ps1") *> $null
    $ErrorActionPreference = $prevEAP
}

$emccCmd = Get-Command emcc -ErrorAction SilentlyContinue
if (-not $emccCmd) {
    $emccBat = Join-Path $emsdkDir "upstream\emscripten\emcc.bat"
    if (Test-Path $emccBat) {
        $env:PATH = "$(Join-Path $emsdkDir 'upstream\emscripten');$env:PATH"
        $emccCmd = Get-Command emcc -ErrorAction SilentlyContinue
    }
}

if (-not $emccCmd) {
    Write-Error "Emscripten (emcc) not found. Install emsdk in $emsdkDir or add emcc to PATH."
    exit 1
}

Write-Host "Compiling C99 Core to WebAssembly (docs/finance_core.wasm)..."
& $emccCmd.Source -std=c99 -O2 -Iinclude `
    src/finance_db.c src/ai_engine.c src/advisor_bot.c src/json_bridge.c src/wasm_api.c `
    -sMODULARIZE=1 `
    -sEXPORT_NAME=createFinanceCore `
    "-sEXPORTED_FUNCTIONS=[_wasm_init,_wasm_command,_malloc,_free]" `
    "-sEXPORTED_RUNTIME_METHODS=[ccall,cwrap,FS]" `
    -sFORCE_FILESYSTEM=1 `
    -sALLOW_MEMORY_GROWTH=1 `
    -o docs/finance_core.js

if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Copy-Item "gui/public/index.html" "docs/index.html" -Force
Copy-Item "gui/public/styles.css" "docs/styles.css" -Force
Copy-Item "gui/public/app.js" "docs/app.js" -Force
New-Item -ItemType File -Path "docs/.nojekyll" -Force | Out-Null

Write-Host "WebAssembly static website ready in docs/"
