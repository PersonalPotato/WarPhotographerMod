"""Builds the "camera at the eye" additive pose from an in-game bone dump.

Input: a pose dump written by the self-test (-wpSelfTestPose writes $profile:WarPhotographer/pose_aiming.txt): one line
per bone, "<name> x0 y0 z0 x1 y1 z1 x2 y2 z2 px py pz", the bone's model-space matrix (Enfusion rows: X axis, Y axis,
Z axis, position). That is the base pose: the vanilla pistol aim with the camera at arm's length.

The script moves the right arm so the camera's eyepiece sits just in front of the right eye:
  * the right wrist goes beside the face, at the camera body's right end, and a two-bone solve bends the elbow down
    and out like a photographer's;
  * the hand holds the camera's right end: the M9 grip's hand shape and rotation, moved along the camera, so the
    camera is upright, faces the aim direction and has its eyepiece at the eye;
  * the game takes where the camera hangs from the hand, and where the left hand goes, from the weapon's IK pose, so
    the camera gets its own IK pose (--ik) built from the M9's.

Output: channel data for the Workbench TxaExporter (plugin WP_ExportAnimPlugin), written as a script class, one channel
per track of the export profile, as model-space matrices: the target pose (key) and the base pose (diff). With an ABS
profile (101_FullBodyABS) the result is a full-body pose that replaces the pistol's standing aim idle
(Locomotion.ErcADS.Idle); an ADD profile would give the difference instead.

Usage: python make_face_pose.py <pose dump> <export profile .apr> scripts/WorkbenchGame/WarPhotographer/WP_AnimExportData.c
  101_FullBodyABS.apr: the aiming pose: from pose_aiming_pistol.txt the standing one (WP_Camera_FaceADS_Idle), from
  pose_crouch_pistol.txt the crouched one (WP_Camera_FaceADS_Cro), from pose_prone_pistol.txt the prone one
  (WP_Camera_FaceADS_Pne).
  501_IK.apr with --ik: the camera's IK pose (WP_Camera_IK): where the camera hangs from the right hand and where the
  left hand goes on the camera.
"""

import math
import os
import sys

KEYFRAMES = 2
FPS = 30

# Camera model (tools/blender/make_camera.py), camera space: x right, y up, z forward (lens), origin = RightHandProp
EYEPIECE = (0.0, 0.0105, -0.09)  # centre of the eyepiece's back face
EYE_GAP = 0.03  # eyepiece this far in front of the eyeball centre (eye bone)
ELBOW_POLE = (0.6, -0.8, 0.0)  # elbow points down and out to the right
ELBOW_FLOOR = 0.04  # the elbow stays this far above the ground (matters lying down)

# Lying down, the game turns the wrist and upper arm a little on top of the pose (about 17 degrees of roll at the
# camera), so the prone pose aims off by the opposite amount. Keyed by the bone dump: (where a level camera ended up
# in game: its axes, and how far its eyepiece was from the spot in front of the eye), measured with the self-test's
# pose check (-wpSelfTestPose).
AIM_OFF = {
    "pose_prone_pistol.txt": ([(0.9548, 0.2948, 0.0381), (-0.2950, 0.9555, -0.0010), (-0.0367, -0.0103, 0.9993)], (-0.0306, -0.0245, -0.0002)),
}

# The grip comes from the M9's IK pose (tools/anim/m9_ik_pose.txt, read from the game's p_m9_ik.anm with anm_reader.py):
# the same hand shape and hand-to-camera rotation, but the hand moved from under the camera to its right end.
GRIP_SOURCE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "m9_ik_pose.txt")
HAND_SHIFT = (0.075, 0.0, 0.02)  # camera space: from the pistol grip to the camera's right end, a little forward
LEFT_HAND_IN_CAMERA = (-0.03, -0.075, -0.03)  # camera space: left hand under the body, supporting the lens


# --- small vector / matrix helpers (row-vector convention, like Enfusion: p' = p * M) ---
def add(a, b):
    return tuple(x + y for x, y in zip(a, b))


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def mul(a, s):
    return tuple(x * s for x in a)


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def length(a):
    return math.sqrt(dot(a, a))


def norm(a):
    return mul(a, 1.0 / length(a))


def vec_mat(v, m):
    """v (3) times 3x3 m (rows)."""
    return tuple(sum(v[i] * m[i][j] for i in range(3)) for j in range(3))


def mat_mul(a, b):
    return [vec_mat(row, b) for row in a]


def transpose(m):
    return [tuple(m[i][j] for i in range(3)) for j in range(3)]


def frame(u, n):
    """Orthonormal basis rows from a direction and a plane normal."""
    u = norm(u)
    n = norm(sub(n, mul(u, dot(n, u))))
    return [u, n, cross(u, n)]


def rotation_between_frames(a, b):
    """R with a[i] * R = b[i] (row convention): R = A^T B."""
    return mat_mul(transpose(a), b)


