# Wording guard. FlowLock must never claim to be safe with anti-cheat, never
# claim to remove packet loss, and never claim to be code-signed. This runs in CI
# so a phrase cannot slip into the interface, the README or the docs unnoticed.
$ErrorActionPreference = "Stop"

$banned = @(
  @{ name = "vanguard-compatible"; pattern = 'vanguard[- ]compatib' },
  @{ name = "vanguard-safe";      pattern = 'vanguard[- ]safe' },
  @{ name = "anti-cheat-safe";    pattern = 'anti-?cheat[- ]safe' },
  @{ name = "ban-safe";           pattern = 'ban[- ]safe' },
  @{ name = "undetected";         pattern = 'undetect' },
  @{ name = "bypass";             pattern = 'bypass(es)? (the )?(anti-?cheat|vanguard|eac|battleye)' },
  @{ name = "very-safe";          pattern = '(very|completely|totally|100%) safe' },
  @{ name = "removes-loss";       pattern = '(removes|fixes|eliminates) (all )?(packet )?loss' },
  @{ name = "guarantee";          pattern = '(?<!not )(?<!no )guarantee' },
  @{ name = "signed-exe";         pattern = '(our|the flowlock) (exe|build|installer) is (code-)?signed' }
  @{ name = "touches-nothing";    pattern = '(does not|doesn.t|never) (touch|change|modify) (the )?(registry|your (machine|pc|system)|other programs)' }
)

$files = @()
$files += Get-ChildItem -Path src -Recurse -Include *.cpp, *.h -File
$files += Get-ChildItem -Path docs -Recurse -Include *.md -File
$files += Get-Item README.md
$files += Get-Item installer/FlowLock.iss
# The site is shipped copy too: a claim the app cannot back does the same damage
# there as in the window, and it was the site that carried the untrue one.
$files += Get-ChildItem -Path site -Recurse -Include *.html -File

$hits = 0
foreach ($f in $files) {
  $text = (Get-Content $f.FullName -Raw)
  if (-not $text) { continue }
  $lower = $text.ToLower()
  foreach ($b in $banned) {
    if ([regex]::IsMatch($lower, $b.pattern)) {
      Write-Host "CLAIM FAIL $($f.FullName) matches $($b.name)"
      $hits++
    }
  }
}
Write-Host "TEST claims scanned=$($files.Count) banned-hits=$hits"
if ($hits -gt 0) { exit 1 }
Write-Host "TEST claims RESULT PASS"
