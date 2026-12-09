import gzip
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from wasm.compress_wasm import compress_wasm


class WasmCompressionTests(unittest.TestCase):
    def test_gzip_is_reproducible_and_preserves_the_executable(self):
        with tempfile.TemporaryDirectory(dir=ROOT / 'tmp') as directory:
            source = Path(directory) / 'game.wasm'
            binary = b'\0asm\1\0\0\0' + bytes(range(256)) * 20
            source.write_bytes(binary)
            output = compress_wasm(source)
            compressed = output.read_bytes()
            self.assertEqual(gzip.decompress(compressed), binary)
            self.assertEqual(source.read_bytes(), binary)
            self.assertLess(len(compressed), len(binary))
            self.assertEqual(compress_wasm(source).read_bytes(), compressed)

    def test_deployment_validators_require_gzip_and_reject_raw_and_oversized_executables(self):
        with tempfile.TemporaryDirectory(dir=ROOT / 'tmp') as directory:
            script = Path(directory) / 'validate.ps1'
            script.write_text(r'''
param([string]$Repository, [string]$Stage)
$ErrorActionPreference = 'Stop'
. (Join-Path $Repository 'wasm/WasmCommon.ps1')
Add-Type -AssemblyName System.IO.Compression.FileSystem
$dist = Join-Path $Stage 'dist'
foreach ($name in Get-WasmDeploymentArtifactNames) {
    $path = Join-Path $dist $name
    New-Item -ItemType Directory -Path (Split-Path -Parent $path) -Force | Out-Null
    [IO.File]::WriteAllText($path, 'fixture kyschess.html')
}
$manifestPath = Join-Path $dist (Get-WasmManifestFileName)
$fixtureBytes = [System.Text.Encoding]::UTF8.GetByteCount('fixture kyschess.html')
$manifestDirs = @('/game', '/game/font', '/game/font/wasm', '/game/music', '/game/resource', '/game/save')
$manifestFiles = @(Get-WasmRequiredManifestGameAssetNames | ForEach-Object { "/game/$_" })
$manifestSizes = @(1..$manifestFiles.Count | ForEach-Object { $fixtureBytes })
$validManifest = "var KYS_MANIFEST = {`n  dirs: $($manifestDirs | ConvertTo-Json -Compress),`n  files: $($manifestFiles | ConvertTo-Json -Compress),`n  sizes: $($manifestSizes | ConvertTo-Json -Compress)`n};`n"
[IO.File]::WriteAllText($manifestPath, $validManifest)
function Check-Package([bool]$ShouldPass) {
    $zip = Join-Path $Stage "$([guid]::NewGuid()).zip"
    [IO.Compression.ZipFile]::CreateFromDirectory($dist, $zip)
    foreach ($check in @(
        { Assert-WasmDeploymentDirectory -DistDir $dist },
        { Assert-WasmDeploymentArchive -PackagePath $zip }
    )) {
        $passed = $true
        try { & $check } catch { $passed = $false }
        if ($passed -ne $ShouldPass) { throw 'Unexpected deployment validation result' }
    }
}
Check-Package $true
[IO.File]::WriteAllText($manifestPath, "/*`n  files: $($manifestFiles | ConvertTo-Json -Compress)`n*/`nvar KYS_MANIFEST = {`n  dirs: $($manifestDirs | ConvertTo-Json -Compress),`n  files: [],`n  sizes: []`n};`n")
Check-Package $false
[IO.File]::WriteAllText($manifestPath, "var KYS_MANIFEST = {`n  dirs: $($manifestDirs | ConvertTo-Json -Compress),`n  files: [],`n  sizes: []`n};`n")
Check-Package $false
[IO.File]::WriteAllText($manifestPath, "var KYS_MANIFEST = {`n  dirs: [=],`n  files: $($manifestFiles | ConvertTo-Json -Compress),`n  sizes: $($manifestSizes | ConvertTo-Json -Compress)`n};`n")
Check-Package $false
[IO.File]::WriteAllText($manifestPath, "var KYS_MANIFEST = {`n  dirs: [`"/game`"],`n  files: $($manifestFiles | ConvertTo-Json -Compress),`n  sizes: $($manifestSizes | ConvertTo-Json -Compress)`n};`n")
Check-Package $false
[IO.File]::WriteAllText($manifestPath, "var KYS_MANIFEST = {`n  dirs: [`"/game/resource`", `"/game`", `"/game/font`", `"/game/font/wasm`", `"/game/music`", `"/game/save`"],`n  files: $($manifestFiles | ConvertTo-Json -Compress),`n  sizes: $($manifestSizes | ConvertTo-Json -Compress)`n};`n")
Check-Package $false
[IO.File]::WriteAllText($manifestPath, "var KYS_MANIFEST = {`n  dirs: $($manifestDirs | ConvertTo-Json -Compress),`n  files: [$($manifestFiles | ConvertTo-Json -Compress)],`n  sizes: $($manifestSizes | ConvertTo-Json -Compress)`n};`n")
Check-Package $false
[IO.File]::WriteAllText($manifestPath, "var KYS_MANIFEST = {`n  dirs: $($manifestDirs | ConvertTo-Json -Compress),`n  files: [$($manifestFiles | ConvertTo-Json -Compress)],`n  sizes: [$fixtureBytes]`n};`n")
Check-Package $false
[IO.File]::WriteAllText($manifestPath, "var KYS_MANIFEST = {`n  dirs: $($manifestDirs + '/game/resource/kit-palace-estate.zip' | ConvertTo-Json -Compress),`n  files: $($manifestFiles | ConvertTo-Json -Compress),`n  sizes: $($manifestSizes | ConvertTo-Json -Compress)`n};`n")
Check-Package $false
[IO.File]::WriteAllText($manifestPath, "var KYS_MANIFEST = {`n  dirs: $($manifestDirs + '/game/resource/kit-palace-estate.zip/' | ConvertTo-Json -Compress),`n  files: $($manifestFiles | ConvertTo-Json -Compress),`n  sizes: $($manifestSizes | ConvertTo-Json -Compress)`n};`n")
Check-Package $false
$zeroSizes = @($manifestSizes); $zeroSizes[0] = 0
[IO.File]::WriteAllText($manifestPath, "var KYS_MANIFEST = {`n  dirs: $($manifestDirs | ConvertTo-Json -Compress),`n  files: $($manifestFiles | ConvertTo-Json -Compress),`n  sizes: $($zeroSizes | ConvertTo-Json -Compress)`n};`n")
Check-Package $false
$filesWithoutFont = @($manifestFiles | Where-Object { $_ -ne '/game/font/wasm/chinese.ttf' })
$sizesWithoutFont = @(1..$filesWithoutFont.Count | ForEach-Object { $fixtureBytes })
[IO.File]::WriteAllText($manifestPath, "var KYS_MANIFEST = {`n  dirs: $($manifestDirs | ConvertTo-Json -Compress),`n  files: $($filesWithoutFont | ConvertTo-Json -Compress),`n  sizes: $($sizesWithoutFont | ConvertTo-Json -Compress)`n};`n")
Check-Package $false
$filesWithoutDb = @($manifestFiles | Where-Object { $_ -ne '/game/save/game.db' })
$sizesWithoutDb = @(1..$filesWithoutDb.Count | ForEach-Object { $fixtureBytes })
[IO.File]::WriteAllText($manifestPath, "var KYS_MANIFEST = {`n  dirs: $($manifestDirs | ConvertTo-Json -Compress),`n  files: $($filesWithoutDb | ConvertTo-Json -Compress),`n  sizes: $($sizesWithoutDb | ConvertTo-Json -Compress)`n};`n")
Check-Package $false
[IO.File]::WriteAllText($manifestPath, $validManifest)
$kitPath = Join-Path $dist 'kys/game/resource/kit-palace-estate.zip'
[IO.File]::WriteAllBytes($kitPath, [byte[]]@())
Check-Package $false
[IO.File]::WriteAllText($kitPath, 'fixture kyschess.html')
$dupZip = Join-Path $Stage 'duplicate-entry.zip'
[IO.Compression.ZipFile]::CreateFromDirectory($dist, $dupZip)
$dupArchive = [IO.Compression.ZipFile]::Open($dupZip, [IO.Compression.ZipArchiveMode]::Update)
try {
    $dupEntry = $dupArchive.CreateEntry('kys/game/save/game.db')
    $writer = [IO.StreamWriter]::new($dupEntry.Open())
    try { $writer.Write('fixture kyschess.html') } finally { $writer.Dispose() }
} finally {
    $dupArchive.Dispose()
}
$dupPassed = $true
try { Assert-WasmDeploymentArchive -PackagePath $dupZip } catch { $dupPassed = $false }
if ($dupPassed) { throw 'Duplicate ZIP entry should have failed validation' }
$caseZip = Join-Path $Stage 'case-duplicate-entry.zip'
[IO.Compression.ZipFile]::CreateFromDirectory($dist, $caseZip)
$caseArchive = [IO.Compression.ZipFile]::Open($caseZip, [IO.Compression.ZipArchiveMode]::Update)
try {
    $caseEntry = $caseArchive.CreateEntry('KYS/game/save/game.db')
    $writer = [IO.StreamWriter]::new($caseEntry.Open())
    try { $writer.Write('fixture kyschess.html') } finally { $writer.Dispose() }
} finally {
    $caseArchive.Dispose()
}
$casePassed = $true
try { Assert-WasmDeploymentArchive -PackagePath $caseZip } catch { $casePassed = $false }
if ($casePassed) { throw 'Case-colliding ZIP entry should have failed validation' }
foreach ($badEntryName in @('kys/game/save/game.db/', 'kys/game/save/game.db/nested.txt')) {
    $collisionZip = Join-Path $Stage "$([guid]::NewGuid()).zip"
    [IO.Compression.ZipFile]::CreateFromDirectory($dist, $collisionZip)
    $collisionArchive = [IO.Compression.ZipFile]::Open($collisionZip, [IO.Compression.ZipArchiveMode]::Update)
    try {
        $badEntry = $collisionArchive.CreateEntry($badEntryName)
        if (-not $badEntryName.EndsWith('/')) {
            $writer = [IO.StreamWriter]::new($badEntry.Open())
            try { $writer.Write('nested') } finally { $writer.Dispose() }
        }
    } finally {
        $collisionArchive.Dispose()
    }
    $collisionPassed = $true
    try { Assert-WasmDeploymentArchive -PackagePath $collisionZip } catch { $collisionPassed = $false }
    if ($collisionPassed) { throw "File/directory ZIP collision '$badEntryName' should have failed validation" }
}
$raw = Join-Path $dist 'kyschess.wasm'
[IO.File]::WriteAllText($raw, 'raw executable')
Check-Package $false
Remove-Item -LiteralPath $raw
$gzip = [IO.File]::OpenWrite((Join-Path $dist 'kyschess.wasm.gz'))
$gzip.SetLength(25MB + 1)
$gzip.Dispose()
Check-Package $false
''', encoding='utf-8')
            completed = subprocess.run(
                ['pwsh', '-NoProfile', '-File', str(script), str(ROOT), directory],
                text=True, encoding='utf-8', capture_output=True,
            )
            self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)


if __name__ == '__main__':
    unittest.main()
