#Requires -Version 5.1
<#
.SYNOPSIS
    Builds Subsurface on Windows with MSVC and Qt6.

.DESCRIPTION
    This script builds Subsurface including libdivecomputer and the googlemaps
    plugin. It assumes vcpkg dependencies are already installed (run
    setup-dependencies.ps1 first).

.PARAMETER VcpkgRoot
    Path to the vcpkg installation. Defaults to $env:VCPKG_ROOT or C:\vcpkg.

.PARAMETER Qt6Dir
    Path to Qt6 installation. Defaults to $env:Qt6_DIR.

.PARAMETER BuildType
    Build type: Debug or Release. Defaults to Release.

.PARAMETER SourceDir
    Path to Subsurface source. Defaults to the repository root.

.PARAMETER BuildDir
    Path for build output. Defaults to <SourceDir>\build-msvc.

.PARAMETER Clean
    If specified, removes the build directory before building.

.PARAMETER SkipLibdivecomputer
    Skip building libdivecomputer (use if already built).

.PARAMETER SkipGooglemaps
    Skip building the googlemaps plugin.

.PARAMETER SkipQlitehtml
    Skip building the qlitehtml library.

.PARAMETER Jobs
    Number of parallel build jobs. Defaults to number of processors.

.EXAMPLE
    .\build.ps1

.EXAMPLE
    .\build.ps1 -BuildType Debug -Clean

.EXAMPLE
    .\build.ps1 -Qt6Dir "C:\Qt\6.10.3\msvc2022_64"
#>

param(
    [string]$VcpkgRoot = "",
    [string]$Qt6Dir = "",
    [string]$BuildType = "Release",
    [string]$SourceDir = "",
    [string]$BuildDir = "",
    [switch]$Clean,
    [switch]$SkipLibdivecomputer,
    [switch]$SkipGooglemaps,
    [switch]$SkipQlitehtml,
    [int]$Jobs = 0
)

$ErrorActionPreference = "Stop"

# This script checks $LASTEXITCODE after native commands itself. PowerShell 7.4+ can instead raise
# an error for a non-zero exit code when a caller sets this preference, which would bypass those
# checks and their cleanup. Setting it here is local to the script and is ignored by PowerShell 5.1.
$PSNativeCommandUseErrorActionPreference = $false

# ---------------------------------------------------------------
# Helper functions
# ---------------------------------------------------------------

function Write-Step {
    param([string]$Message)
    Write-Host ""
    Write-Host "===============================================================================" -ForegroundColor Cyan
    Write-Host " $Message" -ForegroundColor Cyan
    Write-Host "===============================================================================" -ForegroundColor Cyan
    Write-Host ""
}

function Test-Command {
    param([string]$Command)
    $null = Get-Command $Command -ErrorAction SilentlyContinue
    return $?
}

