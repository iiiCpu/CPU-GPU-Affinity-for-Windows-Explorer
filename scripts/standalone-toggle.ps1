[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

# This script is embedded in the x86 7-Zip SFX package. It runs after the package has been
# extracted to its temporary folder, but before any files or registrations are changed.
if (-not ('DeviceAffinityStandaloneNativeV1' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class DeviceAffinityStandaloneNativeV1 {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern int MessageBoxW(IntPtr hWnd, string text, string caption, uint type);
}
'@
}

$MB_YESNO = [uint32]0x00000004
$MB_ICONQUESTION = [uint32]0x00000020
$MB_DEFBUTTON2 = [uint32]0x00000100
$MB_OK = [uint32]0x00000000
$MB_ICONINFORMATION = [uint32]0x00000040
$MB_ICONERROR = [uint32]0x00000010
$IDYES = 6
$Caption = 'DeviceAffinity 1.0.0'

# standalone-launch.cmd starts the native PowerShell view on x64 Windows before
# invoking this script. This keeps HKCU\Software\Classes registration consistent
# with install.ps1 when the SFX host itself is 32-bit.

$ShellClsid = '{61AB6A23-0B55-4846-80CB-2B190CA837B3}'
$DefaultInstallDir = Join-Path $env:LOCALAPPDATA 'DeviceAffinity\bin'
$KnownFiles = @(
    'DeviceAffinityShell.dll',
    'DeviceAffinityLauncher.exe',
    'DeviceAffinityLauncher32.exe',
    'DeviceAffinityHook64.dll',
    'DeviceAffinityHook32.dll',
    'DeviceAffinityAgent.exe'
)

# Application settings alone do not mean that the program is installed. They are user data and
# must not cause an uninstall prompt or be deleted.
$RegistrationPaths = @(
    'HKCU:\Software\DeviceAffinity\Install',
    "HKCU:\Software\Classes\CLSID\$ShellClsid",
    'HKCU:\Software\Classes\exefile\shellex\PropertySheetHandlers\DeviceAffinity',
    'HKCU:\Software\Classes\lnkfile\shellex\PropertySheetHandlers\DeviceAffinity',
    'HKCU:\Software\Classes\exefile\shell\DeviceAffinityLaunch',
    'HKCU:\Software\Classes\lnkfile\shell\DeviceAffinityLaunch'
)
$Installed = $false
foreach ($path in $RegistrationPaths) {
    if (Test-Path -LiteralPath $path) {
        $Installed = $true
        break
    }
}

$RunKey = Get-Item -LiteralPath 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -ErrorAction SilentlyContinue
if ($null -ne $RunKey -and $null -ne $RunKey.GetValue('DeviceAffinityAgent', $null)) {
    $Installed = $true
}

if (-not $Installed -and (Test-Path -LiteralPath $DefaultInstallDir -PathType Container)) {
    foreach ($name in $KnownFiles) {
        if (Test-Path -LiteralPath (Join-Path $DefaultInstallDir $name) -PathType Leaf) {
            $Installed = $true
            break
        }
    }
}

$Action = if ($Installed) { 'Uninstall' } else { 'Install' }

if ($Installed) {
    $Prompt = "DeviceAffinity is already installed.`n`nUninstall it for the current user?`n`nApplication settings and GPU preferences will be preserved."
} else {
    $Prompt = "DeviceAffinity is not installed.`n`nInstall it for the current user?`n`nNo administrator rights are required."
}
$Answer = [DeviceAffinityStandaloneNativeV1]::MessageBoxW(
    [IntPtr]::Zero, $Prompt, $Caption, ($MB_YESNO -bor $MB_ICONQUESTION -bor $MB_DEFBUTTON2))
if ($Answer -ne $IDYES) {
    exit 0
}

$InstallDir = $DefaultInstallDir
if ($Installed) {
    # Use the registered location when available, so a per-user installation made with a custom
    # InstallDir is also removed completely. Fall back to the standard location for old installs.
    $InprocPath = "HKCU:\Software\Classes\CLSID\$ShellClsid\InprocServer32"
    if (Test-Path -LiteralPath $InprocPath) {
        try {
            $RegisteredDll = (Get-Item -LiteralPath $InprocPath).GetValue('', $null)
            if ($RegisteredDll -is [string] -and $RegisteredDll -match 'DeviceAffinityShell\.dll$') {
                $InstallDir = Split-Path -Path $RegisteredDll -Parent
            }
        } catch {
            # The standard per-user location remains a safe fallback.
        }
    }
}

$InstallScript = Join-Path $PSScriptRoot 'install.ps1'

try {
    # Use explicit named arguments. Array splatting passes these strings positionally in
    # Windows PowerShell 5.1 instead of rebinding them as parameter names.
    # install.ps1 uses Stop error handling. Redirection keeps its console output out of the SFX
    # host while preserving terminating errors for the confirmation dialog below.
    if ($Action -eq 'Uninstall') {
        & $InstallScript -DistDir $PSScriptRoot -InstallDir $InstallDir -Uninstall *> $null
    } else {
        & $InstallScript -DistDir $PSScriptRoot -InstallDir $InstallDir *> $null
    }
    $Succeeded = $?
    if (-not $Succeeded) {
        throw 'The DeviceAffinity installation script reported an error.'
    }

    if ($Action -eq 'Install') {
        $Message = "DeviceAffinity was installed successfully.`n`nOpen the Properties window of an executable or shortcut and select Device affinity."
    } else {
        $Message = "DeviceAffinity was uninstalled successfully.`n`nApplication settings and GPU preferences were preserved."
    }
    [void][DeviceAffinityStandaloneNativeV1]::MessageBoxW(
        [IntPtr]::Zero, $Message, $Caption, ($MB_OK -bor $MB_ICONINFORMATION))
} catch {
    $Message = "DeviceAffinity $Action failed.`n`n$($_.Exception.Message)"
    [void][DeviceAffinityStandaloneNativeV1]::MessageBoxW(
        [IntPtr]::Zero, $Message, $Caption, ($MB_OK -bor $MB_ICONERROR))
    exit 1
}
