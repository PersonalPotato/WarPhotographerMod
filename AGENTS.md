# Rules for AI coding agents

Read this before changing anything in this repo. It applies to every agent (Claude Code, Codex, Copilot, Cursor and
the rest), in a cloud session or on the PC. `CLAUDE.md` points here, so there is one set of rules.

The repo is an Arma Reforger mod written in Enforce Script (Enfusion engine). Start with
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the module layout, the shutter flow and the front page flow. Module
docs: [CAMERA](docs/CAMERA.md), [FILING](docs/FILING.md), [LOADOUT](docs/LOADOUT.md), [PHOTO_LOOK](docs/PHOTO_LOOK.md),
[CAPTURE](docs/CAPTURE.md).

Several agents work on this mod at the same time. Most of these rules exist to keep them out of each other's way.

## 1. Stay in your module

- Each folder under `scripts/Game/WarPhotographer/` is a module with one owner at a time: Core, Camera, Network,
  Snapshot, Scoring, Filing, Loadout, UI, GameMode, Capture, plus Debug (the self-test). The table in ARCHITECTURE.md says what
  each one owns.
- Work only inside the module you were given. If you need something from another module, add a small, named API to
  it (one method or one field) and list it under "Touches other modules" in the PR. Anything bigger goes back to
  whoever owns that module.
- Every script file starts with a header that names its module:
  ```
  // War Photographer: <what this file does>.
  // Owned by: <Module>.
  ```
- Every class is prefixed `WP_`. Script lives under `scripts/Game/WarPhotographer/<Module>/`, prefabs under
  `Prefabs/.../WarPhotographer/`, Workbench-only tools under `scripts/WorkbenchGame/WarPhotographer/`.

### Shared files (conflict hot spots)

- `Core/WP_Types.c` and `Core/WP_PhotoRecord.c`: add fields and enum values at the end. Never rename, reorder or
  remove.
- `Core/WP_Settings.c`: every tunable lives here, not as a literal in module code. Add yours in your module's block.
- `Debug/WP_SelfTest.c`: several PRs have conflicted here. Put your checks in a test file inside your own module (like
  `Scoring/WP_ScorerTests.c`) wrapped in `#ifdef ENABLE_DIAG`, and add one call to it from `WP_SelfTest`.
- `modded class`: keep each one thin and inside the module that owns the behaviour (today: Network, Snapshot,
  Loadout, Debug). Say in its header why it is modded. Don't add a second modded copy of a class another module
  already mods without checking with that module.

## 2. Git: branch, PR, never main

- Never commit or push to `main`. Make a branch, push it, open a PR to `main`. Simon reviews and merges. Don't merge
  your own PR unless Simon asks you to.
- Branch names: `<module>/<short-topic>` (`camera/focus-button`, `filing/contact-sheet`), or `fix/<topic>` for a
  review fix.
- To catch up with main, merge `main` into your branch. Don't rebase or force-push a branch that has an open PR, and
  never rewrite someone else's branch.
- `playtest/*` and `test/pr-*` branches are scratch stacks for testing. Don't build features on them.
- Don't commit Workbench output: `resourceDatabase.rdb`, `*.rdb`, `.vs/`, `*.blend1` (already in `.gitignore`).

### What a PR body needs

1. What changed and why, in plain words.
2. Modules touched, and any API added to a module you don't own.
3. Compile and self-test status: either "compiled, self-test N passes, 0 fails" with the flags used, or a section
   called **Not compiled yet** (see rule 4).
4. Things to check by hand in Workbench or in game.
5. Decisions you took that Simon hasn't confirmed, marked as such.

Update the module's doc in `docs/` in the same PR when behaviour changes.

## 3. Sharing Simon's PC

The PC checkout lives at `C:\Users\Simon\Desktop\War Photographer Mod Arma\WarPhotographerMod`. Workbench opens it and
Simon plays from it.

- **One Remote Control session per folder.** Only one agent drives the PC checkout at a time. If you are a cloud
  agent, you don't touch the PC: push a branch and ask for a PC test.
