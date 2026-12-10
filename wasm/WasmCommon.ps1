Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot '..\tools\ReleasePackagingCommon.ps1')

if ($PSVersionTable.PSVersion.Major -ge 7)
{
    $PSNativeCommandUseErrorActionPreference = $true
}

function Get-WasmPaths
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$WasmDir,

        [string]$VcpkgRoot = $env:VCPKG_ROOT,
        [string]$EmsdkRoot = $env:EMSDK,
        [string]$VcpkgWasm
    )

    if ([string]::IsNullOrWhiteSpace($VcpkgRoot))
    {
        $VcpkgRoot = 'D:\projects\vcpkg'
    }

    if ([string]::IsNullOrWhiteSpace($EmsdkRoot))
    {
        $EmsdkRoot = 'D:\projects\emsdk'
    }

    $projectDir = Split-Path -Parent $WasmDir
    $buildDir = Join-Path $WasmDir 'build'
    $vcpkgManifestRoot = $WasmDir
    $vcpkgInstallRoot = Join-Path $WasmDir 'vcpkg_installed'

    if ([string]::IsNullOrWhiteSpace($VcpkgWasm))
    {
        $VcpkgWasm = Join-Path $vcpkgInstallRoot 'wasm32-emscripten'
    }

    [pscustomobject]@{
        WasmDir = $WasmDir
        ProjectDir = $projectDir
        BuildDir = $buildDir
        VcpkgRoot = $VcpkgRoot
        EmsdkRoot = $EmsdkRoot
        VcpkgManifestRoot = $vcpkgManifestRoot
        VcpkgInstallRoot = $vcpkgInstallRoot
        VcpkgWasm = $VcpkgWasm
        CMakeDir = Join-Path $VcpkgRoot 'downloads\tools\cmake-3.31.10-windows\cmake-3.31.10-windows-x86_64\bin'
        NinjaDir = Join-Path $VcpkgRoot 'downloads\tools\ninja-1.13.2-windows'
        EmsdkEnv = Join-Path $EmsdkRoot 'emsdk_env.ps1'
    }
}

function Install-WasmDependencies
{
    param(
        [Parameter(Mandatory = $true)]
        [pscustomobject]$Paths
    )

    $vcpkgExe = Join-Path $Paths.VcpkgRoot 'vcpkg.exe'
    Ensure-PathExists -Path $vcpkgExe -Message "vcpkg.exe not found at $vcpkgExe"

    $manifestFile = Join-Path $Paths.VcpkgManifestRoot 'vcpkg.json'
    Ensure-PathExists -Path $manifestFile -Message "WASM vcpkg manifest not found at $manifestFile"

    $overlayTriplets = Join-Path $Paths.WasmDir 'triplets'
    $wasmOverlayPorts = Join-Path $Paths.WasmDir 'ports'

    Write-Host '=== Installing WASM dependencies ==='
    New-Item -ItemType Directory -Force -Path $Paths.VcpkgInstallRoot | Out-Null

    $arguments = @(
        'install',
        '--x-wait-for-lock',
        "--x-manifest-root=$($Paths.VcpkgManifestRoot)",
        "--x-install-root=$($Paths.VcpkgInstallRoot)",
        '--triplet=wasm32-emscripten',
        "--overlay-triplets=$overlayTriplets"
    )

    if (Test-Path $wasmOverlayPorts)
    {
        $arguments += "--overlay-ports=$wasmOverlayPorts"
    }

    Invoke-NativeCommand -FilePath $vcpkgExe -ArgumentList $arguments
}

function Add-PathEntry
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$PathEntry
    )

    if (-not (Test-Path $PathEntry))
    {
        return
    }

    $separator = [IO.Path]::PathSeparator
    $entries = @($env:PATH -split [regex]::Escape($separator))
    if ($entries -notcontains $PathEntry)
    {
        $env:PATH = "$PathEntry$separator$env:PATH"
    }
}

