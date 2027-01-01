[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release', 'RelWithDebInfo')]
    [string]$Configuration = 'Release',
    [switch]$NoTests,
    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
if ($NoTests -and $Configuration -ne 'Debug') {
    throw 'The -NoTests option is only valid with -Configuration Debug; Release builds never run tests.'
}
$root = $PSScriptRoot
$distDir = Join-Path $root 'dist'

function Find-VisualStudio {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) {
        throw 'Visual Studio discovery requires vswhere.exe. Install Visual Studio 2019 16.11+ or Visual Studio 2022 with the Desktop development with C++ workload.'
    }

    $json = & $vswhere -all -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json | Out-String
    if ($LASTEXITCODE -ne 0) {
        throw "vswhere failed with exit code $LASTEXITCODE."
    }
    if ([string]::IsNullOrWhiteSpace($json)) {
        throw 'vswhere returned no Visual Studio installations.'
    }
    # Windows PowerShell 5.1 treats ConvertFrom-Json's array as one pipeline object
    # when it is wrapped in @(); cast the result instead so each installation is visited.
    $installations = [object[]]($json | ConvertFrom-Json)
    $selected = $null
    $selectedVersion = $null
    foreach ($installation in $installations) {
        $version = [version]$installation.installationVersion
        $supported = $version.Major -eq 17 -or ($version.Major -eq 16 -and $version -ge [version]'16.11.0')
        if (-not $supported) {
            continue
        }
        if ($null -eq $selected -or $version -gt $selectedVersion) {
            $generator = if ($version.Major -eq 17) { 'Visual Studio 17 2022' } else { 'Visual Studio 16 2019' }
            $selected = [pscustomobject]@{
                InstallationPath = $installation.installationPath
                Version = $version
                Generator = $generator
            }
            $selectedVersion = $version
        }
    }
    if ($null -eq $selected) {
        throw 'No supported Visual Studio C++ toolset was found. Install Visual Studio 2019 16.11+ or Visual Studio 2022.'
    }
    return $selected
}

function Find-CMake {
    param([object]$VisualStudio)

    $command = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if ($null -ne $command) {
        return $command.Source
    }
    $candidates = @()
    if ($null -ne $VisualStudio -and $VisualStudio.InstallationPath) {
        $candidates += Join-Path $VisualStudio.InstallationPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    }
    $candidates += @(
        (Join-Path ${env:ProgramFiles} 'CMake\bin\cmake.exe'),
        (Join-Path ${env:ProgramFiles(x86)} 'CMake\bin\cmake.exe')
    )
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path -LiteralPath $candidate)) {
            return $candidate
        }
    }
    throw 'CMake 3.21 or newer was not found. Install CMake or use a supported Visual Studio installation with its bundled CMake.'
}

function Invoke-Tool {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [AllowEmptyCollection()][string[]]$Arguments = @()
    )
    Write-Host "> $FilePath $($Arguments -join ' ')" -ForegroundColor DarkGray
    & $FilePath @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed with exit code ${LASTEXITCODE}: $FilePath $($Arguments -join ' ')"
    }
}

function Get-CMakeCacheValue {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Name
    )
    foreach ($line in @(Get-Content -LiteralPath $Path)) {
        $separator = $line.IndexOf('=')
        if ($separator -lt 0) {
            continue
        }
        $key = $line.Substring(0, $separator).Split(':')[0]
        if ($key -eq $Name) {
            return $line.Substring($separator + 1)
        }
    }
    return $null
}

function Assert-BuildTree {
    param(
        [Parameter(Mandatory = $true)][string]$Directory,
        [Parameter(Mandatory = $true)][string]$Platform,
        [Parameter(Mandatory = $true)][string]$Configuration
    )
    $cache = Join-Path $Directory 'CMakeCache.txt'
    if (-not (Test-Path -LiteralPath $cache -PathType Leaf)) {
        return
    }

    $generator = Get-CMakeCacheValue -Path $cache -Name 'CMAKE_GENERATOR'
    $cachedPlatform = Get-CMakeCacheValue -Path $cache -Name 'CMAKE_GENERATOR_PLATFORM'
    $configurationTypes = Get-CMakeCacheValue -Path $cache -Name 'CMAKE_CONFIGURATION_TYPES'
    if ($supportedGenerators -notcontains $generator -or $cachedPlatform -ne $Platform) {
        throw "Build tree ${Directory} has generator [$generator] and platform [$cachedPlatform]; expected one of [$($supportedGenerators -join ', ')] and '$Platform'. Use -Clean to recreate it."
    }
    if (-not [string]::IsNullOrEmpty($configurationTypes)) {
        $configurations = @($configurationTypes -split ';')
        if ($configurations -notcontains $Configuration) {
            throw "Build tree ${Directory} does not contain configuration '$Configuration'. Available: $configurationTypes. Use -Clean to recreate it."
        }
    }
}

