"""Turns the nine approved KE-100 hold poses (poses/WP_KE100_<stance>_<lens>.txt) into .txa animations.

It does what the Enfusion Blender Tools and Workbench's TxaExporter do together, so no Workbench is needed for the
.txa (Workbench still turns each .txa into an .anm when the file is registered):

1. Each bone's posed Blender world matrix goes to Enfusion space the way EBT's geometry_utils.to_enfusion_space does
   it: swap Y and Z, then transpose (row-vector convention). In Bohemia's Character_AnimationRig_Example.blend the
   export empties (child_<bone>) sit exactly on the Character armature's bones at rest, so the Character bone matrices
   in the pose files are already the game's bone frames.
2. The whole pose is turned 180 degrees about up, so it faces +Z like the in-game bone dumps that
   WP_Camera_FaceADS_* were built from. This only changes EntityPosition: every other key is parent-relative.
3. Each node's key is written relative to its parent in the 101_FullBodyABS hierarchy, as translation and quaternion.
   The hierarchy, and which nodes carry #t and #q, are read from a reference .txa made with that profile.

Checked against Workbench: run with --check and it rebuilds WP_Camera_FaceADS_Pne.txa from the channel data in
scripts/WorkbenchGame/WarPhotographer/WP_AnimExportData.c, matching it within 0.005 mm and 1e-7 (quaternion).

Two nodes are not animated on the Blender rig, so their keys are copied from Simon's FaceADS pose for the same stance
(Idle, Cro, Pne), which came from the game (GAME_KEYS):
  * Collision stays at the origin on the rig.
  * LeftHandProp stays at its rest spot, about 0.9 m from the posed hand, so a left-hand item (spare lens, cassette)
    would float at knee height. In game it sits at a fixed offset from LeftHand (the same in every stance and in the
    vanilla M9 grip, tools/anim/m9_ik_pose.txt), and that local key is used on every frame.

Usage (from the repo root; any Python 3, e.g. Blender's):
  python tools/anim/ke100/make_ke100_txa.py           writes Anims/WarPhotographer/KE100/WP_KE100_<Stance>_<Lens>.txa
  python tools/anim/ke100/make_ke100_txa.py --check   compares the converter with Workbench's own output
"""

import math
import os
import re
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", ".."))
POSES = os.path.join(ROOT, "tools", "anim", "ke100", "poses")
ANIMS = os.path.join(ROOT, "Anims", "WarPhotographer")
OUT = os.path.join(ANIMS, "KE100")
STANCES = {"stand": ("Stand", "Idle"), "crouch": ("Crouch", "Cro"), "prone": ("Prone", "Pne")}
LENSES = ("28", "50", "200")
IDENTITY = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]


def parse_txa(path):
    """Nodes in file order: dicts with name, parent, t, q (None when the node has no such key)."""
    nodes, open_nodes, blocks = [], [], []
    for raw in open(path):
        line = raw.strip()
        m = re.match(r'^\$node "([^"]+)" \{$', line)
        if m:
            node = {"name": m.group(1), "parent": open_nodes[-1]["name"] if open_nodes else "", "t": None, "q": None}
            nodes.append(node)
            open_nodes.append(node)
            blocks.append("node")
        elif line.endswith("{"):
            blocks.append("block")
        elif line == "}":
            if blocks.pop() == "node":
                open_nodes.pop()
        elif line.startswith("#t "):
            open_nodes[-1]["t"] = [float(v) for v in line[3:].split()]
        elif line.startswith("#q "):
            open_nodes[-1]["q"] = [float(v) for v in line[3:].split()]
    return nodes


def mat_mul(a, b):
    return [sum(a[i * 4 + k] * b[k * 4 + j] for k in range(4)) for i in range(4) for j in range(4)]


def inv_rigid(a):
    """Inverse of a row-vector rigid transform [R 0; p 1]."""
    r = [0.0] * 16
    for i in range(3):
        for j in range(3):
            r[i * 4 + j] = a[j * 4 + i]
    for j in range(3):
        r[12 + j] = -sum(a[12 + k] * r[k * 4 + j] for k in range(3))
    r[15] = 1.0
    return r


def orthonormal(a):
    """Unit scale, orthonormal rows, keeping the handedness of the third row."""
    x = a[0:3]
    y = a[4:7]
    z0 = a[8:11]
    n = lambda v: [c / math.sqrt(sum(d * d for d in v)) for c in v]
    x = n(x)
    d = sum(p * q for p, q in zip(x, y))
    y = n([c - d * e for c, e in zip(y, x)])
    z = [x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]]
    if sum(p * q for p, q in zip(z, z0)) < 0:
        z = [-c for c in z]
    return x + [0] + y + [0] + z + [0] + a[12:15] + [1]


