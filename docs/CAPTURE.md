# Capture: real photo images

Owned by the Capture module (`scripts/Game/WarPhotographer/Capture/`). Full plan:
[War Photographer: real photo capture plan](https://claude.ai/artifact/GFpfT3jnWSAQbeRbWCdK9f).

Real images are an optional, PC-first extra. Scoring, filing, the contact sheet and the front page all work without
them (captioned frame). Capture runs only on the photographer's own machine, never on a dedicated server.

## How a photo is made

`WP_CameraComponent` calls `WP_CaptureService.Get().Capture(portrait)` in the frame the shutter reads the camera
transform, so the picture and the score describe the same instant. It returns this machine's shot id, or -1 if no
image will be made.

1. Hide the viewfinder overlay (`WP_Viewfinder.SetHiddenForCapture`), the game HUD and, with
   `m_bCaptureHideAllUi` (on by default), every other visible top-level widget in the workspace except the world view (a `RenderTargetWidget`;
   hiding it freezes the presented frame with the UI on it): the hint box with the
   last shot's score, the Game Master editor, other mods' UI. The Game Master editor fades its panels by opacity, so
   its own instant hide (`SCR_MenuEditorComponent.SetVisible(false, true)`) is used as well. Only what the grab hid
   is shown again. The photo look (exposure,
   depth of field, blur, grain) is post-process on the main camera, so it stays in the picture.
2. After a wait (`m_iCaptureHideFrames` world frames, `m_iCaptureHideTicks` ticks and `m_iCaptureHideMs`, capped at
   `m_iCaptureHideMaxMs`; launch parameters `-wpCaptureHideMs=` etc. override them; a widget hidden this frame can
   still be in a grab taken soon after), hiding
   anything that showed itself meanwhile, `System.MakeScreenshot` writes `shots/raw_<shotId>.bmp` (pass the path without `.bmp`: the engine
   always appends it). Wait until the file exists and its size stops changing (`m_iCaptureFileWaitMs`), then bring
   the overlay and HUD back: 4 to 6 frames in all. The viewfinder's shutter blackout plays after this, never during
   it (see [VIEWFINDER](VIEWFINDER.md)). Script can't read pixels any other
   way: `PixelRawData` and `ScreenshotTextureData` are opaque.
3. In the background, `m_iCaptureSliceMs` per frame, one shot at a time (`m_iCaptureQueueMax` waiting):
   `WP_BmpReader` reads the BMP, `WP_ImageScaleJob` crops `WP_FilmFrame.GetRect(portrait, bmpW, bmpH)` (exactly the
   viewfinder's frame lines) and shrinks it to `m_iPhotoWidth` x `m_iPhotoHeight` (960x640, or 640x960 portrait),
   averaging `m_iCaptureSamples`^2 source pixels per output pixel. `WP_DdsWriteJob` writes `shots/<shotId>.dds` as
   BC1 (about 300 KB), then a `<shotId>.done` marker, and the raw BMP is deleted.
4. `GetOnShotReady()` fires with `(shotId, path)`. UI shows the file with
   `ImageWidget.LoadImageTexture(0, path, true, true)` once it is registered against a photo id.

If a screenshot never appears (a platform that can't write files), capture switches itself off for the session and
every photo keeps its captioned frame. Capture never runs on a headless server. Files from the last session are
deleted at start, because shot ids restart.

## Matching an image to its photo

The shot id rides to the server in `WP_ShutterRequest.m_iClientShotId` and is kept on `WP_PhotoRecord.m_iClientShotId`.
The shutter result (`WP_SendShutterResult`) brings back the photo id with it, and Network passes both to
`WP_CaptureService.LinkShot(shotId, photoId)`. Whichever comes second, the server's answer or the finished file,
registers the image: `WP_PhotoThumbnail.Register(photoId, path)`. From then on the photographer's own contact sheet
and front page show the real picture. A refused shot (photo id 0) has its image deleted.

Not built yet: uploads of picks and carried rolls, and the front page push to other players. See the plan's build steps.

## Uploads: picked photos to the server

Only selects travel, and only from the photographer's own machine, which has the shot (`WP_ImageUploader` on the
client, `WP_ImageStore` on the server).

1. A pick on the contact sheet fires `WP_PictureDesk.GetOnSelectChanged()` (Filing). If `m_bPhotoImages` is on, the
   photo had an image taken (`m_iClientShotId` > 0) and its photographer is still connected, the store asks that
   player's machine for it: `WP_RequestImage(photoId, m_iWireImageLongSide)` (Network). A carried roll's pick still
   asks the photographer, not the picker.
2. The photographer's machine finds the shot (`WP_CaptureService.GetShotOfPhoto`), waits for it if it is still being
   processed (up to `m_iImageUploadWaitMs`), decodes the stored 960x640 BC1 (`WP_DdsReadJob`), shrinks it to 720x480
   (480x720 portrait, `WP_ImageShrinkJob`) and writes `shots/<shotId>_w720.dds`. All time-sliced at
   `m_iCaptureSliceMs`. A second request for the same size resends that file.
3. It sends the file as `m_iImagePartInts` ints a part (8 KB) with `WP_SendImagePart`, paced to
   `m_iImageUploadBytesPerSec` (64 KB/s, so a 170 KB photo takes about 3 s). No image on this machine: one part with
   `partCount` 0, so the server stops waiting.
4. The server accepts parts only from the player it asked, for a photo that is still a select, in order, within
   `m_iMaxImageBytes` and at most twice the upload rate (counted over 5 s). Part 0 must be a BC1 DDS header no larger
   than `m_iMaxImageSide`; the whole file must match the size its header gives and the checksum. Anything else ends
   the upload and tells the photographer to stop.
5. A dropped select cancels its upload (`WP_RequestImage(photoId, 0)`). An upload with no part for
   `m_iImageUploadTimeoutMs`, or whose photographer left, is dropped; that photo uses the fallback.
6. Complete images stay in server memory up to `m_iImageCacheMaxBytes` (32 MB), dropping images of photos that are no
   longer selects first, then the oldest. `GetOnImageReady()` fires for each; step 5 (front page images) pushes from
   there.

Host settings: `m_bKeepImages` (off by default) also writes each image to
`$profile:WarPhotographer/images/<session>_<photoId>.dds`, and at startup deletes kept images older than
`m_iImageRetentionDays` (14; 0 keeps them). `m_bPhotoImages` off turns real images off for the server.

Self-test checks (`WP_ImageTests`, diag builds): BC1 write and read back, header refusals, wire sizes, retention day
maths, and the store's rules with made-up records.

## Carried rolls: thumbnails for the filer

When a teammate files your roll (`WP_GalleryManager.GetOnPhotosFiled`, filer is not the photographer), the store asks
your machine for each frame at `m_iRollThumbLongSide` (240x160, about 19 KB; `m_bRollThumbnails`). The uploader makes
them like any other copy, but a select's 720 request always goes ahead of thumbnails in its queue. Each thumbnail is
checked like an upload (no larger than asked for), relayed straight to the filer in one go
(`WP_ImagePusher.SendWhole`) and not kept on the server. A full roll takes a while on your machine (about a second a
frame), so thumbnails get a longer stall timeout (`m_iRollThumbTimeoutMs`, 3 min). If you have left, the filer sees
placeholders. With `-wpPushToSelf` (diag) your own rolls count as carried, so this can be tested on one
machine: the sheet shows the 240x160 thumbnails in place of your own frames.

The filer's contact sheet listens to `WP_PhotoThumbnail.GetOnRegistered` and redraws as frames arrive. A received
thumbnail is replaced by the 720 front page copy if that photo makes the page; never the other way round
(`WP_ImageReceiver` keeps the side it registered). The size rides on every part (`longSide` on `WP_SendImagePart`,
`WP_SendPushedImagePart` and in `WP_RequestImage`, where `-longSide` cancels one size and 0 cancels all).

## Front page push: everyone sees the pictures

At round end `WP_FrontPageDesk.Publish` sends the page text, then calls `WP_ImagePusher.Start` with the page's photo
ids in page order.

1. Every 100 ms the pusher queues a transfer for each (player, photo) pair whose image the server's store has. The
   photographer of a photo is skipped: their machine took it. A photo whose upload is still under way when the round
   ends is queued as soon as it lands.
2. Parts (`m_iImagePartInts`, 8 KB) go out with `WP_SendPushedImagePart`, round-robin over the players of the most
   urgent photo still going, so the lead reaches everyone before the supporting photos start. Budget:
   `m_iImagePushBytesPerSec` (2 MB/s) across the server, and at most `m_iImagePushPlayerBytesPerSec` (256 KB/s) to one
   player. A 5-photo page is about 850 KB a player.
3. `WP_ImageReceiver` on each machine checks the header, order and checksum, writes
   `<m_sCaptureFolder>/received/<photoId>.dds` and calls `WP_PhotoThumbnail.Register`. The open page rebuilds with the
   picture (`GetOnRegistered`). The folder is emptied when a new world starts. A machine that can't write the file
   keeps the re-shoot or captioned frame.
4. A player who connects while the page is up gets the page (`WP_FrontPageDesk.SendPageTo`) on the next tick and then
   the images.

Testing on one machine (diag builds): `-wpPushToSelf` pushes every photo to its own photographer too, and the
receiver replaces the local image with the pushed copy (log: `Image push: photo #N to player M done`, then
`Image receiver: photo #N in`). On a listen host the part goes to the receiver by a direct call, not an RPC, so this
checks the pusher, budget and receiver but not the network.

Not covered yet: a player who leaves and rejoins during the page doesn't get the images again; a supporting-photo
size smaller than the upload (`m_iWireSupportingWidth` in the plan) would need the server to re-encode, so every page
photo goes at the uploaded 720x480.

## Format test (`-wpCaptureSpike`)

`WP_CaptureSpike` (diag builds only) first tests the format: it writes `spike_bc1.dds`, `spike_rgba.dds` and
`spike_bc1_512.dds`, loads each into an `ImageWidget`, and screenshots the result to `spike_shown.bmp`, all in
`$profile:WarPhotographer/capture/spike/`. Then it takes a landscape and a portrait shot through `WP_CaptureService`,
the way the shutter does, and screenshots them side by side to `spike_service.bmp`.

```
powershell -ExecutionPolicy Bypass -File "<worktree>\tools\run_playtest.ps1" -CaptureSpike
```

Read the `CAPTURESPIKE PASS/FAIL/TIME` lines in the newest `console.log`, then look at `spike_shown.bmp`: three
pictures of the starting view, right way up, with natural colours (red and blue not swapped). If the BC1 files load,
BC1 is the format for storing, sending and showing photos. If only RGBA loads, the plan falls back to sending a
compressed copy and writing RGBA on each machine.

### Result, 10 Dec 2026 (PC, windowed 1280x720)

All checks passed: BC1 960x640, RGBA 960x640 and BC1 512x512 all load from `$profile` and show the right way up with
correct colours. **BC1 is the photo format.** Times at a 3 ms slice: screenshot to file 28 ms (2 frames); read, crop
and shrink 1.8 s (every crop pixel, before the sample cap); BC1 960x640 encode 1.1 s (307 KB); RGBA 0.15 s (2.4 MB).
