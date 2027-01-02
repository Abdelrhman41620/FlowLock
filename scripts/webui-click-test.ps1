# Drives the real page and checks the engine took it.
#
# The web window is a WebView2 control, so the page can be driven the way a
# person drives it: open the app with a debugging port, click a control in the
# page, then read the value back out of the page - which is drawn from the
# engine's frame, not from what the page asked for. A control that changes the
# page and not the engine fails here.
#
# The check is a quota, because it is a value and not a flag: add one for a
# program with a size, read the size back out of the row the page drew, then
# remove it and prove the row is gone.

$ErrorActionPreference = 'Stop'

# --remote-allow-origins is what lets a plain WebSocket client talk to the
# debugger; without it Chromium refuses the connection and the test would wait
# on a socket that is never going to open.
# No environment variable turns the port on: this job builds the app with
# -DFLOWLOCK_WEBUI_DEBUGGER=ON, and a build without it has no code that could
# open a port. The test only has to know where to look.

# The runner has no Evergreen WebView2, which is why the window never opened on
# the first attempt: the app needs a runtime to build its window on, and the
# only one here is the Fixed Version this build bundles. Point the app at it.
$wv = Get-ChildItem -Path 'dist/FlowLock/WebView2Runtime' -Recurse -Filter 'msedgewebview2.exe' -ErrorAction SilentlyContinue |
      Select-Object -First 1
if ($wv) {
  $env:WEBVIEW2_BROWSER_EXECUTABLE_FOLDER = $wv.Directory.FullName
  Write-Host "TEST click runtime $($wv.Directory.FullName)"
} else {
  Write-Host "TEST click no bundled runtime found under dist/FlowLock/WebView2Runtime"
}

# Nothing in here may hang: a stuck step holds the runner and tells nobody why.
# The scripts this drives are the page's own: one of them waits for the rail
# and another for a quota row to appear, each with its own bounded loop. The
# harness has to outlive them, or it reports a timeout for work that was
# still running.
$script:Deadline = [DateTime]::UtcNow.AddSeconds(360)
function Await($task, [int]$ms, [string]$what) {
  $left = [int][Math]::Max(1, ($script:Deadline - [DateTime]::UtcNow).TotalMilliseconds)
  $use = [Math]::Min($ms, $left)
  if (-not $task.Wait($use)) { throw "timed out waiting for $what" }
  return $task.Result
}
$exe = Join-Path (Get-Location) 'build/FlowLock.exe'
if (-not (Test-Path $exe)) { throw "no build/FlowLock.exe to drive" }