$visualStudio = Find-VisualStudio
$cmake = Find-CMake -VisualStudio $visualStudio
$supportedGenerators = @('Visual Studio 16 2019', 'Visual Studio 17 2022')
$minhookSource = Join-Path $root 'third_party\minhook\src\hook.c'
if (-not (Test-Path -LiteralPath $minhookSource -PathType Leaf)) {
    throw 'The MinHook submodule is not initialized. Run: git submodule update --init --recursive'
}
$buildX64 = Join-Path $root 'build\x64'
$buildX86 = Join-Path $root 'build\x86'
# Tests, probes and their command-line options are Debug-only. Release always uses the
# production target set, even when an old build cache had DA_BUILD_TESTS enabled.
$includeTests = $Configuration -eq 'Debug'
if (-not $includeTests) {
    $NoTests = $true
}

if ($Clean) {
    foreach ($path in @($buildX64, $buildX86, $distDir)) {
        if (Test-Path -LiteralPath $path) {
            Remove-Item -LiteralPath $path -Recurse -Force
        }
    }
}

# --- Configure and build x64 and x86 ---------------------------------------------------------
foreach ($target in @(
        @{ Dir = $buildX64; Arch = 'x64' },
        @{ Dir = $buildX86; Arch = 'Win32' })) {
    Assert-BuildTree -Directory $target.Dir -Platform $target.Arch -Configuration $Configuration
    $configureArgs = @('-S', $root, '-B', $target.Dir, "-DDA_BUILD_TESTS=$includeTests")
    if (-not (Test-Path -LiteralPath (Join-Path $target.Dir 'CMakeCache.txt'))) {
        $configureArgs += @('-G', $visualStudio.Generator, '-A', $target.Arch)
    }
    Invoke-Tool $cmake $configureArgs
    Invoke-Tool $cmake @('--build', $target.Dir, '--config', $Configuration, '--parallel')
}

if ($includeTests) {
    # These targets are EXCLUDE_FROM_ALL so an ordinary Release build never builds them.
    Invoke-Tool $cmake @('--build', $buildX64, '--config', $Configuration, '--target',
        'device_affinity_tests', 'shell_smoke_tests', 'da_probe', '--parallel')
    Invoke-Tool $cmake @('--build', $buildX86, '--config', $Configuration, '--target',
        'da_probe', 'affinity_width_tests', '--parallel')
}

$outX64 = Join-Path $buildX64 "out\$Configuration"
$outX86 = Join-Path $buildX86 "out\$Configuration"

# --- Stage dist\ ------------------------------------------------------------------------------
if (Test-Path -LiteralPath $distDir) {
    Get-ChildItem -LiteralPath $distDir -File | Remove-Item -Force
} else {
    New-Item -ItemType Directory -Path $distDir -Force | Out-Null
}

$artifacts = @(
    @{ Source = (Join-Path $outX64 'DeviceAffinityShell.dll'); Name = 'DeviceAffinityShell.dll' },
    @{ Source = (Join-Path $outX64 'DeviceAffinityLauncher.exe'); Name = 'DeviceAffinityLauncher.exe' },
    @{ Source = (Join-Path $outX64 'DeviceAffinityAgent.exe'); Name = 'DeviceAffinityAgent.exe' },
    @{ Source = (Join-Path $outX64 'DeviceAffinityHook64.dll'); Name = 'DeviceAffinityHook64.dll' },
    @{ Source = (Join-Path $outX64 'DeviceAffinityPagePreview.exe'); Name = 'DeviceAffinityPagePreview.exe' },
    @{ Source = (Join-Path $outX86 'DeviceAffinityLauncher32.exe'); Name = 'DeviceAffinityLauncher32.exe' },
    @{ Source = (Join-Path $outX86 'DeviceAffinityHook32.dll'); Name = 'DeviceAffinityHook32.dll' }
)
if ($includeTests) {
    $artifacts += @(
        @{ Source = (Join-Path $outX64 'AffinityProbe.exe'); Name = 'AffinityProbe.exe' },
        @{ Source = (Join-Path $outX86 'AffinityProbe32.exe'); Name = 'AffinityProbe32.exe' }
    )
}

foreach ($artifact in $artifacts) {
    if (-not (Test-Path -LiteralPath $artifact.Source)) {
        throw "Build artifact not found: $($artifact.Source)"
    }
    Copy-Item -LiteralPath $artifact.Source -Destination (Join-Path $distDir $artifact.Name) -Force
}

# --- Tests (Debug only) -----------------------------------------------------------------------
if ($includeTests -and -not $NoTests) {
    Invoke-Tool (Join-Path $outX64 'device_affinity_tests.exe') @()
    Invoke-Tool (Join-Path $outX64 'shell_smoke_tests.exe') @()
    Invoke-Tool (Join-Path $outX86 'affinity_width_tests.exe') @()
}

Write-Host ''
Write-Host "Done. Files in ${distDir}:" -ForegroundColor Green
Get-ChildItem -LiteralPath $distDir -File | Sort-Object Name | ForEach-Object {
    Write-Host ("  {0,-32} {1,10:N0} bytes" -f $_.Name, $_.Length)
}
