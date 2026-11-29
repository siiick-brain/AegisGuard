param([string]$Path = (Join-Path $PSScriptRoot '../docs/expected-results.md'))

$ErrorActionPreference = 'Stop'
$rows = @(Get-Content -LiteralPath $Path -Encoding UTF8 | Where-Object { $_ -match '^\|\s*T\d+\s*\|' })
$thresholds = @()
foreach ($row in $rows) {
    $columns = ($row.Trim().Trim('|') -split '\|').Trim()
    if ($columns.Count -ne 3 -or -not $columns[1] -or
        $columns[2] -notmatch '\b(at least|at most|equals|below|above)\s+(?:\d|Met\b|Missed\b|Partial\b|Reported\b)') {
        throw "Prediction lacks a measurable comparison: $row"
    }
    $thresholds += $columns[0]
}
foreach ($threshold in 1..7) {
    if ("T$threshold" -notin $thresholds) { throw "Missing T$threshold prediction" }
}
Write-Output "PASS: $($rows.Count) predictions."
