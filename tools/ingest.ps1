# Imports new or changed art into Workbench in one go: models, textures, materials, animations and prefabs.
# See docs/ASSET_PIPELINE.md.
#
#   powershell -ExecutionPolicy Bypass -File tools\ingest.ps1 Assets\Items\WarPhotographer\Camera_KE100
#   powershell -ExecutionPolicy Bypass -File tools\ingest.ps1 Assets\Items\WarPhotographer\Lenses Anims\WarPhotographer
#
# Paths are folders or files, relative to the addon (this checkout or worktree) or absolute. With no path it takes
# every resource folder. What it does:
#   1. Preflight: tools/check_assets.py, and tools/blender/wp_asset_check.py on each FBX if Blender is found.
#   2. Registers and builds the textures (WP_RegisterResourcesPlugin), retrying any whose .edds didn't appear.
#   3. Rewrites path-only texture references in the .emat files with the new GUIDs (check_assets.py --fix-refs).
#   4. Registers and builds the rest (materials, models, animations, prefabs), retrying the same way.
#   4b. Fixes model settings Workbench's defaults get wrong (skinning off on models with bones, a missing collider
#      material) with check_assets.py --fix-meta, and rebuilds those models.
#   5. Checks the result: every model's .xob has geometry, the Workbench log has no "Collider is not valid" or import
#      errors, check_assets.py passes. Then lists the files to commit.
# Close Workbench first: a second Workbench on the same project fights over the resource database.
# A new FBX makes Workbench ask "as Model / as Animation"; the script answers it (Animation only for FBX under Anims\).
param(
    [Parameter(Position = 0, ValueFromRemainingArguments = $true)][string[]]$Paths,
    [string]$Workbench,
    [string]$GameAddons,
    [string]$Blender,
    [string]$Python,
    [int]$Retries = 4,
    [int]$StallSec = 180,
    [string]$Physmat = "{439C1A3B5A3C7EE6}Common/Materials/Physics/metal.physmat",
    [switch]$Force,
    [switch]$SkipBlenderCheck
)
# Continue, not Stop: Windows PowerShell turns a native tool's stderr into errors, and Blender and Python both write there.
$ErrorActionPreference = "Continue"
$addon = Split-Path $PSScriptRoot
$gproj = Join-Path $addon "addon.gproj"
$resourceDirs = @("Assets", "Anims", "Configs", "Prefabs", "UI", "Sounds", "Language", "worlds", "Worlds", "Missions")
$textureExt = @(".png", ".tga", ".tif", ".tiff", ".dds")
$skipExt = @(".meta", ".txo", ".xob", ".edds", ".anm", ".blend", ".blend1", ".md", ".txt", ".jpg", ".jpeg", ".py")

function Say($msg, $color = "Gray") { Write-Host $msg -ForegroundColor $color }
function Fail($msg) { Say "INGEST FAILED: $msg" Red; exit 1 }

# --- find the tools ---------------------------------------------------------------------------------------------------
function Get-SteamLibraries {
    $libs = @()
    foreach ($steam in @("${env:ProgramFiles(x86)}\Steam", "$env:ProgramFiles\Steam")) {
        if (Test-Path $steam) { $libs += $steam }
        $vdf = Join-Path $steam "steamapps\libraryfolders.vdf"
        if (Test-Path $vdf) {
            foreach ($m in [regex]::Matches((Get-Content $vdf -Raw), '"path"\s+"([^"]+)"')) {
                $libs += $m.Groups[1].Value -replace '\\\\', '\'
            }
        }
    }
    return $libs | Select-Object -Unique
}