class Bone:
    def __init__(self, axes, pos):
        self.axes = [tuple(r) for r in axes]
        self.pos = tuple(pos)

    def rotate(self, r, pivot):
        self.axes = [vec_mat(row, r) for row in self.axes]
        self.pos = add(vec_mat(sub(self.pos, pivot), r), pivot)

    def floats(self):
        a = self.axes
        p = self.pos
        return [a[0][0], a[0][1], a[0][2], 0, a[1][0], a[1][1], a[1][2], 0, a[2][0], a[2][1], a[2][2], 0, p[0], p[1], p[2], 1]

    def copy(self):
        return Bone(self.axes, self.pos)


def quat_matrix(q):
    """Rotation rows from a quaternion (x, y, z, w), in the game's row-vector convention."""
    x, y, z, w = q
    return [(1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)),
            (2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)),
            (2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y))]


def load_ik_pose(path):
    """name -> (rotation rows, translation), local to the profile parent."""
    out = {}
    for line in open(path):
        parts = line.split()
        if len(parts) == 8:
            v = [float(x) for x in parts[1:]]
            out[parts[0]] = (quat_matrix(v[3:7]), tuple(v[0:3]))
    return out


def load_dump(path):
    bones = {}
    extra = {}
    for line in open(path):
        parts = line.split()
        if len(parts) != 13:
            continue
        v = [float(x) for x in parts[1:]]
        b = Bone([v[0:3], v[3:6], v[6:9]], v[9:12])
        if parts[0].startswith("@"):
            extra[parts[0][1:]] = b
        else:
            bones[parts[0]] = b
    return bones, extra


def load_profile(path):
    """Track names and parents, in profile order."""
    tracks = []
    for line in open(path):
        line = line.strip()
        if not line.startswith('"'):
            continue
        q = line.split('"')
        if len(q) >= 5:
            tracks.append((q[1], q[3]))
    return tracks


def subtree(root, children):
    out = [root]
    for c in children.get(root, []):
        out += subtree(c, children)
    return out


def main():
    dump_path, profile_path, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
    ik_mode = "--ik" in sys.argv
    base, _ = load_dump(dump_path)
    tracks = load_profile(profile_path)
    children = {}
    for name, parent in tracks:
        children.setdefault(parent, []).append(name)

    full_tracks = load_profile(os.path.join(os.path.dirname(profile_path), "101_FullBodyABS.apr"))
    for name, parent in full_tracks:
        children.setdefault(parent, [])
        if name not in children[parent]:
            children[parent].append(name)

    pose = {k: v.copy() for k, v in base.items()}
    ik = load_ik_pose(GRIP_SOURCE)

    shoulder = pose["RightArm"].pos
    elbow = pose["RightForeArm"].pos
    wrist = pose["RightHand"].pos
    upper = length(sub(elbow, shoulder))
    lower = length(sub(wrist, elbow))

    # Where the camera goes: level, upright and facing straight ahead (the aim pitch is layered on top in game),
    # eyepiece just in front of the right eye
    cam_axes = [(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)]
    aim_off = AIM_OFF.get(os.path.basename(dump_path))
    if aim_off:
        cam_axes = transpose(aim_off[0])
    eye = pose["rightEye"].pos
    cam_pos = sub(add(eye, (0, 0, EYE_GAP)), vec_mat(EYEPIECE, cam_axes))
    if aim_off:
        cam_pos = sub(cam_pos, aim_off[1])

    # The hand: the M9 grip's rotation, moved to the camera's right end
    grip_rot, grip_pos = ik["RightHandProp"]
    hand_in_camera = add(mul(vec_mat(grip_pos, transpose(grip_rot)), -1), HAND_SHIFT)
    grip_pos_new = mul(vec_mat(hand_in_camera, grip_rot), -1)
    hand_axes = mat_mul(transpose(grip_rot), cam_axes)
    wrist_target = add(cam_pos, vec_mat(hand_in_camera, cam_axes))

    # Two-bone solve for the elbow
    to_wrist = sub(wrist_target, shoulder)
    d = min(length(to_wrist), upper + lower - 1e-4)
    u = norm(to_wrist)
    v = norm(sub(ELBOW_POLE, mul(u, dot(ELBOW_POLE, u))))
    cos_a = max(-1.0, min(1.0, (upper * upper + d * d - lower * lower) / (2 * upper * d)))
    sin_a = math.sqrt(1 - cos_a * cos_a)
    elbow_target = add(shoulder, mul(add(mul(u, cos_a), mul(v, sin_a)), upper))
    if elbow_target[1] < ELBOW_FLOOR:
        # Swing the elbow about the shoulder-wrist line, the least it takes to clear the ground
        w = cross(u, v)
        for step in range(1, 181):
            found = False
            for sign in (1, -1):
                t = math.radians(step * sign)
                v2 = add(mul(v, math.cos(t)), mul(w, math.sin(t)))
                candidate = add(shoulder, mul(add(mul(u, cos_a), mul(v2, sin_a)), upper))
                if candidate[1] >= ELBOW_FLOOR and candidate[0] > shoulder[0]:
                    elbow_target, found = candidate, True
                    break
            if found:
                break

    # Upper arm: map (shoulder->elbow, arm plane) onto the new ones
    old_normal = cross(sub(elbow, shoulder), sub(wrist, shoulder))
    new_normal = cross(sub(elbow_target, shoulder), sub(wrist_target, shoulder))
    r1 = rotation_between_frames(frame(sub(elbow, shoulder), old_normal), frame(sub(elbow_target, shoulder), new_normal))
    for name in subtree("RightArm", children):
        if name in pose:
            pose[name].rotate(r1, shoulder)

    # Forearm: bend about the elbow so the wrist lands on its target
    wrist_now = pose["RightHand"].pos
    elbow_now = pose["RightForeArm"].pos
    r2 = rotation_between_frames(frame(sub(wrist_now, elbow_now), new_normal), frame(sub(wrist_target, elbow_now), new_normal))
    for name in subtree("RightForeArm", children):
        if name in pose:
            pose[name].rotate(r2, elbow_now)

    # Hand: turn about the wrist to the grip's rotation (fingers follow)
    r3 = mat_mul(transpose(pose["RightHand"].axes), hand_axes)
    wrist_now = pose["RightHand"].pos
    for name in subtree("RightHand", children):
        if name in pose:
            pose[name].rotate(r3, wrist_now)

    pose["RightHandProp"] = Bone(cam_axes, cam_pos)

    print("upper %.3f lower %.3f reach %.3f" % (upper, lower, length(to_wrist)))
    print("wrist target %s got %s" % (fmt(wrist_target), fmt(pose["RightHand"].pos)))
    print("elbow %s -> %s" % (fmt(elbow), fmt(pose["RightForeArm"].pos)))
    print("camera %s -> %s (eye %s)" % (fmt(base["RightHandProp"].pos), fmt(cam_pos), fmt(eye)))
    print("hand in camera space %s" % fmt(hand_in_camera))

    identity = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
    channels = []
    if ik_mode:
        # The camera's IK pose: the M9's, with the camera hung from the new grip and the left hand under the lens
        local = dict(ik)
        local["RightHandProp"] = (grip_rot, grip_pos_new)
        for name in ("LeftHandIKTarget", "LeftHandOrigin"):
            local[name] = (ik[name][0], LEFT_HAND_IN_CAMERA)
        model = {"RightHand": pose["RightHand"], "LeftHand": pose["LeftHand"]}
        parents = dict(tracks)
        for name, parent in tracks:
            if name in model:
                continue
            rot, pos = local[name]
            p = model[parent]
            model[name] = Bone(mat_mul(rot, p.axes), add(p.pos, vec_mat(pos, p.axes)))
        for name, _ in tracks:
            channels.append((name, model[name].floats(), model[name].floats()))
    else:
        for name, _ in tracks:
            source = base if os.environ.get("WP_POSE_BASE_ONLY") else pose
            key = source[name].floats() if name in source else identity
            diff = base[name].floats() if name in base else identity
            channels.append((name, key, diff))
    write_script(out_path, os.path.splitext(os.path.basename(profile_path))[0], channels)


