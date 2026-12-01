param(
    [Parameter(Mandatory = $true)][string]$GodotPath,
    [string]$BuildDir = (Join-Path $PSScriptRoot '..\build'),
    [ValidateSet('speed', 'teleport', 'aim_snap', 'flood', 'out_of_bounds', 'aimbot', 'triggerbot', 'clock_jump', 'replay')]
    [string]$Cheat,
    [double]$Seconds = 300,
    [switch]$Headless
)

$ErrorActionPreference = 'Stop'
$arguments = @('-m', 'tools.play_demo', '--build-dir', (Resolve-Path $BuildDir), '--godot', $GodotPath,
    '--seconds', $Seconds)
if ($Cheat) { $arguments += @('--cheat', $Cheat) }
if ($Headless) { $arguments += '--headless' }

Push-Location (Resolve-Path (Join-Path $PSScriptRoot '..'))
try {
    & python @arguments
    if ($LASTEXITCODE -ne 0) { throw "Demo failed with exit code $LASTEXITCODE." }
} finally {
    Pop-Location
}
