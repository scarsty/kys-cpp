[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$GameDir,
    [string]$SaveId,
    [string]$DepsDir,
    [string]$BuildDir = (Join-Path $PSScriptRoot 'build')
)
$ErrorActionPreference = 'Stop'
$game = (Resolve-Path -LiteralPath $GameDir).Path
if (!(Test-Path -LiteralPath (Join-Path $game 'config/kysmod.ini'))) {
    throw 'GameDir must be an individual game directory containing config/kysmod.ini'
}
if (!$SaveId) { $SaveId = Split-Path $game -Leaf }
if (!$env:EMSDK) { throw 'Set EMSDK to your activated Emscripten SDK directory.' }
& (Join-Path $env:EMSDK 'emsdk_env.ps1')
$env:EMSCRIPTEN_ROOT = Join-Path $env:EMSDK 'upstream/emscripten'
if (!$DepsDir) {
    if (!$env:VCPKG_ROOT) { throw 'Set VCPKG_ROOT or pass -DepsDir.' }
    & (Join-Path $env:VCPKG_ROOT 'vcpkg.exe') install "--x-manifest-root=$PSScriptRoot" `
        "--overlay-ports=$PSScriptRoot/ports" "--overlay-triplets=$PSScriptRoot/triplets" --triplet wasm32-emscripten
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    $DepsDir = Join-Path $PSScriptRoot 'vcpkg_installed/wasm32-emscripten'
}
& emcmake cmake -S $PSScriptRoot -B $BuildDir -G Ninja -DCMAKE_BUILD_TYPE=Release `
    "-DWASM_DEPS_DIR=$((Resolve-Path -LiteralPath $DepsDir).Path)" "-DGAME_DIR=$game" "-DKYS_SAVE_ID=$SaveId"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& cmake --build $BuildDir --parallel 8
exit $LASTEXITCODE
