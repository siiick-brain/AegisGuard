param([string]$WorkflowDirectory = $PSScriptRoot)

$ErrorActionPreference = 'Stop'
$failures = 0
$references = 0
Get-ChildItem -LiteralPath $WorkflowDirectory -File | Where-Object {
    $_.Extension -in @('.yml', '.yaml')
} | ForEach-Object {
    $file = $_
    $lineNumber = 0
    foreach ($line in Get-Content -LiteralPath $file.FullName -Encoding UTF8) {
        $lineNumber++
        if ($line -notmatch '^\s*(?:-\s*)?["'']?uses["'']?\s*:\s*(?<ref>.*?)\s*(?:#.*)?$') {
            if ($line -match '^[^#]*[{,]\s*["'']?uses["'']?\s*:') {
                Write-Output ('{0}:{1} must put uses on its own line' -f $file.Name, $lineNumber)
                $failures++
            }
            continue
        }
        $references++
        $action = $Matches.ref.Trim().Trim('"', "'")
        if ($action -notmatch '^[\w.-]+/[\w./-]+@[0-9a-f]{40}$') {
            Write-Output ('{0}:{1} references an action without a full commit SHA' -f $file.Name, $lineNumber)
            $failures++
        }
    }
}
Write-Output "Action references: $references"
Write-Output "References without a 40-character SHA: $failures"
if ($failures -or -not $references) { exit 1 }
