# Photo look: exposure settings change the picture

While the camera is raised, the view looks the way the photo will come out. Code: `scripts/Game/WarPhotographer/Camera/WP_PhotoLook.c`. Materials: `UI/Materials/WarPhotographer/WP_Look_*.emat`. Tunables: the "Photo look" block in `WP_Settings`.

| Setting | What you see | How |
| --- | --- | --- |
| Exposure (shutter, aperture, ISO vs the light) | Over-exposed: brighter, highlights blow out, colour washes out. Under-exposed: darker, shadows go murky and muddy. | `BaseWorld.AdjustCameraEV` shifts the engine's own exposure by the meter's error in stops, so the tone mapper clips highlights for real. A `ColorsEffect` pass lowers saturation a little per stop (contrast changes are off: they made under-exposure milky). See "Exposure and the viewfinder overlay" below. |
| Aperture | Wide open: shallow depth of field, background (or foreground) out of focus. Stopped down: more in focus. Like a real lens, it shows most with a near subject (a soldier at 3 m at f/2 on the 50mm, or anything on the 200mm); at 15 m and beyond a 50mm stays fairly sharp. | `DepthOfFieldBokeh` pass with the lens focal length, the f-number and where the lens is focused (see Focus below). |
| Shutter speed | Slow shutter smears the picture when the camera moves (hand sway, panning, suppression shake). A still camera stays sharp. | `RotBlur` pass, power grows with shutter time. Subjects moving across a still frame are not blurred: the engine has no per-object motion blur pass to drive. Scoring still counts subject blur. |
| Film speed | ISO 100 clean, 400 light grain, 1600 heavy grain. Under-exposing adds grain. | `FilmGrain` pass. |

The exposure error is the same number the meter needle shows (`WP_Exposure.GetExposureError`), so needle centred = normal picture. Auto mode at night runs out of aperture and shutter and shows dark, as a real camera would; the scorer still gives Auto full exposure marks (follow-up for Scoring).

## Exposure and the viewfinder overlay

The look shifts the engine's own exposure (`BaseWorld.AdjustCameraEV`). An earlier PC test suggested that this also brightened the viewfinder overlay, so PR 34 tried the look's `ColorsEffect` pass instead (`m_bLookExposureInPostProcess`, now off by default). That route doesn't work. On the PC, `ColorsEffect` runs in HDR before auto exposure and its `Brightness` adds light (0 = unchanged; `Brightness 1` turned the picture white). Auto exposure then evens it out, so 2 stops under came out brighter and harsher than a correct shot. The overlay's black strips read the same (34) on every shot with that route; check them again with the camera-EV route on the current viewfinder (solid strips since PR 25).

The front-page re-shoot puts its camera in manual exposure and folds the shift into its HDR brightness when the look uses the camera EV, and leaves it to the look otherwise, so the shift is never counted twice.

## Focus

- Hold the focus button (middle mouse, right stick click; action `WP_CameraFocus` in `Configs/System/chimeraInputCommon.conf`) and the camera autofocuses on the nearest thing in the focus area in the middle of the frame (`WP_Autofocus`: five rays, so gaps between branches don't send it to the horizon), easing like a focus motor.
- Let go and the lens stays focused there, so you can focus on a subject and reframe. The shutter takes the photo at that focus.
- The first raise of a camera that has never been focused focuses once on its own.
- Viewfinder autofocus square: faint while holding focus, white while autofocus hunts, green once it locks; it follows the locked subject on screen (see VIEWFINDER.md).
- `m_bAutofocusNeedsButton = false` brings back always-on centre autofocus. The server takes the client's focus distance (`m_bTrustClientFocus`), because it can't see a focus-and-reframe; turn that off to have it measure the centre at the shutter.

## Exposure triangle

Shutter speeds run 1/8000 to 1/8, so f/2 works in full sun on ISO 100 (sunny 16: f/16 at 1/125 is f/2 at 1/8000), and a wide-open, fast shot is correctly exposed: normal brightness on screen, needle centred, full exposure marks. The meter, the look and the scorer all use `WP_Exposure.GetCameraEv` against `GetSceneEv`.

## Photo capture

- Screenshot capture (tier 1) gets the look for free, because it is drawn on the main camera. Hide the viewfinder widgets for that frame.
- Re-shoot through a `RenderTargetWidget` camera (tier 2): `new WP_PhotoLook().Apply(cameraIndex, WP_PhotoLookParams.FromRequest(request, sceneEv))`, then `Clear()` after. The front page does this for a lead photo with no image (`UI/WP_PhotoReshoot.c`). It renders the place as it is now, with the photo's settings and its exposure error at the time it was taken. The people in the shot have moved on.
- `WP_PhotoLookDriver.GetOnScreen()` gives the look currently on screen.

## Workbench checks (written without Workbench)

1. The four `.emat` files register and load (run `WP_RegisterResourcesPlugin` on them if Workbench doesn't pick them up). The material class names and parameter names are taken from other Enfusion materials, not from the Reforger material editor: `DepthOfFieldBokehEffect` (FocusDistance, FocalLength, FocalLengthNear, FStop, FStopMin, FStopMax; confirmed against vanilla `Common/Postprocess/DOF.emat`), `RotBlurEffect` (Power, MinAnglePerSec, MaxAnglePerSec, MinDepth, MaxDepth), `ColorsEffect` (Saturation, Contrast; Brightness only with `m_bLookExposureInPostProcess`), `FilmGrainEffect` (Intensity, GrainSize, NoiseMap). Fix any that the material editor names differently. A missing one logs `Photo look: ... has no parameter ...` once.
2. The grain `NoiseMap` points at `Assets/_SharedData/Noises/ST_PerlinNoise_02_NMO.edds`; swap in any vanilla noise texture if that one isn't there.
3. Post-process slots 11-14 don't clash with the world's own effects (`m_iLookPriority*`).
4. The self-test (`run_playtest.ps1 -Auto`) checks the maths and that every pass loaded, then saves `look_correct`, `look_over2`, `look_under2`, `look_wide_open`, `look_stopped_down`, `look_slow_shutter`, `look_iso1600`, `look_dof_strong` and `look_dof_slot8` screenshots (every shot except over2, under2 and slow_shutter is metered correctly; slow_shutter switches the brightness shift off because f/16 at 1/8 can't be exposed in daylight; a soldier is spawned 3 m ahead for the aperture shots) to `$profile:WarPhotographer/`. Tune `m_fLookDofScale`, `m_fLookBlurPerSixtieth` and the grain values against those.