- **Never `git checkout`, `switch`, `reset`, `stash` or `clean` in a working tree you didn't create.** The shared
  checkout may have someone's uncommitted work in it and may be on a branch Simon was asked to play. Leave it on the
  branch you were told to leave it on.
- **Work in a git worktree of your own.** Create it from the shared checkout's repo, outside the
  `War Photographer Mod Arma` folder:
  ```
  git -C "C:\Users\Simon\Desktop\War Photographer Mod Arma\WarPhotographerMod" worktree add ^
      "C:\Users\Simon\Desktop\WP_worktrees\<topic>\WarPhotographerMod" <your-branch>
  ```
  Keep the last folder named `WarPhotographerMod`, and give each worktree its own parent folder. The game is started
  with the worktree's parent as `-addonsDir`, and two folders with the same addon ID (`WarPhotographerMod` in
  `addon.gproj`) under one `-addonsDir` collide. Remove the worktree with `git worktree remove` when the PR is merged.
- **Don't disturb Simon's Workbench or game.** Before you start the game or Workbench, check what is running
  (`Get-Process ArmaReforger*`). Never close or kill a Workbench or game you didn't start; wait or ask. Close every
  Workbench window your own checks opened.
- **One game at a time.** Don't start a self-test while another agent's run is still going.

## 4. Compiling and testing

There is no Workbench in a cloud session. **Code written without Workbench is "uncompiled" until it has compiled on
the PC and the self-test has passed.** Say so in the PR, under **Not compiled yet**, with the things to check.
Several PRs written this way had compile errors the first time; don't claim something works that hasn't run.

On the PC:

1. Compile the scripts in Workbench (both the Game and WorkbenchGame script modules). Fix errors before anything else.
   Do this after **every** branch switch, merge or new worktree, before you start the game: it rebuilds
   `resourceDatabase.rdb` (see the gotcha in section 5).