if (-not $Workbench) {
    foreach ($lib in Get-SteamLibraries) {
        $c = Join-Path $lib "steamapps\common\Arma Reforger Tools\Workbench\ArmaReforgerWorkbenchSteamDiag.exe"
        if (Test-Path $c) { $Workbench = $c; break }
    }
}
if (-not $Workbench -or -not (Test-Path $Workbench)) { Fail "Workbench not found. Pass -Workbench <path to ArmaReforgerWorkbenchSteamDiag.exe>." }
if (-not $GameAddons) {
    foreach ($lib in Get-SteamLibraries) {
        $c = Join-Path $lib "steamapps\common\Arma Reforger\addons"
        if (Test-Path $c) { $GameAddons = $c; break }
    }
}
if (-not $GameAddons -or -not (Test-Path $GameAddons)) { Fail "Game addons folder not found. Pass -GameAddons <Arma Reforger\addons>." }

if (-not $Python) {
    foreach ($name in @("py", "python", "python3")) {
        $cmd = Get-Command $name -ErrorAction SilentlyContinue
        if ($cmd) { $Python = $cmd.Source; break }
    }
}
if (-not $Blender -and -not $SkipBlenderCheck) {
    $cmd = Get-Command blender -ErrorAction SilentlyContinue
    if ($cmd) { $Blender = $cmd.Source }
    else {
        $c = Get-ChildItem "$env:ProgramFiles\Blender Foundation\*\blender.exe" -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | Select-Object -First 1
        if ($c) { $Blender = $c.FullName }
    }
}
if (-not $Python -and $Blender) {
    # Blender ships its own Python; check_assets.py needs nothing else.
    $c = Get-ChildItem (Join-Path (Split-Path $Blender) "*\python\bin\python.exe") -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($c) { $Python = $c.FullName }
}
if (-not $Python) { Fail "Python not found (needed for tools\check_assets.py). Install it, or pass -Python <python.exe>." }

$running = Get-Process ArmaReforgerWorkbench* -ErrorAction SilentlyContinue
if ($running) { Fail "Workbench is running (PID $($running.Id -join ', ')). Close it first: two Workbenches on one project fight over the resource database. Never close one you didn't start without asking." }

# --- what to import ---------------------------------------------------------------------------------------------------
if (-not $Paths -or $Paths.Count -eq 0) { $Paths = $resourceDirs | Where-Object { Test-Path (Join-Path $addon $_) } }
$files = @()
foreach ($p in $Paths) {
    $abs = if ([System.IO.Path]::IsPathRooted($p)) { $p } else { Join-Path $addon $p }
    if (-not (Test-Path $abs)) { Fail "no such path: $p" }
    if ((Get-Item $abs).PSIsContainer) { $files += Get-ChildItem $abs -Recurse -File | ForEach-Object { $_.FullName } }
    else { $files += (Resolve-Path $abs).Path }
}

function Get-Output($file) {
    # The file Workbench builds from a source, or $null if the source's own .meta is the result.
    $ext = [System.IO.Path]::GetExtension($file).ToLower()
    $stem = $file.Substring(0, $file.Length - $ext.Length)
    if ($textureExt -contains $ext) { return "$stem.edds" }
    if ($ext -eq ".txa") { return "$stem.anm" }
    if ($ext -eq ".fbx") { if (Test-Path "$stem.anm.meta") { return "$stem.anm" } return "$stem.xob" }
    return $null
}

function Test-Built($file) {
    # Registered, and built if it is a source.
    $out = Get-Output $file
    if ($out) { return (Test-Path "$out.meta") -and (Test-Path $out) }
    return Test-Path "$file.meta"
}

function Test-Done($file) {
    # Registered and built, and the build is newer than the source.
    if (-not (Test-Built $file)) { return $false }
    $out = Get-Output $file
    if ($out) { return (Get-Item $out).LastWriteTime -ge (Get-Item $file).LastWriteTime }
    return $true
}

$todo = @($files | Where-Object {
    $ext = [System.IO.Path]::GetExtension($_).ToLower()
    -not ($skipExt -contains $ext) -and -not (Test-Done $_)
})
if ($todo.Count -eq 0) { Say "Nothing new or changed to import." Green; exit 0 }
Say "To import ($($todo.Count)):" Cyan
$todo | ForEach-Object { Say ("  " + $_.Substring($addon.Length + 1)) }

