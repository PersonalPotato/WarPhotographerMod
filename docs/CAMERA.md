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
