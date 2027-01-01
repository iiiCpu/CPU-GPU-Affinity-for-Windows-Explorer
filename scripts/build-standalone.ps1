[CmdletBinding()]
param(
    [string]$DistDir,
    [string]$OutputPath,
    [string]$SevenZipPath
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

$root = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
if (-not $DistDir) {
    $DistDir = Join-Path $root 'dist'
}
if (-not $OutputPath) {
    $OutputPath = Join-Path $root 'artifacts\DeviceAffinitySetup.exe'
}
$DistDir = [System.IO.Path]::GetFullPath($DistDir)
$OutputPath = [System.IO.Path]::GetFullPath($OutputPath)
$sfxSource = Join-Path $root 'third_party\7zip\bin\7zSD.sfx'
$sfxManifest = Join-Path $PSScriptRoot 'standalone-asInvoker.manifest'

# These are exactly the files used by install.ps1's default per-user installation.
# In particular, do not stage Debug probes or the optional page-preview helper.
$payloadNames = @(
    'DeviceAffinityShell.dll',
    'DeviceAffinityLauncher.exe',
    'DeviceAffinityLauncher32.exe',
    'DeviceAffinityHook64.dll',
    'DeviceAffinityHook32.dll',
    'DeviceAffinityAgent.exe'
)
$requiredFiles = @(
    (Join-Path $root 'install.ps1'),
    (Join-Path $PSScriptRoot 'standalone-toggle.ps1'),
    (Join-Path $PSScriptRoot 'standalone-launch.cmd'),
    $sfxSource,
    $sfxManifest
)
foreach ($name in $payloadNames) {
    $requiredFiles += Join-Path $DistDir $name
}
$missing = @($requiredFiles | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })
if ($missing.Count -gt 0) {
    throw "Required standalone package file is missing: $($missing -join ', ')"
}

function Find-SevenZip {
    if ($SevenZipPath) {
        $candidate = [System.IO.Path]::GetFullPath($SevenZipPath)
        if (-not (Test-Path -LiteralPath $candidate -PathType Leaf)) {
            throw "7-Zip executable not found: $candidate"
        }
        return $candidate
    }

    $command = Get-Command 7z.exe -ErrorAction SilentlyContinue
    if ($null -ne $command) {
        return $command.Source
    }
    $command = Get-Command 7zr.exe -ErrorAction SilentlyContinue
    if ($null -ne $command) {
        return $command.Source
    }

    $bases = @($env:ProgramFiles, ${env:ProgramFiles(x86)})
    foreach ($base in $bases) {
        if (-not $base) {
            continue
        }
        foreach ($name in @('7z.exe', '7zr.exe')) {
            $candidate = Join-Path $base "7-Zip\$name"
            if (Test-Path -LiteralPath $candidate -PathType Leaf) {
                return $candidate
            }
        }
    }
    throw '7-Zip was not found. Install 7-Zip or pass -SevenZipPath to 7z.exe/7zr.exe.'
}

function Find-ManifestTool {
    $command = Get-Command mt.exe -ErrorAction SilentlyContinue
    if ($null -ne $command) {
        return $command.Source
    }

    $base = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin'
    if (Test-Path -LiteralPath $base -PathType Container) {
        $architecture = if ([Environment]::Is64BitOperatingSystem) { 'x64' } else { 'x86' }
        $candidates = Get-ChildItem -LiteralPath $base -Directory |
            Where-Object { $_.Name -match '^[0-9]+(?:\.[0-9]+)+$' } |
            Sort-Object { [version]$_.Name } -Descending |
            ForEach-Object { Join-Path $_.FullName "$architecture\mt.exe" }
        foreach ($candidate in $candidates) {
            if (Test-Path -LiteralPath $candidate -PathType Leaf) {
                return $candidate
            }
        }
    }
    throw 'The Windows SDK Manifest Tool (mt.exe) was not found. Install the Windows SDK or run from a Visual Studio C++ developer environment.'
}

