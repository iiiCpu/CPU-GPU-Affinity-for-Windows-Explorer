<#
.SYNOPSIS
    DeviceAffinity integration tests: agent, CPU affinity, thread limits (x64 and x86),
    shortcuts, and failure when the hook cannot be installed.

.DESCRIPTION
    The script uses only temporary copies of AffinityProbe*.exe under %TEMP%, so settings for
    real applications in HKCU\Software\DeviceAffinity\Applications are not changed. All registry
    values and temporary files created by the script are removed when it finishes. The temporary
    ThreadLimitEnabled installer option is enabled for launcher tests and restored afterward.
    A built dist directory (build.ps1) or a -BinDir with the same files is required.

.PARAMETER BinDir
    Directory containing built binaries (defaults to dist next to the project).

.PARAMETER KeepTemp
    Keep the temporary directory after completion for debugging.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\scripts\integration-test.ps1
#>
[CmdletBinding()]
param(
    [string]$BinDir,
    [switch]$KeepTemp
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

$root = Split-Path -Path $PSScriptRoot -Parent
if (-not $BinDir) {
    $BinDir = Join-Path $root 'dist'
}
$BinDir = [System.IO.Path]::GetFullPath($BinDir)

$SettingsKey = 'HKCU:\Software\DeviceAffinity\Applications'
$InstallOptionsKey = 'HKCU:\Software\DeviceAffinity\Install'
$ThreadLimitValueName = 'ThreadLimitEnabled'

$requiredFiles = @(
    'DeviceAffinityAgent.exe',
    'DeviceAffinityLauncher.exe',
    'DeviceAffinityLauncher32.exe',
    'DeviceAffinityHook64.dll',
    'DeviceAffinityHook32.dll',
    'AffinityProbe.exe',
    'AffinityProbe32.exe'
)
foreach ($name in $requiredFiles) {
    if (-not (Test-Path -LiteralPath (Join-Path $BinDir $name) -PathType Leaf)) {
        throw "File not found $(Join-Path $BinDir $name). Run build.ps1 first (or specify -BinDir)."
    }
}

if (-not ('DeviceAffinityTestNativeV3' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class DeviceAffinityTestNativeV3 {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindowW(string lpClassName, string lpWindowName);
    public static IntPtr FindAgentWindow() { return FindWindowW(null, "DeviceAffinityAgent"); }
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern IntPtr CreateEventW(IntPtr attributes, bool manualReset, bool initialState, string name);
    [DllImport("kernel32.dll")]
    public static extern bool CloseHandle(IntPtr handle);
    [DllImport("user32.dll")]
    public static extern bool PostMessageW(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    public static extern uint GetLongPathNameW(string lpszShortPath, StringBuilder lpszLongPath, uint cchBuffer);
    public static string SelectPartialAffinity(string groupMasks) {
        if (String.IsNullOrEmpty(groupMasks)) { return null; }
        string[] entries = groupMasks.Split(';');
        string fallback = null;
        int usableGroups = 0;
        foreach (string entry in entries) {
            string[] pair = entry.Split(':');
            ulong mask;
            if (pair.Length != 2 || !UInt64.TryParse(pair[1],
                    System.Globalization.NumberStyles.HexNumber, null, out mask) || mask == 0) {
                continue;
            }
            usableGroups++;
            ulong lowestBit = mask & (~mask + 1);
            if (fallback == null) {
                fallback = pair[0] + ":" + lowestBit.ToString("X16");
            }
            // Prefer a strict subset within one group. If every group has only one CPU, selecting
            // just one group is still a strict subset when more than one group is active.
            if ((mask & (mask - 1)) != 0) {
                return pair[0] + ":" + lowestBit.ToString("X16");
            }
        }
        return usableGroups > 1 ? fallback : null;
    }
}
'@
}

# ---------------------------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------------------------
$script:checks = 0
$script:stepNumber = 0

function Write-Step {
    param([Parameter(Mandatory = $true)][string]$Text)
    $script:stepNumber++
    Write-Host ("[{0}] {1}" -f $script:stepNumber, $Text) -ForegroundColor Cyan
}

function Write-Pass {
    param([Parameter(Mandatory = $true)][string]$Text)
    $script:checks++
    Write-Host "    OK: $Text" -ForegroundColor DarkGreen
}

function Assert-Equal {
    param($Actual, $Expected, [Parameter(Mandatory = $true)][string]$Message)
    $a = if ($null -eq $Actual) { '<null>' } else { [string]$Actual }
    $e = if ($null -eq $Expected) { '<null>' } else { [string]$Expected }
    if ($a -ne $e) {
        throw "$Message — got [$a], expected [$e]"
    }
    Write-Pass "$Message = $a"
}

function Assert-True {
    param([bool]$Condition, [Parameter(Mandatory = $true)][string]$Message)
    if (-not $Condition) {
        throw "$Message — condition is false"
    }
    Write-Pass $Message
}

function Assert-FileContains {
    param([Parameter(Mandatory = $true)][string]$Path, [Parameter(Mandatory = $true)][string]$Needle, [Parameter(Mandatory = $true)][string]$Message)
    if (-not (Test-Path -LiteralPath $Path)) {
        throw "$Message — file not found: $Path"
    }
    $text = [System.IO.File]::ReadAllText($Path, [System.Text.Encoding]::UTF8)
    if ($text.IndexOf($Needle, [System.StringComparison]::OrdinalIgnoreCase) -lt 0) {
        throw "$Message — $Path does not contain: $Needle"
    }
    Write-Pass $Message
}

function Get-LongPathName {
    param([Parameter(Mandatory = $true)][string]$Path)
    $full = [System.IO.Path]::GetFullPath($Path)
    $buffer = New-Object System.Text.StringBuilder 32767
    $length = [DeviceAffinityTestNativeV3]::GetLongPathNameW($full, $buffer, [uint32]$buffer.Capacity)
    if ($length -gt 0 -and $length -lt $buffer.Capacity) {
        return $buffer.ToString()
    }
    return $full
}

function Stop-Agent {
    $processes = @(Get-Process -Name 'DeviceAffinityAgent' -ErrorAction SilentlyContinue)
    if ($processes.Count -eq 0) {
        return
    }
    $window = [DeviceAffinityTestNativeV3]::FindAgentWindow()
    if ($window -ne [IntPtr]::Zero) {
        [void][DeviceAffinityTestNativeV3]::PostMessageW($window, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
    }
    $deadline = (Get-Date).AddSeconds(3)
    while ((Get-Date) -lt $deadline) {
        if (@(Get-Process -Name 'DeviceAffinityAgent' -ErrorAction SilentlyContinue).Count -eq 0) {
            return
        }
        Start-Sleep -Milliseconds 100
    }
    Get-Process -Name 'DeviceAffinityAgent' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    Start-Sleep -Milliseconds 200
}

function ConvertTo-QuotedArgument {
    param([Parameter(Mandatory = $true)][string]$Argument)
    if ($Argument.Length -gt 0 -and $Argument -notmatch '[\s"]') {
        return $Argument
    }
    $escaped = $Argument -replace '(\\*)"', '$1$1\"'
    $escaped = $escaped -replace '(\\+)$', '$1$1'
    return '"' + $escaped + '"'
}

function Start-Exe {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string[]]$Arguments = @(),
        [string]$WorkingDirectory = ''
    )
    $info = New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName = $FilePath
    $info.Arguments = (($Arguments | ForEach-Object { ConvertTo-QuotedArgument $_ }) -join ' ')
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    if ($WorkingDirectory) {
        $info.WorkingDirectory = $WorkingDirectory
    }
    return [System.Diagnostics.Process]::Start($info)
}

function Invoke-Exe {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string[]]$Arguments = @(),
        [int]$TimeoutMs = 30000,
        [string]$WorkingDirectory = ''
    )
    $process = Start-Exe -FilePath $FilePath -Arguments $Arguments -WorkingDirectory $WorkingDirectory
    try {
        if (-not $process.WaitForExit($TimeoutMs)) {
            try { $process.Kill() } catch { }
            throw "Process $FilePath did not finish within $TimeoutMs ms (arguments: $($Arguments -join ' '))"
        }
        return $process.ExitCode
    } finally {
        $process.Dispose()
    }
}