# --- 1. preflight -----------------------------------------------------------------------------------------------------
Say "`n== Preflight" Cyan
$fbx = @($todo | Where-Object { $_.ToLower().EndsWith(".fbx") })
if ($fbx.Count -gt 0 -and $Blender -and -not $SkipBlenderCheck) {
    $check = Join-Path $PSScriptRoot "blender\wp_asset_check.py"
    $bad = 0
    foreach ($f in $fbx) {
        & $Blender -b --factory-startup -P $check -- --fbx $f 2>&1 | Where-Object { $_ -match "^\s+(ERROR|WARNING)|wp_asset_check" } | ForEach-Object { Say $_ }
        if ($LASTEXITCODE -ne 0) { $bad++ }
    }
    if ($bad -gt 0 -and -not $Force) { Fail "$bad FBX files failed the Blender check. Fix them (tools\blender\wp_asset_check.py --rebuild-colliders --export ...) or pass -Force." }
}
elseif ($fbx.Count -gt 0) { Say "Blender not found: skipping the FBX check (pass -Blender <blender.exe>)." Yellow }

# --- Workbench runs ---------------------------------------------------------------------------------------------------
$logRoots = @((Join-Path ([Environment]::GetFolderPath("MyDocuments")) "My Games"), (Join-Path $env:USERPROFILE "Documents\My Games")) | Select-Object -Unique
$started = Get-Date

# Workbench builds new files in the background, on its main loop. A plugin that exits as soon as it has queued the
# builds leaves only the first one written (seen on the PC, 10 Dec), so the plugin runs with -wpStay: it queues
# everything and stays open, and this script waits until every output exists, then closes the Workbench it started.
# If the outputs stop appearing for $StallSec seconds it closes Workbench and starts another run with what is left, so
# in the worst case it falls back to one file per run and still finishes.
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes -ErrorAction SilentlyContinue

function Invoke-ImportPrompt($procId, $answer) {
    # Answers Workbench's question for a brand-new FBX: a "Register Resource File(s)" window ("File ... is ambiguous.
    # Do you want to register it as a model or as an animation?") with buttons "as Model", "as Animation" and "Cancel".
    # Only in the Workbench this script started ($procId), so Simon's own Workbench is never touched. The "The same for
    # all FBX files" box is left alone: nobody knows yet whether it outlasts the run.
    try {
        $ae = [System.Windows.Automation.AutomationElement]
        $scope = [System.Windows.Automation.TreeScope]::Descendants
        [System.Windows.Automation.Condition[]]$dialogConds = @(
            [System.Windows.Automation.PropertyCondition]::new($ae::ProcessIdProperty, [int]$procId),
            [System.Windows.Automation.PropertyCondition]::new($ae::ControlTypeProperty, [System.Windows.Automation.ControlType]::Window),
            [System.Windows.Automation.PropertyCondition]::new($ae::NameProperty, "Register Resource File(s)"))
        $byDialog = [System.Windows.Automation.AndCondition]::new($dialogConds)
        $dialog = $ae::RootElement.FindFirst($scope, $byDialog)
        if (-not $dialog) { return $false }
        [System.Windows.Automation.Condition[]]$buttonConds = @(
            [System.Windows.Automation.PropertyCondition]::new($ae::ControlTypeProperty, [System.Windows.Automation.ControlType]::Button),
            [System.Windows.Automation.PropertyCondition]::new($ae::NameProperty, $answer))
        $byButton = [System.Windows.Automation.AndCondition]::new($buttonConds)
        $button = $dialog.FindFirst($scope, $byButton)
        if (-not $button) { return $false }
        $button.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
        Say "  answered Workbench's FBX question: $answer" Yellow
        return $true
    }
    catch { return $false }  # e.g. ElementNotAvailableException while the dialog closes
}

function Close-OurWorkbench($p) {
    if ($p.HasExited) { return }
    $null = $p.CloseMainWindow()
    if (-not $p.WaitForExit(15000)) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue; $null = $p.WaitForExit(10000) }
}

