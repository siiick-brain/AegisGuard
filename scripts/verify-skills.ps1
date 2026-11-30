param(
    [switch]$Strict,
    [string]$Evidence = (Join-Path $PSScriptRoot '..\docs\skills-evidence.md'),
    [string]$Report = (Join-Path $PSScriptRoot '..\artifacts\skills-report.md')
)

$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
$allowed = @('Verified', 'Not verified', 'Planned', 'Not deployed')
$rows = @(Get-Content -LiteralPath $Evidence -Encoding UTF8 | Where-Object { $_ -match '^\|\s*\d+\s*\|' })
$results = foreach ($line in $rows) {
    $cells = @($line.Trim('|').Split('|') | ForEach-Object { $_.Trim() })
    $number, $item, $status, $proof = $cells[0], $cells[1], $cells[2], $cells[3]
    $outcome = $status
    $why = $proof
    if ($status -notin $allowed) {
        $outcome = 'Fail'
        $why = "unknown status '$status'"
    } elseif ($status -eq 'Verified') {
        # A Verified row must point at a file that exists and is not empty.
        $path = Join-Path $root $proof
        if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or (Get-Item -LiteralPath $path).Length -eq 0) {
            $outcome = 'Fail'
            $why = "missing or empty proof $proof"
        }
    } elseif ([string]::IsNullOrWhiteSpace($proof)) {
        $outcome = 'Fail'
        $why = 'no recorded cause'
    }
    [pscustomobject]@{ Number = [int]$number; Item = $item; Outcome = $outcome; Detail = $why }
}

$failures = @($results | Where-Object Outcome -eq 'Fail')
$lines = @('# Skills report', '', "Rows: $($results.Count). Fail: $($failures.Count).", '',
    '| # | Item | Outcome | Proof or cause |', '|---:|---|---|---|')
$lines += $results | ForEach-Object { "| $($_.Number) | $($_.Item) | $($_.Outcome) | $($_.Detail) |" }
New-Item -ItemType Directory -Force -Path (Split-Path $Report) | Out-Null
Set-Content -LiteralPath $Report -Value $lines -Encoding UTF8

foreach ($row in $results) { Write-Output ('{0,2} {1,-13} {2}' -f $row.Number, $row.Outcome, $row.Item) }
Write-Output "Rows: $($results.Count). Fail: $($failures.Count)."
if ($Strict -and ($failures.Count -gt 0 -or $results.Count -ne 40)) {
    exit 1
}