function Set-EmscriptenEnvironment
{
    param(
        [Parameter(Mandatory = $true)]
        [pscustomobject]$Paths
    )

    if (-not (Test-Path $Paths.EmsdkEnv))
    {
        throw "emsdk_env.ps1 not found at $($Paths.EmsdkEnv)"
    }

    & $Paths.EmsdkEnv | Out-Null

    $env:EMSDK = $Paths.EmsdkRoot
    $env:EMSCRIPTEN_ROOT = Join-Path $Paths.EmsdkRoot 'upstream\emscripten'
    $env:EM_CONFIG = Join-Path $Paths.EmsdkRoot '.emscripten'

    Add-PathEntry -PathEntry $Paths.CMakeDir
    Add-PathEntry -PathEntry $Paths.NinjaDir
}

function Invoke-ProjectPython
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$ProjectDir,

        [Parameter(Mandatory = $true)]
        [string[]]$ArgumentList
    )

    $venvPython = Join-Path $ProjectDir '.venv\Scripts\python.exe'
    if (Test-Path $venvPython)
    {
        Invoke-NativeCommand -FilePath $venvPython -ArgumentList $ArgumentList
        return
    }

    $python = Get-Command python -ErrorAction SilentlyContinue
    if ($null -ne $python)
    {
        Invoke-NativeCommand -FilePath $python.Source -ArgumentList $ArgumentList
        return
    }

    $py = Get-Command py -ErrorAction SilentlyContinue
    if ($null -ne $py)
    {
        Invoke-NativeCommand -FilePath $py.Source -ArgumentList (@('-3') + $ArgumentList)
        return
    }

    throw 'Python was not found. Install Python or create .venv before running this script.'
}

function Build-WasmPromoPage
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$ProjectDir,

        [Parameter(Mandatory = $true)]
        [string]$GameDir,

        [Parameter(Mandatory = $true)]
        [string]$OutputPath
    )

    Write-Host '=== Building promo page ==='
    Invoke-ProjectPython -ProjectDir $ProjectDir -ArgumentList @(
        (Join-Path $ProjectDir 'tools\promo\build_page.py'),
        '--game-dir',
        $GameDir,
        '--config-dir',
        (Join-Path $ProjectDir 'config'),
        '--output',
        $OutputPath,
        '--play-url',
        (Get-WasmMainHtmlFileName)
    )
}

function Invoke-WasmConfigureBuild
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$WasmDir,

        [Parameter(Mandatory = $true)]
        [string]$BuildDir,

        [Parameter(Mandatory = $true)]
        [string]$DepsDir,

        [string]$BuildType = 'Release'
    )

    New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

    Push-Location $BuildDir
    try
    {
        Write-Host '=== Configuring ==='
        Invoke-NativeCommand -FilePath 'emcmake' -ArgumentList @(
            'cmake',
            $WasmDir,
            "-DCMAKE_BUILD_TYPE=$BuildType",
            "-DWASM_DEPS_DIR=$DepsDir",
            "-DCMAKE_PREFIX_PATH=$DepsDir",
            '-G',
            'Ninja'
        )

        Write-Host ''
        Write-Host '=== Building ==='
        Invoke-NativeCommand -FilePath 'emmake' -ArgumentList @('ninja')
        Invoke-ProjectPython -ProjectDir (Split-Path -Parent $WasmDir) -ArgumentList @(
            (Join-Path $WasmDir 'compress_wasm.py'),
            (Join-Path $BuildDir 'kyschess.wasm')
        )
    }
    finally
    {
        Pop-Location
    }
}

function Get-WasmMainHtmlFileName
{
    'kyschess.html'
}

function Get-WasmManifestFileName
{
    'kys_manifest.js'
}

