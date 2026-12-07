$ErrorActionPreference = 'Continue'
# Probe only: does Windows accept a VPNGate relay's SSTP certificate when the
# connection is dialled by host name instead of by IP? The build's own probe
# already showed that by IP it is refused with CERT_E_CN_NO_MATCH.
$csv = (Invoke-WebRequest -UseBasicParsing 'https://www.vpngate.net/api/iphone/').Content
$rows = $csv -split "`r?`n" | Where-Object { $_ -and -not $_.StartsWith('#') -and -not $_.StartsWith('*') }
Write-Host "PROBE rows=$($rows.Count)"

$tried = 0
foreach ($row in $rows) {
  if ($tried -ge 2) { break }
  $t = $row.Split(',')
  $hostName = $t[0].Trim()
  $ip = $t[1].Trim()
  if (-not $ip -or -not $hostName) { continue }
  $tried++
  Write-Host "PROBE relay host=$hostName ip=$ip"
  foreach ($target in @($ip, $hostName)) {
    Remove-VpnConnection -Name 'SstpProbe' -Force -ErrorAction SilentlyContinue | Out-Null
    Add-VpnConnection -Name 'SstpProbe' -ServerAddress $target -TunnelType Sstp -AuthenticationMethod Pap -Force -ErrorAction SilentlyContinue | Out-Null
    $r = Start-Process -FilePath rasdial.exe -ArgumentList 'SstpProbe','vpn','vpn' -PassThru -Wait -NoNewWindow
    Write-Host "PROBE sstp target=$target exit=$($r.ExitCode)"
    if ($r.ExitCode -eq 0) {
      $pub = (Invoke-WebRequest -UseBasicParsing 'https://api.ipify.org').Content
      Write-Host "PROBE sstp connected target=$target public-ip=$pub"
      Start-Process rasdial.exe -ArgumentList 'SstpProbe','/disconnect' -Wait -NoNewWindow
    }
  }
  Remove-VpnConnection -Name 'SstpProbe' -Force -ErrorAction SilentlyContinue | Out-Null
}
Write-Host "PROBE done"
