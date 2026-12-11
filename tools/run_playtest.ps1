# Starts Arma Reforger (diag build) with this mod on Arland and drops you in as a press photographer,
# next to an AI subject, with AI squads and a blast nearby to photograph. Close the game when done.
# Add -Auto to run the automated self-test instead (it closes the game and prints results to the log).
# Add -CaptureSpike to run the photo capture format test instead of the self-test (CAPTURESPIKE lines in the log;
# it closes the game unless -Stay is given too).
param([switch]$Auto, [switch]$CaptureSpike, [switch]$Stay, [switch]$PushToSelf, [switch]$UgcHideAll)
$game = "C:\Program Files (x86)\Steam\steamapps\common\Arma Reforger\ArmaReforgerSteamDiag.exe"
$mods = Split-Path (Split-Path $PSScriptRoot)
$args2 = @("-addonsDir", "`"$mods`"", "-addons", "WarPhotographerMod", "-world", "worlds/GameMaster/GM_Arland.ent", "-wpSelfTest", "-window", "-nosplash")
if ($CaptureSpike) {
    $args2 = $args2 | Where-Object { $_ -ne "-wpSelfTest" }
    $args2 += "-wpCaptureSpike"
    if ($Stay) { $args2 += "-wpSelfTestStay" }
}
elseif (-not $Auto) { $args2 += "-wpSelfTestStay" }
# -PushToSelf: the round-end image push also sends each photo to its own photographer (test on one machine)
if ($PushToSelf) { $args2 += "-wpPushToSelf" }
# -UgcHideAll: treat every author, yourself too, as blocked, to see hidden photos and captions on one machine
if ($UgcHideAll) { $args2 += "-wpUgcHideAll" }
Start-Process -FilePath $game -ArgumentList $args2 -WorkingDirectory (Split-Path $game)
