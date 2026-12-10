# Asset pipeline: Blender to Workbench

How a model, texture or animation gets from Blender into the mod with as few Workbench round trips as possible. Three
tools do the work:

| Tool | Runs where | What it does |
|---|---|---|
| `tools/blender/wp_asset_check.py` | Blender, or the `bpy` module (CI, cloud) | Checks a model, fixes colliders, exports the FBX with the mod's settings |
| `tools/check_assets.py` | Any Python 3.8+ (CI, cloud, PC) | Checks `.meta` files, built files and GUID references; fixes references |
| `tools/ingest.ps1` | Simon's PC (Workbench) | Registers and builds everything in the right order, then checks the result |

The **Asset check** GitHub Action runs the first two on every PR, so most problems show up before anyone opens
Workbench.

## Checklist for a new model

Before you open the PR:

1. **Names.** Visual meshes end in `_LOD0`, `_LOD1`, ... Colliders are `UBX_`, `UCX_`, `USP_`, `UCS_`, `UCL_` or `UTM_`
   and each has a custom property `usage` with its layer preset (items use `ItemFireView`).
2. **Bones.** Bones that script drives keep the names the script expects (`i_advance_lever_WPCamera` for the film
   advance lever, see `Camera/WP_AdvanceLever.c`). No leaf bones. At most 4 bone weights per vertex. Every moving part
   is skinned 100% to its bone.
3. **No animation in the model FBX.** An FBX with animation takes imports as an empty model, with no error. Part
   animations go in separate `.anm` files.
4. **Colliders.** Convex hulls must be closed, convex and clean. Run the check (step 6) and let it rebuild them if
   it complains.
5. **Materials.** Each material slot has an `.emat` with the same name next to the FBX or in its `data/` folder.
   Textures follow Enfusion suffixes (`_BCR`, `_NMO`, ...). Reference textures by path for now; `ingest.ps1` adds the
   GUIDs once they're registered.
6. **Check and export** (Blender 4.2 or later, no add-ons needed):
   ```
   blender -b MyModel.blend --factory-startup -P tools/blender/wp_asset_check.py -- --rebuild-colliders --require-bones i_advance_lever_WPCamera --export Assets/Items/WarPhotographer/MyModel/MyModel.fbx --save MyModel.blend
   ```
   It exports only if there are no errors. To check an FBX someone else made: `-- --fbx path/to/Model.fbx`. Without
   Blender: `pip install bpy` (Python 3.13), then `python tools/blender/wp_asset_check.py --fbx path/to/Model.fbx`.
7. **Say what's missing.** A PR from outside Workbench has no `.meta`, `.xob` or `.edds` files yet. That's fine: the
   Asset check fails on them until someone runs `ingest.ps1`, so say in the PR that it needs importing.

## Checklist for animations and poses

Export animations from Blender with Bohemia's Enfusion Blender Tools (EBT), not by converting bone matrices by hand.
Blender's bone axes differ from the game's in a way that changes from bone to bone, and EBT handles that for you.
From the KE-100 poses: the best single axis mapping still left a typical bone about 57 degrees out.

1. Start Workbench with the net API enabled (EBT exports through it), with this addon's project open.
2. In Blender, on Bohemia's character rig (Rigify: control rig as the secondary armature), make one action per pose or
   animation. A static pose is a 2-frame action.
3. **Enfusion Tools -> Export -> Enfusion Animation (.txa)**. Add one row per action, all in one export:
   - **Profile**: `101_FullBodyABS` for a full-body hold pose (it replaces a vanilla full-body idle, like
     `WP_Camera_FaceADS_*`); `501_IK` for a weapon IK pose. The profile must match the skeleton, or nothing is exported.
   - **File**: `WP_<Item>_<Stance>_<Variant>`, for example `WP_KE100_Stand_50`. Keep existing file names unless the PR
     says it replaces them.
   - **Save location**: `Anims/WarPhotographer/<Item>/` in your checkout.
   - **Diff pose**: leave empty for ABS and IK profiles.
4. Commit the `.txa` files. `tools/ingest.ps1 Anims\WarPhotographer\<Item>` builds the `.anm` and `.meta` for all of them
   in one run, and `check_assets.py` flags any `.txa` without its `.anm`.
