"""Builds the KE-100's IK pose (Anims/WarPhotographer/KE100/WP_KE100_IK.txa, profile 501_IK) from an approved hold pose.

The game reads an item's IK pose to know where the item hangs from the right hand (RightHandProp), where the left
hand goes on the item (LeftHandIKTarget / LeftHandOrigin, in RightHandProp space) and which way each elbow points
(the ForeArmDirection nodes). Without it the left hand is never placed on the camera.

Everything comes from the hold pose (poses/WP_KE100_<stance>_<lens>.txt, read the same way as make_ke100_txa.py):
  * fingers, Inbetween and LeftHandProp: the pose's own bones;
  * RightHandProp: the camera item frame;
  * LeftHandIKTarget and LeftHandOrigin: the pose's LeftHand bone (target = origin: the hand is where the pose has it);
  * Left/RightForeArmDirection(+Origin): the pose's forearm bones (elbows), so the IK bends the arms the same way;
  * RightHandOrigin: kept from WP_Camera_IK.txa (a sub-millimetre offset on RightHand).
The node layout and which nodes carry #t/#q come from WP_Camera_IK.txa, which Workbench made with 501_IK.

Usage (repo root, any Python 3): python tools/anim/ke100/make_ke100_ik.py [stand_50]
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_ke100_txa import ANIMS, OUT, POSES, IDENTITY, parse_txa, mat_mul, inv_rigid, orthonormal, quat, keys_from_pose, write_txa  # noqa: E402

TEMPLATE = os.path.join(ANIMS, "WP_Camera_IK.txa")


def parse_by_indent(path):
    """Nodes in file order (name, parent, t, q); the parent is the nearest earlier node indented less.
    make_ke100_txa.parse_txa counts braces, which WP_Camera_IK.txa's layout throws off."""
    nodes, stack = [], []
    for raw in open(path):
        line = raw.strip()
        ind = len(raw) - len(raw.lstrip(" "))
        if line.startswith('$node "'):
            while stack and stack[-1][0] >= ind:
                stack.pop()
            node = {"name": line.split('"')[1], "parent": stack[-1][1]["name"] if stack else "", "t": None, "q": None}
            nodes.append(node)
            stack.append((ind, node))
        elif line.startswith("#t ") and stack:
            stack[-1][1]["t"] = [float(v) for v in line[3:].split()]
        elif line.startswith("#q ") and stack:
            stack[-1][1]["q"] = [float(v) for v in line[3:].split()]
    return nodes


def from_local(t, q, parent):
    x, y, z, w = q
    r = [1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0,
         2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0,
         2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0,
         t[0], t[1], t[2], 1]
    return mat_mul(r, parent)


def main():
    pose = sys.argv[1] if len(sys.argv) > 1 else "stand_50"
    keys = keys_from_pose(os.path.join(POSES, "WP_KE100_%s.txt" % pose))
    keys["RightHandProp"] = keys["camera"]
    nodes = parse_by_indent(TEMPLATE)
    tmpl = {n["name"]: n for n in nodes}

    def parent_of(n):
        # The template nests every track under LeftHandRing1 in its text, but its keys are relative to the profile's
        # parents (its RightHandProp key equals WP_Camera_FaceADS_Idle's, which is relative to RightHand).
        if n["parent"] and not (n["parent"] == "LeftHandRing1" and not n["name"].startswith("LeftHandRing")):
            return n["parent"]
        return "LeftHand" if n["name"].startswith("Left") else "RightHand"

    model = {}
    for n in nodes:  # file order: parents first
        name, parent = n["name"], parent_of(n)
        pm = model.get(parent) or orthonormal(keys[parent])
        if name in ("LeftHandIKTarget", "LeftHandOrigin"):
            m = keys["LeftHand"]
        elif name.startswith("LeftForeArmDirection"):
            m = keys["LeftForeArm"]
        elif name.startswith("RightForeArmDirection"):
            m = keys["RightForeArm"]
        elif name in keys:
            m = keys[name]
        else:  # RightHandOrigin (and anything else not in the pose): keep the template's local key
            t = n["t"] or [0, 0, 0]
            q = n["q"] or [0, 0, 0, 1]
            m = from_local(t, q, pm)
            print("kept %s from WP_Camera_IK" % name)
        model[name] = orthonormal(m)

    loc = {}
    for n in nodes:
        pm = model.get(parent_of(n)) or orthonormal(keys[parent_of(n)])
        l = mat_mul(model[n["name"]], inv_rigid(pm))
        loc[n["name"]] = (l[12:15], quat(l))

    for name in ("RightHandProp", "LeftHandIKTarget", "LeftForeArmDirection", "RightForeArmDirection"):
        t, q = loc[name]
        old = tmpl[name]["t"]
        print("%-22s t %s  (was %s)" % (name, " ".join("%.4f" % v for v in t), old))

    out = os.path.join(OUT, "WP_KE100_IK.txa")
    write_txa(out, nodes, loc)
    with open(out, encoding="utf-8") as f:
        text = f.read()
    text = text.rstrip().rstrip("}") + ' $custProps {\n  #custProp "profile" "501_IK"\n }\n}\n'
    with open(out, "w", newline="\n", encoding="utf-8") as f:
        f.write(text)
    print("wrote", out)


if __name__ == "__main__":
    main()
