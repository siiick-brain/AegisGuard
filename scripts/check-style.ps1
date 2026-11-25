param(
    [string]$CommitMessagePath,
    [string[]]$Path,
    [switch]$Staged
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$filePattern = '\.(md|ya?ml|ps1|py|cpp|cc|cxx|h|hpp|sh|cmake)$|(^|/)(CMakeLists\.txt|Dockerfile|commit-msg)$'
$commentTell = '^\s*(?://|/\*|\*|#)\s*(?:this (?:function|method|class|module)\b|helper function\b|initialize the\b|returns the\b|loops through\b|step \d+\b|note that\b|now we\b|([-#=*])\1{3,})'
$stock = '\b(delve|tapestry|testament|pivotal|crucial|facilitate|utilize|leverage|seamless|robust|comprehensive|holistic|synergy)\b|\bin today\b|it is worth noting|plays a key role|not only.+but also'
$failures = 0

Push-Location $root
try {
    if ($Path) {
        $files = $Path
    } elseif ($Staged) {
        $files = @(git -c core.quotepath=false diff --cached --name-only --diff-filter=ACMR)
    } else {
        $files = @(git -c core.quotepath=false ls-files --cached --others --exclude-standard)
        if (Test-Path -LiteralPath 'private/PROGRESS.md') { $files += 'private/PROGRESS.md' }
    }
    if (-not $Path) {
        $files = @($files | Where-Object { $_ -match $filePattern } | Sort-Object -Unique)
    }
    if ($CommitMessagePath) { $files += $CommitMessagePath }
    $allow = @()
    if (Test-Path -LiteralPath '.style-allow') {
        $allow = @(Get-Content -LiteralPath '.style-allow' -Encoding UTF8 |
            Where-Object { $_ -and $_ -notmatch '^\s*#' })
    }

    foreach ($file in $files) {
        if ($Staged -and -not $Path -and $file -ne $CommitMessagePath) {
            $lines = @(git show ":$file")
            if ($LASTEXITCODE) { throw "Cannot read staged content for $file" }
        } elseif (Test-Path -LiteralPath $file -PathType Leaf) {
            $lines = @(Get-Content -LiteralPath $file -Encoding UTF8)
        } else {
            continue
        }
        $markdown = $file -match '\.md$'
        $prose = $markdown -or $file -eq $CommitMessagePath -or ($Path -and $file -match '\.txt$')
        $fence = ''
        for ($index = 0; $index -lt $lines.Count; $index++) {
            $line = $lines[$index]
            if ($markdown -and $line -match '^\s{0,3}(`{3,}|~{3,})(.*)$') {
                $marker = $Matches[1]
                if (-not $fence) { $fence = $marker }
                elseif ($marker[0] -eq $fence[0] -and $marker.Length -ge $fence.Length -and
                    $Matches[2] -match '^\s*$') { $fence = '' }
                continue
            }
            $location = "${file}:$($index + 1)"
            if ($fence -or $location -in $allow) { continue }
            if (-not $prose) {
                if ($line -match $commentTell) {
                    Write-Output "WARN: ${location}: comment style"
                }
                if ($line -notmatch '^\s*(?://+|/\*+|\*|#)\s*(.*)$') { continue }
                $line = $Matches[1]
            }
            $line = $line -replace '(`+).*?\1', ' CODE '
            if ($line -match '[\u2013\u2014]|,\s*and\b|\band\s*,') {
                Write-Output "FAIL: ${location}: dash or comma near and"
                $failures++
            }
            if ($line -match (',\s+or\b|' + $stock)) {
                Write-Output "WARN: ${location}: comma before or or stock phrase"
            }
        }
    }

    if (-not $Path) {
        $diffArguments = @('diff', '--check')
        if ($Staged) { $diffArguments += '--cached' }
        $diffOutput = @(git @diffArguments)
        if ($LASTEXITCODE) {
            Write-Output "FAIL: git diff check: $($diffOutput -join ' ')"
            $failures++
        }
    }
} finally {
    Pop-Location
}
if ($failures) { exit 1 }
Write-Output "PASS: $($files.Count) files checked."
