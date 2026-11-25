param(
    [string]$Path = (Join-Path (Split-Path -Parent $PSScriptRoot) 'private/PROMPT.md')
)

$ErrorActionPreference = 'Stop'
$lines = @(Get-Content -LiteralPath $Path -Encoding UTF8)
$headings = @(Select-String -LiteralPath $Path -Pattern '^## ITEM (\d+): .+$' -Encoding UTF8)
$ids = @($headings | ForEach-Object { [int]$_.Matches[0].Groups[1].Value })
$failures = [System.Collections.Generic.List[string]]::new()
if ($ids.Count -eq 0 -or @($ids | Sort-Object -Unique).Count -ne $ids.Count) {
    $failures.Add('Expected unique ITEM headings')
}

for ($index = 0; $index -lt $headings.Count; $index++) {
    $heading = $headings[$index]
    $first = $heading.LineNumber - 1
    $end = $lines.Count
    if ($index + 1 -lt $headings.Count) {
        $end = $headings[$index + 1].LineNumber - 1
    }
    $block = @($lines[$first..($end - 1)])
    $label = "ITEM $($ids[$index])"
    if ($block.Count -gt 40) {
        $failures.Add("$label exceeds 40 lines")
    }
    foreach ($field in @('Goal', 'Needs', 'Expected', 'Done when', 'Evidence')) {
        if (-not ($block -match "^${field}:\s+\S")) {
            $failures.Add("$label lacks $field")
        }
    }
    $needs = ($block -match '^Needs:') -join ' '
    foreach ($dependency in [regex]::Matches($needs, '\d+')) {
        if ([int]$dependency.Value -notin $ids) {
            $failures.Add("$label references missing ITEM $($dependency.Value)")
        }
    }
    foreach ($range in [regex]::Matches($needs, '(\d+)\s+to\s+(\d+)')) {
        foreach ($dependency in ([int]$range.Groups[1].Value)..([int]$range.Groups[2].Value)) {
            if ($dependency -notin $ids) {
                $failures.Add("$label references missing ITEM $dependency")
            }
        }
    }
    if (-not ($block -match '^Expected:.*(\d|\b[\w.-]+[/\\][\w.-]+|\b[\w-]+\.(md|json|log|ps1)\b)')) {
        $failures.Add("$label needs a number or file path in Expected")
    }
    if (-not ($block -match '^Done when:.*(\b(tests?|ctest|pytest|build|actionlint|grep|OCR|hook|suite|script|gate|check|ADR)\b|[\w./-]+\.[\w]+|\w+_\w+)')) {
        $failures.Add("$label needs a verification reference in Done when")
    }
}

if ($failures.Count) {
    $failures | ForEach-Object { Write-Output "FAIL: $_" }
    exit 1
}
Write-Output "PASS: $($ids.Count) items checked."
