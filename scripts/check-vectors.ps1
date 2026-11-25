param([string]$Path = (Join-Path $PSScriptRoot '../docs/protocol-vectors.json'))

$ErrorActionPreference = 'Stop'
$data = Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json
$messages = @('HELLO','INPUT','SNAPSHOT','EVENT','PING','PONG')
$events = @('hit','kill','death','respawn','round_start','round_end','reject','enforcement_notice')
$names = @{}
foreach ($vector in $data.vectors) {
    if (-not $vector.name -or $names.ContainsKey($vector.name) -or
        $vector.hex -cnotmatch '^(?:[0-9a-f]{2})+$' -or
        $vector.valid -isnot [bool] -or $vector.valid -ne ($vector.error -ceq 'none') -or
        $vector.message -cnotin $messages -or
        ($vector.message -ceq 'EVENT' -and $vector.event -cnotin $events)) {
        throw "Invalid vector metadata: $($vector.name)"
    }
    $names[$vector.name] = $true
}
function Confirm-VectorPair([string]$Name, [object[]]$Vectors) {
    $valid = @($Vectors | Where-Object valid).Count
    $invalid = $Vectors.Count - $valid
    if (-not $valid -or -not $invalid) { throw "$Name needs valid and invalid vectors" }
    Write-Output "$Name valid=$valid invalid=$invalid"
}
foreach ($message in $messages) {
    Confirm-VectorPair $message @($data.vectors | Where-Object message -CEQ $message)
}
foreach ($event in $events) {
    Confirm-VectorPair "EVENT/$event" @($data.vectors | Where-Object event -CEQ $event)
}
Write-Output "PASS: $($data.vectors.Count) vectors."