def quat(a):
    """(x, y, z, w) of a row-vector rotation, the inverse of make_face_pose.quat_matrix."""
    m = [a[0:3], a[4:7], a[8:11]]
    tr = m[0][0] + m[1][1] + m[2][2]
    if tr > 0:
        s = math.sqrt(tr + 1) * 2
        return [(m[1][2] - m[2][1]) / s, (m[2][0] - m[0][2]) / s, (m[0][1] - m[1][0]) / s, s / 4]
    if m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = math.sqrt(1 + m[0][0] - m[1][1] - m[2][2]) * 2
        return [s / 4, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] - m[2][1]) / s]
    if m[1][1] > m[2][2]:
        s = math.sqrt(1 + m[1][1] - m[0][0] - m[2][2]) * 2
        return [(m[0][1] + m[1][0]) / s, s / 4, (m[1][2] + m[2][1]) / s, (m[2][0] - m[0][2]) / s]
    s = math.sqrt(1 + m[2][2] - m[0][0] - m[1][1]) * 2
    return [(m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, s / 4, (m[0][1] - m[1][0]) / s]


def local_keys(nodes, keys):
    out = {}
    for node in nodes:
        k = orthonormal(keys[node["name"]])
        p = orthonormal(keys[node["parent"]]) if node["parent"] else IDENTITY
        loc = mat_mul(k, inv_rigid(p))
        out[node["name"]] = (loc[12:15], quat(loc))
    return out


def keys_from_pose(path):
    """name -> Enfusion model-space matrix (row-vector, 16 floats); 'camera' is the RightHandProp item frame."""
    keys = {"Scene_Root": IDENTITY}
    swap = [0, 2, 1, 3]
    for line in open(path):
        parts = line.split()
        if not parts or parts[0].startswith("#"):
            continue
        m = [float(v) for v in (parts[1:17] if parts[0] == "camera" else parts[2:18])]
        t = [0.0] * 16
        for i in range(4):
            for j in range(4):
                t[j * 4 + i] = m[swap[i] * 4 + swap[j]]  # (C M C^-1)^T, C swaps Y and Z
        for i in (0, 4, 8, 12):  # turn 180 degrees about up: negate X and Z
            t[i] = -t[i]
            t[i + 2] = -t[i + 2]
        keys[parts[0]] = t
    return keys


def fmt(v, digits):
    if abs(v) < 0.5 * 10 ** -digits:
        return "0"
    s = ("%." + str(digits) + "f") % v
    return s.rstrip("0").rstrip(".")


def write_txa(path, nodes, loc):
    children = {}
    for node in nodes:
        children.setdefault(node["parent"], []).append(node)
    lines = ['$animation "" {', " #version 2", " #fps 30", " #numFrames 1"]

    def emit(node, ind):
        t, q = loc[node["name"]]
        lines.append('%s$node "%s" {' % (ind, node["name"]))
        lines.append("%s $keys t q {" % ind)
        lines.append("%s  $frame 0 1 {" % ind)
        if node["t"] is not None:
            lines.append("%s   #t %s" % (ind, " ".join(fmt(v, 7) for v in t)))
        if node["q"] is not None:
            lines.append("%s   #q %s" % (ind, " ".join(fmt(v, 8) for v in q)))
        lines.append("%s  }" % ind)
        lines.append("%s }" % ind)
        for child in children.get(node["name"], []):
            emit(child, ind + " ")
        lines.append("%s}" % ind)

    for node in children[""]:
        emit(node, " ")
    lines.append("}")
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def compare(nodes, loc):
    dt = dq = 0.0
    for node in nodes:
        t, q = loc[node["name"]]
        if node["t"] is not None:
            dt = max(dt, max(abs(a - b) for a, b in zip(node["t"], t)))
        if node["q"] is not None:
            dq = max(dq, 1 - abs(sum(a * b for a, b in zip(node["q"], q))))
    return dt, dq


def check():
    src = open(os.path.join(ROOT, "scripts", "WorkbenchGame", "WarPhotographer", "WP_AnimExportData.c")).read()
    names = re.findall(r'names\.Insert\("([^"]+)"\)', src)
    frames = [[float(v) for v in m.split(",")] for m in re.findall(r"keyData\.InsertAll\(\{([^}]*)\}\)", src)]
    keys = {n: frames[i * 2] for i, n in enumerate(names)}
    for which in ("Idle", "Cro", "Pne"):
        nodes = parse_txa(os.path.join(ANIMS, "WP_Camera_FaceADS_%s.txa" % which))
        dt, dq = compare(nodes, local_keys(nodes, keys))
        print("WP_Camera_FaceADS_%s: max translation error %.2e m, max rotation error (1-|q.q'|) %.2e" % (which, dt, dq))
    print("WP_AnimExportData.c holds the channel data of one of these; that one must match (~1e-6 m, ~1e-7).")


GAME_KEYS = ("Collision", "LeftHandProp")


def game_keys(ref):
    """Local keys of GAME_KEYS taken from a FaceADS reference .txa (node name -> (t, q))."""
    out = {}
    for name in GAME_KEYS:
        node = next(n for n in ref if n["name"] == name)
        out[name] = (node["t"] or [0, 0, 0], node["q"] or [0, 0, 0, 1])
    return out


def main():
    if "--check" in sys.argv:
        check()
        return
    os.makedirs(OUT, exist_ok=True)
    for stance, (stance_name, face) in STANCES.items():
        ref = parse_txa(os.path.join(ANIMS, "WP_Camera_FaceADS_%s.txa" % face))
        fixed = game_keys(ref)
        for lens in LENSES:
            keys = keys_from_pose(os.path.join(POSES, "WP_KE100_%s_%s.txt" % (stance, lens)))
            missing = [n["name"] for n in ref if n["name"] not in keys]
            if missing:
                raise SystemExit("pose %s_%s has no %s" % (stance, lens, ", ".join(missing)))
            loc = local_keys(ref, keys)
            loc.update(fixed)
            prop = keys["RightHandProp"]
            cam = keys["camera"]
            err = max(abs(a - b) for a, b in zip(prop, cam))
            path = os.path.join(OUT, "WP_KE100_%s_%s.txa" % (stance_name, lens))
            write_txa(path, ref, loc)
            print("%s: %d nodes, RightHandProp vs camera frame %.1e" % (os.path.relpath(path, ROOT), len(ref), err))


if __name__ == "__main__":
    main()
