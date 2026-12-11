# War Photographer: code layout

All script lives under `scripts/Game/WarPhotographer/`, one folder per module. Each module has one owner at a time so parallel work doesn't collide. Every class is prefixed `WP_`.

| Module | Folder | Owns | Talks to |
| --- | --- | --- | --- |
| Core | `Core/` | Shared enums (`WP_Types`), settings, logging, data records (`WP_ShutterRequest`, `WP_PhotoRecord`), and `WP_PhotoService`, the server-side seam that runs a shutter press through the other modules | everything |
| Camera | `Camera/` | `WP_CameraComponent` (gadget, shutter input, exposure settings, autofocus), `WP_LensData` | Network (sends requests) |
| Network | `Network/` | `modded class SCR_PlayerController`: the shutter RPC to the server and the result RPC back to the owner. Transport only | Core, UI |
| Snapshot | `Snapshot/` | `WP_SnapshotBuilder` (frustum, bone raycasts), `WP_Snapshot`, `WP_EventBuffer` (rolling event log) | Scoring reads its output |
| Scoring | `Scoring/` | `WP_PhotoScorer`: category scores, weights, story tags, anti-exploit rules | reads Snapshot, writes `WP_PhotoRecord` |
| Filing | `Filing/` | `WP_PhotoStore` (prototype stand-in), then film roll item, press point, gallery, Public Support, JSON persistence | Core |
| Loadout | `Loadout/` | Press role: vest, loadout prefab, arsenal entries, roll and lens items, spare bodies | Camera, Filing prefabs |
| UI | `UI/` | `WP_PhotoFeedback` (prototype hint), then viewfinder overlay, meter needle, gallery, front page | Network calls into it |
| GameMode | `GameMode/` | Round-level server logic: `WP_FrontPageDesk` sends the front page to every player at round end and collects their votes | UI (page data), Filing (gallery), Network |
| Capture | `Capture/` | Real photo images on the photographer's machine: screenshot, crop to the film frame, shrink, encode to DDS; picked photos upload to the server's image store (see [CAPTURE](CAPTURE.md)). Client-only, optional: nothing in scoring or filing waits on it | UI (`WP_PhotoThumbnail.Register`), Camera |
| Debug | `Debug/` | `WP_SelfTest`, the automated in-game smoke test (diag builds and `-wpSelfTest` only) | calls each module's own test file |

Prefabs live under `Prefabs/Items/WarPhotographer/`.

## Shutter flow

1. `WP_CameraComponent.ActivateAction` (gadget fire input while raised) waits the shutter lag, reads the rendered camera transform and FOV, autofocuses on the centre, builds a `WP_ShutterRequest`. `WP_CaptureService.Capture` takes the real image on the photographer's machine in the same frame (Capture, optional).
2. `SCR_PlayerController.WP_SendShutter` sends it to the server (or calls straight through in single player / on a listen host).
3. `WP_PhotoService.HandleShutter` validates (rate limit, camera held, camera near eyes, FOV within the lens range, frames left).
4. `WP_SnapshotBuilder.Build` → `WP_PhotoScorer.Score` → `WP_PhotoStore.AddUnfiled`.
5. `SCR_PlayerController.WP_SendShutterResult` → `WP_PhotoFeedback.ShowShutterResult` on the photographer's client.

## Contact sheet flow

1. Server: `WP_PressPointComponent.FileFilm` files the rolls, then `WP_PictureDesk.SendSheet` sends the filer their contact sheet in parts (`SCR_PlayerController.WP_SendContactSheetPart`). "Review contact sheet" at a press point does the same later.
2. Client: `WP_ContactSheetUI.ReceivePart` reassembles the `WP_ContactSheet` and opens the screen.
3. A pick or drop goes to the server with `WP_SendSelect`; `WP_PictureDesk.HandleSelect` applies the rules, writes `m_iSelectedById` on the gallery record and answers with `WP_SendSelectResult`.

## Front page flow

1. Server: `WP_FrontPageDesk` listens to `SCR_BaseGameMode.GetOnGameModeEnd` (hooked from `WP_PhotoStore.EnsureHooked`, so it runs on dedicated servers too).
2. At round end it composes the page from the selects (`WP_PictureDesk.GetFrontPageCandidates`, then `WP_FrontPage.Compose`) and calls `SCR_PlayerController.WP_SendFrontPage` for every connected player.
3. Each client shows it through `WP_FrontPageUI.ShowFromWire`. Single player and a listen host take the same path without the RPC.
4. A vote goes back with `SCR_PlayerController.WP_SendFrontPageVote` to `WP_FrontPageDesk.HandleVote`: one vote per player, and the counts are saved on the gallery records (`m_iFrontPageVotes`).
5. Pictures: each photo shows its captured image if this machine has one (`WP_PhotoThumbnail`). If the lead photo has none, it shows a captioned frame, or, with `m_bFrontPageReshoot` on, `WP_PhotoReshoot` renders the spot it was taken from, live, on its own render camera (`m_iFrontPageReshootCamera`) with the photo's lens and `WP_PhotoLook`. The page carries the camera position, angles, lens and exposure for this (wire `WPFP3` and later). When an image arrives (`WP_PhotoThumbnail.GetOnRegistered`) the page rebuilds in place, keeping focus and vote. Lever: `m_bFrontPageReshoot`, off by default (Simon prefers the captioned frame until the screenshot arrives).
6. Real images (Capture): right after the page text, `WP_ImagePusher` streams the page's photos from the server's image store (picked photos were uploaded when picked) to every player, lead first, within `m_iImagePushBytesPerSec`. Each client's `WP_ImageReceiver` writes the file and calls `WP_PhotoThumbnail.Register`, which swaps the picture in. Players who connect while the page is up get the page (`WP_FrontPageDesk.SendPageTo`) and then the images.
7. Blocked players and the UGC privilege (UI, `WP_UgcFilter`): a photo's image and a typed caption are user-generated content. Before a page or contact sheet is shown, each client hides another player's image (captioned frame instead) and typed caption (automatic caption instead) when this player lacks `SocialComponent.IsPrivilegedTo(EUserInteraction.UserGeneratedContent)` or the author is restricted (`SocialComponent.IsRestricted(authorId, ...)`, for example blocked), the same rule vanilla applies to map markers. Your own photos and captions always show. The page wire (`WPFP4`) and contact sheet lines carry the photographer's player id, the caption author (`WP_PhotoRecord.m_iCaptionById`, set by `WP_PictureDesk.ApplyCaption`) and the automatic caption. Lever: `m_bHideBlockedUgc`.

## Rules for parallel work

The full rules for agents (git, the shared PC checkout, testing, Enforce Script gotchas) are in [AGENTS.md](../AGENTS.md).

- Stay inside your module's folder. If you need a change in another module, keep it to a small, named API addition and say so in the PR.
- `Core/WP_Types.c` and `Core/WP_PhotoRecord.c` are shared: add fields and enum values at the end, don't rename or reorder.
- Keep each `modded class` thin and in the module that owns the behaviour (today Network, Snapshot, Loadout and Debug).
- Tunables go in `WP_Settings`, not as literals in module code.
- Singletons reset themselves when the world changes, because statics survive between Workbench play sessions.

## Testing in single player

Open a world in Workbench (for example a Game Master or Conflict test world), place `Prefabs/Items/WarPhotographer/WP_Camera_SLR.et` near the player or in an arsenal, play, pick it up, equip it, raise it (right mouse) and fire (left mouse). Score breakdowns print in the hint box and in the Workbench log with the `[WarPhotographer]` prefix. Deaths of AI are recorded as events, so shooting a firefight scores Moment.