function Test-Rebuilt($file, $since) {
    # With $since (file -> time before the rebuild): its output has been written again since then.
    if (-not $since) { return Test-Done $file }
    $out = Get-Output $file
    if (-not $out -or -not (Test-Path $out)) { return $false }
    return (Get-Item $out).LastWriteTime -gt $since[$file]
}

function Invoke-Register($batch, $label, $since = $null) {
    # Every file goes into the first run (new or changed); later runs retry only files still not built. With $since
    # (a forced rebuild of registered files) "built" means the output was rewritten after that time.
    $runs = [Math]::Max($Retries, $batch.Count + 1)
    for ($run = 1; $run -le $runs; $run++) {
        if ($run -eq 1) { $left = @($batch) }
        elseif ($since) { $left = @($batch | Where-Object { -not (Test-Rebuilt $_ $since) }) }
        else { $left = @($batch | Where-Object { -not (Test-Built $_) }) }
        if ($left.Count -eq 0) { return }
        Say "`n== $label, run $run ($($left.Count) files)" Cyan
        $list = ($left | ForEach-Object { $_ -replace '\\', '/' }) -join ";"
        $wbArgs = @("-gproj", "`"$gproj`"", "-addonsDir", "`"$GameAddons`"", "-wbModule=ResourceManager", "-plugin=WP_RegisterResourcesPlugin", "-wpStay=1", "-wpFiles=`"$list`"")
        $answer = "as Model"
        $fbxLeft = @($left | Where-Object { $_.ToLower().EndsWith(".fbx") })
        if ($fbxLeft.Count -gt 0 -and -not ($fbxLeft | Where-Object { $_ -notmatch '[\\/]Anims[\\/]' })) { $answer = "as Animation" }

        $p = Start-Process -FilePath $Workbench -ArgumentList $wbArgs -WorkingDirectory (Split-Path $Workbench) -PassThru
        $lastCount = -1
        $lastChange = Get-Date
        while (-not $p.HasExited) {
            Start-Sleep -Milliseconds 1500
            if ($fbxLeft.Count -gt 0) { $null = Invoke-ImportPrompt $p.Id $answer }
            $built = @($left | Where-Object { Test-Rebuilt $_ $since }).Count
            if ($built -ne $lastCount) { $lastCount = $built; $lastChange = Get-Date; Say "  built $built of $($left.Count)" }
            if ($built -eq $left.Count) { Start-Sleep -Seconds 5; break }  # let the last file finish writing
            if (((Get-Date) - $lastChange).TotalSeconds -gt $StallSec) { Say "  nothing new for $StallSec s: closing this run" Yellow; break }
        }
        Close-OurWorkbench $p
    }
    if ($since) { $left = @($batch | Where-Object { -not (Test-Rebuilt $_ $since) }) }
    else { $left = @($batch | Where-Object { -not (Test-Built $_) }) }
    if ($left.Count -gt 0) {
        $left | ForEach-Object { Say ("  not built: " + $_.Substring($addon.Length + 1)) Red }
        Fail "$($left.Count) files still not built after $runs runs. Check the Workbench log (listed below) for why."
    }
}

function Invoke-Python($argList) {
    $script = Join-Path $PSScriptRoot "check_assets.py"
    if ((Split-Path $Python -Leaf) -eq "py.exe") { & $Python -3 $script --root $addon @argList 2>&1 | ForEach-Object { Write-Host "  $_" } }
    else { & $Python $script --root $addon @argList 2>&1 | ForEach-Object { Write-Host "  $_" } }
    return $LASTEXITCODE
}

# --- 2. textures, 3. material references, 4. everything else ------------------------------------------------------------
$textures = @($todo | Where-Object { $textureExt -contains [System.IO.Path]::GetExtension($_).ToLower() })
$rest = @($todo | Where-Object { -not ($textureExt -contains [System.IO.Path]::GetExtension($_).ToLower()) })
if ($textures.Count -gt 0) { Invoke-Register $textures "Textures" }
Say "`n== Material references" Cyan
$null = Invoke-Python @("--fix-refs", "--quiet")
if ($rest.Count -gt 0) {
    # Materials before models, so a model's first build already finds its .emat.
    $order = @{ ".emat" = 0; ".fbx" = 1; ".txa" = 1 }
    $rest = @($rest | Sort-Object { $e = [System.IO.Path]::GetExtension($_).ToLower(); if ($order.ContainsKey($e)) { $order[$e] } else { 2 } })
    Invoke-Register $rest "Materials, models, animations and the rest"
}