def write_script(path, profile, channels):
    """Writes the channel data as an Enforce Script class for WP_ExportAnimPlugin (Workbench asks before a plugin may read
    a file, so the data is compiled in instead)."""
    num = lambda values: ", ".join("%.6f" % x for x in values)
    lines = [
        "// Generated by tools/anim/make_face_pose.py: do not edit. Channel data for WP_ExportAnimPlugin.",
        "class WP_AnimExportData",
        "{",
        '\tstatic const string PROFILE = "%s";' % profile,
        "\tstatic const int KEYFRAMES = %d;" % KEYFRAMES,
        "\tstatic const int FPS = %d;" % FPS,
        "",
        "\t//! Channel names in profile order, keyframe data (channel-major, 16 floats a keyframe) and the diff pose.",
        "\tstatic void Get(notnull array<string> names, notnull array<float> keyData, notnull array<float> diffData)",
        "\t{",
    ]
    # Enforce Script limits instructions per function: a few channels per function
    per_part = 6
    parts = [channels[i:i + per_part] for i in range(0, len(channels), per_part)]
    for i in range(len(parts)):
        lines.append("\t\tPart%d(names, keyData, diffData);" % i)
    lines.append("\t}")
    for i, part in enumerate(parts):
        lines += ["", "\tprotected static void Part%d(array<string> names, array<float> keyData, array<float> diffData)" % i, "\t{"]
        for name, key, diff in part:
            lines.append('\t\tnames.Insert("%s");' % name)
            for _ in range(KEYFRAMES):
                lines.append("\t\tkeyData.InsertAll({%s});" % num(key))
            lines.append("\t\tdiffData.InsertAll({%s});" % num(diff))
        lines.append("\t}")
    lines += ["}", ""]
    with open(path, "w", newline="") as f:
        f.write("\r\n".join(lines))


def fmt(v):
    return "(%.3f %.3f %.3f)" % v


if __name__ == "__main__":
    main()
