# KE-100 action animations: hand-off

These are the camera-handling animations, built on the approved hold poses (`../poses/`). `../make_ke100_action_txa.py`
turns the character part into `.txa` in `Anims/WarPhotographer/KE100/Actions/`, and registering those in Workbench
gives the `.anm`.

**Known gaps (11 Dec 2026):**
- **Re-exported clips.** The 28 mm and 200 mm files of `wind`, `film_out` and `film_in` were first exported with the
  scene left at frames 0-15, so they stopped partway. They were exported again from the same action .blends (which
  were complete) at the 50 mm clip lengths: wind 0-24, film_out 0-100, film_in 0-126. The 28/200 `shutter` and
  `finger_*` files are still 16 frames, but their extra frames only hold the last pose, so the converter trims them to
  the 50 mm length (the hold poses are the same for every lens).
- **Twist bones.** Frame 0 of every action has `RightArmTwist` about 16 degrees off the pose files, and the left
  forearm twist a little, while every bone position matches. A blend into the action covers it.
- **`LeftHandProp`** is never moved on the Blender rig (it stays at its rest spot, about 0.9 m from the hand), so the
  converter keys it at the in-game offset from `LeftHand` on every frame. The cassette and lens positions in these files
  are their own `object` lines, not `LeftHandProp`.
- **Camera parts and props** (lever, release, mirror, rewind knob, back, cassette, leader, lens) are not converted:
  they need their own animations on the camera model.

## Actions

| Action | Frames at 30 fps | What happens |
|---|---|---|
| `shutter` | 14 | Right index presses the release. The camera does not move. |
| `finger_out`, `finger_in` | 6 each | Right index lifts off the release (and goes back) for the advance lever. |
| `wind` | 24 | Right thumb pushes the advance lever through 135° and rides it back. |
| `film_out` | 101 | Camera down, left hand cranks the rewind knob (3 turns), pulls it up and pops the back. Then it tips the cassette out and takes it to the belt. |
| `film_in` | 127 | The cassette comes in and seats, and the knob goes down. Then the leader is drawn across to the take-up spool and tucked, the back is closed, and the camera comes back to the eye. |
| `lens` | 113 | Camera turned with the lens to the left. Left hand unlocks the lens 60°, pulls it off, and swaps it at the belt. Then it mounts the new lens, locks it 60° and goes back to the grip. |

Each action exists for every stance (`stand`, `crouch`, `prone`) and lens (`28`, `50`, `200`). Files are named
`WP_KE100_<action>_<stance>_<lens>.txt`. Frame 0 and the last frame are the approved hold pose for that stance, so the
actions blend from and to the idle hold.

## File format

The space is the same as the pose files: Blender world space of Bohemia's example character, with +X the character's
right, -Y its forward and +Z up, in metres. Matrices are 4x4, row-major, written as 16 numbers.

```
fps 30 frames N
rest <bone> <4x4>                        once per Character deform bone
frame <n>
camera <4x4>                             KE100.fbx origin (the RightHandProp item frame)
part <bone> rot|loc <value>              KE100 rig parts: AdvanceLever, ShutterRelease, Mirror, RewindKnob (rot and loc), BackDoor.
                                         rot is in radians about the bone's Y axis; loc is in mm along it
object <name> <4x4> visible 0|1          KE100_Cassette, KE100_Leader, PM<lens>_Rig (the lens origin; this matrix carries the 0.001 mm scale)
leader <x y> * 16                        leader ribbon points in the KE100_Leader object's space (a 24 mm wide strip along local Z)
<bone> <4x4>                             posed Character bones
```

The bone delta `pose @ inverse(rest)` applies directly to the game's rest skeleton, as with the poses.

## Props the game needs
- **Cassette.** A 35 mm cartridge: Ø 24.4 mm shell, 37 mm long, with a black felt lip. It's only visible during
  `film_out` and `film_in`.
- **Leader.** A ribbon from the cassette lip across the rails to the take-up spool. It's only visible in `film_in`, from
  the moment the hand takes it until the back is closed. In game it can be a skinned strip, or a few static shapes
  switched along the pull.
- **Lens.** It leaves the camera in `lens` between the unlock and the remount. The game should hide the old lens at
  the belt (around frame 56) and show the new one.

## Checks that were run
- **Contact:** no frame pushes a hand more than 6 mm deeper into the camera, lens or head than the approved hold pose
  already does.
- **Wrists:** every contact pose turns the hand toward the forearm line, with the wrist within about 22° of its rest
  bend. Elbows are placed per frame on the shoulder–wrist circle, kept low and smoothed.
- **Previews:** first-person and side videos were rendered for every stance with the 50 mm lens, and for the lens
  change with every lens. Dan has them; they are not in the repo.

## Scripts (reference only)
`anim_poses.py` (shutter, fingers, wind) and `anim_film.py` (film out/in, lens) are exec'd by `../grip_poses.py` with
`-- <stance>_<lens> anim <action>`. `export_actions.py` writes the text files from a built action .blend.
