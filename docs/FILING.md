# Filing: film rolls, press points, gallery

Owned by the Filing module (`scripts/Game/WarPhotographer/Filing/`).

## How a photo travels

1. `WP_PhotoService.HandleShutter` scores the photo and calls `WP_PhotoStore.AddUnfiled`.
2. The record goes onto the roll in the photographer's camera. Rolls (`WP_FilmRollComponent`, `WP_FilmRoll.et`) are
   inventory items in one of three states: **fresh** (spare), **loaded** (in the camera, replicated `m_bLoaded` flag)
   or **exposed** (has photos, out of the camera). If nothing is loaded, a fresh roll is loaded. If there is no spare
   either, a roll is spawned while `m_bSpawnRollWhenOutOfFilm` is on (prototype default).
3. The camera's reload calls `WP_PhotoStore.LoadFreshRoll(character)` on the server: the old roll becomes exposed
   and stays in the inventory, and a spare is loaded. `UnloadRoll` takes a part-shot roll out early.
4. If the carrier dies, every roll with photos (the loaded one too) is pulled out of the body's inventory, unloaded
   and dropped on the ground (`SCR_BaseGameMode.GetOnControllableDestroyed`). Anyone can pick it up.
5. At a press point (`WP_PressPoint.et`), the "File film" action (hold 10 s) files every roll with photos the player
   carries, whoever shot them, including the part-shot roll in the camera. Filed rolls are deleted. It then tops the
   player's fresh rolls up to `m_iPressPointFreshRolls` (3) and loads one if the camera is empty, so with nothing to
   file the action reads "Collect fresh film". Photos keep the original photographer's name; `m_iFiledById` /
   `m_sFiledByName` record who carried them in.
6. `WP_GalleryManager` holds the filed photos and rewrites
   `$profile:WarPhotographer/gallery_YYYYMMDD_HHMMSS.json` after each filing (one file per session).
7. The filer gets a hint with the count, the average score and the best photo's breakdown, and their contact sheet
   opens (see below).

## Contact sheet and selects

After filing, the filer's **contact sheet** opens: every filed photo they shot or carried in this round, in shot order,
with this filing's frames marked NEW. Each frame shows its story tag, rating, caption and score breakdown. The player
picks up to `m_iMaxSelects` (5) **selects**; only selects can make the front page. "Review contact sheet" at any press
point reopens it to look again or swap picks, until the round ends.

- Server: `WP_PictureDesk` (Filing) owns the rules and stores the pick on the gallery record (`m_iSelectedById`, also
  in the gallery JSON). The client only asks (`SCR_PlayerController.WP_SendSelect`) and marks a frame once the server
  answers (`WP_SendSelectResult`).
- Rules: the photo is on the player's sheet; they stand within `m_fContactSheetRange` of a press point; one holder per
  photo (if a teammate carried your roll in, whoever picks first holds it); no repeat frames; at most `m_iMaxSelects`.
- Transport: the sheet goes as `WP_ContactSheet` wire parts of `m_iContactSheetFramesPerPart` frames
  (`WP_SendContactSheetPart`), so 100 frames never make one huge RPC.
- Screen: `WP_ContactSheetUI` (UI), menu actions only, so it works on a controller: browse with MenuLeft/Right/Up/Down,
  page with MenuTabLeft/Right, pick or drop with MenuSelect, done with MenuBack. Character controls are off while it
  is open; it closes on death and when the front page appears.
- Front page: `WP_FrontPageDesk` composes from `WP_PictureDesk.GetFrontPageCandidates`: the selects, or every filed
  photo if nobody picked anything all round (so a round is never blank).
- `WP_PictureDesk.GetOnSelectChanged()` fires after every pick or drop `(record, playerId, selected)`. Capture's image
  store listens to ask the photographer's machine for the picked photo's image (see [CAPTURE](CAPTURE.md)).
- Captions: every photo gets an automatic caption at the shutter (`WP_CaptionWriter`, Scoring), built from what was in
  frame: side, role or vehicle type, how many, what was happening (firing, under fire, a blast, medics at work, a
  comrade falling, a wreck, a look into the lens) and the light (dawn, dusk, night). On the contact sheet the player
  can write their own (MenuRefresh, then type; leaving write mode keeps it). The server checks it like a pick, makes
  it one line of at most `m_iMaxCaptionLength` (100) characters, and stores it in `m_sCaption`. An empty caption goes
  back to the automatic one. The front page prints `WP_PhotoRecord.GetCaptionText()` plus grid, time and
  photographer. `m_bPlayerCaptions` turns player captions off for servers that don't want free text on the page.
  The writer's player id goes in `m_iCaptionById` (0 when the caption is cleared), so a player who blocked them sees
  the automatic caption instead (UI's `WP_UgcFilter`, see ARCHITECTURE.md, front page flow step 7).
- Thumbnails: every picture is drawn by `WP_PhotoThumbnail.Create`. Until capture exists it is a placeholder with the
  subject written in it; a capture module only has to call `WP_PhotoThumbnail.Register(photoId, path)` and both the
  contact sheet and the front page show the image.

## Hooks for other modules

- `WP_PhotoStore.Get().GetFiled()`: every photo filed this session (`array<ref WP_PhotoRecord>`).
- `WP_GalleryManager.Get().GetOnPhotosFiled()`: server invoker `(array<ref WP_PhotoRecord> records, int filedById)`,
  for Public Support, "mentioned in dispatches" and the front page.
- Camera and UI (client or server): `WP_FilmRollComponent.FindLoadedRoll(character)`, `CountFreshRolls(character)`,
  and on a roll `GetFramesLeft()`, `GetCapacity()`, `GetPhotoCount()`, `IsFresh()`, `IsLoaded()`, `IsExposed()`.
- Camera (server): `WP_PhotoStore.Get().LoadFreshRoll(character)`, `UnloadRoll(character)`.
- Loadout (server): `WP_PhotoStore.Get().GiveFreshRolls(character, count)`.
- `WP_GalleryManager.Load(path)`: read a saved gallery back.

## Settings (`WP_Settings`)

- `m_bDropRollsOnDeath` (default true)
- `m_bSpawnRollWhenOutOfFilm` (default true until Loadout gives rolls)
- `m_iPressPointFreshRolls` (default 3)
- `m_bSaveGallery` (default true)
- `m_sGalleryFolder` (default `$profile:WarPhotographer`)
- `m_iMaxSelects` (5), `m_bFrontPageSelectsOnly` (true), `m_bOpenContactSheetOnFiling` (true),
  `m_bContactSheetShowScores` (true; off makes picking a judgement call), `m_fContactSheetRange` (8 m),
  `m_bAllowRepeatSelects` (false), `m_iContactSheetFramesPerPart` (8), `m_bPlayerCaptions` (true),
  `m_iMaxCaptionLength` (100)

## Not done yet

- Real meshes: the roll uses the binocular mesh as a placeholder, and the press point prefab has no mesh or
  collision. Put `WP_PressPointComponent` and the action on a tent or radio table prefab, or add a mesh to it.
- Game Master placement (`SCR_EditableEntityComponent` on the press point).
- Spare bodies at the press point, confiscating film, faction rules on who may file where.
- The camera's frame counter and reload move onto the roll in the camera PR.
