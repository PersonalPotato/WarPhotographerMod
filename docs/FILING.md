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
7. The filer gets a hint with the count, the average score and the best photo's breakdown.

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

## Not done yet

- Real meshes: the roll uses the binocular mesh as a placeholder, and the press point prefab has no mesh or
  collision. Put `WP_PressPointComponent` and the action on a tent or radio table prefab, or add a mesh to it.
- Game Master placement (`SCR_EditableEntityComponent` on the press point).
- Spare bodies at the press point, confiscating film, faction rules on who may file where.
- The camera's frame counter and reload move onto the roll in the camera PR.
