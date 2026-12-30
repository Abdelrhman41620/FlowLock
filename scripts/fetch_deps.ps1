# Downloads WinDivert, Dear ImGui and nlohmann/json into third_party/
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$tp = Join-Path $root "third_party"
New-Item -ItemType Directory -Force $tp | Out-Null
$tmp = Join-Path $env:TEMP "flowlock_deps"
New-Item -ItemType Directory -Force $tmp | Out-Null
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
function Get-File($url, $out) {
  for ($i = 1; $i -le 5; $i++) {
    try { Invoke-WebRequest $url -OutFile $out -TimeoutSec 120; return } catch { Write-Host "retry $i for $url : $_"; Start-Sleep -Seconds (3 * $i) }
  }
  throw "download failed: $url"
}

# WinDivert 2.2.2
$wdZip = Join-Path $tmp "windivert.zip"
Get-File "https://github.com/basil00/WinDivert/releases/download/v2.2.2/WinDivert-2.2.2-A.zip" $wdZip
Expand-Archive $wdZip -DestinationPath $tmp -Force
$wd = Join-Path $tp "WinDivert"
if (Test-Path $wd) { Remove-Item $wd -Recurse -Force }
Move-Item (Join-Path $tmp "WinDivert-2.2.2-A") $wd

# Dear ImGui 1.91.9
$imZip = Join-Path $tmp "imgui.zip"
Get-File "https://github.com/ocornut/imgui/archive/refs/tags/v1.91.9.zip" $imZip
Expand-Archive $imZip -DestinationPath $tmp -Force
$im = Join-Path $tp "imgui"
if (Test-Path $im) { Remove-Item $im -Recurse -Force }
Move-Item (Join-Path $tmp "imgui-1.91.9") $im

# nlohmann/json 3.11.3
$nl = Join-Path $tp "nlohmann"
New-Item -ItemType Directory -Force $nl | Out-Null
Get-File "https://raw.githubusercontent.com/nlohmann/json/v3.11.3/single_include/nlohmann/json.hpp" (Join-Path $nl "json.hpp")
Write-Host "Dependencies ready in $tp"

# WebView2 SDK (only needed by a build with -DFLOWLOCK_WEB_UI=ON)
$wv2Zip = Join-Path $tmp "webview2.zip"
Get-File "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.2903.40" $wv2Zip
$wv2 = Join-Path $tp "WebView2"
if (Test-Path $wv2) { Remove-Item $wv2 -Recurse -Force }
Expand-Archive $wv2Zip -DestinationPath $wv2 -Force
Write-Host "WebView2 SDK ready in $wv2"
