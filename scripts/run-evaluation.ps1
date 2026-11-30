param(
    [string]$BuildDir = (Join-Path $PSScriptRoot '..\build'),
    [string]$Output = (Join-Path $PSScriptRoot '..\artifacts\eval'),
    [int]$LegitimateRuns = 208,
    [int]$Parallel = 4,
    [ValidateSet('cheats', 'legitimate', 'scale')]
    [string[]]$Only = @()
)

$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
$arguments = @('-m', 'tools.evaluate_sim', '--build-dir', (Resolve-Path $BuildDir),
    '--output', $Output, '--legitimate-runs', $LegitimateRuns, '--parallel', $Parallel)
foreach ($cohort in $Only) { $arguments += @('--only', $cohort) }

Push-Location $root
try {
    & python @arguments
    if ($LASTEXITCODE -ne 0) { throw "Evaluation failed with exit code $LASTEXITCODE." }
} finally {
    Pop-Location
}
