# Filing: film rolls, press points, gallery

Owned by the Filing module (`scripts/Game/WarPhotographer/Filing/`).

## How a photo travels

1. `WP_PhotoService.HandleShutter` scores the photo and calls `WP_PhotoStore.AddUnfiled`.
2. The record goes onto a film roll item in the photographer's inventory (`WP_FilmRollComponent`), in this order:
   the roll they are already exposing, a fresh roll from their inventory, or a new `WP_FilmRoll.et` spawned into their
   inventory (left at their feet if there is no room).
3. If the carrier dies, every roll with photos on it is pulled out of the body's inventory and dropped on the ground
   (`SCR_BaseGameMode.GetOnControllableDestroyed`). Anyone can pick it up with the normal item pickup.
4. At a press point (`WP_PressPoint.et`), the "File film" action (hold 10 s) files every roll with photos the player
   carries, whoever shot them. The roll is used up and deleted. Photos keep the original photographer's name;
   `m_iFiledById` / `m_sFiledByName` record who carried them in.
5. `WP_GalleryManager` holds the filed photos and rewrites
   `$profile:WarPhotographer/gallery_YYYYMMDD_HHMMSS.json` after each filing (one file per session).
6. The filer gets a hint with the count, the average score and the best photo's breakdown.

## Hooks for other modules

- `WP_PhotoStore.Get().GetFiled()`: every photo filed this session (`array<ref WP_PhotoRecord>`).
- `WP_GalleryManager.Get().GetOnPhotosFiled()`: server invoker `(array<ref WP_PhotoRecord> records, int filedById)`,
  for Public Support, "mentioned in dispatches" and the front page.
- `WP_FilmRollComponent.FindRollsCarriedBy(character, outRolls)`, `IsFresh()`, `IsFull()`, `GetPhotoCount()`
  (replicated): for a camera reload or a roll counter in the UI.
- `WP_GalleryManager.Load(path)`: read a saved gallery back.

## Settings (`WP_Settings`)

- `m_bDropRollsOnDeath` (default true)
- `m_bSaveGallery` (default true)
- `m_sGalleryFolder` (default `$profile:WarPhotographer`)

## Not done yet

- Real meshes: the roll uses the binocular mesh as a placeholder, and the press point prefab has no mesh or
  collision. Put `WP_PressPointComponent` and the action on a tent or radio table prefab, or add a mesh to it.
- Game Master placement (`SCR_EditableEntityComponent` on the press point).
- Fresh rolls and spare bodies at the press point, confiscating film, faction rules on who may file where.
- The camera's frame counter (`WP_CameraComponent.m_iFramesLeft`) is still separate from the roll and never resets.