function Set-AppSetting {
    param([Parameter(Mandatory = $true)][string]$ExePath, [Parameter(Mandatory = $true)][string]$Value)
    if (-not (Test-Path -LiteralPath $SettingsKey)) {
        New-Item -Path $SettingsKey -Force | Out-Null
    }
    New-ItemProperty -Path $SettingsKey -Name $ExePath -Value $Value -PropertyType String -Force | Out-Null
    if ($script:TouchedSettings -notcontains $ExePath) {
        [void]$script:TouchedSettings.Add($ExePath)
    }
}

function Set-ThreadLimitOption {
    param([Parameter(Mandatory = $true)][int]$Value)
    if (-not (Test-Path -LiteralPath $InstallOptionsKey)) {
        New-Item -Path $InstallOptionsKey -Force | Out-Null
    }
    New-ItemProperty -Path $InstallOptionsKey -Name $ThreadLimitValueName -Value $Value -PropertyType DWord -Force | Out-Null
}

function Restore-ThreadLimitOption {
    if ($script:installKeyExisted) {
        if ($script:hadThreadLimitValue) {
            Set-ThreadLimitOption -Value $script:oldThreadLimitValue
        } else {
            Remove-ItemProperty -Path $InstallOptionsKey -Name $ThreadLimitValueName -ErrorAction SilentlyContinue
        }
    } elseif (Test-Path -LiteralPath $InstallOptionsKey) {
        Remove-ItemProperty -Path $InstallOptionsKey -Name $ThreadLimitValueName -ErrorAction SilentlyContinue
        $item = Get-Item -LiteralPath $InstallOptionsKey
        if ($item.ValueCount -eq 0 -and $item.SubKeyCount -eq 0) {
            Remove-Item -LiteralPath $InstallOptionsKey -Force -ErrorAction SilentlyContinue
        }
    }
}