$proc = Start-Process -FilePath $exe -PassThru
try {
  # The page has to be up before anything can be clicked. WebView2's own
  # processes start the endpoint, so this waits for it rather than for the app.
  $targets = $null
  for ($i = 0; $i -lt 60; $i++) {
    try {
      $targets = Invoke-RestMethod -Uri 'http://127.0.0.1:9222/json' -TimeoutSec 1
      if ($targets) { break }
    } catch { }
    if ($i % 10 -eq 0) {
      Write-Host "TEST click waiting for the debugger, attempt $i, app running=$(-not $proc.HasExited)"
    }
    Start-Sleep -Milliseconds 800
  }
  if (-not $targets) {
    # The app keeps its own account of the window in webui.log. On a failure
    # this is the difference between guessing and reading: it says whether the
    # runtime was found, whether the data folder was made, and why the browser
    # stopped if it did.
    # The log falls back to %LOCALAPPDATA% when the exe folder is not writable,
    # and a window that could not open leaves its reason in webui-fallback.txt.
    foreach ($p in @(
        (Join-Path $env:APPDATA 'FlowLock\webui-fallback.txt'),
        (Join-Path $env:APPDATA 'FlowLock\webui.log'),
        (Join-Path $env:LOCALAPPDATA 'FlowLock\webui.log'),
        (Join-Path (Get-Location) 'build\webui.log'),
        (Join-Path (Get-Location) 'dist\FlowLock\webui.log'))) {
      if (Test-Path $p) {
        Write-Host "TEST click applog --- $p"
        Get-Content $p -Tail 40 | ForEach-Object { Write-Host "TEST click applog $_" }
      } else {
        Write-Host "TEST click applog (missing $p)"
      }
    }
    Write-Host "TEST click applog window title: '$($proc.MainWindowTitle)'"
    $cfg = Join-Path $env:APPDATA 'FlowLock\config.json'
    if (Test-Path $cfg) {
      $webUi = (Get-Content $cfg -Raw | ConvertFrom-Json).webUi
      Write-Host "TEST click applog webUi in config: $webUi"
    }
    throw "the page's debugging endpoint never answered; the window may not have opened"
  }

  # WebView2 answers with an about:blank target before the app's own page is
  # there, so the target is chosen by the address the app navigates to and not
  # by being the first page in the list.
  $page = $null
  for ($i = 0; $i -lt 40 -and -not $page; $i++) {
    $page = $targets | Where-Object { $_.type -eq 'page' -and $_.url -like '*flowlock.local*' } | Select-Object -First 1
    if (-not $page) {
      Start-Sleep -Milliseconds 500
      try { $targets = Invoke-RestMethod -Uri 'http://127.0.0.1:9222/json' -TimeoutSec 2 } catch { }
    }
  }
  if (-not $page) {
    $targets | ForEach-Object { Write-Host "TEST click target $($_.type) $($_.url)" }
    throw "the window never navigated to its own page; the targets above are everything it offered"
  }
  Write-Host "TEST click page $($page.url)"

  # The debugger socket is re-made whenever it dies. The page replaces its own
  # document while it boots, and a target that is replaced takes its socket with
  # it: that is a fact about a window that is still starting, not a failure of
  # the thing being tested.
  $script:Ws = $null
  $script:CdpId = 0

  function Send-Cdp([string]$method, [string]$params) {
    if (-not $script:Ws -or $script:Ws.State -ne [Net.WebSockets.WebSocketState]::Open) {
      throw "the debugger socket is closed"
    }
    $script:CdpId++
    $id = $script:CdpId
    $json = "{`"id`":$id,`"method`":`"$method`",`"params`":$params}"
    $bytes = [Text.Encoding]::UTF8.GetBytes($json)
    [void](Await $script:Ws.SendAsync([ArraySegment[byte]]::new($bytes), [Net.WebSockets.WebSocketMessageType]::Text, $true,
                  [Threading.CancellationToken]::None) 15000 'sending a command to the page')
    $buf = New-Object byte[] 65536
    # The debugger also pushes events (Runtime.enable is all events), so the
    # answer to this call is the message carrying this id, not the next one.
    for ($m = 0; $m -lt 200; $m++) {
      $sb = New-Object Text.StringBuilder
      for ($k = 0; $k -lt 200; $k++) {
        # Long enough for the page's own bounded loops to finish. Fifteen seconds
        # was shorter than the wait-for-the-rail script and turned a page that was
        # still working into "the page never answered".
        $res = Await $script:Ws.ReceiveAsync([ArraySegment[byte]]::new($buf), [Threading.CancellationToken]::None) 120000 'the page to answer'
        [void]$sb.Append([Text.Encoding]::UTF8.GetString($buf, 0, $res.Count))
        if ($res.EndOfMessage) { break }
      }
      $text = $sb.ToString()
      $obj = $null
      try { $obj = $text | ConvertFrom-Json } catch { }
      if ($obj -and ($obj.PSObject.Properties.Name -contains 'id') -and ($obj.id -eq $id)) { return $text }
    }
    throw "the page never answered $method"
  }

  function Connect-Debugger() {
    for ($i = 0; $i -lt 25; $i++) {
      try {
        $t = Invoke-RestMethod -Uri 'http://127.0.0.1:9222/json' -TimeoutSec 2
        $pg = $t | Where-Object { $_.type -eq 'page' -and $_.url -like '*flowlock.local*' } | Select-Object -First 1
        if ($pg) {
          $w = [System.Net.WebSockets.ClientWebSocket]::new()
          [void](Await $w.ConnectAsync([Uri]$pg.webSocketDebuggerUrl, [Threading.CancellationToken]::None) 10000 'the debugger socket')
          $script:Ws = $w
          Write-Host "TEST click attached to $($pg.url) target=$($pg.id) ws=$($pg.webSocketDebuggerUrl)"
          # A trivial round trip before anything that matters: if the page cannot
          # answer 1+1, the problem is the debugger link, not the page's own code,
          # and the log should say which.
          $probe = $null
          try { $probe = Send-Cdp 'Runtime.evaluate' '{"expression":"1+1","returnByValue":true}' } catch { $probe = "probe failed: $($_.Exception.Message)" }
          Write-Host "TEST click probe $probe"
          try { [void](Send-Cdp 'Runtime.enable' '{}') } catch { }
          return $true
        }
      } catch { }
      Start-Sleep -Milliseconds 800
    }
    return $false
  }

  function Eval([string]$js) {
    for ($try = 0; $try -lt 10; $try++) {
      # A process that is already gone cannot answer, and retrying against it
      # costs minutes and tells nobody anything: the crash that ends the app also
      # closes the debugger socket, so every retry looks like "the page is still
      # starting". Say it once, then go straight to the log.
      if ($proc.HasExited) {
        Write-Host "TEST click the app exited before this call could run: code $($proc.ExitCode)"
        break
      }
      if (-not $script:Ws -or $script:Ws.State -ne [Net.WebSockets.WebSocketState]::Open) {
        if (-not (Connect-Debugger)) { Start-Sleep -Milliseconds 700; continue }
      }
      $payload = @{ expression = $js; awaitPromise = $true; returnByValue = $true } | ConvertTo-Json -Compress -Depth 5
      try {
        $reply = Send-Cdp 'Runtime.evaluate' $payload
      } catch {
        # A closed socket or a destroyed context: the page is still starting.
        Write-Host "TEST click retry after: $($_.Exception.Message)"
        $script:Ws = $null
        Start-Sleep -Milliseconds 900
        continue
      }
      $obj = $reply | ConvertFrom-Json
      if ($obj.error) {
        if ($obj.error.code -eq -32000) { $script:Ws = $null; Start-Sleep -Milliseconds 900; continue }
        throw "the page refused the call: $($obj.error.message)"
      }
      if ($obj.result.exceptionDetails) {
        throw "the page threw: $($obj.result.exceptionDetails.exception.description)"
      }
      if ($obj.result.result.PSObject.Properties.Name -contains 'value') {
        return $obj.result.result.value
      }
      Write-Host "TEST click raw reply $reply"
      return $null
    }
    # The app keeps its own account of the window, and by now it is the only
    # thing that can say whether the process is still alive or ended without a
    # word. Dumped here, in the step log, so the next run is read rather than
    # guessed at.
    Write-Host "TEST click applog: the page kept being replaced; the app's own log follows"
    foreach ($p in @(
        (Join-Path (Get-Location) 'dist\FlowLock\webui.log'),
        (Join-Path (Get-Location) 'build\webui.log'),
        (Join-Path $env:LOCALAPPDATA 'FlowLock\webui.log'),
        (Join-Path $env:APPDATA 'FlowLock\webui-fallback.txt'))) {
      if (Test-Path $p) {
        Write-Host "TEST click applog --- $p"
        Get-Content $p -Tail 60 | ForEach-Object { Write-Host "TEST click applog $_" }
      } else {
        Write-Host "TEST click applog (missing $p)"
      }
    }
    Write-Host "TEST click applog app exited: $($proc.HasExited) code: $(if ($proc.HasExited) { $proc.ExitCode } else { 'still running' })"
    throw "the page kept replacing itself before the call could run"
  }

  if (-not (Connect-Debugger)) { throw "the debugger never accepted a connection" }

  # Wait for the app's own frame: the page says "waiting" until one arrives, and
  # a click before that lands on a control that is not there yet.
  $ready = Eval @'
(async () => {
  const sleep = (ms) => new Promise(r => setTimeout(r, ms));
  for (let i = 0; i < 60; i++) {
    const els = [...document.querySelectorAll('button,a,[role="button"]')];
    if (els.some(e => (e.textContent || '').trim() === 'Limits')) return 'ok';
    // The welcome card is the first screen on a fresh profile: it is a page, not
    // a failure, and the next step presses its start button.
    if (document.querySelector('[data-testid="engine-start"]')) return 'ok';
    await sleep(500);
  }
  return 'no rail and no start button; text: ' + (document.body.innerText || '').slice(0, 200);
})()
'@
  if ($ready -ne 'ok') { throw "the page never drew its rail ($ready)" }

  $added = Eval @'
(async () => {
  const sleep = (ms) => new Promise(r => setTimeout(r, ms));
  const clickText = (txt) => {
    const el = [...document.querySelectorAll('button,a,[role="button"]')]
      .find(e => (e.textContent || '').trim() === txt);
    if (!el) return false;
    el.click();
    return true;
  };
  // What the page was handed when it loaded, and whether the feed it is meant to
  // read answers. Without this, "the form is disabled" says nothing about why.
  const boot = window.__FLOWLOCK_BOOT__ || null;
  let feed = 'no boot object';
  if (boot) {
    feed = await new Promise((res) => {
      try {
        const s = new WebSocket('ws://127.0.0.1:' + boot.port + '/?token=' + boot.token);
        const done = (v) => { try { s.close(); } catch (e) {} res(v); };
        s.onopen = () => done('open');
        s.onerror = () => done('error');
        setTimeout(() => done('timeout'), 4000);
      } catch (e) { res('threw ' + e.message); }
    });
  }
  const diag = (extra) => Object.assign({
    startFound: !!document.querySelector('[data-testid="engine-start"]'),
    boot: boot ? { port: boot.port, tokenLen: (boot.token || '').length } : null,
    feed,
    body: (document.body.innerText || '').slice(0, 400),
  }, extra || {});

  // A fresh profile opens on the welcome card with the engine not started, and
  // the quota form is disabled until the engine is there. That button is the
  // app's own way to start it, so the test presses it rather than reaching
  // around the page.
  const startBtn = document.querySelector('[data-testid="engine-start"]');
  if (startBtn) {
    startBtn.click();
    await sleep(3000);
  }
  for (let i = 0; i < 45; i++) {
    const form = document.querySelector('[data-testid="quota-add"]');
    if (form && !form.disabled) break;
    if (!form) {
      const rail = [...document.querySelectorAll('button,a,[role="button"]')]
        .find(e => (e.textContent || '').trim() === 'Limits');
      if (rail) rail.click();
    }
    await sleep(1000);
  }

  const app = document.querySelector('[data-testid="quota-app"]');
  const mb = document.querySelector('[data-testid="quota-mb"]');
  const add = document.querySelector('[data-testid="quota-add"]');
  if (!app || !mb || !add) return diag({ ok: false, why: 'the quota form is not on the page' });
  if (add.disabled) return diag({ ok: false, why: 'the form is disabled, so the engine is not connected' });

  const setValue = (el, v) => {
    const setter = Object.getOwnPropertyDescriptor(window.HTMLInputElement.prototype, 'value').set;
    setter.call(el, v);
    el.dispatchEvent(new Event('input', { bubbles: true }));
  };

  setValue(app, 'flowlock-click.exe');
  setValue(mb, '100');
  await sleep(300);
  add.click();
  await sleep(3000);

  const rows = [...document.querySelectorAll('[data-testid="quota-row"]')];
  const mine = rows.find(r => r.getAttribute('data-quota-app') === 'flowlock-click.exe');
  if (!mine) return diag({ ok: false, why: 'the quota never appeared in the list', rows: rows.length });
  return {
    ok: mine.getAttribute('data-quota-limit') === '104857600',
    limit: mine.getAttribute('data-quota-limit'),
    id: mine.getAttribute('data-quota-id'),
    rows: rows.length,
  };
})()
'@

  $limit = $added.limit
  $qid = $added.id
  Write-Host "TEST click added id=$qid limit=$limit ok=$($added.ok)"
  if (-not $added.ok) { throw "a click on Add did not put a 100 MB quota in front of the engine ($($added | ConvertTo-Json -Compress))" }

  $removed = Eval @'
(async () => {
  const sleep = (ms) => new Promise(r => setTimeout(r, ms));
  const id = '__QID__';
  const row = document.querySelector('[data-testid="quota-row"][data-quota-id="' + id + '"]');
  if (!row) return { ok: false, why: 'the row is gone before it could be removed' };
  const btn = row.querySelector('[data-testid="quota-remove"]');
  if (!btn) return { ok: false, why: 'the row has no Remove' };
  btn.click();
  await sleep(2500);
  const still = document.querySelector('[data-testid="quota-row"][data-quota-id="' + id + '"]');
  return { ok: !still, gone: !still };
})()
'@.Replace('__QID__', $qid)

  Write-Host "TEST click removed id=$qid ok=$($removed.ok)"
  if (-not $removed.ok) { throw "a click on Remove did not take the quota off the engine ($($removed | ConvertTo-Json -Compress))" }

  try { [void](Await $ws.CloseAsync([Net.WebSockets.WebSocketCloseStatus]::NormalClosure, 'done',
                 [Threading.CancellationToken]::None) 5000 'closing the socket') } catch { }
  Write-Host "TEST click the page drove the engine: a quota added by a click read back 104857600 bytes, and removed by a click is gone"
}
finally {
  # Every failure carries the app's own account of the window with it. A test
  # that fails with only its own opinion cannot be diagnosed from the log, and
  # that is exactly what happened tonight.
  foreach ($p in @(
      (Join-Path (Get-Location) 'build\webui.log'),
      (Join-Path (Get-Location) 'dist\FlowLock\webui.log'),
      (Join-Path $env:LOCALAPPDATA 'FlowLock\webui.log'))) {
    if (Test-Path $p) {
      Write-Host "TEST click applog --- $p"
      Get-Content $p -Tail 40 | ForEach-Object { Write-Host "TEST click applog $_" }
    }
  }
  Write-Host "TEST click applog app exited: $($proc.HasExited) code: $(if ($proc.HasExited) { $proc.ExitCode } else { 'still running' })"
  if ($proc -and -not $proc.HasExited) { Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue }
  Remove-Item Env:\WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS -ErrorAction SilentlyContinue
}
