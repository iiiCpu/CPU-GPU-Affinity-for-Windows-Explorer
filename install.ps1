<#
.SYNOPSIS
    Installs or removes the Device affinity property sheet extension for Windows Explorer (per-user).

.DESCRIPTION
    Installation does not require administrator rights: files are copied to the user profile and
    registration is written under HKEY_CURRENT_USER\Software\Classes and HKEY_CURRENT_USER\...\Run.
    Application settings (HKCU\Software\DeviceAffinity\Applications) and GPU preferences
    (HKCU\Software\Microsoft\DirectX\UserGpuPreferences) are not changed by uninstall.

.PARAMETER Uninstall
    Remove the extension: stop the agent, remove registration, autostart, and files from InstallDir.

.PARAMETER NoAgent
    Do not install or enable the background agent. When -ThreadLimit is specified, settings are
    applied only through the Run with device affinity context menu.

.PARAMETER ThreadLimit
    Enable the thread-limit section and register the Run with device affinity context-menu item.
    This option is disabled by default. Without it, both are omitted.

.PARAMETER DistDir
    Directory containing built files (defaults to dist next to this script).

.PARAMETER InstallDir
    Installation directory (defaults to %LOCALAPPDATA%\DeviceAffinity\bin).

.PARAMETER RestartExplorer
    Restart explorer.exe to release or unload DeviceAffinityShell.dll.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\install.ps1
