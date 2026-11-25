param([string]$Path = (Join-Path $PSScriptRoot '../docs/evaluation-seeds.md'))

$ErrorActionPreference = 'Stop'
$lines = Get-Content -LiteralPath $Path -Encoding UTF8
$groups = @{}
foreach ($line in $lines) {
    if ($line -notmatch '^\|\s*(Calibration|Evaluation)\s*\|\s*((?:\d+\s*,\s*)*\d+)\s*\|$') {
        continue
    }
    $group = $Matches[1]
    if ($groups.ContainsKey($group)) { throw "Duplicate seed group: $group" }
    $groups[$group] = @($Matches[2] -split ',' | ForEach-Object { [uint32]$_.Trim() })
}
if ($groups.Count -ne 2) { throw 'Both seed groups are required' }
$seen = [System.Collections.Generic.HashSet[uint32]]::new()
foreach ($seed in $groups.Calibration + $groups.Evaluation) {
    if (-not $seen.Add($seed)) { throw "Duplicate seed: $seed" }
}
Write-Output "PASS: $($groups.Calibration.Count) calibration seeds and $($groups.Evaluation.Count) evaluation seeds."
