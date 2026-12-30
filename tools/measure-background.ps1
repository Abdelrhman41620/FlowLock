# Measures what FlowLock costs while it is visible and while it is in the
# background, per process and for the whole tree, and writes one JSON report.
#
# Nothing here is estimated: every figure is read from the running process. The
# window is minimised with the same call Windows makes when a person minimises
# it, so the host sees the same message it sees in real use.
param(
  [Parameter(Mandatory = $true)][string]$Exe,
  [int]$VisibleSeconds = 60,
  [int]$BackgroundSeconds = 60,
  [string]$Out = "measure.json"
)

$ErrorActionPreference = "Stop"

Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class W {
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int nCmdShow);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
}
"@

function Get-Tree([int]$rootPid) {
  $all = Get-CimInstance Win32_Process | Select-Object ProcessId, ParentProcessId
  $set = New-Object System.Collections.Generic.HashSet[int]
  [void]$set.Add($rootPid)
  $added = $true
  while ($added) {
    $added = $false
    foreach ($p in $all) {
      if ($set.Contains([int]$p.ParentProcessId) -and -not $set.Contains([int]$p.ProcessId)) {
        [void]$set.Add([int]$p.ProcessId); $added = $true
      }
    }
  }
  return $set
}

function Sample([int]$rootPid, [int]$seconds) {
  $first = @{}
  foreach ($procId in (Get-Tree $rootPid)) {
    $p = Get-Process -Id $procId -ErrorAction SilentlyContinue
    if ($p) { $first[$procId] = @{ cpu = $p.TotalProcessorTime.TotalSeconds; read = $null; write = $null } }
  }
  Start-Sleep -Seconds $seconds
  $rows = @()
  $names = @{}
  foreach ($procId in (Get-Tree $rootPid)) {
    $p = Get-Process -Id $procId -ErrorAction SilentlyContinue
    if (-not $p) { continue }
    $io = $null
    try { $io = (Get-CimInstance Win32_Process -Filter "ProcessId=$procId").ReadTransferCount } catch {}
    $cpuNow = $p.TotalProcessorTime.TotalSeconds
    $cpu0 = if ($first.ContainsKey($procId)) { $first[$procId].cpu } else { $cpuNow }
    $rows += [pscustomobject]@{
      pid      = $procId
      name     = $p.ProcessName
      wsMB     = [math]::Round($p.WorkingSet64 / 1MB, 1)
      privateMB= [math]::Round($p.PrivateMemorySize64 / 1MB, 1)
      cpuPct   = [math]::Round((($cpuNow - $cpu0) / $seconds) * 100 / [Environment]::ProcessorCount, 2)
    }
  }
  return $rows
}

$proc = Start-Process -FilePath $Exe -PassThru
$deadline = (Get-Date).AddSeconds(25)
while ((Get-Date) -lt $deadline) {
  $proc.Refresh()
  if ($proc.MainWindowHandle -ne [IntPtr]::Zero) { break }
  Start-Sleep -Milliseconds 500
}
$hwnd = $proc.MainWindowHandle
if ($hwnd -eq [IntPtr]::Zero) {
  "No window appeared within 25s - the app did not reach its UI, so there is nothing to measure." | Write-Output
  try { $proc.Kill() } catch {}
  exit 2
}
Start-Sleep -Seconds 6   # let the page settle before the visible sample

$visible = Sample $proc.Id $VisibleSeconds
[void][W]::ShowWindow($hwnd, 6)   # SW_MINIMIZE, the same call the title bar makes
Start-Sleep -Seconds 8           # teardown happens on the message
$background = Sample $proc.Id $BackgroundSeconds

# GPU: the counters are per engine instance named pid_<n>_...
$gpu = @()
try {
  $c = (Get-Counter '\GPU Engine(*)\Utilization Percentage' -ErrorAction Stop).CounterSamples
  $gpu = $c | Where-Object { $_.CookedValue -gt 0 } | ForEach-Object {
    [pscustomobject]@{ instance = $_.InstanceName; pct = [math]::Round($_.CookedValue, 2) }
  }
} catch { $gpu = @([pscustomobject]@{ instance = "unavailable"; pct = -1 }) }

$report = [pscustomobject]@{
  exe         = $Exe
  windowed    = [pscustomobject]@{
    processes = $visible
    totalWSMB = [math]::Round(($visible | Measure-Object wsMB -Sum).Sum, 1)
    totalCpuPct = [math]::Round(($visible | Measure-Object cpuPct -Sum).Sum, 2)
    browserProcesses = ($visible | Where-Object { $_.name -like "msedgewebview2*" }).Count
  }
  background  = [pscustomobject]@{
    processes = $background
    totalWSMB = [math]::Round(($background | Measure-Object wsMB -Sum).Sum, 1)
    totalCpuPct = [math]::Round(($background | Measure-Object cpuPct -Sum).Sum, 2)
    browserProcesses = ($background | Where-Object { $_.name -like "msedgewebview2*" }).Count
  }
  gpuTop      = $gpu | Select-Object -First 8
  sampledAt   = (Get-Date).ToString("o")
}
$report | ConvertTo-Json -Depth 6 | Tee-Object -FilePath $Out
try { $proc.Kill() } catch {}