function Initialize-WasmGameAssets
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$ProjectDir,

        [Parameter(Mandatory = $true)]
        [string]$WasmDir,

        [Parameter(Mandatory = $true)]
        [string]$SourceGameDir,

        [Parameter(Mandatory = $true)]
        [string]$DestinationGameDir,

        [Parameter(Mandatory = $true)]
        [string]$ManifestPath,

        [string]$Version
    )

    # Older builds linked this directory to the source assets. Delete only the link.
    $destination = Get-Item -LiteralPath $DestinationGameDir -ErrorAction SilentlyContinue
    if ($null -ne $destination -and ($destination.Attributes -band [IO.FileAttributes]::ReparsePoint))
    {
        [IO.Directory]::Delete($destination.FullName)
    }

    Copy-ReleaseGameAssets -SourceGameDir $SourceGameDir -DestinationGameDir $DestinationGameDir -Version $Version
    foreach ($requiredAsset in Get-WasmRequiredGameAssetNames)
    {
        $requiredPath = Join-Path $DestinationGameDir $requiredAsset
        Ensure-PathExists -Path $requiredPath -Message "Required WASM game asset missing: $requiredPath"
    }

    Write-Host '=== Subsetting WASM fonts ==='
    Invoke-ProjectPython -ProjectDir $ProjectDir -ArgumentList @(
        (Join-Path $WasmDir 'prepare_fonts.py'),
        '--project-dir',
        $ProjectDir,
        '--game-dir',
        $DestinationGameDir
    )
    Invoke-ProjectPython -ProjectDir $ProjectDir -ArgumentList @(
        (Join-Path $WasmDir 'prepare_soundfont.py'),
        (Join-Path $DestinationGameDir 'music\mid.sf2'),
        (Join-Path $DestinationGameDir 'music\mid.sf3')
    )
    foreach ($assetName in Get-WasmExcludedGameAssetNames)
    {
        Remove-Item -LiteralPath (Join-Path $DestinationGameDir $assetName)
    }

    Write-Host '=== Generating manifest ==='
    Invoke-ProjectPython -ProjectDir $ProjectDir -ArgumentList @(
        (Join-Path $WasmDir 'gen_manifest.py'),
        $DestinationGameDir,
        $ManifestPath
    )
}

function Get-WasmBuildArtifactNames
{
    @(
        (Get-WasmMainHtmlFileName)
        'kyschess.js'
        (Get-WasmManifestFileName)
        'kyschess.wasm'
    )
}

function Get-WasmSiteAssetNames
{
    @(
        'wasm-loader.js'
        'favicon.png'
        'apple-touch-icon.png'
        'icon-192.png'
        'icon-512.png'
        'site.webmanifest'
    )
}

function Get-WasmRequiredGameAssetNames
{
    @(
        'resource/kit-palace-estate.zip'
        'resource/kit-shared-nature.zip'
        'resource/kit-mountain-sect.zip'
        'resource/kit-snow-mountain.zip'
        'resource/kit-mountain-cave.zip'
        'resource/kit-riverside.zip'
    )
}

function Get-WasmDeploymentArtifactNames
{
    'index.html'
    Get-WasmBuildArtifactNames | ForEach-Object {
        if ($_ -eq 'kyschess.wasm') { "$_.gz" } else { $_ }
    }
    Get-WasmSiteAssetNames
    'kys/game/music/mid.sf3'
    'kys/game/music/mid.sf3.gz'
    'kys/game/font/wasm/chinese.ttf'
    'kys/game/font/wasm/chinese.ttf.gz'
    'kys/game/font/wasm/english.ttf'
    'kys/game/font/wasm/english.ttf.gz'
    'kys/game/save/game.db'
    Get-WasmRequiredGameAssetNames | ForEach-Object { "kys/game/$_" }
}

function Get-WasmRequiredManifestGameAssetNames
{
    Get-WasmDeploymentArtifactNames | Where-Object {
        $_.StartsWith('kys/game/', [System.StringComparison]::Ordinal) -and -not $_.EndsWith('.gz', [System.StringComparison]::Ordinal)
    } | ForEach-Object {
        $_.Substring('kys/game/'.Length)
    }
}

function Get-WasmExcludedGameAssetNames
{
    'music/mid.sf2'
    'font/chinese.ttf'
    'font/english.ttf'
}

function Get-WasmBuildArtifactPaths
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$BuildDir
    )

    foreach ($artifactName in Get-WasmBuildArtifactNames)
    {
        Join-Path $BuildDir $artifactName
    }
}