function Read-AppSetting {
    param([Parameter(Mandatory = $true)][string]$ExePath)
    if (-not (Test-Path -LiteralPath $SettingsKey)) {
        return $null
    }
    $item = Get-Item -LiteralPath $SettingsKey
    return $item.GetValue($ExePath, $null)
}

function Remove-AppSetting {
    param([Parameter(Mandatory = $true)][string]$ExePath)
    if (Test-Path -LiteralPath $SettingsKey) {
        $item = Get-Item -LiteralPath $SettingsKey
        if ($null -ne $item.GetValue($ExePath, $null)) {
            Remove-ItemProperty -LiteralPath $SettingsKey -Name $ExePath -ErrorAction SilentlyContinue
        }
    }
}

function Read-Report {
    param([Parameter(Mandatory = $true)][string]$Path)
    if (-not (Test-Path -LiteralPath $Path)) {
        throw "Probe report was not created: $Path"
    }
    $map = @{}
    foreach ($line in @(Get-Content -LiteralPath $Path -Encoding UTF8)) {
        $index = $line.IndexOf('=')
        if ($index -gt 0) {
            $map[$line.Substring(0, $index).Trim()] = $line.Substring($index + 1).Trim()
        }
    }
    return $map
}

function Assert-ReportAffinity {
    param($Report, [Parameter(Mandatory = $true)][string]$ExpectedGroupMasks, [Parameter(Mandatory = $true)][string]$Message)
    Assert-Equal $Report['group_error'] '0' "$Message (group-aware affinity query succeeded)"
    Assert-True (-not [string]::IsNullOrEmpty($Report['group_masks'])) "$Message (group masks were reported)"
    Assert-Equal $Report['group_masks'] $ExpectedGroupMasks $Message
}

function New-Shortcut {
    param(
        [Parameter(Mandatory = $true)][string]$LnkPath,
        [Parameter(Mandatory = $true)][string]$TargetPath,
        [string]$Arguments = '',
        [string]$WorkingDirectory = ''
    )
    $shell = New-Object -ComObject WScript.Shell
    try {
        $shortcut = $shell.CreateShortcut($LnkPath)
        $shortcut.TargetPath = $TargetPath
        $shortcut.Arguments = $Arguments
        if ($WorkingDirectory) {
            $shortcut.WorkingDirectory = $WorkingDirectory
        }
        $shortcut.Description = 'DeviceAffinity integration test shortcut'
        $shortcut.Save()
    } finally {
        [void][System.Runtime.InteropServices.Marshal]::ReleaseComObject($shell)
    }
}

# ---------------------------------------------------------------------------------------------
# Test state
# ---------------------------------------------------------------------------------------------
$script:TouchedSettings = New-Object System.Collections.ArrayList
$script:failed = $false
$tempRoot = $null
$script:probeProcess = $null
$previousAgentPath = $null
$oldLog = $env:DEVICE_AFFINITY_LOG
$oldNoUi = $env:DEVICE_AFFINITY_NO_UI
$script:installKeyExisted = Test-Path -LiteralPath $InstallOptionsKey
$script:hadThreadLimitValue = $false
$script:oldThreadLimitValue = 0
if ($script:installKeyExisted) {
    $installItem = Get-Item -LiteralPath $InstallOptionsKey
    $script:hadThreadLimitValue = $null -ne $installItem.GetValue($ThreadLimitValueName, $null)
    if ($script:hadThreadLimitValue) {
        $script:oldThreadLimitValue = [int]$installItem.GetValue($ThreadLimitValueName)
    }
}