$sevenZip = Find-SevenZip
$manifestTool = Find-ManifestTool
$work = Join-Path ([System.IO.Path]::GetTempPath()) ('DeviceAffinity.Sfx.' + [guid]::NewGuid().ToString('N'))
$stage = Join-Path $work 'payload'
$archive = Join-Path $work 'payload.7z'
$config = Join-Path $work 'config.txt'
$tempOutput = $OutputPath + '.tmp'

try {
    New-Item -ItemType Directory -Path $stage -Force | Out-Null
    # Keep the submodule untouched: embed the manifest only in a temporary copy.
    $sfx = Join-Path $work '7zSD.sfx'
    Copy-Item -LiteralPath $sfxSource -Destination $sfx
    & $manifestTool -manifest $sfxManifest -outputresource:"${sfx};1"
    if ($LASTEXITCODE -ne 0) {
        throw "mt.exe failed with exit code $LASTEXITCODE while embedding the asInvoker manifest."
    }
    Copy-Item -LiteralPath (Join-Path $root 'install.ps1') -Destination (Join-Path $stage 'install.ps1')
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'standalone-toggle.ps1') -Destination (Join-Path $stage 'standalone-toggle.ps1')
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'standalone-launch.cmd') -Destination (Join-Path $stage 'standalone-launch.cmd')
    foreach ($name in $payloadNames) {
        Copy-Item -LiteralPath (Join-Path $DistDir $name) -Destination (Join-Path $stage $name)
    }

    Push-Location $stage
    try {
        $entries = @(Get-ChildItem -LiteralPath $stage -File | Select-Object -ExpandProperty Name)
        $archiveArguments = @('a', '-t7z', '-mx=9', $archive) + $entries
        & $sevenZip @archiveArguments
        if ($LASTEXITCODE -ne 0) {
            throw "7-Zip failed with exit code $LASTEXITCODE while creating the payload archive."
        }
    } finally {
        Pop-Location
    }

    # 7zSD.sfx expects this exact three-part layout: module + UTF-8 config + archive.
    # ExecuteFile runs the embedded cmd launcher; the current directory is the extraction folder.
    # The launcher selects native PowerShell on x64 to avoid registry-view redirection.
    $configText = [string]::Join("`r`n", @(
        ';!@Install@!UTF-8!',
        'Title="DeviceAffinity 1.0.0"',
        'Progress="no"',
        'ExecuteFile="cmd.exe"',
        'ExecuteParameters="/c standalone-launch.cmd"',
        ';!@InstallEnd@!',
        ''
    ))
    $utf8NoBom = New-Object System.Text.UTF8Encoding -ArgumentList $false
    [System.IO.File]::WriteAllText($config, $configText, $utf8NoBom)

    # Copy bytes rather than using Add-Content so neither the module nor archive is re-encoded.
    $outputDirectory = Split-Path -Path $OutputPath -Parent
    if (-not (Test-Path -LiteralPath $outputDirectory -PathType Container)) {
        New-Item -ItemType Directory -Path $outputDirectory -Force | Out-Null
    }
    $outputStream = [System.IO.File]::Create($tempOutput)
    try {
        foreach ($part in @($sfx, $config, $archive)) {
            $inputStream = [System.IO.File]::OpenRead($part)
            try {
                $inputStream.CopyTo($outputStream)
            } finally {
                $inputStream.Dispose()
            }
        }
    } finally {
        $outputStream.Dispose()
    }
    Move-Item -LiteralPath $tempOutput -Destination $OutputPath -Force

    $hash = Get-FileHash -LiteralPath $OutputPath -Algorithm SHA256
    Write-Host "Created $OutputPath" -ForegroundColor Green
    Write-Host ("Size: {0:N0} bytes" -f (Get-Item -LiteralPath $OutputPath).Length)
    Write-Host "SHA256: $($hash.Hash)"
} finally {
    if (Test-Path -LiteralPath $tempOutput) {
        Remove-Item -LiteralPath $tempOutput -Force -ErrorAction SilentlyContinue
    }
    if (Test-Path -LiteralPath $work) {
        Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
    }
}