5. Say which vanilla animation each one replaces, and attach a preview render per pose so the in-game result can be
   compared.

## Importing on the PC

Close Workbench, then from the checkout or worktree:

```
powershell -ExecutionPolicy Bypass -File tools\ingest.ps1 Assets\Items\WarPhotographer\Camera_KE100 Assets\Items\WarPhotographer\Lenses
```

It finds Workbench, the game's addons folder, Python and Blender itself (pass `-Workbench`, `-GameAddons`, `-Python`,
`-Blender` if it can't). Then it:

1. runs the checks above (stops on FBX errors unless `-Force`);
2. registers and builds the textures, re-running Workbench for any whose `.edds` didn't appear;
3. rewrites path-only texture references in the `.emat` files with the new GUIDs (`check_assets.py --fix-refs`);
4. registers and builds materials, then models, animations and everything else, re-running the same way;
5. fixes model settings Workbench's defaults get wrong: `ExportSkinning 1` and `ExportSceneHierarchy 1` on a model
   with bones, and collider surfaces set to `metal.physmat` in place of the default `material/metal.gamemat`, which
   doesn't exist (`-Physmat` picks another). Then it rebuilds those models;
6. checks that every `.xob` has geometry, and that the Workbench log has no `Collider is not valid` or
   `RESOURCES (E): Wrong GUID` lines. It also checks that `check_assets.py` passes, then lists the files to commit.

A brand-new FBX makes Workbench ask "as Model / as Animation". `ingest.ps1` answers it for you: Model, or Animation
for an FBX under `Anims\`.

Commit everything it lists: the `.meta`, `.xob`, `.edds` and `.anm` files with their sources. Without the `.meta`
files every checkout gets new GUIDs and every reference breaks.

## Checking resources from anywhere

```
python tools/check_assets.py                  # errors: missing .meta, missing platforms, not imported, bad refs
python tools/check_assets.py --fix-refs       # put GUIDs into path-only references to our own files
python tools/check_assets.py --fix-platforms  # add missing platforms to simple .meta files (prefabs, configs, emats)
python tools/check_assets.py --fix-meta       # skinning on models with bones, .physmat collider surfaces (rebuild after)
```

## Why each check exists (PR 19)

- **Empty model, no error:** the camera FBX had animation takes. The export now always uses `bake_anim=False`, and
  `ingest.ps1` flags an `.xob` under 1 KB.
- **`Collider is not valid`:** three convex hulls were rejected although Blender called them closed and convex. Enfusion
  doesn't document its rules. The check fails sliver triangles, tiny faces, short edges and open or non-convex hulls,
  and warns about neighbouring faces that bend by less than 2 degrees. `--rebuild-colliders` rebuilds a hull from 64
  points or fewer, losing no more than 4% of its volume. Workbench's verdict is the real test, so `ingest.ps1` reads it
  from the log.
- **Camera renders black:** the `.emat` referenced its textures by path, with no GUID. `check_assets.py` fails that,
  and `--fix-refs` repairs it once the textures are registered.
- **No `.meta` files in the PR:** each checkout re-imported with new GUIDs. `check_assets.py` fails a resource with no
  `.meta`, or a source with no built file.
- **One new file per Workbench run:** Workbench writes built files on its main loop, so a plugin that exits right after
  queueing them leaves only the first one. `WP_RegisterResourcesPlugin` queues everything and, with `-wpStay=1`, stays
  open; `ingest.ps1` waits until every output exists and then closes the Workbench it started. If nothing new appears
  for 3 minutes it starts another run with what's left, so the worst case is one file per run, and it still finishes.
- **Camera bones dropped, collider material missing (PC run, 10 Dec):** Workbench's default model `.meta` has no
  `ExportSkinning`/`ExportSceneHierarchy` and points colliders at a `.gamemat` that doesn't exist. The log said
  `RESOURCES (E): Wrong GUID/name`, but nothing read it. `check_assets.py` fails both, and `ingest.ps1` fixes them,
  rebuilds and reads the log.
- **"Import as Model or Animation" stops an unattended run:** `ingest.ps1` answers it with UI Automation (Animation only
  for FBX files under `Anims\`).
