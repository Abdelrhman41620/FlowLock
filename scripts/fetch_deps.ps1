# Downloads WinDivert, Dear ImGui and nlohmann/json into third_party/
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$tp = Join-Path $root "third_party"
New-Item -ItemType Directory -Force $tp | Out-Null
$tmp = Join-Path $env:TEMP "flowlock_deps"
New-Item -ItemType Directory -Force $tmp | Out-Null
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

# WinDivert 2.2.2
$wdZip = Join-Path $tmp "windivert.zip"
Invoke-WebRequest "https://github.com/basil00/WinDivert/releases/download/v2.2.2/WinDivert-2.2.2-A.zip" -OutFile $wdZip
Expand-Archive $wdZip -DestinationPath $tmp -Force
$wd = Join-Path $tp "WinDivert"
if (Test-Path $wd) { Remove-Item $wd -Recurse -Force }
Move-Item (Join-Path $tmp "WinDivert-2.2.2-A") $wd

# Dear ImGui 1.91.9
$imZip = Join-Path $tmp "imgui.zip"
Invoke-WebRequest "https://github.com/ocornut/imgui/archive/refs/tags/v1.91.9.zip" -OutFile $imZip
Expand-Archive $imZip -DestinationPath $tmp -Force
$im = Join-Path $tp "imgui"
if (Test-Path $im) { Remove-Item $im -Recurse -Force }
Move-Item (Join-Path $tmp "imgui-1.91.9") $im

# nlohmann/json 3.11.3
$nl = Join-Path $tp "nlohmann"
New-Item -ItemType Directory -Force $nl | Out-Null
Invoke-WebRequest "https://raw.githubusercontent.com/nlohmann/json/v3.11.3/single_include/nlohmann/json.hpp" -OutFile (Join-Path $nl "json.hpp")
Write-Host "Dependencies ready in $tp"
