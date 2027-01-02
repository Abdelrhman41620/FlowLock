# Proves the window stays up, not just that it opens.
#
# The app has already shipped twice tonight looking green while dying seconds
# after the window appeared. Opening is not the property that matters to the
# person using it: staying open is. So this starts the real app on the real
# page, watches it for ninety seconds, and fails the moment the process exits
# or the page's target disappears - with the app's own log dumped into the step
# output, because a dead window with no log is the thing that cost us the night.

$ErrorActionPreference = 'Stop'

# The runner has no Evergreen WebView2; the window builds on the Fixed Version
# runtime this build bundles, exactly as the click test does.
$wv = Get-ChildItem -Path 'dist/FlowLock/WebView2Runtime' -Recurse -Filter 'msedgewebview2.exe' -ErrorAction SilentlyContinue |
      Select-Object -First 1
if ($wv) {
  $env:WEBVIEW2_BROWSER_EXECUTABLE_FOLDER = $wv.Directory.FullName
  Write-Host "TEST soak runtime $($wv.Directory.FullName)"
} else {
  Write-Host "TEST soak no bundled runtime found under dist/FlowLock/WebView2Runtime"
}

$exe = Join-Path (Get-Location) 'build/FlowLock.exe'
if (-not (Test-Path $exe)) { throw "no build/FlowLock.exe to run" }

# A fresh window profile and a fresh log. The page keeps its own marker in the
# WebView2 profile and stops asking to start the engine once it has asked, so a
# profile left behind by an earlier test would let this one pass without ever
# exercising the start at all - a green run that proves nothing. The log is
# emptied for the same reason: the assertion below has to be about this launch.
Get-Process msedgewebview2 -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500
foreach ($p in @(
    (Join-Path (Get-Location) 'build/webui.log'),
    (Join-Path $env:LOCALAPPDATA 'FlowLock/WebView2'))) {
  if (Test-Path $p) { Remove-Item -Recurse -Force $p -ErrorAction SilentlyContinue }
}

$seconds = 90
$fail = $false
$proc = Start-Process -FilePath $exe -PassThru
try {
  $page = $null
  for ($i = 0; $i -lt 60 -and -not $page; $i++) {
    try { $targets = Invoke-RestMethod -Uri 'http://127.0.0.1:9222/json' -TimeoutSec 2 } catch { $targets = $null }
    if ($targets) {
      $page = $targets | Where-Object { $_.type -eq 'page' -and $_.url -like '*flowlock.local*' } | Select-Object -First 1
    }
    if (-not $page) { Start-Sleep -Milliseconds 500 }
  }
  if (-not $page) {
    Write-Host "TEST soak FAIL the window never reached its page"
    $fail = $true
  } else {
    Write-Host "TEST soak page $($page.url)"
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($sw.Elapsed.TotalSeconds -lt $seconds) {
      Start-Sleep -Seconds 5
      $t = [int]$sw.Elapsed.TotalSeconds
      $alive = -not $proc.HasExited
      $still = $null
      try {
        $now = Invoke-RestMethod -Uri 'http://127.0.0.1:9222/json' -TimeoutSec 2
        $still = $now | Where-Object { $_.type -eq 'page' -and $_.url -like '*flowlock.local*' } | Select-Object -First 1
      } catch { }
      Write-Host "TEST soak t=${t}s alive=$alive page=$([bool]$still)"
      if (-not $alive) {
        Write-Host "TEST soak FAIL the app exited after ${t}s, exit code $($proc.ExitCode)"
        $fail = $true
        break
      }
      if (-not $still) {
        Write-Host "TEST soak FAIL the page's target was gone after ${t}s while the process was still up"
        $fail = $true
        break
      }
    }
    if (-not $fail) {
      # A window that stays up with nothing in it is not the property either: the
      # page has to have drawn, and the engine this launch starts has to have
      # come up. Both are read from the app's own log, not from the fact that a
      # process exists.
      $logPath = Join-Path (Get-Location) 'build/webui.log'
      $log = if (Test-Path $logPath) { Get-Content $logPath -Raw } else { '' }
      if ($log -match 'page drew its first screen') {
        Write-Host "TEST soak the page drew its first screen and the app stayed up"
      } else {
        Write-Host "TEST soak FAIL the process stayed up but the page never drew"
        $fail = $true
      }
      if ($log -match 'engine thread:|engine start:') {
        Write-Host "TEST soak the engine started in this launch"
      } else {
        Write-Host "TEST soak FAIL the engine never started in this launch"
        $fail = $true
      }
    }
    if (-not $fail) { Write-Host "TEST soak PASS the window and its page stayed up for $seconds seconds" }
  }
} finally {
  foreach ($p in @(
      (Join-Path (Get-Location) 'dist\FlowLock\webui.log'),
      (Join-Path (Get-Location) 'build\webui.log'),
      (Join-Path $env:LOCALAPPDATA 'FlowLock\webui.log'),
      (Join-Path $env:APPDATA 'FlowLock\webui-fallback.txt'))) {
    if (Test-Path $p) {
      Write-Host "TEST soak applog --- $p"
      Get-Content $p -Tail 40 | ForEach-Object { Write-Host "TEST soak applog $_" }
    }
  }
  if ($proc -and -not $proc.HasExited) { Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue }
}
if ($fail) { throw "the window did not stay up" }
