<#
.SYNOPSIS
  G2 ground truth around the threshold: every bot gets one weapon, and sv_maxspeed caps how fast anyone moves, stepped
  through fractions of that weapon's max speed around 0.34. Bots running at the cap fire at exactly that fraction,
  so the game's own log (run_server.ps1) shows where moving starts to cost accuracy.
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File tools\g2\sweep.ps1 -Weapon weapon_ak47 -MaxSpeed 215 -OutDir ..\m4\g2\sweep-ak47
#>
param(
    [Parameter(Mandatory = $true)][string]$Weapon,
    [Parameter(Mandatory = $true)][double]$MaxSpeed,
    [Parameter(Mandatory = $true)][string]$OutDir,
    [string]$Fractions = '0.330,0.336,0.338,0.339,0.3395,0.340,0.3402,0.3405,0.341,0.342,0.344,0.348',
    [int]$Hold = 14,
    [switch]$RestartEach
)
$steps = @('mp_maxmoney 0', 'mp_buytime 0', 'mp_freezetime 0', "mp_t_default_primary $Weapon",
    "mp_ct_default_primary $Weapon", 'mp_warmup_end', 'mp_restartgame 1', 'wait 4')
foreach ($f in $Fractions -split ',') {
    $cap = [Math]::Round([double]$f * $MaxSpeed, 4)
    $steps += "sv_maxspeed $([string]::Format([Globalization.CultureInfo]::InvariantCulture, '{0}', $cap))"
    # Bots fire on the move mostly in the first clash after spawning, so each step starts a new round.
    if ($RestartEach) { $steps += 'mp_restartgame 1' }
    $steps += "wait $Hold"
}
& powershell -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'run_server.ps1') -Seconds 1 -Commands ($steps -join ';') -OutDir $OutDir
