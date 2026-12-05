param(
    [string]$PkgDir = "release_package",
    [string]$GameDir,
    [string]$Version,
    [string]$ZipPath
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

if ([string]::IsNullOrWhiteSpace($GameDir))
{
    $GameDir = Join-Path $PSScriptRoot 'work\game-dev'
}

. (Join-Path $PSScriptRoot 'tools\ReleasePackagingCommon.ps1')

Write-Host "========================================"
Write-Host "Building Release Package"
Write-Host "Target: $PkgDir"
Write-Host "========================================"

# Step 1: Build MSVC Release
Write-Host "[1/5] Building MSVC Release..."
$iconGenerator = Join-Path $PSScriptRoot 'tools\GenerateAppIcons.ps1'
& powershell -ExecutionPolicy Bypass -File $iconGenerator -Target Windows
if ($LASTEXITCODE -ne 0) {
    Write-Error "Icon generation failed!"
    exit 1
}

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    Write-Error "Visual Studio not found!"
    exit 1
}

$msbuild = & $vswhere -latest -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" | Select-Object -First 1
$dumpbin = & $vswhere -latest -find "VC\Tools\MSVC\**\bin\Hostx64\x64\dumpbin.exe" | Select-Object -First 1

if (-not $msbuild) {
    Write-Error "MSBuild not found!"
    exit 1
}
if (-not $dumpbin) {
    Write-Error "dumpbin not found!"
    exit 1
}

$buildProperties = @('/p:Configuration=Release', '/p:Platform=x64')
& $msbuild kys.sln @buildProperties /m "/t:kys;kys_chess_cli"
if ($LASTEXITCODE -ne 0) {
    Write-Error "Build failed!"
    exit 1
}

$gameProject = Join-Path $PSScriptRoot 'src\kys.vcxproj'
$vcpkgTripletDir = & $msbuild $gameProject @buildProperties -nologo -getProperty:_ZVcpkgCurrentInstalledDir
if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($vcpkgTripletDir)) {
    throw 'MSBuild could not resolve the Release vcpkg installation.'
}
$vcpkgBin = Join-Path $vcpkgTripletDir 'bin'
Ensure-PathExists -Path $vcpkgBin -Message "Release vcpkg dependencies not found: $vcpkgBin"

# Step 2: Create package structure
Write-Host "[2/5] Creating package structure..."
if (Test-Path $PkgDir) {
    Remove-Item -Recurse -Force $PkgDir
}
New-Item -ItemType Directory -Path "$PkgDir\bin" -Force | Out-Null

# Step 3: Copy executables and DLLs
Write-Host "[3/5] Copying executables and dependencies..."
$packageExecutableNames = @('kys.exe', 'kys_chess_cli.exe')
$packageExecutablePaths = @()
foreach ($executableName in $packageExecutableNames) {
    $sourcePath = Join-Path $PSScriptRoot "x64\Release\$executableName"
    Ensure-PathExists -Path $sourcePath -Message "Release executable not found: $sourcePath"
    $destinationPath = Join-Path $PkgDir "bin\$executableName"
    Copy-Item $sourcePath $destinationPath -Force
    $packageExecutablePaths += $destinationPath
}

# Resolve the dependency closure from the vcpkg tree used to link the executable.
$processedDlls = @{}
$scannedFiles = @{}
$toScan = @($packageExecutablePaths)
$maxIterations = 5000
$iteration = 0

while ($toScan.Count -gt 0 -and $iteration -lt $maxIterations) {
    $iteration++
    $currentFile = $toScan[0]
    if ($toScan.Count -eq 1) {
        $toScan = @()
    } else {
        $toScan = $toScan[1..($toScan.Count-1)]
    }

    if ($scannedFiles.ContainsKey($currentFile)) { continue }
    $scannedFiles[$currentFile] = $true

    $dumpOutput = & $dumpbin /dependents $currentFile 2>$null
    $dlls = $dumpOutput | Where-Object { $_ -match '^\s+\S+\.dll$' } | ForEach-Object { $_.Trim() }

    foreach ($dll in $dlls) {
        if ($processedDlls.ContainsKey($dll)) { continue }
        $processedDlls[$dll] = $true

        if ($dll -match '^(KERNEL32|USER32|WS2_32|ADVAPI32|SHELL32|ole32|OLEAUT32|GDI32|msvcrt|VCRUNTIME|ucrtbase|api-ms-)') {
            continue
        }

        $sourcePath = Join-Path $vcpkgBin $dll
        if (Test-Path $sourcePath) {
            $targetPath = "$PkgDir\bin\$dll"
            Copy-Item $sourcePath $targetPath -Force
            $toScan += $targetPath
        }
    }
}

# Step 4: Copy resources
Write-Host "[4/5] Copying resources..."
Copy-ReleaseGameAssets -SourceGameDir $GameDir -DestinationGameDir "$PkgDir\game" -Version $Version

# Step 5: Copy changelog and create portable launcher
Write-Host "[5/5] Finalizing package..."
$promoPython = Join-Path $PSScriptRoot '.venv\Scripts\python.exe'
$promoBuilder = Join-Path $PSScriptRoot 'tools\promo\build_page.py'
Ensure-PathExists -Path $promoPython -Message "Promo page Python environment not found: $promoPython"
Ensure-PathExists -Path $promoBuilder -Message "Promo page builder not found: $promoBuilder"
Invoke-NativeCommand -FilePath $promoPython -ArgumentList @(
    $promoBuilder,
    '--game-dir',
    $GameDir,
    '--config-dir',
    (Join-Path $PSScriptRoot 'config'),
    '--output',
    (Join-Path $PkgDir '金群自走棋说明.html')
)

$changelog = Get-ChildItem "docs\*.md" | Where-Object { $_.Name -match '\u66f4\u65b0\u65e5\u5fd7' } | Select-Object -First 1
if ($changelog) {
    Copy-Item $changelog.FullName "$PkgDir\" -Force
}

$launcherPath = Join-Path $PSScriptRoot 'x64\Release\kys_launcher.exe'
Ensure-PathExists -Path $launcherPath -Message "Release launcher not found: $launcherPath"
Copy-Item -LiteralPath $launcherPath -Destination (Join-Path $PkgDir '金群自走棋.exe') -Force

Write-Host "========================================"
Write-Host "Package created in: $PkgDir"
Write-Host "========================================"

if (-not [string]::IsNullOrWhiteSpace($ZipPath)) {
    Write-Host "Creating Windows zip..."
    New-ZipFromDirectory -SourceDir $PkgDir -ZipPath $ZipPath
    $zipInfo = Get-Item $ZipPath
    Write-Host "Windows zip created: $ZipPath ($(Format-FileSize -Bytes $zipInfo.Length))"
}