function Get-WasmDeploymentArtifactPaths
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$DistDir
    )

    foreach ($artifactName in Get-WasmDeploymentArtifactNames)
    {
        Join-Path $DistDir $artifactName
    }
}

function Test-WasmManifestIncludedGameAsset
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$RelativePath
    )

    $normalized = $RelativePath.Replace('\', '/')
    if ($normalized.EndsWith('.gz', [System.StringComparison]::Ordinal) -or
        $normalized.EndsWith('.br', [System.StringComparison]::Ordinal))
    {
        return $false
    }
    $excludedAssets = [System.Collections.Generic.HashSet[string]]::new(
        [string[]](Get-WasmExcludedGameAssetNames),
        [System.StringComparer]::Ordinal
    )
    return -not $excludedAssets.Contains($normalized)
}

function Assert-WasmManifestContent
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$Content,

        [Parameter(Mandatory = $true)]
        [string]$Source,

        [System.Collections.Generic.IDictionary[string, long]]$ExpectedGameFileSizes = $null
    )

    $pattern = '\A(?:[ \t]*//[^\r\n]*\r?\n)*var KYS_MANIFEST = \{\r?\n  dirs: (\[[^\r\n]*\]),\r?\n  files: (\[[^\r\n]*\]),\r?\n  sizes: (\[[^\r\n]*\])\r?\n\};\r?\n?\z'
    $match = [regex]::Match($Content, $pattern)
    if (-not $match.Success)
    {
        throw "WASM asset manifest does not match the generated KYS_MANIFEST format: $Source"
    }

    $manifestJson = '{"dirs":' + $match.Groups[1].Value + ',"files":' + $match.Groups[2].Value + ',"sizes":' + $match.Groups[3].Value + '}'
    $manifest = ConvertFrom-Json -InputObject $manifestJson
    if ($manifest.dirs -isnot [System.Array] -or $manifest.files -isnot [System.Array] -or $manifest.sizes -isnot [System.Array])
    {
        throw "WASM asset manifest dirs, files, and sizes must be arrays: $Source"
    }
    if ($manifest.sizes.Count -ne $manifest.files.Count)
    {
        throw "WASM asset manifest sizes count ($($manifest.sizes.Count)) does not match files count ($($manifest.files.Count)): $Source"
    }

    $canonicalDirPattern = '\A/game(?:/[^/\0\\]+)*\z'
    $canonicalFilePattern = '\A/game(?:/[^/\0\\]+)+\z'
    $hasDotSegment = {
        param([string]$PathValue)
        foreach ($segment in ($PathValue -split '/'))
        {
            if ($segment -eq '.' -or $segment -eq '..')
            {
                return $true
            }
        }
        return $false
    }

    $createdDirs = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::Ordinal)
    for ($i = 0; $i -lt $manifest.dirs.Count; $i++)
    {
        $entry = $manifest.dirs[$i]
        if ($entry -isnot [string] -or $entry -cnotmatch $canonicalDirPattern -or (& $hasDotSegment $entry))
        {
            throw "WASM asset manifest dirs contains a noncanonical entry at index ${i}: $Source"
        }
        $slashIndex = $entry.LastIndexOf('/')
        if ($slashIndex -le 0 -or $createdDirs.Contains($entry.Substring(0, $slashIndex)))
        {
            [void]$createdDirs.Add($entry)
        }
    }

    $fileSizes = [System.Collections.Generic.Dictionary[string, long]]::new([System.StringComparer]::Ordinal)
    for ($i = 0; $i -lt $manifest.files.Count; $i++)
    {
        $fileEntry = $manifest.files[$i]
        $sizeEntry = $manifest.sizes[$i]
        if ($fileEntry -isnot [string] -or $fileEntry -cnotmatch $canonicalFilePattern -or (& $hasDotSegment $fileEntry))
        {
            throw "WASM asset manifest files contains a noncanonical entry at index ${i}: $Source"
        }
        if (($sizeEntry -isnot [int] -and $sizeEntry -isnot [long]) -or $sizeEntry -lt 0)
        {
            throw "WASM asset manifest sizes contains an invalid size at index ${i}: $Source"
        }
        if ($fileSizes.ContainsKey($fileEntry))
        {
            throw "WASM asset manifest files contains duplicate entry '$fileEntry': $Source"
        }
        $fileSizes[$fileEntry] = [long]$sizeEntry
    }

    $validateEntry = {
        param([string]$ManifestEntry, [bool]$RequirePositiveSize, [Nullable[long]]$ExpectedSize)
        if (-not $fileSizes.ContainsKey($ManifestEntry))
        {
            throw "WASM asset manifest files array is missing required asset '$ManifestEntry': $Source"
        }
        if ($RequirePositiveSize -and $fileSizes[$ManifestEntry] -le 0)
        {
            throw "WASM asset manifest declares zero size for required asset '$ManifestEntry': $Source"
        }
        if ($null -ne $ExpectedSize -and $fileSizes[$ManifestEntry] -ne $ExpectedSize)
        {
            throw "WASM asset manifest size mismatch for '$ManifestEntry' (manifest=$($fileSizes[$ManifestEntry]), packaged=$ExpectedSize): $Source"
        }
        if ($createdDirs.Contains($ManifestEntry))
        {
            throw "WASM asset manifest dirs collides with file path '$ManifestEntry': $Source"
        }
        $parentDir = $ManifestEntry.Substring(0, $ManifestEntry.LastIndexOf('/'))
        if (-not $createdDirs.Contains($parentDir))
        {
            throw "WASM asset manifest dirs cannot create parent directory '$parentDir' in order for '$ManifestEntry': $Source"
        }
    }

    foreach ($requiredAsset in Get-WasmRequiredManifestGameAssetNames)
    {
        & $validateEntry "/game/$requiredAsset" $true $null
    }

    if ($null -ne $ExpectedGameFileSizes)
    {
        foreach ($pair in $ExpectedGameFileSizes.GetEnumerator())
        {
            & $validateEntry $pair.Key $false $pair.Value
        }
        if ($fileSizes.Count -ne $ExpectedGameFileSizes.Count)
        {
            throw "WASM asset manifest files count ($($fileSizes.Count)) does not match packaged game asset count ($($ExpectedGameFileSizes.Count)): $Source"
        }
    }
}

