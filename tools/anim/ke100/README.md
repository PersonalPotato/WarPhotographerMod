# KE-100 hold poses and action animations: hand-off

These are the camera-holding poses for the Asaka Pentra KE-100 (`Assets/Items/WarPhotographer/Camera_KE100/`) with the
PM28, PM50 and PM200 lenses. Dan has approved the grip and all nine stance/lens poses. **The hands are final: don't
re-solve or "improve" them.** What is left is getting them into the game, which is Simon's side.

What is in the mod (`101_FullBodyABS` profile, each `.txa` with its `.anm` built in Workbench):

| Files | What |
|---|---|
| `Anims/WarPhotographer/KE100/WP_KE100_<Stance>_<Lens>` | The nine hold poses (stance `Stand`, `Crouch`, `Prone`; lens `28`, `50`, `200`), from `make_ke100_txa.py`. |
| `Anims/WarPhotographer/KE100/Actions/WP_KE100_<Action>_<Stance>_<Lens>` | 63 action clips: `Shutter`, `Wind`, `FingerOut`, `FingerIn`, `FilmOut`, `FilmIn` and `Lens` for every stance and lens, from `make_ke100_action_txa.py`. Each starts and ends on its hold pose. See `actions/README.md`. |

Nothing plays them yet: `WP_Camera_Player.asi` still uses the FaceADS poses (Simon's side). This folder holds the pose
and action data, the rules behind it and the scripts that made it.

`LeftHandProp` (where a left-hand item hangs) is not animated on the Blender rig, so both converters key it at the
in-game offset from `LeftHand`, read from the FaceADS poses (the same as the vanilla M9 grip). It sits in the left palm
on every frame of every pose and clip.

## What's here

| Path | What it is |
|---|---|
| `actions/` | The action animations (shutter, wind, finger moves, film out/in with leader pull, lens change) for every stance and lens, as per-frame data. See `actions/README.md`. |
| `poses/WP_KE100_<stance>_<lens>.txt` | The nine poses as bone matrices (format below). Stances `stand`, `crouch`, `prone`; lenses `28`, `50`, `200`. |
| `previews/pose_<stance>_<lens>.jpg` | Render of each pose from five angles (front, right, back, below, full body). Use these to check an import. |
| `GRIP_RULES.md` | How people actually hold an SLR, and the rules the poses follow: finger angles, joint limits, per-lens left hand, gameplay rules. |
| `grip_v1_rig.json` | The approved hand state: both hand IK controls in camera space, plus every finger control's local rotation, on Bohemia's Rigify example rig. |
| `make_ke100_action_txa.py` | Writes the action `.txa` files from `actions/` into `Anims/WarPhotographer/KE100/Actions/` (`WP_KE100_<Action>_<Stance>_<Lens>.txa`): the same maths per frame, character only. It trims held padding frames, and skips any clip shorter than its 50 mm version (an export that was cut off). |
| `make_ke100_txa.py` | Writes the nine `.txa` files from `poses/`, the same maths as the Enfusion Blender Tools and Workbench's TxaExporter, no Workbench needed. `--check` rebuilds a FaceADS `.txa` from `WP_AnimExportData.c` to prove the converter matches Workbench. |
| `grip_lab.py`, `grip_poses.py` | The Blender 4.2 scripts that built and rendered the poses. For reference only. They need Bohemia's `Character_AnimationRig_Example.blend` and `Handgun_M9.blend` (Arma Reforger Tools sample data) plus our camera source .blends, none of which are in this repo. You don't need to run them. |

## Pose file format

Plain text, one line per item, Blender world space of Bohemia's example character in its rest position:
**+X = character's right, -Y = character's forward, +Z = up, metres.** Matrices are 4x4, row-major, written as 16
numbers. The translation is in the last column (`m[0][3] m[1][3] m[2][3]`).

```
camera <16>                      KE100.fbx model origin (the RightHandProp item frame) in world space
<bone> pose <16> rest <16>       each deform bone of the Character skeleton: posed, then rest, world space
```

- Bone names are the Enfusion character skeleton names (`Hips`, `Spine1`, `RightHand`, `RightHandIndex2`, `RightHandProp`, ...)
  as they appear in Bohemia's example rig.
- Bone axes are Blender's (bone Y along the bone) as imported from Bohemia's FBX. The `rest` matrix is there so you
  don't need to know that convention: the rest-to-pose delta of each bone, `pose @ inverse(rest)`, applies directly to
  the game's own rest skeleton.
- Converting a world-space point to Enfusion model space (x right, y up, z forward): `(x, y, z)_E = (x_B, z_B, -y_B)`.
- The camera matrix uses the same item frame as `tools/anim/make_face_pose.py`: eyepiece at `(0, 0.0105, -0.090)` in
  Enfusion camera space (`EYEPIECE`), 30 mm in front of the right eye bone (`EYE_GAP`).

## How the poses were made

- **Body:** taken from Bohemia's sample actions on the example rig: standing from `p_m9_ik`, crouching from
  `p_pst_M9_weapon_inspection_cro_right_loop`, prone from `p_pst_M9_weapon_inspection_pne_right_loop`. Arm, hand and
  prop controls were removed from those actions. The camera's eyepiece is placed 30 mm in front of the right eye.
- **Right hand:** holds the right end like a handle. Thumb on the back plate right of the eyepiece, index pad on the
  shutter button, middle finger on the front plate, ring and pinky curled under. It was contact-solved against the
  camera mesh: no finger is more than about 1 mm into the body.
- **Left hand:** palm up under the lens, with thumb and index on the focus ring.
- **Elbows:** set per stance (a pole vector), because prone and crouched arms can't flare the way standing ones do.
  The hands themselves are an exact copy across stances: the same hand-to-camera transform and finger rotations, 0.00 mm
  apart.

## How it should go into the game (suggested; Simon's call)

1. **Hold poses → `.anm`.** *Done: see the table at the top.* One full-body pose per stance and lens, through `WP_ExportAnimPlugin` with the
   `101_FullBodyABS` profile, the same way `WP_Camera_FaceADS_Idle/Cro/Pne` were made. Name them
   `WP_KE100_<Stance>_<Lens>` so the existing FaceADS files stay untouched. Converting these dumps into
   `WP_AnimExportData` channels should be a small change to `make_face_pose.py`'s output stage: the key is the posed
   matrix in model space, the diff is the base pose.
2. **IK pose (`501_IK`).** Use `stand_50`: the camera relative to `RightHand`, and the left hand relative to the camera.
   That replaces the M9-derived grip in `WP_Camera_IK`. The hand shape is the same in every stance, so one IK pose
   covers them all.
3. **Per-lens poses.** Only the left hand changes with the lens. Either pick the pose by the mounted lens, or keep the
   50 mm pose for all three for now (see the caveats).
4. **Fingers** live in the full-body pose. If the IK pose or the animation graph overrides finger bones, the grip will
   fall apart: the index has to stay on the shutter.

## Caveats (honest list)

- **28 mm and 200 mm use the 50 mm left hand.** Dan approved that for now. The 200 mm should later move the left palm
  forward under the barrel (GRIP_RULES.md, section C).
- **Crouch and prone** report the right forearm or sleeve up to 17 mm (crouch) and 31 mm (prone) inside the
  head-and-camera volume. The hands match standing exactly, so this is most likely the sleeve against the tilted head in
  those base poses. Check in game. If it shows, lower the elbow (the pole vector) rather than touching the hands.
- **Action animations are character only.** The camera's moving parts (shutter release, mirror, rewind knob, back door;
  the advance lever is driven in script by `Camera/WP_AdvanceLever.c`), the cassette, the film leader and the lens
  hand-off are in `actions/` as data but are not animated in game yet.
- The prone aim-offset correction in `make_face_pose.py` (`AIM_OFF`) was measured for the pistol-based pose. Re-measure
  it with the self-test pose check once these are in.