.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\install.ps1 -ThreadLimit
.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\install.ps1 -Uninstall
#>
[CmdletBinding()]
param(
    [switch]$Uninstall,
    [switch]$NoAgent,
    [Alias('EnableThreadLimit')]
    [switch]$ThreadLimit,
    [string]$DistDir,
    [string]$InstallDir,
    [switch]$RestartExplorer
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

$ShellClsid = '{61AB6A23-0B55-4846-80CB-2B190CA837B3}'
$ClassesRoot = 'HKCU:\Software\Classes'
$ClsidKey = Join-Path $ClassesRoot "CLSID\$ShellClsid"
$RunKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$RunValueName = 'DeviceAffinityAgent'
$HandlerKeyName = 'DeviceAffinity'
$VerbKeyName = 'DeviceAffinityLaunch'
$InstallOptionsKey = 'HKCU:\Software\DeviceAffinity\Install'
$ThreadLimitValueName = 'ThreadLimitEnabled'
$threadLimitEnabled = $false
if ($ThreadLimit) {
    $threadLimitEnabled = $true
}

# Use the same Win32 UI-language source as the runtime. PowerShell's CurrentUICulture can differ
# when a profile or -UICulture is supplied, which would register a different menu verb.
# Add-Type types are cached for the lifetime of the PowerShell host. Use a versioned type name so
# rerunning this script in the same console cannot reuse a type from an older installer.
if (-not ('DeviceAffinityInstallNativeV3' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class DeviceAffinityInstallNativeV3 {
    [DllImport("kernel32.dll")]
    public static extern ushort GetUserDefaultUILanguage();
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindowW(string lpClassName, string lpWindowName);
    public static IntPtr FindAgentWindow() { return FindWindowW(null, "DeviceAffinityAgent"); }
    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint processId);
    public static uint GetWindowProcessId(IntPtr hWnd) {
        uint processId = 0;
        GetWindowThreadProcessId(hWnd, out processId);
        return processId;
    }
    [DllImport("user32.dll")]
    public static extern bool PostMessageW(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll")]
    public static extern bool IsWindow(IntPtr hWnd);
}
'@
}

# The runtime uses the same language selection: DEVICE_AFFINITY_LANG overrides the Windows UI
# language, and English is the fallback for unsupported cultures. Keep these titles in sync with
# the context-menu entry in src/common/LocalizationData.h.
$LanguageMap = @{
    0x09 = 'en'
    0x19 = 'ru'
    0x22 = 'uk'
    0x07 = 'de'
    0x0C = 'fr'
    0x0A = 'es'
    0x10 = 'it'
    0x16 = 'pt'
    0x15 = 'pl'
    0x13 = 'nl'
    0x04 = 'zh'
    0x11 = 'ja'
    0x12 = 'ko'
}
$UiLanguage = $LanguageMap[[int]([DeviceAffinityInstallNativeV3]::GetUserDefaultUILanguage() -band 0x3FF)]
if (-not $UiLanguage) {
    $UiLanguage = 'en'
}
if ($env:DEVICE_AFFINITY_LANG) {
    $UiLanguage = ($env:DEVICE_AFFINITY_LANG -split '[-_]')[0].ToLowerInvariant()
}
$VerbTitles = @{
    en = 'Run with device affinity'
    ru = 'Запустить с привязкой устройств'
    uk = "Запустити з прив’язкою пристроїв"
    de = 'Mit Gerätezuordnung ausführen'
    fr = "Exécuter avec l’affinité des périphériques"
    es = 'Ejecutar con afinidad de dispositivos'
    it = 'Esegui con affinità dei dispositivi'
    pt = 'Executar com afinidade de dispositivos'
    pl = 'Uruchom z powiązaniem urządzeń'
    nl = 'Starten met apparaatkoppeling'
    zh = '使用设备亲和性运行'
    ja = 'デバイスアフィニティで実行'
    ko = '기기 친화성으로 실행'
}
$VerbTitle = $VerbTitles[$UiLanguage]
if (-not $VerbTitle) {
    $VerbTitle = $VerbTitles['en']
}
$FeatureTitles = @{
    en = 'Device affinity'
    ru = 'Привязка устройств'
    uk = "Прив’язка пристроїв"
    de = 'Gerätezuordnung'
    fr = 'Affinité des périphériques'
    es = 'Afinidad de dispositivos'
    it = 'Affinità dei dispositivi'
    pt = 'Afinidade de dispositivos'
    pl = 'Powiązanie urządzeń'
    nl = 'Apparaatkoppeling'
    zh = '设备亲和性'
    ja = 'デバイスアフィニティ'
    ko = '기기 친화성'
}
$FeatureTitle = $FeatureTitles[$UiLanguage]
if (-not $FeatureTitle) {
    $FeatureTitle = $FeatureTitles['en']
}

# Installer output is developer-facing text, but it should not remain Russian on an English or
# other localized system. These entries provide an English fallback; Russian is kept verbatim.
$InstallTextTranslations = @{
    'Удаление расширения «Привязка устройств»...' = 'Removing the "Device affinity" extension...'
    'Расширение удалено. Настройки приложений и предпочтения GPU сохранены.' = 'The extension was removed. Application settings and GPU preferences were preserved.'
    'Проводник перезапущен.' = 'Explorer has been restarted.'
    'Если Проводник уже загружал расширение, перезапустите его (или повторите с -RestartExplorer), чтобы выгрузить DLL.' = 'If Explorer has already loaded the extension, restart it (or retry with -RestartExplorer) to unload the DLL.'
    'Установка расширения «Привязка устройств»...' = 'Installing the "Device affinity" extension...'
    'Фоновый агент не обнаружен после запуска. Проверьте журнал (переменная DEVICE_AFFINITY_LOG) или запустите его вручную.' = 'The background agent was not detected after startup. Check the log (DEVICE_AFFINITY_LOG) or start it manually.'
    'Фоновый агент не устанавливался (-NoAgent): настройки применяются при запуске через контекстное меню.' = 'The background agent was not installed (-NoAgent): settings apply when launched through the context menu.'
    'Готово. Установлено в:' = 'Done. Installed to:'
    '  • Автозапуск агента:' = '  • Agent autostart:'
    '  • Вкладка «Привязка устройств» в свойствах .exe и ярлыков на .exe' = '  • "Device affinity" tab in .exe and .exe shortcut properties'
    '  • Контекстное меню: «Запустить с привязкой устройств»' = '  • Context menu: Run with device affinity'
    'Если окно «Свойства» уже было открыто, закройте его и откройте заново. При необходимости перезапустите Проводник.' = 'If the Properties window is already open, close and reopen it. Restart Explorer if necessary.'
}
function Convert-InstallText {
    param([Parameter(Mandatory = $true)][string]$Text)
    if ($UiLanguage -eq 'ru') {
        return $Text
    }
    $result = $Text
    foreach ($entry in $InstallTextTranslations.GetEnumerator()) {
        $result = $result.Replace($entry.Key, $entry.Value)
    }
    return $result
}

# Dynamic values are interpolated only after the static sentence has been selected. In particular,
# never run phrase replacement over a path or an OS exception message: a folder named " в " must
# not be changed into " to ".
function Convert-DeleteError {
    param([Parameter(Mandatory = $true)][string]$Path, [Parameter(Mandatory = $true)][string]$ErrorMessage)
    if ($UiLanguage -eq 'ru') {
        return "Не удалось удалить файл ${Path}: ${ErrorMessage}. Возможно, он используется explorer.exe; повторите с -RestartExplorer."
    }
    return "Failed to delete file ${Path}: ${ErrorMessage}. The file may be in use by explorer.exe; retry with -RestartExplorer."
}

function Convert-CopyError {
    param([Parameter(Mandatory = $true)][string]$Name, [Parameter(Mandatory = $true)][string]$Directory,
          [Parameter(Mandatory = $true)][string]$ErrorMessage)
    if ($UiLanguage -eq 'ru') {
        return "Не удалось скопировать ${Name} в ${Directory}: ${ErrorMessage} Закройте приложения, использующие файл, или повторите с -RestartExplorer."
    }
    return "Failed to copy ${Name} to ${Directory}: ${ErrorMessage} Close applications using the file or retry with -RestartExplorer."
}

function Convert-MissingDirectory {
    param([Parameter(Mandatory = $true)][string]$Directory)
    if ($UiLanguage -eq 'ru') {
        return "Каталог с файлами не найден: ${Directory}. Сначала выполните build.ps1 (или укажите -DistDir)."
    }
    return "The file directory was not found: ${Directory}. Run build.ps1 first (or specify -DistDir)."
}

function Convert-MissingFiles {
    param([Parameter(Mandatory = $true)][string]$Directory, [Parameter(Mandatory = $true)][string]$Files)
    if ($UiLanguage -eq 'ru') {
        return "В каталоге ${Directory} отсутствуют файлы: ${Files}. Выполните build.ps1."
    }
    return "The directory ${Directory} is missing required files: ${Files}. Run build.ps1."
}

function Convert-AgentStarted {
    param([Parameter(Mandatory = $true)][int]$ProcessId)
    if ($UiLanguage -eq 'ru') {
        return "Фоновый агент запущен (PID ${ProcessId})."
    }
    return "Background agent started (PID ${ProcessId})."
}

if (-not $DistDir) {
    $DistDir = Join-Path $PSScriptRoot 'dist'
}
if (-not $InstallDir) {
    $InstallDir = Join-Path $env:LOCALAPPDATA 'DeviceAffinity\bin'
}
$DistDir = [System.IO.Path]::GetFullPath($DistDir)
$InstallDir = [System.IO.Path]::GetFullPath($InstallDir)

# Files copied into InstallDir. Probe/preview binaries are development helpers and are not installed.
$RuntimeFiles = @(
    'DeviceAffinityShell.dll',
    'DeviceAffinityLauncher.exe',
    'DeviceAffinityLauncher32.exe',
    'DeviceAffinityHook64.dll',
    'DeviceAffinityHook32.dll'
)
$AgentFile = 'DeviceAffinityAgent.exe'

function Get-CurrentSessionProcessIds {
    param([Parameter(Mandatory = $true)][string]$Name)

    $sessionId = [System.Diagnostics.Process]::GetCurrentProcess().SessionId
    $filterName = $Name -replace "'", "''"
    $processes = @(Get-CimInstance -ClassName Win32_Process -Filter "Name = '$filterName.exe'" -ErrorAction Stop)
    return @($processes | Where-Object { $_.SessionId -eq $sessionId } | ForEach-Object { [int]$_.ProcessId })
}

function Stop-CurrentSessionProcess {
    param(
        [Parameter(Mandatory = $true)][int]$ProcessId,
        [Parameter(Mandatory = $true)][string]$Name
    )
    try {
        Stop-Process -Id $ProcessId -Force -ErrorAction Stop
    } catch {
        # A process can exit between enumeration and Stop-Process. Any other failure must remain
        # visible instead of allowing installation to continue with a locked executable.
        $stillRunning = @(Get-CurrentSessionProcessIds -Name $Name)
        if ($stillRunning -contains $ProcessId) {
            throw
        }
    }
}

function Stop-Agent {
    $processIds = @(Get-CurrentSessionProcessIds -Name 'DeviceAffinityAgent')
    if ($processIds.Count -eq 0) {
        return
    }
    # Ask the hidden agent window to close (WM_CLOSE -> PostQuitMessage), then wait briefly.
    # FindWindowW is global, so verify that the window belongs to one of the selected PIDs.
    $window = [DeviceAffinityInstallNativeV3]::FindAgentWindow()
    if ($window -ne [IntPtr]::Zero) {
        $windowPid = [int][DeviceAffinityInstallNativeV3]::GetWindowProcessId($window)
        if ($processIds -contains $windowPid) {
            [void][DeviceAffinityInstallNativeV3]::PostMessageW($window, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
        }
    }
    $deadline = (Get-Date).AddSeconds(3)
    while ((Get-Date) -lt $deadline) {
        $left = @(Get-CurrentSessionProcessIds -Name 'DeviceAffinityAgent')
        if ($left.Count -eq 0) {
            return
        }
        Start-Sleep -Milliseconds 100
    }
    $left = @(Get-CurrentSessionProcessIds -Name 'DeviceAffinityAgent')
    foreach ($processId in $left) {
        Stop-CurrentSessionProcess -ProcessId $processId -Name 'DeviceAffinityAgent'
    }
    Start-Sleep -Milliseconds 200
    $left = @(Get-CurrentSessionProcessIds -Name 'DeviceAffinityAgent')
    if ($left.Count -gt 0) {
        throw "Could not stop DeviceAffinityAgent process(es): $($left -join ', ')."
    }
}

function Set-RegistryDefault {
    param([Parameter(Mandatory = $true)][string]$Path, [Parameter(Mandatory = $true)][string]$Value)
    if (-not (Test-Path -LiteralPath $Path)) {
        New-Item -Path $Path -Force | Out-Null
    }
    Set-Item -LiteralPath $Path -Value $Value
}

function Set-RegistryString {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Name,
        [Parameter(Mandatory = $true)][string]$Value
    )
    if (-not (Test-Path -LiteralPath $Path)) {
        New-Item -Path $Path -Force | Out-Null
    }
    New-ItemProperty -Path $Path -Name $Name -Value $Value -PropertyType String -Force | Out-Null
}

function Set-RegistryDword {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Name,
        [int]$Value
    )
    if (-not (Test-Path -LiteralPath $Path)) {
        New-Item -Path $Path -Force | Out-Null
    }
    New-ItemProperty -Path $Path -Name $Name -Value $Value -PropertyType DWord -Force | Out-Null
}

function Remove-RegistryValue {
    param([Parameter(Mandatory = $true)][string]$Path, [Parameter(Mandatory = $true)][string]$Name)
    if (Test-Path -LiteralPath $Path) {
        $item = Get-Item -LiteralPath $Path
        if ($null -ne $item.GetValue($Name, $null)) {
            Remove-ItemProperty -LiteralPath $Path -Name $Name -ErrorAction SilentlyContinue
        }
    }
}

# Deletes key only when it has no subkeys and no values; used to clean up keys created by install.
function Remove-EmptyRegistryKey {
    param([Parameter(Mandatory = $true)][string]$Path)
    for ($i = 0; $i -lt 8; ++$i) {
        if (-not (Test-Path -LiteralPath $Path)) {
            return
        }
        $key = Get-Item -LiteralPath $Path
        $hasDefault = $false
        try {
            $hasDefault = ($key.GetValue('', $null) -ne $null)
        } catch {
            $hasDefault = $false
        }
        if ($key.SubKeyCount -eq 0 -and $key.ValueCount -eq 0 -and -not $hasDefault) {
            Remove-Item -LiteralPath $Path -Force
            $parent = Split-Path -Path $Path -Parent
            if (-not $parent) {
                return
            }
            $Path = $parent
        } else {
            return
        }
    }
}

function Restart-Explorer {
    $explorers = @(Get-CurrentSessionProcessIds -Name 'explorer')
    try {
        foreach ($processId in $explorers) {
            Stop-CurrentSessionProcess -ProcessId $processId -Name 'explorer'
        }
        if ($explorers.Count -gt 0) {
            Start-Sleep -Milliseconds 700
        }
    } finally {
        # A stop failure can happen after one or more Explorer processes have already exited.
        # Always restore the shell when none remains, including on the error path.
        if (@(Get-CurrentSessionProcessIds -Name 'explorer').Count -eq 0) {
            Start-Process -FilePath (Join-Path $env:WINDIR 'explorer.exe') -ErrorAction Stop
        }
    }
    $left = @(Get-CurrentSessionProcessIds -Name 'explorer')
    $remainingOriginal = @($left | Where-Object { $explorers -contains $_ })
    if ($remainingOriginal.Count -gt 0) {
        throw "Could not stop Explorer process(es): $($remainingOriginal -join ', ')."
    }
}

function Unregister-ContextMenu {
    foreach ($progId in @('exefile', 'lnkfile')) {
        $verbKey = Join-Path $ClassesRoot "$progId\shell\$VerbKeyName"
        Remove-Item -LiteralPath $verbKey -Recurse -Force -ErrorAction SilentlyContinue
    }
    Remove-EmptyRegistryKey -Path (Join-Path $ClassesRoot 'exefile\shell')
    Remove-EmptyRegistryKey -Path (Join-Path $ClassesRoot 'lnkfile\shell')
}

function Register-ShellExtension {
    param(
        [Parameter(Mandatory = $true)][string]$Directory,
        [Parameter(Mandatory = $true)][bool]$IncludeThreadLimit
    )

    $shellDll = Join-Path $Directory 'DeviceAffinityShell.dll'
    $launcher = Join-Path $Directory 'DeviceAffinityLauncher.exe'

    # COM in-proc server (per-user registration under HKCU\Software\Classes\CLSID).
    Set-RegistryDefault -Path $ClsidKey -Value 'DeviceAffinity Shell Extension'
    Set-RegistryDefault -Path "$ClsidKey\InprocServer32" -Value $shellDll
    Set-RegistryString -Path "$ClsidKey\InprocServer32" -Name 'ThreadingModel' -Value 'Apartment'

    # Property sheet page for .exe files (ProgID "exefile", which HKCR\.exe points to) and for
    # shortcuts (ProgID "lnkfile"; the extension resolves the shortcut target itself).
    # Convention: a subkey under PropertySheetHandlers whose default value is the handler CLSID.
    foreach ($progId in @('exefile', 'lnkfile')) {
        $handlerKey = Join-Path $ClassesRoot "$progId\shellex\PropertySheetHandlers\$HandlerKeyName"
        Set-RegistryDefault -Path $handlerKey -Value $ShellClsid
    }

    if ($IncludeThreadLimit) {
        # Explorer context menu verb: "Запустить с привязкой устройств".
        $command = '"' + $launcher + '" "%1"'
        foreach ($progId in @('exefile', 'lnkfile')) {
            $verbKey = Join-Path $ClassesRoot "$progId\shell\$VerbKeyName"
            Set-RegistryDefault -Path $verbKey -Value $VerbTitle
            Set-RegistryString -Path $verbKey -Name 'Icon' -Value ('"' + $launcher + '",0')
            Set-RegistryDefault -Path "$verbKey\command" -Value $command
        }
    } else {
        # Reinstalling without the option must remove a menu item left by an earlier install.
        Unregister-ContextMenu
    }
}

function Unregister-ShellExtension {
    # Files may be in use; remove registration first so nothing starts them again.
    Remove-Item -LiteralPath $ClsidKey -Recurse -Force -ErrorAction SilentlyContinue

    foreach ($progId in @('exefile', 'lnkfile')) {
        $handlers = Join-Path $ClassesRoot "$progId\shellex\PropertySheetHandlers"
        Remove-Item -LiteralPath (Join-Path $handlers $HandlerKeyName) -Recurse -Force -ErrorAction SilentlyContinue
        # Also tolerate a value-based registration left by older development builds.
        Remove-RegistryValue -Path $handlers -Name $ShellClsid
        $verbKey = Join-Path $ClassesRoot "$progId\shell\$VerbKeyName"
        Remove-Item -LiteralPath $verbKey -Recurse -Force -ErrorAction SilentlyContinue
    }

    # Clean up keys that became empty (only keys without values/subkeys are removed).
    Remove-EmptyRegistryKey -Path (Join-Path $ClassesRoot 'exefile\shellex\PropertySheetHandlers')
    Remove-EmptyRegistryKey -Path (Join-Path $ClassesRoot 'exefile\shellex')
    Remove-EmptyRegistryKey -Path (Join-Path $ClassesRoot 'exefile\shell')
    Remove-EmptyRegistryKey -Path (Join-Path $ClassesRoot 'exefile')
    Remove-EmptyRegistryKey -Path (Join-Path $ClassesRoot 'lnkfile\shellex\PropertySheetHandlers')
    Remove-EmptyRegistryKey -Path (Join-Path $ClassesRoot 'lnkfile\shellex')
}

# ---------------------------------------------------------------------------------------------
# Uninstall
# ---------------------------------------------------------------------------------------------
if ($Uninstall) {
    Write-Host (Convert-InstallText 'Удаление расширения «Привязка устройств»...') -ForegroundColor Cyan
    Stop-Agent
    Remove-RegistryValue -Path $RunKey -Name $RunValueName
    Unregister-ShellExtension
    Remove-RegistryValue -Path $InstallOptionsKey -Name $ThreadLimitValueName
    Remove-EmptyRegistryKey -Path $InstallOptionsKey

    if ($RestartExplorer) {
        Restart-Explorer
        Start-Sleep -Milliseconds 600
    }

    if (Test-Path -LiteralPath $InstallDir) {
        $names = @($RuntimeFiles) + @($AgentFile)
        foreach ($name in $names) {
            $file = Join-Path $InstallDir $name
            if (Test-Path -LiteralPath $file) {
                try {
                    Remove-Item -LiteralPath $file -Force
                } catch {
                    Write-Warning (Convert-DeleteError -Path $file -ErrorMessage $_.Exception.Message)
                }
            }
        }
        $remaining = @(Get-ChildItem -LiteralPath $InstallDir -Force -ErrorAction SilentlyContinue)
        if ($remaining.Count -eq 0) {
            Remove-Item -LiteralPath $InstallDir -Force -ErrorAction SilentlyContinue
            $parent = Split-Path -Path $InstallDir -Parent
            if ($parent) {
                $parentItems = @(Get-ChildItem -LiteralPath $parent -Force -ErrorAction SilentlyContinue)
                if ($parentItems.Count -eq 0) {
                    Remove-Item -LiteralPath $parent -Force -ErrorAction SilentlyContinue
                }
            }
        }
    }

    Write-Host (Convert-InstallText 'Расширение удалено. Настройки приложений и предпочтения GPU сохранены.') -ForegroundColor Green
    if ($RestartExplorer) {
        Write-Host (Convert-InstallText 'Проводник перезапущен.') -ForegroundColor Green
    } else {
        Write-Host (Convert-InstallText 'Если Проводник уже загружал расширение, перезапустите его (или повторите с -RestartExplorer), чтобы выгрузить DLL.') -ForegroundColor DarkGray
    }
    return
}

# ---------------------------------------------------------------------------------------------
# Install
# ---------------------------------------------------------------------------------------------
Write-Host (Convert-InstallText 'Установка расширения «Привязка устройств»...') -ForegroundColor Cyan

if (-not (Test-Path -LiteralPath $DistDir -PathType Container)) {
    throw (Convert-MissingDirectory -Directory $DistDir)
}

$needed = @($RuntimeFiles)
if (-not $NoAgent) {
    $needed += $AgentFile
}
$missing = @()
foreach ($name in $needed) {
    if (-not (Test-Path -LiteralPath (Join-Path $DistDir $name) -PathType Leaf)) {
        $missing += $name
    }
}
if ($missing.Count -gt 0) {
    throw (Convert-MissingFiles -Directory $DistDir -Files ($missing -join ', '))
}

$explorerStoppedForCopy = $false
if ($RestartExplorer) {
    Stop-Agent
    $explorers = @(Get-CurrentSessionProcessIds -Name 'explorer')
    if ($explorers.Count -gt 0) {
        # Stop explorer before copying so DeviceAffinityShell.dll is not locked. Mark this before
        # stopping so the finally block also restores Explorer if a later stop operation fails.
        $explorerStoppedForCopy = $true
        foreach ($processId in $explorers) {
            Stop-CurrentSessionProcess -ProcessId $processId -Name 'explorer'
        }
        Start-Sleep -Milliseconds 700
    }
}

try {
    # The agent executable is locked while running; stop it before copying files.
    Stop-Agent

    if (-not (Test-Path -LiteralPath $InstallDir -PathType Container)) {
        New-Item -ItemType Directory -Path $InstallDir -Force | Out-Null
    }

    $copyList = @($RuntimeFiles)
    if (-not $NoAgent) {
        $copyList += $AgentFile
    }
    foreach ($name in $copyList) {
        $source = Join-Path $DistDir $name
        $destination = Join-Path $InstallDir $name
        try {
            Copy-Item -LiteralPath $source -Destination $destination -Force
        } catch {
            throw (Convert-CopyError -Name $name -Directory $InstallDir -ErrorMessage $_.Exception.Message)
        }
    }

    if ($NoAgent -and (Test-Path -LiteralPath (Join-Path $InstallDir $AgentFile))) {
        Remove-Item -LiteralPath (Join-Path $InstallDir $AgentFile) -Force -ErrorAction Stop
    }

    Set-RegistryDword -Path $InstallOptionsKey -Name $ThreadLimitValueName -Value ([int]$threadLimitEnabled)
    Register-ShellExtension -Directory $InstallDir -IncludeThreadLimit $threadLimitEnabled

    if ($NoAgent) {
        Remove-RegistryValue -Path $RunKey -Name $RunValueName
    } else {
        $agentPath = Join-Path $InstallDir $AgentFile
        Set-RegistryString -Path $RunKey -Name $RunValueName -Value ('"' + $agentPath + '"')
    }

    if ($RestartExplorer) {
        Restart-Explorer
        # Restart-Explorer's finally block has already made the restart attempt.
        $explorerStoppedForCopy = $false
        Start-Sleep -Milliseconds 800
    }
} finally {
    if ($explorerStoppedForCopy -and (@(Get-CurrentSessionProcessIds -Name 'explorer').Count -eq 0)) {
        # Never leave the user without the shell if installation failed after explorer was stopped.
        try {
            Start-Process -FilePath (Join-Path $env:WINDIR 'explorer.exe') -ErrorAction Stop
        } catch {
            Write-Warning "Could not restart Explorer: $($_.Exception.Message)"
        }
    }
}

if (-not $NoAgent) {
    $agentPath = Join-Path $InstallDir $AgentFile
    Start-Process -FilePath $agentPath -WorkingDirectory $InstallDir | Out-Null
    Start-Sleep -Milliseconds 500
    $running = @(Get-CurrentSessionProcessIds -Name 'DeviceAffinityAgent')
    if ($running.Count -gt 0) {
        Write-Host (Convert-AgentStarted -ProcessId $running[0]) -ForegroundColor Green
    } else {
        Write-Warning (Convert-InstallText 'Фоновый агент не обнаружен после запуска. Проверьте журнал (переменная DEVICE_AFFINITY_LOG) или запустите его вручную.')
    }
} elseif ($NoAgent -and $threadLimitEnabled) {
    Write-Host (Convert-InstallText 'Фоновый агент не устанавливался (-NoAgent): настройки применяются при запуске через контекстное меню.') -ForegroundColor DarkGray
}

Write-Host ''
Write-Host (Convert-InstallText 'Готово. Установлено в:') $InstallDir -ForegroundColor Green
Write-Host (Convert-InstallText '  • Вкладка «Привязка устройств» в свойствах .exe и ярлыков на .exe') -ForegroundColor DarkGray
if ($threadLimitEnabled) {
    Write-Host (Convert-InstallText '  • Контекстное меню: «Запустить с привязкой устройств»') -ForegroundColor DarkGray
}
if (-not $NoAgent) {
    Write-Host (Convert-InstallText '  • Автозапуск агента: HKCU\Software\Microsoft\Windows\CurrentVersion\Run') -ForegroundColor DarkGray
}
Write-Host ''
Write-Host (Convert-InstallText 'Если окно «Свойства» уже было открыто, закройте его и откройте заново. При необходимости перезапустите Проводник.') -ForegroundColor DarkGray