# --- 4b. model settings Workbench's defaults get wrong, then rebuild those models ----------------------------------------
# A new model's .meta lacks ExportSkinning/ExportSceneHierarchy (the bones are dropped) and gives colliders the
# non-existent material/metal.gamemat. check_assets.py --fix-meta corrects both (metal.physmat unless -Physmat), and the
# models it touched are built again.
$resourceErrorsSince = $started
$changedList = Join-Path $env:TEMP "wp_ingest_changed.txt"
Say "`n== Model settings" Cyan
$null = Invoke-Python @("--fix-meta", "--quiet", "--physmat", $Physmat, "--changed-list", $changedList)
$changedFbx = @()
if (Test-Path $changedList) { $changedFbx = @(Get-Content $changedList | Where-Object { $_ } | ForEach-Object { Join-Path $addon ($_ -replace '/', '\') }) }
if ($changedFbx.Count -gt 0) {
    $since = @{}
    foreach ($f in $changedFbx) { $since[$f] = (Get-Item (Get-Output $f)).LastWriteTime }
    $resourceErrorsSince = Get-Date  # the first build's resource errors are the ones just fixed
    Invoke-Register $changedFbx "Rebuild models with corrected settings" $since
}

# --- 5. check the result ----------------------------------------------------------------------------------------------
Say "`n== Result" Cyan
$problems = 0
foreach ($f in $todo) {
    $out = Get-Output $f
    if ($out -and $out.ToLower().EndsWith(".xob")) {
        $size = (Get-Item $out).Length
        if ($size -lt 1024) { Say "  EMPTY MODEL: $($out.Substring($addon.Length + 1)) is $size bytes (visual meshes not *_LOD0, or animation takes in the FBX)" Red; $problems++ }
    }
}

$logs = foreach ($root in $logRoots) {
    if (Test-Path $root) { Get-ChildItem $root -Recurse -Filter console.log -ErrorAction SilentlyContinue | Where-Object { $_.FullName -match "Workbench" -and $_.LastWriteTime -ge $started } }
}
$logs = @($logs | Sort-Object LastWriteTime)
if ($logs.Count -eq 0) { Say "  No Workbench log found under $($logRoots -join ', '): check collider and import errors by hand." Yellow }
foreach ($log in $logs) {
    $patterns = @("Collider is not valid", "without geometry", "Convex is not", "WPREG (FAIL|TIMEOUT)")
    # Wrong GUID/name for a resource (e.g. a missing collider material). Only from runs after the model settings fix.
    # Not every "RESOURCES (E)" line: Workbench prints a "==== Resource leaks ====" block under that tag on every exit.
    if ($log.CreationTime -ge $resourceErrorsSince) { $patterns += "RESOURCES \(E\): Wrong GUID" }
    $hits = Select-String -Path $log.FullName -Pattern $patterns -ErrorAction SilentlyContinue
    foreach ($h in $hits) { Say "  LOG: $($h.Line.Trim())" Red; $problems++ }
}

Say "`n== check_assets.py" Cyan
if ((Invoke-Python @("--quiet")) -ne 0) { $problems++ }

Say "`n== Files to commit" Cyan
& git -C $addon status --short -- $resourceDirs

if ($logs.Count -gt 0) { Say "`nWorkbench logs: $(($logs | ForEach-Object { $_.FullName }) -join ', ')" }
if ($problems -gt 0) { Fail "$problems problems above." }
Say "`nINGEST OK: everything registered and built. Commit the files listed above (.meta, .xob, .edds, .anm with their sources)." Green
