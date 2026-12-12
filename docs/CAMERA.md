# Camera: controls and exposure modes

Owned by the Camera module (`scripts/Game/WarPhotographer/Camera/`).

## Controls

The `WP_` actions are defined in `Configs/System/chimeraInputCommon.conf` (in `CharacterGeneralContext`), so players
can rebind them in the game's control settings. The camera component reads the action names from attributes, so a
prefab can point them somewhere else.

| What | Keyboard and mouse | Gamepad | When |
| --- | --- | --- | --- |
| Raise to the eye | Right mouse | LT | Camera drawn |
| Shutter | Left mouse | RT | Raised |
| Focus (hold, let go to keep it) | Middle mouse | R3 | Raised |
| Film advance lever; change film on an empty roll | R (tap) | X (tap) | Drawn |
| Change film early | R (hold) | X (hold) | Drawn |
| Exposure mode: Auto, A, S, M, then Auto | V | D-pad right | Drawn |
| Pick the value to adjust (shutter or aperture, Manual only) | N (tap) | D-pad left (tap) | Drawn |
| Change lens (next carried lens, about 3 s) | H, or hold N | Hold d-pad left | Drawn |
| Adjust the selected value | Mouse wheel | D-pad up / down | Raised |
| Turn the camera on its side (2:3 portrait) or back level (3:2) | O | Y | Raised |

Notes:

- V is the vanilla fire-mode key. The camera has one fire mode and one muzzle, so the vanilla action does nothing while
  the camera is in hand.
- The adjust actions (`WP_CameraAdjustUp/Down` on the d-pad, `WP_CameraWheelUp/Down` on the wheel) live in their own context,
  `WP_CameraRaisedContext` (Priority 45, Flags `0xa 0`, written the way vanilla writes context flags). The camera
  activates it every frame while raised. It sits above `CharacterMovementContext` (Priority 10), where vanilla binds the
  plain wheel to movement speed, so while aiming the wheel changes exposure instead.
- The focus, mode, setting and lens actions are in `WP_CameraRaisedContext` as well as `CharacterGeneralContext`.
  While aiming, vanilla `CharacterWeaponAimContext` (Priority 40) is on, and it binds middle mouse and d-pad right to
  `WeaponSwitchOptics`, R3 to `CharacterLeanToggleADSRight` and d-pad up/down to `WeaponZeroingADS`. In
  `CharacterGeneralContext` (Priority 10) alone, the camera never heard those buttons while raised (the focus button did
  nothing by hand, though the self-test, which presses it in script, passed). Priority 45 puts the camera's context above
  the aim context.
- Vanilla scope zoom is RB + d-pad up/down in the magnification context, which the camera never activates, so the plain
  d-pad here doesn't clash with it.
- The wheel has its own actions, `WP_CameraWheelUp/Down` (`Type AnalogRelative`, same context). The camera polls their
  values every frame while raised and steps once each time a value rises past 0.5, then waits for it to drop below 0.2
  before stepping again. (Action listeners didn't work for the wheel: `VALUE` stepped every frame while the value
  lingered, `DOWN` fired once per raise.) The d-pad keeps a `DOWN` listener: one step per press, no repeat when held.

- The orientation action (`WP_CameraOrientation`) is only in `WP_CameraRaisedContext`, so Y keeps its vanilla meaning
  with the camera lowered. Whether the raised context also stops the vanilla Y action while raised needs checking on the
  PC.

## Portrait

The orientation button turns the camera on its side. The frame becomes 2:3 (`WP_LensData.GetFrameAspect(true)`), and
the view gets 1.5x taller in frame size (`WP_LensData.GetFrameVerticalFov`) so the long side, now vertical, keeps the
lens's full 36 mm angle. The 50mm goes from 27.0 to 39.6 degrees tall; the short side across is the old 27.0 degrees.
The scale is on the tangent, not the angle, so it is exact for every lens (the 28mm goes from 46.4 to 65.5 degrees).

`WP_CameraComponent.IsPortrait()` tells the UI which frame to draw, and `GetOnCameraStateChanged` fires when it flips.
The shutter request carries `m_bPortrait`, and the aspect 2/3. Over the network the orientation rides on the aspect
(below 1 means portrait). The server sets the aspect again from `m_bPortrait`, checks the FOV against the portrait FOV
of the lens, and works out the lens from it. The photo record keeps `m_bPortrait` for Scoring and the UI.

## Exposure modes

| Mode | Viewfinder | Player sets | Camera sets |
| --- | --- | --- | --- |
| Auto | AUTO | nothing | shutter (hand-holdable for the lens) and aperture |
| Aperture priority | A | aperture | shutter |
| Shutter priority | S | shutter | aperture |
| Manual | M | both | nothing |

Values the camera sets are drawn dimmer in the viewfinder; the one the adjust input changes is underlined. Switching
mode keeps the exposure where it was and selects the value the new mode lets you set. In Manual, N switches between
shutter and aperture.

The server never takes the camera-set values from the client: `WP_PhotoService` rebuilds a `WP_ExposureState` from the
mode and the values the player sets in it, and solves the rest itself.

## Autofocus subject lock

While the focus button is held (or always, with `m_bAutofocusNeedsButton` off), autofocus locks on to the character or
vehicle the focus area hits. While locked, focus follows that subject (a character's chest, a vehicle's centre)
instead of whatever is in the middle of the frame, so you can lock on and reframe. The lock drops when you let go of the
focus button (the focus distance stays), lower the camera, or the subject dies, is deleted or leaves the frame.

`WP_CameraComponent.GetFocusSubject()` and `GetFocusSubjectPoint()` give the UI the subject and the world point to draw
the focus brackets at. The server doesn't know about the lock: with `m_bTrustClientFocus` on it takes the client's focus
distance, otherwise it measures the centre of the frame.

## Sounds

The shutter and the film advance lever play sounds at the camera: `SOUND_WP_SHUTTER` when the shutter fires and
`SOUND_WP_WIND` when the lever is worked (`WP_CameraComponent.PlayCameraSound`, through the prefab's
`WeaponSoundComponent`). The events are in `Sounds/WarPhotographer/Camera/WP_Camera_KE100.acp`, on the `WPN_Handling`
mixer input, heard out to about 15 m. `WP_Settings.m_bCameraSounds` turns them off.

- Only the photographer's own machine plays them. Other players hearing them needs a broadcast from the server
  (Network); not done yet.
- The samples are cut from the CC0 "SLR SFX" pack (see `Sounds/WarPhotographer/Camera/CREDITS.md`) by
  `tools/sound/prep_camera_sounds.py`. The wind-on runs 0.66 s, longer than the 0.35 s lever stroke: the ratchet
  covers the throw and the spring return lands just after the lever is back.