try {
    Write-Step 'Preparing the temporary directory and probe copies'
    $tempRoot = Get-LongPathName (Join-Path $env:TEMP ("DeviceAffinityIntegration_" + [Guid]::NewGuid().ToString('N')))
    New-Item -ItemType Directory -Path $tempRoot -Force | Out-Null

    $x64ProbeSource = Join-Path $BinDir 'AffinityProbe.exe'
    $x86ProbeSource = Join-Path $BinDir 'AffinityProbe32.exe'
    $probeAffinity = Join-Path $tempRoot 'AgentProbe.exe'
    $probeThreads = Join-Path $tempRoot 'ThreadProbe.exe'
    $probeBoth = Join-Path $tempRoot 'BothProbe.exe'
    $probePlain = Join-Path $tempRoot 'PlainProbe.exe'
    $probeLnk = Join-Path $tempRoot 'LnkProbe.exe'
    $probe32 = Join-Path $tempRoot 'Probe32.exe'
    $probeBadHook = Join-Path $tempRoot 'BadHookProbe.exe'
    $probeNoHook = Join-Path $tempRoot 'NoHookProbe.exe'
    foreach ($target in @($probeAffinity, $probeThreads, $probeBoth, $probePlain, $probeLnk, $probeBadHook, $probeNoHook)) {
        Copy-Item -LiteralPath $x64ProbeSource -Destination $target -Force
    }
    Copy-Item -LiteralPath $x86ProbeSource -Destination $probe32 -Force

    # Ask the probe for the affinity inherited by its child processes. Environment.ProcessorCount
    # is only a system-wide count and does not describe process-restricted or cross-group CPUs.
    $topologyPath = Join-Path $tempRoot 'topology.txt'
    $topologyCode = Invoke-Exe -FilePath $x64ProbeSource -Arguments @('--out', $topologyPath)
    Assert-Equal $topologyCode 0 'Affinity topology probe exited successfully'
    $topology = Read-Report $topologyPath
    Assert-Equal $topology['group_error'] '0' 'The topology probe could query processor groups'
    Assert-True (-not [string]::IsNullOrEmpty($topology['group_masks'])) 'The topology probe reported active group masks'
    $partialAffinity = [DeviceAffinityTestNativeV3]::SelectPartialAffinity($topology['group_masks'])
    Assert-True (-not [string]::IsNullOrEmpty($partialAffinity)) 'An active strict-subset affinity is available for testing'
    $expectedGroupMasks = $partialAffinity
    Write-Host "    Affinity selection for the test: $partialAffinity" -ForegroundColor DarkGray

    $existingAgents = @(Get-Process -Name 'DeviceAffinityAgent' -ErrorAction SilentlyContinue)
    if ($existingAgents.Count -gt 0) {
        try {
            $previousAgentPath = $existingAgents[0].Path
        } catch {
            $previousAgentPath = $null
        }
        Stop-Agent
    }

    $env:DEVICE_AFFINITY_NO_UI = '1'
    $env:DEVICE_AFFINITY_LOG = $null

    # -----------------------------------------------------------------------------------------
    Write-Step 'Agent: existing processes are unchanged; new processes receive CPU affinity'
    # -----------------------------------------------------------------------------------------
    $agentLog = Join-Path $tempRoot 'agent.log'
    $agentExe = Join-Path $BinDir 'DeviceAffinityAgent.exe'
    Set-AppSetting -ExePath $probeAffinity -Value ("v=1;affinity=$partialAffinity;")

    $r1Path = Join-Path $tempRoot 'agent-existing.txt'
    $r2Path = Join-Path $tempRoot 'agent-new.txt'

    # probe1 starts BEFORE the agent, sleeps 900 ms before reading its affinity.
    $script:probeProcess = Start-Exe -FilePath $probeAffinity -Arguments @('--wait-affinity', '900', '--out', $r1Path)
    $env:DEVICE_AFFINITY_LOG = $agentLog
    $agentProcess = Start-Exe -FilePath $agentExe
    $env:DEVICE_AFFINITY_LOG = $null

    $deadline = (Get-Date).AddSeconds(5)
    $agentWindow = [IntPtr]::Zero
    while ((Get-Date) -lt $deadline) {
        $agentWindow = [DeviceAffinityTestNativeV3]::FindAgentWindow()
        if ($agentWindow -ne [IntPtr]::Zero) {
            break
        }
        Start-Sleep -Milliseconds 50
    }
    Assert-True ($agentWindow -ne [IntPtr]::Zero) 'The agent window appeared (agent started)'

    # probe2 is created after the agent took its initial snapshot; the agent must apply the mask.
    $code = Invoke-Exe -FilePath $probeAffinity -Arguments @('--wait-affinity', '700', '--out', $r2Path) -TimeoutMs 10000
    Assert-Equal $code 0 'Exit code of the new probe'
    if (-not $script:probeProcess.WaitForExit(10000)) {
        try { $script:probeProcess.Kill() } catch { }
        throw 'The probe started before the agent did not finish'
    }
    $script:probeProcess.Dispose()
    $script:probeProcess = $null

    $r1 = Read-Report $r1Path
    $r2 = Read-Report $r2Path
    Assert-ReportAffinity $r1 $topology['group_masks'] 'The process that existed before the agent retained its original affinity'
    Assert-ReportAffinity $r2 $expectedGroupMasks 'The new process received the saved CPU affinity selection'
    Assert-FileContains $agentLog ("Applied affinity to pid " + $r2['pid']) 'The agent log contains affinity applied to the new PID'
    $agentLogText = [System.IO.File]::ReadAllText($agentLog, [System.Text.Encoding]::UTF8)
    Assert-True ($agentLogText.IndexOf(("Applied affinity to pid " + $r1['pid'] + ":"), [System.StringComparison]::Ordinal) -lt 0) 'Affinity was not applied to the existing process'

    # A second agent instance must exit immediately without disturbing the first one.
    $code = Invoke-Exe -FilePath $agentExe -Arguments @() -TimeoutMs 5000
    Assert-Equal $code 0 'The second agent instance exited with code 0 (single-instance)'
    $agentProcesses = @(Get-Process -Name 'DeviceAffinityAgent' -ErrorAction SilentlyContinue)
    Assert-True ($agentProcesses.Count -ge 1) 'The first agent instance is still running'
    $agentProcess.Dispose()

    Write-Step 'Stopping the agent: subsequent checks run without the background agent'
    Stop-Agent
    $agentProcesses = @(Get-Process -Name 'DeviceAffinityAgent' -ErrorAction SilentlyContinue)
    Assert-Equal $agentProcesses.Count 0 'Agent processes have stopped'

    # -----------------------------------------------------------------------------------------
    Write-Step 'Launcher: a saved thread limit is ignored while the install option is disabled'
    # -----------------------------------------------------------------------------------------
    Set-ThreadLimitOption -Value 0
    Set-AppSetting -ExePath $probeThreads -Value 'v=1;threads=3;'
    $defaultLimitPath = Join-Path $tempRoot 'default-limit.txt'
    $code = Invoke-Exe -FilePath (Join-Path $BinDir 'DeviceAffinityLauncher.exe') -Arguments @('--wait', '--quiet', $probeThreads, '--out', $defaultLimitPath, '--threads', '3') -TimeoutMs 10000
    Assert-Equal $code 0 'Launcher exit code with the install option disabled'
    $defaultLimit = Read-Report $defaultLimitPath
    Assert-Equal $defaultLimit['created'] '3' 'All requested threads were created because the saved limit was ignored'
    Assert-Equal $defaultLimit['failed'] '0' 'No thread creation was denied while the install option was disabled'

    # -----------------------------------------------------------------------------------------
    Write-Step 'Launcher x64: thread limit 3 (hook), without CPU affinity'
    # -----------------------------------------------------------------------------------------
    Set-ThreadLimitOption -Value 1
    $launcherLog = Join-Path $tempRoot 'launcher.log'
    $launcherExe = Join-Path $BinDir 'DeviceAffinityLauncher.exe'
    Set-AppSetting -ExePath $probeThreads -Value 'v=1;threads=3;'
    $r3Path = Join-Path $tempRoot 'threads3.txt'
    $env:DEVICE_AFFINITY_LOG = $launcherLog
    $code = Invoke-Exe -FilePath $launcherExe -Arguments @('--wait', '--quiet', $probeThreads, '--out', $r3Path, '--threads', '5', '--threads-second', '3') -TimeoutMs 20000
    $env:DEVICE_AFFINITY_LOG = $null
    Assert-Equal $code 0 'Launcher exit code'
    $r3 = Read-Report $r3Path
    Assert-ReportAffinity $r3 $topology['group_masks'] 'Without an affinity setting the affinity is unrestricted'
    Assert-Equal $r3['created'] '2' 'Created 2 additional threads with limit 3 (1 main + 2)'
    Assert-Equal $r3['failed'] '3' 'Thread creation was denied above the limit'
    Assert-Equal $r3['first_error'] '565' 'Error code when exceeding the limit (STATUS_TOO_MANY_THREADS)'
    Assert-Equal $r3['wait_error'] '0' 'All first-batch thread waits completed'
    Assert-Equal $r3['threads_after'] '3' 'The actual process thread count equals the limit'
    Assert-Equal $r3['second_created'] '3' 'After threads finish the counter is released (all 3 created sequentially)'
    Assert-Equal $r3['second_failed'] '0' 'There were no denials in the second series'
    Assert-Equal $r3['second_wait_error'] '0' 'All second-batch thread waits completed'
    Assert-FileContains $launcherLog 'NtCreateThreadEx hooked, thread limit = 3' 'Hook installed with limit 3 (hook log)'

    # -----------------------------------------------------------------------------------------
    Write-Step 'Launcher x64: CPU affinity and thread limit together'
    # -----------------------------------------------------------------------------------------
    Set-AppSetting -ExePath $probeBoth -Value ("v=1;affinity=$partialAffinity;threads=4;")
    $r4Path = Join-Path $tempRoot 'both.txt'
    $code = Invoke-Exe -FilePath $launcherExe -Arguments @('--wait', '--quiet', $probeBoth, '--out', $r4Path, '--threads', '5') -TimeoutMs 20000
    Assert-Equal $code 0 'Launcher exit code'
    $r4 = Read-Report $r4Path
    Assert-ReportAffinity $r4 $expectedGroupMasks 'CPU affinity was applied by the launcher before main started'
    Assert-Equal $r4['created'] '3' 'Created 3 threads with limit 4 (1 main + 3)'
    Assert-Equal $r4['failed'] '2' '2 threads were denied'
    Assert-Equal $r4['first_error'] '565' 'Error code when exceeding the limit'
    Assert-Equal $r4['wait_error'] '0' 'All CPU-affinity test thread waits completed'
    Assert-Equal $r4['threads_after'] '4' 'The process thread count equals limit 4'

    # -----------------------------------------------------------------------------------------
    Write-Step 'Launcher without settings: application starts without restrictions'
    # -----------------------------------------------------------------------------------------
    $r5Path = Join-Path $tempRoot 'plain.txt'
    $code = Invoke-Exe -FilePath $launcherExe -Arguments @('--wait', '--quiet', $probePlain, '--out', $r5Path, '--threads', '3') -TimeoutMs 20000
    Assert-Equal $code 0 'Launcher exit code'
    $r5 = Read-Report $r5Path
    Assert-ReportAffinity $r5 $topology['group_masks'] 'The affinity is unrestricted without saved settings'
    Assert-Equal $r5['created'] '3' 'All 3 threads were created (limit not set)'
    Assert-Equal $r5['failed'] '0' 'No denials'
    Assert-True ($null -eq (Read-AppSetting $probePlain)) 'The launcher does not create an application settings entry'

    # -----------------------------------------------------------------------------------------
    Write-Step 'Launcher x64: .lnk shortcut (target, arguments from shortcut, target settings)'
    # -----------------------------------------------------------------------------------------
    $lnkPath = Join-Path $tempRoot 'Probe Shortcut.lnk'   # Also test a space in the path.
    $r6Path = Join-Path $tempRoot 'shortcut.txt'
    New-Shortcut -LnkPath $lnkPath -TargetPath $probeLnk -Arguments ("--out `"$r6Path`" --threads 5") -WorkingDirectory $tempRoot
    Assert-True (Test-Path -LiteralPath $lnkPath) 'Shortcut created'
    Set-AppSetting -ExePath $probeLnk -Value 'v=1;threads=3;'
    $code = Invoke-Exe -FilePath $launcherExe -Arguments @('--wait', '--quiet', $lnkPath) -TimeoutMs 20000
    Assert-Equal $code 0 'Launcher exit code when launching a shortcut'
    $r6 = Read-Report $r6Path
    Assert-Equal $r6['created'] '2' 'Shortcut arguments were passed to the target; thread limit 3 was applied'
    Assert-Equal $r6['failed'] '3' '3 threads were denied'
    Assert-Equal $r6['first_error'] '565' 'Error code when exceeding the limit'
    Assert-Equal $r6['wait_error'] '0' 'All shortcut-test thread waits completed'

    # -----------------------------------------------------------------------------------------
    Write-Step 'Launcher x64 -> 32-bit launcher: x86 application with CPU affinity and thread limit'
    # -----------------------------------------------------------------------------------------
    Set-AppSetting -ExePath $probe32 -Value ("v=1;affinity=$partialAffinity;threads=4;")
    $r7Path = Join-Path $tempRoot 'probe32.txt'
    $x86Log = Join-Path $tempRoot 'launcher-x86.log'
    $env:DEVICE_AFFINITY_LOG = $x86Log
    $code = Invoke-Exe -FilePath $launcherExe -Arguments @('--wait', '--quiet', $probe32, '--out', $r7Path, '--threads', '5') -TimeoutMs 20000
    $env:DEVICE_AFFINITY_LOG = $null
    Assert-Equal $code 0 'x64 launcher exit code (delegation)'
    $r7 = Read-Report $r7Path
    Assert-ReportAffinity $r7 $expectedGroupMasks 'CPU affinity was applied to the 32-bit process'
    Assert-Equal $r7['created'] '3' 'Created 3 threads with limit 4 (1 main + 3)'
    Assert-Equal $r7['failed'] '2' '2 threads were denied'
    Assert-Equal $r7['first_error'] '565' 'Error code when exceeding the limit'
    Assert-Equal $r7['wait_error'] '0' 'All x86-test thread waits completed'
    Assert-Equal $r7['threads_after'] '4' 'The 32-bit process thread count equals limit 4'
    Assert-FileContains $x86Log 'Delegate to 32-bit launcher' 'The x64 launcher delegated launch to DeviceAffinityLauncher32.exe'
    Assert-FileContains $x86Log 'NtCreateThreadEx hooked, thread limit = 4' '32-bit hook installed with limit 4'

    # -----------------------------------------------------------------------------------------
    Write-Step 'Regression: x64 -> 32-bit delegation preserves a relative target path'
    # -----------------------------------------------------------------------------------------
    # The parent resolves the relative target from the caller's working directory. Delegation must
    # not resolve the same raw argument from the launcher module directory instead.
    $relativeReportPath = Join-Path $tempRoot 'probe32-relative.txt'
    $code = Invoke-Exe -FilePath $launcherExe -Arguments @('--wait', '--quiet', 'Probe32.exe', '--out', $relativeReportPath, '--threads', '5') -TimeoutMs 20000 -WorkingDirectory $tempRoot
    Assert-Equal $code 0 'Relative x86 target is launched through x64-to-x86 delegation'
    $relativeReport = Read-Report $relativeReportPath
    Assert-ReportAffinity $relativeReport $expectedGroupMasks 'Relative-target delegation preserved the saved affinity'
    Assert-Equal $relativeReport['created'] '3' 'Relative-target delegation applies the saved thread limit'
    Assert-Equal $relativeReport['failed'] '2' 'Relative-target delegation enforces the limit'
    Assert-Equal $relativeReport['wait_error'] '0' 'All relative-delegation thread waits completed'

    # -----------------------------------------------------------------------------------------
    Write-Step 'Failure: a pre-existing readiness event cancels the launch'
    # -----------------------------------------------------------------------------------------
    $collisionName = 'Local\DeviceAffinityHookReady_Test_' + [Guid]::NewGuid().ToString('N')
    $collisionEvent = [DeviceAffinityTestNativeV3]::CreateEventW([IntPtr]::Zero, $true, $false, $collisionName)
    Assert-True ($collisionEvent -ne [IntPtr]::Zero) 'The test readiness event was created'
    $collisionEventError = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
    Assert-Equal $collisionEventError 0 'The test readiness event was new, not a collision'
    $oldReadyOverride = $env:DEVICE_AFFINITY_TEST_HOOK_READY_EVENT
    try {
        $env:DEVICE_AFFINITY_TEST_HOOK_READY_EVENT = $collisionName
        Set-AppSetting -ExePath $probeNoHook -Value 'v=1;threads=3;'
        $collisionReportPath = Join-Path $tempRoot 'readiness-collision.txt'
        $code = Invoke-Exe -FilePath $launcherExe -Arguments @('--wait', '--quiet', $probeNoHook, '--out', $collisionReportPath, '--threads', '5') -TimeoutMs 10000
        Assert-True ($code -ne 0) "Launcher rejected the pre-existing readiness event (code $code)"
        Assert-True (-not (Test-Path -LiteralPath $collisionReportPath)) 'The target was not launched after the readiness collision'
    } finally {
        $env:DEVICE_AFFINITY_TEST_HOOK_READY_EVENT = $oldReadyOverride
        if ($collisionEvent -ne [IntPtr]::Zero) {
            [void][DeviceAffinityTestNativeV3]::CloseHandle($collisionEvent)
        }
    }

    # -----------------------------------------------------------------------------------------
    Write-Step 'Failure: application is not launched when the hook cannot be installed'
    # -----------------------------------------------------------------------------------------
    # 1) The hook DLL is absent next to the launcher copy.
    $noHookDir = Join-Path $tempRoot 'nohook'
    New-Item -ItemType Directory -Path $noHookDir -Force | Out-Null
    Copy-Item -LiteralPath $launcherExe -Destination (Join-Path $noHookDir 'DeviceAffinityLauncher.exe') -Force
    Set-AppSetting -ExePath $probeNoHook -Value 'v=1;threads=3;'
    $r8Path = Join-Path $tempRoot 'nohook.txt'
    $code = Invoke-Exe -FilePath (Join-Path $noHookDir 'DeviceAffinityLauncher.exe') -Arguments @('--wait', '--quiet', $probeNoHook, '--out', $r8Path, '--threads', '2') -TimeoutMs 10000
    Assert-True ($code -ne 0) "Launcher returned an error without the hook DLL (code $code)"
    Assert-True (-not (Test-Path -LiteralPath $r8Path)) 'Target was not launched (report absent)'

    # 2) The hook DLL exists but cannot be loaded (corrupted file), so injection fails.
    $badHookDir = Join-Path $tempRoot 'badhook'
    New-Item -ItemType Directory -Path $badHookDir -Force | Out-Null
    Copy-Item -LiteralPath $launcherExe -Destination (Join-Path $badHookDir 'DeviceAffinityLauncher.exe') -Force
    Set-Content -LiteralPath (Join-Path $badHookDir 'DeviceAffinityHook64.dll') -Value 'this is not a valid DLL' -Encoding Ascii
    Set-AppSetting -ExePath $probeBadHook -Value 'v=1;threads=3;'
    $r9Path = Join-Path $tempRoot 'badhook.txt'
    $badLog = Join-Path $tempRoot 'badhook.log'
    $env:DEVICE_AFFINITY_LOG = $badLog
    $code = Invoke-Exe -FilePath (Join-Path $badHookDir 'DeviceAffinityLauncher.exe') -Arguments @('--wait', '--quiet', $probeBadHook, '--out', $r9Path, '--threads', '2') -TimeoutMs 15000
    $env:DEVICE_AFFINITY_LOG = $null
    Assert-True ($code -ne 0) "Launcher returned an error after failed injection (code $code)"
    Assert-True (-not (Test-Path -LiteralPath $r9Path)) 'The suspended process was terminated and not launched without the limit (report absent)'
    Start-Sleep -Milliseconds 300
    $leftover = @(Get-Process -Name 'BadHookProbe' -ErrorAction SilentlyContinue)
    Assert-Equal $leftover.Count 0 'No BadHookProbe processes remain'

    # -----------------------------------------------------------------------------------------
    Write-Step 'Checking for leftover entries'
    # -----------------------------------------------------------------------------------------
    foreach ($probe in @($probeAffinity, $probeThreads, $probeBoth, $probeLnk, $probe32, $probeNoHook, $probeBadHook)) {
        Remove-AppSetting -ExePath $probe
    }
    Assert-True ($null -eq (Read-AppSetting $probeAffinity)) 'Temporary registry values were removed'

    Write-Host ''
    Write-Host ("ALL CHECKS PASSED: {0} checks" -f $script:checks) -ForegroundColor Green
}
catch {
    Write-Host ''
    Write-Host ("TEST FAILED after {0} successful checks: {1}" -f $script:checks, $_.Exception.Message) -ForegroundColor Red
    $script:failed = $true
}
finally {
    if ($null -ne $script:probeProcess) {
        try {
            if (-not $script:probeProcess.HasExited) { $script:probeProcess.Kill() }
            $script:probeProcess.Dispose()
        } catch { }
    }
    Stop-Agent
    Restore-ThreadLimitOption
    foreach ($exePath in $script:TouchedSettings) {
        Remove-AppSetting -ExePath $exePath
    }
    $env:DEVICE_AFFINITY_LOG = $oldLog
    $env:DEVICE_AFFINITY_NO_UI = $oldNoUi
    if ($previousAgentPath -and (Test-Path -LiteralPath $previousAgentPath)) {
        Start-Process -FilePath $previousAgentPath -ErrorAction SilentlyContinue | Out-Null
    }
    if ($tempRoot -and (Test-Path -LiteralPath $tempRoot)) {
        if ($KeepTemp) {
            Write-Host "Temporary directory preserved: $tempRoot" -ForegroundColor DarkGray
        } else {
            for ($attempt = 0; $attempt -lt 5; ++$attempt) {
                try {
                    Remove-Item -LiteralPath $tempRoot -Recurse -Force -ErrorAction Stop
                    break
                } catch {
                    Start-Sleep -Milliseconds 300
                }
            }
        }
    }
}

if ($script:failed) {
    exit 1
}
exit 0
