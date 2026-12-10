# Starts Arma Reforger (diag build) with this mod on Arland and drops you in as a press photographer,
# next to an AI subject, with AI squads and a blast nearby to photograph. Close the game when done.
# Add -Auto to run the automated self-test instead (it closes the game and prints results to the log).
param([switch]$Auto)
$game = "C:\Program Files (x86)\Steam\steamapps\common\Arma Reforger\ArmaReforgerSteamDiag.exe"
$mods = Split-Path (Split-Path $PSScriptRoot)
$args2 = @("-addonsDir", "`"$mods`"", "-addons", "WarPhotographerMod", "-world", "worlds/GameMaster/GM_Arland.ent", "-wpSelfTest", "-window", "-nosplash")
if (-not $Auto) { $args2 += "-wpSelfTestStay" }
Start-Process -FilePath $game -ArgumentList $args2 -WorkingDirectory (Split-Path $game)