function ConvertTo-ComparablePath {
    # Return a path with native separators, no "." or ".." segments and no trailing separator,
    # so that equivalent spellings of one directory compare equal. The path need not exist.
    param([string]$Path)
    $full = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
    return $full.Replace('/', '\').TrimEnd('\')
}

function Test-PathIsWithin {
    param(
        [string]$Path,
        [string]$Parent
    )
    $comparablePath = ConvertTo-ComparablePath $Path
    $comparableParent = ConvertTo-ComparablePath $Parent
    return $comparablePath.StartsWith("$comparableParent\", [System.StringComparison]::OrdinalIgnoreCase)
}

function Update-PathEnvironment {
    [CmdletBinding(SupportsShouldProcess)]
    param()

    $pathVariables = @(
        [System.Environment]::GetEnvironmentVariables('Process').GetEnumerator() |
            Where-Object { [string]::Equals([string]$_.Key, 'Path', [System.StringComparison]::OrdinalIgnoreCase) }
    )

    if ($pathVariables.Count -le 1) {
        return
    }

    $pathEntries = New-Object System.Collections.Generic.List[string]
    $seenPathEntries = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
    foreach ($variable in $pathVariables) {
        foreach ($entry in ([string]$variable.Value -split ';')) {
            if ($entry -and $seenPathEntries.Add($entry)) {
                $pathEntries.Add($entry)
            }
        }
    }

    if (-not $PSCmdlet.ShouldProcess("process environment Path", "deduplicate case-variant variables")) {
        return
    }

    foreach ($variable in $pathVariables) {
        [System.Environment]::SetEnvironmentVariable([string]$variable.Key, $null, 'Process')
    }

    [System.Environment]::SetEnvironmentVariable('Path', ($pathEntries -join ';'), 'Process')
}

# ---------------------------------------------------------------
# Determine paths
# ---------------------------------------------------------------

# Source directory (repository root)
if (-not $SourceDir) {
    $SourceDir = (Get-Item "$PSScriptRoot\..\..").FullName
}

# Build directory
if (-not $BuildDir) {
    $BuildDir = Join-Path $SourceDir "build-msvc"
}

# Install directory (for libdivecomputer)
$InstallDir = Join-Path $SourceDir "install-msvc"

# Jobs
if ($Jobs -le 0) {
    $Jobs = $env:NUMBER_OF_PROCESSORS
    if (-not $Jobs) { $Jobs = 4 }
}

# ---------------------------------------------------------------
# Find vcpkg
# ---------------------------------------------------------------

if (-not $VcpkgRoot) {
    if ($env:VCPKG_ROOT) {
        $VcpkgRoot = $env:VCPKG_ROOT
    } elseif (Test-Path "C:\vcpkg") {
        $VcpkgRoot = "C:\vcpkg"
    } else {
        Write-Error @"
vcpkg not found. Please either:
1. Set the VCPKG_ROOT environment variable
2. Install vcpkg to C:\vcpkg
3. Specify -VcpkgRoot parameter

Run .\setup-dependencies.ps1 after installing vcpkg.
"@
        exit 1
    }
}

$vcpkgInstalled = Join-Path $VcpkgRoot "installed\x64-windows"
if (-not (Test-Path $vcpkgInstalled)) {
    Write-Error @"
vcpkg dependencies not installed. Run:
    .\setup-dependencies.ps1
"@
    exit 1
}

# ---------------------------------------------------------------
# Find Qt6
# ---------------------------------------------------------------

if (-not $Qt6Dir) {
    if ($env:Qt6_DIR) {
        $Qt6Dir = $env:Qt6_DIR
    } else {
        # Try common Qt installation paths
        $qtPaths = @(
            "C:\Qt\6.10*\msvc2026_64",
            "C:\Qt\6.10*\msvc2022_64",
            "$env:USERPROFILE\Qt\6.10*\msvc2026_64",
            "$env:USERPROFILE\Qt\6.10*\msvc2022_64",
            "C:\Qt\6.8*\msvc2026_64",
            "C:\Qt\6.7*\msvc2026_64",
            "C:\Qt\6.6*\msvc2026_64",
            "C:\Qt\6.8*\msvc2022_64",
            "C:\Qt\6.7*\msvc2022_64",
            "C:\Qt\6.6*\msvc2022_64",
            "$env:USERPROFILE\Qt\6.8*\msvc2026_64",
            "$env:USERPROFILE\Qt\6.7*\msvc2026_64",
            "$env:USERPROFILE\Qt\6.8*\msvc2022_64",
            "$env:USERPROFILE\Qt\6.7*\msvc2022_64"
        )
        foreach ($pattern in $qtPaths) {
            $found = Get-ChildItem -Path $pattern -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($found) {
                $Qt6Dir = $found.FullName
                break
            }
        }
    }
}

if (-not $Qt6Dir -or -not (Test-Path $Qt6Dir)) {
    Write-Error @"
Qt6 not found. Please either:
1. Set the Qt6_DIR environment variable
2. Install Qt 6.10 to C:\Qt
3. Specify -Qt6Dir parameter

Install Qt from: https://www.qt.io/download-qt-installer
"@
    exit 1
}

# ---------------------------------------------------------------
# Verify tools
# ---------------------------------------------------------------

Write-Step "Checking prerequisites"

Write-Host "Source directory: $SourceDir"
Write-Host "Build directory:  $BuildDir"
Write-Host "Install directory: $InstallDir"
Write-Host "vcpkg:            $VcpkgRoot"
Write-Host "Qt6:              $Qt6Dir"
Write-Host "Build type:       $BuildType"
Write-Host "Parallel jobs:    $Jobs"
Write-Host ""

# Check for required tools
$missingTools = @()

if (-not (Test-Command "cmake")) {
    $missingTools += "cmake"
}
if (-not (Test-Command "ninja")) {
    $missingTools += "ninja"
}
if (-not (Test-Command "msbuild")) {
    $missingTools += "msbuild (run from Developer Command Prompt or use setup-msvc.ps1)"
}

if ($missingTools.Count -gt 0) {
    Write-Error "Missing required tools: $($missingTools -join ', ')"
    exit 1
}

Write-Host "All prerequisites found." -ForegroundColor Green

# The main CMake cache retains Qt package paths even when CMAKE_PREFIX_PATH changes.
# Require an explicit clean build rather than mixing objects from different Qt versions.
$cmakeCache = Join-Path $BuildDir "CMakeCache.txt"
if (-not $Clean -and (Test-Path -LiteralPath $cmakeCache)) {
    $cachedPrefix = Get-Content -LiteralPath $cmakeCache |
        Where-Object { $_ -match '^CMAKE_PREFIX_PATH:[^=]*=' } |
        Select-Object -First 1
    $cachedQtDir = if ($cachedPrefix) { (($cachedPrefix -split '=', 2)[1] -split ';')[0] }
    # Optional components that were not found, such as Qt6Location, are cached as <name>-NOTFOUND.
    $cachedQtPackageDirs = Get-Content -LiteralPath $cmakeCache |
        Where-Object { $_ -match '^(QT|Qt6[A-Za-z0-9_]*)_DIR:[^=]*=' } |
        ForEach-Object { ($_ -split '=', 2)[1] } |
        Where-Object { $_ -and $_ -notlike '*-NOTFOUND' }
    # -ne on strings is case-insensitive, which matches Windows paths.
    if (-not $cachedQtDir -or
        (ConvertTo-ComparablePath $cachedQtDir) -ne (ConvertTo-ComparablePath $Qt6Dir) -or
        ($cachedQtPackageDirs | Where-Object { -not (Test-PathIsWithin $_ $Qt6Dir) })) {
        Write-Error "The build directory was configured with a different or unknown Qt installation. Rerun with -Clean to switch to $Qt6Dir."
        exit 1
    }
}

# ---------------------------------------------------------------
# Clean if requested
# ---------------------------------------------------------------

if ($Clean) {
    Write-Step "Cleaning build directories"
    if (Test-Path $BuildDir) {
        Remove-Item -Recurse -Force $BuildDir
        Write-Host "Removed $BuildDir"
    }
    if (Test-Path $InstallDir) {
        Remove-Item -Recurse -Force $InstallDir
        Write-Host "Removed $InstallDir"
    }
}

# Create directories
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
New-Item -ItemType Directory -Force -Path "$InstallDir\bin" | Out-Null
New-Item -ItemType Directory -Force -Path "$InstallDir\lib" | Out-Null
New-Item -ItemType Directory -Force -Path "$InstallDir\include" | Out-Null

# ---------------------------------------------------------------
# Build libdivecomputer
# ---------------------------------------------------------------

if (-not $SkipLibdivecomputer) {
    Write-Step "Building libdivecomputer"

    $libdcDir = Join-Path $SourceDir "libdivecomputer"
    $libdcProj = Join-Path $libdcDir "contrib\msvc\libdivecomputer.vcxproj"

    if (-not (Test-Path $libdcProj)) {
        Write-Error "libdivecomputer MSVC project not found at $libdcProj"
        exit 1
    }

    # Parse version info from configure.ac (following upstream's approach)
    $configureAc = Get-Content (Join-Path $libdcDir "configure.ac") -Raw

    if ($configureAc -match 'm4_define\(\[dc_version_major\],\[(\d+)\]\)') {
        $major = $matches[1]
    } else { $major = "0" }

    if ($configureAc -match 'm4_define\(\[dc_version_minor\],\[(\d+)\]\)') {
        $minor = $matches[1]
    } else { $minor = "0" }

    if ($configureAc -match 'm4_define\(\[dc_version_micro\],\[(\d+)\]\)') {
        $micro = $matches[1]
    } else { $micro = "0" }

    if ($configureAc -match 'm4_define\(\[dc_version_suffix\],\[([^\]]*)\]\)') {
        $suffix = $matches[1]
        $version = "$major.$minor.$micro-$suffix"
    } else {
        $version = "$major.$minor.$micro"
    }

    Write-Host "Parsed version from configure.ac: $version" -ForegroundColor Green

    # Generate version.h from version.h.in template
    $versionHIn = Join-Path $libdcDir "include\libdivecomputer\version.h.in"
    $versionHOut = Join-Path $libdcDir "include\libdivecomputer\version.h"
    $versionH = Get-Content $versionHIn -Raw
    $versionH = $versionH -replace '@DC_VERSION@', $version
    $versionH = $versionH -replace '@DC_VERSION_MAJOR@', $major
    $versionH = $versionH -replace '@DC_VERSION_MINOR@', $minor
    $versionH = $versionH -replace '@DC_VERSION_MICRO@', $micro
    $versionH | Out-File -FilePath $versionHOut -Encoding utf8
    Write-Host "Generated version.h" -ForegroundColor Green

    # Generate revision.h with git commit hash
    $revisionH = Join-Path $libdcDir "src\revision.h"
    $gitHash = git -C $libdcDir rev-parse --verify HEAD 2>$null
    if ($gitHash) {
        "#define DC_VERSION_REVISION `"$gitHash`"" | Out-File -FilePath $revisionH -Encoding utf8
        Write-Host "Generated revision.h with revision: $gitHash" -ForegroundColor Green
    } else {
        Write-Error "Could not get git revision for libdivecomputer"
        exit 1
    }

    $savedInclude = $env:INCLUDE
    $savedLib = $env:LIB
    $savedCl = $env:CL
    $savedVcpkgRoot = $env:VCPKG_ROOT
    $msbuildExitCode = 0
    try {
        # Set up include/lib paths for vcpkg
        $env:VCPKG_ROOT = $VcpkgRoot
        $env:INCLUDE = "$vcpkgInstalled\include;$env:INCLUDE"
        $env:LIB = "$vcpkgInstalled\lib;$env:LIB"

        # Suppress deprecation warnings.
        $env:CL = "/WX- /wd4996 /D_CRT_NONSTDC_NO_WARNINGS /D_CRT_SECURE_NO_WARNINGS"

        Write-Host "Building with msbuild..."
        Update-PathEnvironment
        msbuild -m -p:Platform=x64 -p:Configuration=$BuildType -p:EnableLibmtp=true -p:EnableHidapi=true $libdcProj

        $msbuildExitCode = $LASTEXITCODE
    } finally {
        $env:INCLUDE = $savedInclude
        $env:LIB = $savedLib
        $env:CL = $savedCl
        $env:VCPKG_ROOT = $savedVcpkgRoot
    }

    if ($msbuildExitCode -ne 0) {
        Write-Error "libdivecomputer build failed" -ErrorAction Continue
        exit $msbuildExitCode
    }

    # Copy built files
    $outputDir = Join-Path $libdcDir "contrib\msvc\x64\$BuildType\bin"
    Write-Host "Copying built files from $outputDir"

    Get-ChildItem "$outputDir\*.dll" -ErrorAction SilentlyContinue | Copy-Item -Destination "$InstallDir\bin"
    Get-ChildItem "$outputDir\*.lib" -ErrorAction SilentlyContinue | Copy-Item -Destination "$InstallDir\lib"

    # Copy headers
    $includeDir = Join-Path $InstallDir "include\libdivecomputer"
    New-Item -ItemType Directory -Force -Path $includeDir | Out-Null
    Copy-Item "$libdcDir\include\libdivecomputer\*" -Destination $includeDir -Recurse -Force

    Write-Host "libdivecomputer built successfully" -ForegroundColor Green
}

# ---------------------------------------------------------------
# Build googlemaps plugin
# ---------------------------------------------------------------

if (-not $SkipGooglemaps) {
    Write-Step "Building googlemaps plugin"

    $googlemapsDir = Join-Path $SourceDir "googlemaps"

    # Clone if not present
    if (-not (Test-Path $googlemapsDir)) {
        Write-Host "Cloning googlemaps plugin..."
        # Clone the branch directly, into a directory of our own, and move it into place only when
        # the clone succeeded. If only the checkout fails, git leaves the clone behind and a rerun
        # would accept it, so googlemapsDir must never hold a partial clone. The cleanup below then
        # only removes this run's directory, and the move fails rather than replacing a directory
        # that another build created in the meantime.
        $googlemapsClone = "$googlemapsDir.clone-" + [guid]::NewGuid().ToString("N")
        git clone --branch qt6-upstream https://github.com/Subsurface/googlemaps.git $googlemapsClone

        if ($LASTEXITCODE -ne 0) {
            $cloneExitCode = $LASTEXITCODE
            if (Test-Path -LiteralPath $googlemapsClone) {
                Remove-Item -LiteralPath $googlemapsClone -Recurse -Force -ErrorAction Continue
            }
            Write-Error "googlemaps clone failed" -ErrorAction Continue
            exit $cloneExitCode
        }

        try {
            # .NET resolves relative paths against the process working directory, which can differ
            # from the PowerShell location that git and the other commands here use
            $moveFrom = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($googlemapsClone)
            $moveTo = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($googlemapsDir)
            [System.IO.Directory]::Move($moveFrom, $moveTo)
        } catch {
            Remove-Item -LiteralPath $googlemapsClone -Recurse -Force -ErrorAction Continue
            Write-Error "googlemaps clone could not be moved to ${googlemapsDir}: $($_.Exception.Message)" -ErrorAction Continue
            exit 1
        }
    }

    $googlemapsBuild = Join-Path $googlemapsDir "build"
    # qmake may reuse objects built against a different Qt installation.
    if (Test-Path -LiteralPath $googlemapsBuild) {
        Remove-Item -LiteralPath $googlemapsBuild -Recurse -Force
    }
    New-Item -ItemType Directory -Force -Path $googlemapsBuild | Out-Null

    Push-Location $googlemapsBuild

    # Build with qmake
    $qmake = Join-Path $Qt6Dir "bin\qmake.exe"
    if (-not (Test-Path $qmake)) {
        Write-Error "qmake not found at $qmake" -ErrorAction Continue
        Pop-Location
        exit 1
    }

    Write-Host "Running qmake..."
    & $qmake "CONFIG+=release" "$googlemapsDir\googlemaps.pro"

    if ($LASTEXITCODE -ne 0) {
        Write-Error "qmake failed" -ErrorAction Continue
        Pop-Location
        exit $LASTEXITCODE
    }

    Write-Host "Building with nmake..."
    nmake

    if ($LASTEXITCODE -ne 0) {
        Write-Error "googlemaps build failed" -ErrorAction Continue
        Pop-Location
        exit $LASTEXITCODE
    }

    Write-Host "Installing googlemaps plugin..."
    nmake install

    if ($LASTEXITCODE -ne 0) {
        Write-Error "googlemaps install failed" -ErrorAction Continue
        Pop-Location
        exit $LASTEXITCODE
    }

    Pop-Location

    Write-Host "googlemaps plugin built successfully" -ForegroundColor Green
}

# ---------------------------------------------------------------
# Build qlitehtml library
# ---------------------------------------------------------------

if (-not $SkipQlitehtml) {
    Write-Step "Building qlitehtml library"

    $qlitehtmlDir = Join-Path $SourceDir "qlitehtml"
    $qlitehtmlVersion = "ed4bb77c8a993a4d664bf470dd6ad1649cd273f1"

    # Clone if not present
    if (-not (Test-Path $qlitehtmlDir)) {
        Write-Host "Cloning qlitehtml..."
        git clone https://github.com/subsurface/qlitehtml.git $qlitehtmlDir

        if ($LASTEXITCODE -ne 0) {
            Write-Error "qlitehtml clone failed" -ErrorAction Continue
            exit $LASTEXITCODE
        }
    }

    Push-Location $qlitehtmlDir

    # Checkout the correct version
    $currentSha = git rev-parse HEAD 2>$null
    if ($currentSha -ne $qlitehtmlVersion) {
        Write-Host "Checking out version $qlitehtmlVersion..."

        # Only fetch when the pinned revision is not already available locally
        $null = git rev-parse --verify --quiet "${qlitehtmlVersion}^{commit}" 2>$null
        if ($LASTEXITCODE -ne 0) {
            git fetch origin

            if ($LASTEXITCODE -ne 0) {
                Write-Error "qlitehtml fetch failed" -ErrorAction Continue
                Pop-Location
                exit $LASTEXITCODE
            }
        }

        git checkout -f $qlitehtmlVersion

        if ($LASTEXITCODE -ne 0) {
            Write-Error "qlitehtml checkout of $qlitehtmlVersion failed" -ErrorAction Continue
            Pop-Location
            exit $LASTEXITCODE
        }
    }

    # Initialize and update submodules
    Write-Host "Initializing submodules..."
    git submodule init

    if ($LASTEXITCODE -ne 0) {
        Write-Error "qlitehtml submodule init failed" -ErrorAction Continue
        Pop-Location
        exit $LASTEXITCODE
    }

    git submodule update

    if ($LASTEXITCODE -ne 0) {
        Write-Error "qlitehtml submodule update failed" -ErrorAction Continue
        Pop-Location
        exit $LASTEXITCODE
    }

    # qlitehtml currently only allows in-source builds
    # Discard cached Qt package paths before configuring against the selected Qt installation.
    foreach ($entry in @("CMakeCache.txt", "CMakeFiles")) {
        $path = Join-Path $qlitehtmlDir $entry
        if (Test-Path $path) {
            Remove-Item -Path $path -Recurse -Force
        }
    }

    # Configure with cmake
    # litehtml runs clang-tidy with warnings as errors on itself when it finds one, and the one that
    # comes with Visual Studio fails on it, so turn that off
    $cmakeQlitehtmlArgs = @(
        ".",
        "-G", "Ninja",
        "-DCMAKE_BUILD_TYPE=$BuildType",
        "-DCMAKE_PREFIX_PATH=$Qt6Dir",
        "-DCMAKE_INSTALL_PREFIX=$InstallDir",
        "-DLITEHTML_ENABLE_LINT=OFF"
    )

    Write-Host "Running cmake..."
    cmake @cmakeQlitehtmlArgs

    if ($LASTEXITCODE -ne 0) {
        Write-Error "qlitehtml cmake configuration failed" -ErrorAction Continue
        Pop-Location
        exit $LASTEXITCODE
    }

    Write-Host "Building qlitehtml..."
    ninja

    if ($LASTEXITCODE -ne 0) {
        Write-Error "qlitehtml build failed" -ErrorAction Continue
        Pop-Location
        exit $LASTEXITCODE
    }

    Write-Host "Installing qlitehtml..."
    ninja install

    if ($LASTEXITCODE -ne 0) {
        Write-Error "qlitehtml install failed" -ErrorAction Continue
        Pop-Location
        exit $LASTEXITCODE
    }

    # qlitehtml vendors litehtml as an excluded subdirectory. Some CMake/Ninja
    # versions do not include the bundled litehtml install rules from the
    # top-level install target, but Subsurface includes litehtml/master_css.h.
    $litehtmlInclude = Join-Path $qlitehtmlDir "src\3rdparty\litehtml\include"
    if (Test-Path (Join-Path $litehtmlInclude "litehtml\master_css.h")) {
        Write-Host "Installing bundled litehtml headers..."
        Copy-Item "$litehtmlInclude\*" -Destination "$InstallDir\include" -Recurse -Force
    } else {
        Write-Error "Bundled litehtml headers not found at $litehtmlInclude" -ErrorAction Continue
        Pop-Location
        exit 1
    }

    Pop-Location

    Write-Host "qlitehtml built successfully" -ForegroundColor Green
}

# ---------------------------------------------------------------
# Configure and build Subsurface
# ---------------------------------------------------------------

Write-Step "Configuring Subsurface"

Push-Location $BuildDir

$prefixPath = @(
    $Qt6Dir,
    $InstallDir,
    $vcpkgInstalled
) -join ";"

$cmakeArgs = @(
    $SourceDir,
    "-G", "Ninja",
    "-DCMAKE_BUILD_TYPE=$BuildType",
    "-DCMAKE_PREFIX_PATH=$prefixPath",
    "-DCMAKE_TOOLCHAIN_FILE=$VcpkgRoot\scripts\buildsystems\vcpkg.cmake",
    "-DSUBSURFACE_TARGET_EXECUTABLE=DesktopExecutable",
    "-DBUILD_WITH_QT6=ON",
    "-DSUBSURFACE_VCPKG_ROOT=$VcpkgRoot",
    "-DLIBDIVECOMPUTER_INCLUDE_DIR=$InstallDir\include",
    "-DLIBDIVECOMPUTER_LIBRARIES=$InstallDir\lib\libdivecomputer.lib",
    "-DLIBGIT2_INCLUDE_DIR=$vcpkgInstalled\include",
    "-DLIBGIT2_LIBRARIES=$vcpkgInstalled\lib\git2.lib",
    "-DMAKE_TESTS=OFF",
    "-DNO_USERMANUAL=OFF"
)

Write-Host "Running cmake..."
cmake @cmakeArgs

if ($LASTEXITCODE -ne 0) {
    Write-Error "CMake configuration failed" -ErrorAction Continue
    Pop-Location
    exit $LASTEXITCODE
}

Write-Step "Building Subsurface"

cmake --build . --config $BuildType -j $Jobs

if ($LASTEXITCODE -ne 0) {
    Write-Error "Subsurface build failed" -ErrorAction Continue
    Pop-Location
    exit $LASTEXITCODE
}

Pop-Location

Write-Step "Build complete!"

Write-Host "Subsurface has been built successfully." -ForegroundColor Green
Write-Host ""
Write-Host "Build output: $BuildDir" -ForegroundColor Cyan
Write-Host ""
Write-Host "To run Subsurface, you may need to copy DLLs to the build directory:"
Write-Host "  - Qt DLLs: Run windeployqt on subsurface.exe"
Write-Host "  - vcpkg DLLs: Copy from $vcpkgInstalled\bin"
Write-Host "  - libdivecomputer DLL: Copy from $InstallDir\bin"
Write-Host ""
Write-Host "To create an installer, run:"
Write-Host "  cmake --build $BuildDir --target installer"