function Assert-WasmPromoPageContent
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$Content,

        [Parameter(Mandatory = $true)]
        [string]$Source
    )

    $mainHtmlFileName = Get-WasmMainHtmlFileName
    if ($Content.IndexOf($mainHtmlFileName, [System.StringComparison]::Ordinal) -lt 0 -or
        $Content.IndexOf('http-equiv="refresh"', [System.StringComparison]::OrdinalIgnoreCase) -ge 0)
    {
        throw "WASM promo page is invalid: $Source"
    }
}

function Assert-WasmDeploymentDirectory
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$DistDir
    )

    Ensure-PathExists -Path (Join-Path $DistDir 'kys\game') -Message "Game assets not found in $DistDir. Run package.ps1 first."

    foreach ($artifactPath in Get-WasmDeploymentArtifactPaths -DistDir $DistDir)
    {
        Ensure-PathExists -Path $artifactPath -Message "WASM deployment artifact missing: $artifactPath"
        $item = Get-Item -LiteralPath $artifactPath
        if ($item.PSIsContainer -or $item.Length -eq 0)
        {
            throw "WASM deployment artifact must be a nonempty file: $artifactPath"
        }
    }

    foreach ($assetName in Get-WasmExcludedGameAssetNames)
    {
        if (Test-Path -LiteralPath (Join-Path $DistDir "kys/game/$assetName"))
        {
            throw "WASM deployment contains native-only asset: $assetName"
        }
    }

    if (Test-Path (Join-Path $DistDir 'kyschess.wasm'))
    {
        throw 'WASM deployment must contain only the gzip executable, not kyschess.wasm.'
    }
    if ((Get-Item (Join-Path $DistDir 'kyschess.wasm.gz')).Length -gt 25MB)
    {
        throw 'Compressed WASM exceeds the Cloudflare Pages 25 MiB asset limit.'
    }

    $indexPath = Join-Path $DistDir 'index.html'
    Assert-WasmPromoPageContent -Content (Get-Content -Raw $indexPath) -Source $indexPath

    $gameDir = (Get-Item -LiteralPath (Join-Path $DistDir 'kys\game')).FullName
    $expectedGameFileSizes = [System.Collections.Generic.Dictionary[string, long]]::new([System.StringComparer]::Ordinal)
    foreach ($filePath in [System.IO.Directory]::EnumerateFiles($gameDir, '*', [System.IO.SearchOption]::AllDirectories))
    {
        $relPath = $filePath.Substring($gameDir.Length + 1).Replace('\', '/')
        if (Test-WasmManifestIncludedGameAsset -RelativePath $relPath)
        {
            $expectedGameFileSizes["/game/$relPath"] = [long]([System.IO.FileInfo]::new($filePath)).Length
        }
    }

    $manifestPath = Join-Path $DistDir (Get-WasmManifestFileName)
    Assert-WasmManifestContent -Content (Get-Content -Raw $manifestPath) -Source $manifestPath -ExpectedGameFileSizes $expectedGameFileSizes
}

