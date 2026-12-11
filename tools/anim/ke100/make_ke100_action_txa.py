"""Turns the KE-100 action animations (actions/WP_KE100_<action>_<stance>_<lens>.txt) into .txa animations.

Same conversion as make_ke100_txa.py (see there), once per frame: Blender world matrices go to Enfusion space, the
pose turns 180 degrees about up, and each node's key is written relative to its parent in the 101_FullBodyABS
hierarchy read from Simon's WP_Camera_FaceADS_<stance>.txa. Collision and LeftHandProp keep their FaceADS (in-game)
keys on every frame, so LeftHandProp stays in the left palm (see GAME_KEYS in make_ke100_txa.py).

Only the character is converted. The camera's own moving parts (lever, release, mirror, rewind knob, back), the
cassette, the leader and the lens hand-off are in the text files too, but need their own animations on the camera
model; they are not written here.

Some exports have a fixed 16-frame range instead of the action's length. When the file is longer than the 50 mm
version of the same action and its extra frames only hold the last pose, they are trimmed. When it is shorter, the
action is cut off and the file is skipped (reported as SKIP): it has to be exported again.

Usage (from the repo root; any Python 3):
  python tools/anim/ke100/make_ke100_action_txa.py   writes Anims/WarPhotographer/KE100/Actions/WP_KE100_<Action>_<Stance>_<Lens>.txa
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_ke100_txa import ANIMS, IDENTITY, LENSES, ROOT, STANCES, fmt, game_keys, local_keys, parse_txa  # noqa: E402

ACTIONS = {"shutter": "Shutter", "wind": "Wind", "finger_out": "FingerOut", "finger_in": "FingerIn",
           "film_out": "FilmOut", "film_in": "FilmIn", "lens": "Lens"}
SRC = os.path.join(ROOT, "tools", "anim", "ke100", "actions")
OUT = os.path.join(ANIMS, "KE100", "Actions")
HOLD_MM = 0.05  # a frame within this of the one before it only holds the pose


def to_enfusion(m):
    swap = [0, 2, 1, 3]
    t = [0.0] * 16
    for i in range(4):
        for j in range(4):
            t[j * 4 + i] = m[swap[i] * 4 + swap[j]]  # (C M C^-1)^T, C swaps Y and Z
    for i in (0, 4, 8, 12):  # turn 180 degrees about up: negate X and Z
        t[i] = -t[i]
        t[i + 2] = -t[i + 2]
    return t


def read_action(path):
    """fps and a list of frames: name -> Enfusion model-space matrix (row-vector, 16 floats)."""
    fps, frames = 30, []
    for line in open(path):
        p = line.split()
        if not p or p[0].startswith("#") or p[0] in ("rest", "part", "object", "leader"):
            continue
        if p[0] == "fps":
            fps = int(p[1])
        elif p[0] == "frame":
            frames.append({"Scene_Root": IDENTITY})
        elif len(p) == 17:
            frames[-1][p[0]] = to_enfusion([float(v) for v in p[1:17]])
    return fps, frames


def frame_move_mm(a, b):
    return max(sum((a[n][12 + i] - b[n][12 + i]) ** 2 for i in range(3)) ** 0.5 for n in a) * 1000


def write_txa(path, nodes, frames_loc, fps):
    children = {}
    for node in nodes:
        children.setdefault(node["parent"], []).append(node)
    count = len(frames_loc)
    lines = ['$animation "" {', " #version 2", " #fps %d" % fps, " #numFrames %d" % count]

    def emit(node, ind):
        name = node["name"]
        lines.append('%s$node "%s" {' % (ind, name))
        lines.append("%s $keys t q {" % ind)
        keys = []
        for loc in frames_loc:
            t, q = loc[name]
            key = []
            if node["t"] is not None:
                key.append("#t " + " ".join(fmt(v, 7) for v in t))
            if node["q"] is not None:
                key.append("#q " + " ".join(fmt(v, 8) for v in q))
            keys.append(key)
        # "$frame <start> <count>" holds one key over a range; "$frame <n>" is one frame of an animated track
        heads = ["$frame 0 %d" % count] if all(k == keys[0] for k in keys) else ["$frame %d" % f for f in range(count)]
        for head, key in zip(heads, keys):
            lines.append("%s  %s {" % (ind, head))
            for k in key:
                lines.append("%s   %s" % (ind, k))
            lines.append("%s  }" % ind)
        lines.append("%s }" % ind)
        for child in children.get(name, []):
            emit(child, ind + " ")
        lines.append("%s}" % ind)

    for node in children[""]:
        emit(node, " ")
    lines.append("}")
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def main():
    only = sys.argv[1:]
    os.makedirs(OUT, exist_ok=True)
    written, skipped = 0, []
    for action, action_name in ACTIONS.items():
        for stance, (stance_name, face) in STANCES.items():
            ref = parse_txa(os.path.join(ANIMS, "WP_Camera_FaceADS_%s.txa" % face))
            fixed = game_keys(ref)
            _, ref_frames = read_action(os.path.join(SRC, "WP_KE100_%s_%s_50.txt" % (action, stance)))
            for lens in LENSES:
                tag = "%s_%s_%s" % (action, stance, lens)
                if only and tag not in only:
                    continue
                fps, frames = read_action(os.path.join(SRC, "WP_KE100_%s.txt" % tag))
                note = ""
                if len(frames) > len(ref_frames):
                    extra = [frame_move_mm(frames[i], frames[i - 1]) for i in range(len(ref_frames), len(frames))]
                    if max(extra) > HOLD_MM:
                        skipped.append("%s (%d frames, %d in the 50 mm one, extra frames move)" % (tag, len(frames), len(ref_frames)))
                        continue
                    note = ", %d held frames trimmed" % (len(frames) - len(ref_frames))
                    frames = frames[:len(ref_frames)]
                elif len(frames) < len(ref_frames):
                    skipped.append("%s (%d frames, the 50 mm one has %d: cut off)" % (tag, len(frames), len(ref_frames)))
                    continue
                missing = [n["name"] for n in ref if n["name"] not in frames[0]]
                if missing:
                    raise SystemExit("%s has no %s" % (tag, ", ".join(missing)))
                frames_loc = []
                for keys in frames:
                    loc = local_keys(ref, keys)
                    loc.update(fixed)
                    frames_loc.append(loc)
                path = os.path.join(OUT, "WP_KE100_%s_%s_%s.txa" % (action_name, stance_name, lens))
                write_txa(path, ref, frames_loc, fps)
                written += 1
                print("%s: %d frames%s" % (os.path.relpath(path, ROOT), len(frames), note))
    print("%d written" % written)
    for s in skipped:
        print("SKIP " + s)


if __name__ == "__main__":
    main()