2. Run the automated self-test (diag build, Arland, closes itself):
   ```
   powershell -ExecutionPolicy Bypass -File "<worktree>\tools\run_playtest.ps1" -Auto
   ```
   Without `-Auto` it leaves the game open for a hands-on session. Extra flags the self-test reads:
   `-wpSelfTestStay` (don't close), `-wpSelfTestPose` (pose and grip checks with screenshots).
3. The script returns as soon as the game starts. Read the result from the game's newest log folder (`console.log`):
   every check prints `[WarPhotographer] SELFTEST PASS ...` or `SELFTEST FAIL ...`, and the last line is
   `SELFTEST DONE: all checks passed` or `SELFTEST DONE: N failures`.
4. Don't touch the keyboard or mouse in the game window while the test runs, and ask Simon not to. Input reaches the
   test window and has changed stance and view mid-test, giving false fails.
5. Combat-event counts are informational: whether the AI squads find each other varies from run to run.

Known flake, as of 10 Dec 2026: "draw the camera like a pistol" fails some runs. Re-run before blaming your change, and
report both runs. A crash during a run (one showed up in the base game's Logitech keyboard-lighting code) most likely
means a stale resource index: compile after switching branch, before starting the game.

Self-test and test-only code goes inside `#ifdef ENABLE_DIAG` and behind a `-wpSelfTest...` launch flag, so it never
ships in a release build.

## 5. Enforce Script and Enfusion gotchas

Found the hard way in this repo. Add to this list when you hit a new one.

- **`%` (modulo) is rejected when the expression involves a float**, for example `float x = a + (i % 2) * w;` or `%`
  inside a decimal sum. Work it out in an `int` first: `int column = i - (i / 2) * 2;`.
- **Material and effect class names must match the engine exactly.** Depth of field is `DepthOfFieldBokehEffect`
  (not `DepthOfFieldEffectBokeh`); see vanilla `Common/Postprocess/DOF.emat`. Copy class and parameter names from a
  vanilla file, never from another game or memory. Ranges can clamp silently: the DOF pass needs `FStopMin` and
  `FStopMax` or f/2-f/16 get clamped.
- **A stale `resourceDatabase.rdb` crashes the game.** The file is git-ignored and Workbench rewrites it when it
  compiles, so it doesn't change when you switch branches. Running the game on an index from another branch has caused
  access-violation crashes that looked like game bugs. Recompile in Workbench after every checkout, merge or new
  worktree, then run. Each worktree has its own `.rdb`, so a fresh worktree needs a build too.
- **Statics survive between Workbench play sessions.** Singletons must reset themselves when the world changes.
- **Inventory items need a slot size and type** in the prefab, or `TrySpawnPrefabToStorage` refuses them (the film roll
  spawned nowhere until this was fixed).
- **The camera is a two-handed sidearm built on the pistol, not a gadget.** Don't bring back gadget input hooks
  (`SCR_GadgetManagerComponent`); fire, aim and reload come through the weapon.
- **New input actions** go in an override of `Configs/System/chimeraInputCommon.conf` (PR 17 does this for the focus
  button), with a gamepad binding as well as keyboard and mouse. Check vanilla action names in the vanilla config; don't guess them.
- **Don't invent GUIDs.** Vanilla prefab and resource GUIDs come from
  [Arma-Reforger-Samples](https://github.com/BohemiaInteractive/Arma-Reforger-Samples); vanilla script APIs from
  [Arma-Reforger-Script-Diff](https://github.com/BohemiaInteractive/Arma-Reforger-Script-Diff) (clone shallow). For
  new resources of your own, register them in Workbench (or with `WP_RegisterResourcesPlugin` from the command line)
  so the `.meta` and GUID are real.
- **Art goes through the asset pipeline** ([docs/ASSET_PIPELINE.md](docs/ASSET_PIPELINE.md)). Run
  `tools/blender/wp_asset_check.py` on a model before you push it and `tools/check_assets.py` before every PR that
  touches resources; the Asset check workflow runs both. On the PC, import with `tools/ingest.ps1`, not by hand. An
  FBX with animation takes imports as an empty model with no error, and an `.emat` that names a texture by path
  without its `{GUID}` renders black.
- **Every `.meta` lists all six platform configurations**: PC, XBOX_ONE, XBOX_SERIES, PS4, PS5, HEADLESS. A PC-only
  `.meta` breaks the mod on console and dedicated servers.
- **`System.MakeScreenshot` always appends `.bmp`.** Pass the path without an extension (`.../raw` writes
  `raw.bmp`); `raw.bmp` writes `raw.bmp.bmp`. The file lands a frame or two later, so wait for it to exist and stop
  growing. In a window, `System.GetNativeResolution` reports the monitor, not the screenshot: read the size from the
  BMP header.
- **`SCR_HUDManagerComponent.SetVisible(false)` doesn't hide everything.** Hints (`SCR_HintManagerComponent`), menus
  such as the Game Master editor and other mods' widgets stay on screen and end up in a screenshot. To clear the screen,
  hide the visible children of `GetGame().GetWorkspace()` and show only those again (`WP_CaptureService.HideOverlay`),
  **except the world view** (the top-level `RenderTargetWidget`): hiding it freezes the presented frame, so the screenshot
  grabs the last frame with all the UI on it. Hiding the workspace itself crashes the game.
  The Game Master editor fades its panels by opacity, so also call `SCR_MenuEditorComponent.SetVisible(false, true)`.
  A widget hidden this frame can still be in a screenshot taken a few frames later. World frame numbers run faster
  than rendered frames, so wait in ticks and milliseconds too (`m_iCaptureHideMs`).
- **`FileHandle.ReadArray(arr, elementSize, count)` returns bytes read, not elements.** With 4-byte ints, a full read
  returns `count * 4`.
- **Script can't read pixels from memory.** `PixelRawData` and `ScreenshotTextureData` are opaque; go through the
  BMP file (`Capture/WP_BmpReader`). `Math.Min`/`Max` are float-only; compare ints by hand.
- **`LineDrawCommand.m_fOutlineWidth` paints over the line**, so a white line with a black outline came out solid black. For a dark edge, draw a second, wider line in the edge colour first, then the line on top (`WP_Viewfinder.AddLine`).
- UI is built from script widgets (`CanvasWidget` + `FrameSlot`), with no `.layout` files, so it needs no Workbench GUIDs.
  Keep it that way unless the UI owner decides otherwise.

## 6. Server-authoritative and console-safe

From the plan; these are not up for negotiation in a PR.

- **The server owns the game.** Validation, snapshot, scoring, filing, the gallery, the front page and votes all run on
  the server. Guard server code with `!Replication.IsRunning() || Replication.IsServer()` like the existing modules.
- **Never trust the client.** The client sends the camera transform and its settings in one `WP_ShutterRequest`; the
  server re-derives lens, ISO, exposure and focus itself and checks rate, reach, FOV and frames left. The only
  documented exception is focus while reframing (`m_bTrustClientFocus`). Don't add more without saying why in the PR.
- **Scoring never reads pixels.** It works from game state at the shutter, so it stays cheap, deterministic and the
  same on every platform. Real images are an optional PC-first extra: everything must still work with no image
  (captioned frame fallback).
- **RPCs** from client to server go through `SCR_PlayerController` in `Network/` (the player owns it). Keep RPC
  payloads small and rate-limited.
- **It must run on a dedicated server.** No UI or rendering calls on the server path, no hooks that only fire on a
  listen host. Nothing has been tested with two clients on a dedicated server yet, so call out MP risks in the PR.
- **Console-safe.** No PC-only APIs or dependencies in gameplay code, every control has a gamepad binding, and text
  entry must work with a console keyboard, with a setting to switch free text off. Gameplay never depends on a client
  writing files; server data goes to `$profile:`.
- Runs alongside Conflict and Game Master; don't replace or override a whole game mode.

## 7. Design rules

- **Original designs, parody names allowed.** Cameras, lenses, film stock, news outlets and kit can have invented names
  or parody/homage names that nod at a real brand, the way many Arma mods do. A parody name must be **clearly distinct**:
  - **Not a near-copy of the name.** No one- or two-letter changes, swapped vowels, added or dropped letters, or
    sound-alikes of a single word (`Nikkon`, `Kanon`, `Leika`, `Kodac`). Simon has judged PR 19's `Asaka Pentra` as
    distinct enough, so use that as the guide for how close a nod can be.
  - **No real logos, badges or trade dress.** Don't copy or echo a brand's logo, badge shape, wordmark lettering,
    signature colours or label layout (a parody name inside the real maker's badge still reads as the real brand).
    Design your own badge and type.
  - **Nothing a player could mistake for the real thing.** The test: someone who knows the real brand should get the
    joke or the nod, and nobody should think it's the real product, a licensed one or a real model number.
  - **No real model numbers** paired with a parody name, and no real slogans.
  - Good: a fresh name that only hints at the era or type (`Kestrel KX-2`, `Morrow Optical`, `The Frontline Courier`),
    or a pun that changes the whole word so it is plainly a joke. When in doubt, invent a name instead, and say in the
    PR which real brand a parody name nods at so Simon can judge it.
  - Real people's names and real news mastheads stay out entirely.
- **Don't copy code from other mods.** Reading how another mod solves something is fine; copying its code is not
  (Hubert Photo Reporter's licence forbids it).
- **XP, supply and Public Support rewards are paused** (Simon, 10 Dec 2026) until the photo loop works and is fun:
  shoot, file at the press point, review the contact sheet, pick selects, front page. Don't build or wire rewards
  until Simon lifts this.
- Prototype flags `m_bShowScoreOnShutter` and `m_bSpawnRollWhenOutOfFilm` default to on for testing. Don't build
  features that depend on them staying on.
- If a design question changes what the player experiences and Simon hasn't answered it, pick the simplest option,
  say so in the PR, and keep it behind a `WP_Settings` lever.