function Assert-WasmDeploymentArchive
{
    param(
        [Parameter(Mandatory = $true)]
        [string]$PackagePath
    )

    Ensure-PathExists -Path $PackagePath -Message "WASM package not found: $PackagePath"

    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [System.IO.Compression.ZipFile]::OpenRead($PackagePath)
    try
    {
        foreach ($artifactName in Get-WasmDeploymentArtifactNames)
        {
            $entry = $archive.GetEntry($artifactName)
            if ($null -eq $entry -or $entry.Length -eq 0)
            {
                throw "WASM package is missing deployment artifact: $artifactName"
            }
        }

        if ($archive.GetEntry('kyschess.wasm.gz').Length -gt 25MB)
        {
            throw 'Compressed WASM exceeds the Cloudflare Pages 25 MiB asset limit.'
        }

        $indexEntry = $archive.GetEntry('index.html')
        $reader = [System.IO.StreamReader]::new($indexEntry.Open())
        try
        {
            Assert-WasmPromoPageContent -Content $reader.ReadToEnd() -Source "$PackagePath/index.html"
        }
        finally
        {
            $reader.Dispose()
        }

        $seenArchiveFiles = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
        $seenArchiveDirs = [System.Collections.Generic.Dictionary[string, string]]::new([System.StringComparer]::OrdinalIgnoreCase)
        $reservedDeviceNames = [System.Collections.Generic.HashSet[string]]::new(
            [string[]]@(
                'CON', 'PRN', 'AUX', 'NUL', 'CONIN$', 'CONOUT$', 'CLOCK$',
                'COM0', 'COM1', 'COM2', 'COM3', 'COM4', 'COM5', 'COM6', 'COM7', 'COM8', 'COM9',
                "COM$([char]0x00B9)", "COM$([char]0x00B2)", "COM$([char]0x00B3)",
                'LPT0', 'LPT1', 'LPT2', 'LPT3', 'LPT4', 'LPT5', 'LPT6', 'LPT7', 'LPT8', 'LPT9',
                "LPT$([char]0x00B9)", "LPT$([char]0x00B2)", "LPT$([char]0x00B3)"
            ),
            [System.StringComparer]::OrdinalIgnoreCase
        )
        $assertValidArchiveSegment = {
            param([string]$Segment, [string]$RawName)
            $stem = ($Segment -split '\.', 2)[0].TrimEnd(' ')
            if ([string]::IsNullOrEmpty($Segment) -or
                $Segment -eq '.' -or
                $Segment -eq '..' -or
                $Segment.Trim() -cne $Segment -or
                $Segment.EndsWith('.', [System.StringComparison]::Ordinal) -or
                $Segment -match '[<>:"|?*\x00-\x1F]' -or
                $reservedDeviceNames.Contains($stem))
            {
                throw "WASM package contains noncanonical archive entry: $RawName"
            }
        }
        $registerArchiveDir = {
            param([string]$DirPath, [string]$RawName)
            $segments = $DirPath -split '/'
            $prefix = ''
            foreach ($segment in $segments)
            {
                & $assertValidArchiveSegment $segment $RawName
                $prefix = if ($prefix) { "$prefix/$segment" } else { $segment }
                if ($seenArchiveFiles.Contains($prefix))
                {
                    throw "WASM package has file/directory path collision at: $prefix"
                }
                if ($seenArchiveDirs.ContainsKey($prefix))
                {
                    if (-not [string]::Equals($seenArchiveDirs[$prefix], $prefix, [System.StringComparison]::Ordinal))
                    {
                        throw "WASM package has case-colliding directory path: $prefix vs $($seenArchiveDirs[$prefix])"
                    }
                }
                else
                {
                    $seenArchiveDirs[$prefix] = $prefix
                }
            }
        }
        $expectedGameFileSizes = [System.Collections.Generic.Dictionary[string, long]]::new([System.StringComparer]::Ordinal)
        $hasGameAsset = $false
        foreach ($entry in $archive.Entries)
        {
            $entryPath = $entry.FullName.Replace('\', '/')
            if ($entryPath.EndsWith('/', [System.StringComparison]::Ordinal))
            {
                $dirPath = $entryPath.Substring(0, $entryPath.Length - 1)
                if ([string]::IsNullOrEmpty($dirPath))
                {
                    throw "WASM package contains noncanonical archive entry: $($entry.FullName)"
                }
                & $registerArchiveDir $dirPath $entry.FullName
                continue
            }
            $segments = $entryPath -split '/'
            foreach ($segment in $segments)
            {
                & $assertValidArchiveSegment $segment $entry.FullName
            }
            if ($segments.Count -gt 1)
            {
                & $registerArchiveDir ($entryPath.Substring(0, $entryPath.LastIndexOf('/'))) $entry.FullName
            }
            if ($seenArchiveDirs.ContainsKey($entryPath))
            {
                throw "WASM package has file/directory path collision at: $entryPath"
            }
            if (-not $seenArchiveFiles.Add($entryPath))
            {
                throw "WASM package contains duplicate archive entry: $entryPath"
            }
            if ($entryPath.StartsWith('kys/game/', [System.StringComparison]::Ordinal))
            {
                if ($entry.Length -gt 0)
                {
                    $hasGameAsset = $true
                }
                $relPath = $entryPath.Substring('kys/game/'.Length)
                if (Test-WasmManifestIncludedGameAsset -RelativePath $relPath)
                {
                    $expectedGameFileSizes["/game/$relPath"] = [long]$entry.Length
                }
            }
        }

        foreach ($assetName in Get-WasmExcludedGameAssetNames)
        {
            $excludedPath = "kys/game/$assetName"
            if ($seenArchiveFiles.Contains($excludedPath) -or $seenArchiveDirs.ContainsKey($excludedPath))
            {
                throw "WASM package contains native-only asset: $assetName"
            }
        }

        if ($seenArchiveFiles.Contains('kyschess.wasm') -or $seenArchiveDirs.ContainsKey('kyschess.wasm'))
        {
            throw 'WASM package must contain only the gzip executable, not kyschess.wasm.'
        }

        if (-not $hasGameAsset)
        {
            throw 'WASM package does not contain game assets under kys/game/.'
        }

        $manifestFileName = Get-WasmManifestFileName
        $manifestEntry = $archive.GetEntry($manifestFileName)
        $manifestReader = [System.IO.StreamReader]::new($manifestEntry.Open())
        try
        {
            Assert-WasmManifestContent -Content $manifestReader.ReadToEnd() -Source "$PackagePath/$manifestFileName" -ExpectedGameFileSizes $expectedGameFileSizes
        }
        finally
        {
            $manifestReader.Dispose()
        }
    }
    finally
    {
        $archive.Dispose()
    }
}
