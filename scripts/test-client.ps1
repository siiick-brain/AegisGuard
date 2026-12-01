[CmdletBinding()]
param(
    [string]$GodotPath = 'godot',
    [string]$ClientRoot,
    [string]$WireVectors,
    [switch]$IsolationOnly,
    [string]$IntegrationConfig,
    [string]$Constants,
    [string]$NegativeLog,
    [string]$ExportLog
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$repo = Split-Path -Parent $PSScriptRoot
if (-not $ClientRoot) { $ClientRoot = Join-Path $repo 'client' }
if (-not $WireVectors) { $WireVectors = Join-Path $repo 'docs/protocol-vectors.json' }
$ClientRoot = (Resolve-Path -LiteralPath $ClientRoot).Path

$keyword = '(?i)(?:aimbot|triggerbot|wallhack|speedhack|cheatsim|client[_-]?spoof)'
$network = '\b(?:connect_to_host|connect_to_url|connect_to_stream|StreamPeerTCP\.new|StreamPeerTLS\.new|PacketPeerUDP|ENetMultiplayerPeer|WebSocketPeer|HTTPRequest|HTTPClient|TCPServer|UDPServer)\b'

$runtimeResources = @('main.gd', 'net_client.gd', 'player_input.gd', 'prediction.gd', 'scoreboard.gd', 'wire.gd', 'world_view.gd', 'scenes/Arena.tscn', 'scenes/HUD.tscn', 'scenes/LocalPlayer.tscn', 'scenes/Main.tscn', 'scenes/RemotePlayer.tscn')

function Get-RelativeClientPath([string]$File) {
    return [IO.Path]::GetRelativePath($ClientRoot, $File).Replace('\', '/')
}

function Test-ClientIsolation {
    $socketDial = @{
        'net_client.gd' = '^\s*if _tcp\.connect_to_host\(_host, _port\) != OK:\s*$'
        'tls_spike.gd' = '^\s*var error := tcp\.connect_to_host\(host, port\)\s*$'
    }
    $engineFiles = @(Get-ChildItem -LiteralPath $ClientRoot -Recurse -Force | Where-Object {
        (Get-RelativeClientPath $_.FullName) -notmatch '(^|/)\.godot(/|$)'
    })
    if ($engineFiles | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }) {
        throw 'Client sources cannot contain filesystem links.'
    }
    $textFiles = @($engineFiles | Where-Object {
        -not $_.PSIsContainer -and $_.Extension -in @(
            '.gd', '.tscn', '.tres', '.txt', '.md', '.cfg', '.json', '.godot', '.svg', '.uid'
        )
    })
    foreach ($file in $textFiles) {
        $relative = Get-RelativeClientPath $file.FullName
        $body = Get-Content -Raw -LiteralPath $file.FullName
        if ($body -match $keyword) { throw "Forbidden client keyword in $relative" }
        if ($body -match '(?i)\btools[\\/]') { throw "Foreign tree reference in $relative" }
        if ($file.Extension -notin @('.gd', '.tscn', '.tres', '.godot', '.cfg')) { continue }
        if ($body -match 'res://(?:[^"\r\n]*/)?\.\.(?:/|")') {
            throw "Resource escapes client root in $relative"
        }
        foreach ($line in ($body -split '\r?\n')) {
            if ($line -notmatch $network) { continue }
            if (-not $socketDial.ContainsKey($relative)) {
                throw "Unexpected network API in $relative"
            }
            if ($line -match '\bconnect_to_host\b' -and $line -cnotmatch $socketDial[$relative]) {
                throw "Socket does not use the configured host in $relative"
            }
            if ($line -notmatch '\b(?:connect_to_host|connect_to_stream|StreamPeerTCP\.new|StreamPeerTLS\.new)\b') {
                throw "Unexpected transport in $relative"
            }
        }
    }

    $net = Get-Content -Raw -LiteralPath (Join-Path $ClientRoot 'net_client.gd')
    if (@([regex]::Matches($net, '(?m)^\s*_host\s*=')).Count -ne 1 -or
        $net -notmatch '(?m)^\s*_host = str\(config\.get_value\("server", "host", ""\)\)\s*$') {
        throw 'Client host must come from the server configuration.'
    }
    $spike = Get-Content -Raw -LiteralPath (Join-Path $ClientRoot 'tls_spike.gd')
    if ($spike -notmatch '(?m)^\s*var host := str\(config\.get_value\("server", "host", ""\)\)\s*$' -or
        $spike -notmatch '(?m)^\s*if host != "127\.0\.0\.1":\s*$') {
        throw 'TLS probe must use the configured loopback host.'
    }

    $preset = Get-Content -Raw -LiteralPath (Join-Path $ClientRoot 'export_presets.cfg')
    $expected = @(
        'export_filter="resources"',
        ('export_files=PackedStringArray(' + (($runtimeResources | ForEach-Object { '"res://' + $_ + '"' }) -join ', ') + ')'),
        'include_filter="client_config.cfg,shared/sim_constants.json"',
        'exclude_filter="addons/*,tests/*,tls_spike.gd,tls_spike.gd.uid"',
        'export_path=""'
    )
    if (@([regex]::Matches($preset, '(?m)^\s*\[preset\.\d+\]\s*$')).Count -ne 1) {
        throw 'Expected one client export preset.'
    }
    $actual = @($preset -split '\r?\n' | ForEach-Object { $_.Trim() } | Where-Object {
        $_ -match '^(?:export_filter|export_files|include_filter|exclude_filter|export_path)\s*='
    })
    if (Compare-Object $expected $actual -CaseSensitive) {
        throw 'Unexpected client export files, filters or destination.'
    }
    if (-not (Test-Path -LiteralPath (Join-Path $ClientRoot 'scenes/Main.tscn') -PathType Leaf)) {
        throw 'Export preset main scene is missing.'
    }
    Write-Host 'PASS: client keywords, configured sockets and export allowlist.'
}

function Test-PlantedKeyword {
    $tempRoot = (Resolve-Path -LiteralPath ([IO.Path]::GetTempPath())).Path
    $folder = Join-Path $tempRoot ('aegisguard-client-negative-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path (Join-Path $folder 'scenes') | Out-Null
    try {
        foreach ($path in @('net_client.gd', 'tls_spike.gd', 'export_presets.cfg', 'scenes/Main.tscn')) {
            Copy-Item -LiteralPath (Join-Path $ClientRoot $path) -Destination (Join-Path $folder $path)
        }
        Set-Content -LiteralPath (Join-Path $folder 'planted.gd') -Value '# aimbot'
        $output = @(& (Get-Process -Id $PID).Path -NoProfile -File $PSCommandPath -ClientRoot $folder -IsolationOnly 2>&1)
        $code = $LASTEXITCODE
        if ($NegativeLog) {
            $output | ForEach-Object { "$_" } | Set-Content -LiteralPath $NegativeLog
        }
        if ($code -eq 0 -or ($output -join ' ') -notmatch 'Forbidden client keyword in planted\.gd') {
            throw 'The planted keyword did not produce the expected isolation failure.'
        }
        Write-Host "PASS: planted keyword rejected with exit $code."
    } finally {
        $resolved = (Resolve-Path -LiteralPath $folder).Path
        if ((Split-Path -Parent $resolved) -ceq $tempRoot -and
            (Split-Path -Leaf $resolved) -cmatch '^aegisguard-client-negative-[a-f0-9]{32}$') {
            Remove-Item -LiteralPath $resolved -Recurse
        }
    }
}


# The CI Godot container has no fontconfig. The project bundles its fonts, so
# only that exact engine message is ignored and every other error still fails.
function Get-GodotErrors([string[]]$Lines) {
    @($Lines -match '^\s*(SCRIPT )?ERROR:' |
        Where-Object { $_ -notmatch '^\s*ERROR: Unable to load fontconfig, system font support is disabled\.\s*$' })
}

function Test-ClientPack {
    $packDir = Join-Path (Split-Path -Parent $ClientRoot) 'artifacts'
    New-Item -ItemType Directory -Path $packDir -Force | Out-Null
    $pack = Join-Path $packDir ('client-isolation-' + [guid]::NewGuid().ToString('N') + '.pck')
    try {
        $output = @(& $GodotPath --headless --path $ClientRoot --export-pack 'Windows Desktop' $pack 2>&1)
        $code = $LASTEXITCODE
        $plain = @($output | ForEach-Object { "$_" -replace '\x1b\[[0-9;]*m', '' })
        if ($ExportLog) { $plain | Set-Content -LiteralPath $ExportLog }
        if ($code -or -not (Test-Path -LiteralPath $pack -PathType Leaf) -or (Get-GodotErrors $plain)) {
            $plain | Write-Output
            throw 'Godot client pack export failed.'
        }
        $paths = @($plain | ForEach-Object {
            if ($_ -match 'Storing File:\s*(.+?)\s*$') { $Matches[1] }
        })
        $required = @('res://client_config.cfg', 'res://project.binary') + @($runtimeResources | ForEach-Object {
            'res://' + $_ + '.remap'
        })
        if (Test-Path -LiteralPath (Join-Path $ClientRoot 'shared/sim_constants.json') -PathType Leaf) {
            $required += 'res://shared/sim_constants.json'
        }
        foreach ($path in $required) {
            if ($path -cnotin $paths) { throw "Required client resource is absent from pack: $path" }
        }
        foreach ($path in $paths) {
            if ($path -cnotmatch '^res://[a-zA-Z0-9_./-]+$' -or
                $path -match '(?:^|/)\.\.(?:/|$)|^res://(?:addons/|tests/|tls_spike\.)') {
                throw "Unexpected packaged resource $path"
            }
        }
        Push-Location $packDir
        try {
            $bootOutput = @(& $GodotPath --headless --main-pack $pack --quit-after 6 2>&1)
            if ($LASTEXITCODE -or (Get-GodotErrors ($bootOutput | ForEach-Object { "$_" }))) {
                $bootOutput | Write-Output
                throw 'Packaged client failed its headless boot.'
            }
        } finally {
            Pop-Location
        }
        Write-Host "PASS: inspected $($paths.Count) packed file paths."
    } finally {
        if (Test-Path -LiteralPath $pack -PathType Leaf) { Remove-Item -LiteralPath $pack }
    }
}

Test-ClientIsolation
if ($IsolationOnly) { exit 0 }
Test-PlantedKeyword

$expectedVersion = (Get-Content -Raw -LiteralPath (Join-Path $ClientRoot '.godot-version')).Trim()
$engine = (@(& $GodotPath --version) -join [Environment]::NewLine).Trim()
if ($LASTEXITCODE -or $engine -cne $expectedVersion) {
    throw "Expected Godot $expectedVersion but found $engine."
}

$env:AEGISGUARD_WIRE_VECTORS = (Resolve-Path -LiteralPath $WireVectors).Path
$importOutput = @(& $GodotPath --headless --path $ClientRoot --editor --import --quit 2>&1)
$importExit = $LASTEXITCODE
$importOutput | Write-Output
if ($importExit -or (Get-GodotErrors ($importOutput | ForEach-Object { "$_" }))) { throw 'Godot project import failed.' }

$testOutput = @(& $GodotPath --headless --path $ClientRoot -s res://addons/gut/gut_cmdln.gd '-gdir=res://tests' -gexit 2>&1)
$testExit = $LASTEXITCODE
$testOutput | Write-Output
if ($testExit -or ($testOutput -match '^\s*SCRIPT ERROR:') -or
    -not ($testOutput -match '^Passing Tests\s+[1-9][0-9]*\s*$')) { throw 'Godot unit tests failed.' }

Test-ClientPack

if ($IntegrationConfig) {
    $argsForClient = @('--config', (Resolve-Path -LiteralPath $IntegrationConfig).Path, '--smoke')
    if ($Constants) { $argsForClient += @('--constants', (Resolve-Path -LiteralPath $Constants).Path) }
    & $GodotPath --headless --path $ClientRoot -- @argsForClient
    exit $LASTEXITCODE
}
