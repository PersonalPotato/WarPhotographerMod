# Capture: real photo images

Owned by the Capture module (`scripts/Game/WarPhotographer/Capture/`). Full plan:
[War Photographer: real photo capture plan](https://claude.ai/artifact/GFpfT3jnWSAQbeRbWCdK9f).

Real images are an optional, PC-first extra. Scoring, filing, the contact sheet and the front page all work without
them (captioned frame). Capture runs only on the photographer's own machine, never on a dedicated server.

## How a photo is made

1. `System.MakeScreenshot` writes a full-screen BMP to `m_sCaptureFolder`. The file appears a few frames after the
   call, so capture waits until it exists and its size stops changing. Script can't read pixels any other way:
   `PixelRawData` and `ScreenshotTextureData` are opaque.
2. `WP_BmpReader` reads it a row at a time (24- or 32-bit, either row order) as `0xRRGGBB` ints.
3. `WP_ImageScaleJob` crops the film frame and box-filters it down to `m_iPhotoWidth` x `m_iPhotoHeight` (960x640,
   3:2), a few rows per frame within `m_iCaptureSliceMs`.
4. `WP_DdsWriteJob` writes a DDS: BC1 (DXT1, 300 KB at 960x640) or uncompressed RGBA (2.4 MB), also time-sliced.
5. UI shows it with `ImageWidget.LoadImageTexture(0, path, true, true)` through `WP_PhotoThumbnail.Register`.

Not built yet: the shutter hook, hiding the HUD and viewfinder for the grab, the viewfinder's own frame rectangle,
portrait, uploads and the front page push. See the plan's build steps.

## Format test (`-wpCaptureSpike`)

`WP_CaptureSpike` (diag builds only) runs steps 1 to 4 once, writes `spike_bc1.dds`, `spike_rgba.dds` and
`spike_bc1_512.dds`, loads each into an `ImageWidget`, and screenshots the result to `spike_shown.bmp`, all in
`$profile:WarPhotographer/capture/spike/`.

```
powershell -ExecutionPolicy Bypass -File "<worktree>\tools\run_playtest.ps1" -CaptureSpike
```

Read the `CAPTURESPIKE PASS/FAIL/TIME` lines in the newest `console.log`, then look at `spike_shown.bmp`: three
pictures of the starting view, right way up, with natural colours (red and blue not swapped). If the BC1 files load,
BC1 is the format for storing, sending and showing photos. If only RGBA loads, the plan falls back to sending a
compressed copy and writing RGBA on each machine.
