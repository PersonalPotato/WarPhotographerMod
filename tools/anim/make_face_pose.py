"""Builds the "camera at the eye" additive pose from an in-game bone dump.

Input: a pose dump written by the self-test (-wpSelfTestPose writes $profile:WarPhotographer/pose_aiming.txt): one line
per bone, "<name> x0 y0 z0 x1 y1 z1 x2 y2 z2 px py pz", the bone's model-space matrix (Enfusion rows: X axis, Y axis,
Z axis, position). That is the base pose: the vanilla pistol aim with the camera at arm's length.

The script moves the right arm so the camera's eyepiece sits just in front of the right eye:
  * the right wrist goes beside the face, at the camera body's right end, and a two-bone solve bends the elbow down
    and out like a photographer's;
  * RightHandProp (where the camera hangs) is moved relative to the hand so the camera is upright, faces the aim
    direction, and has its eyepiece at the eye;
  * the left hand needs nothing: the game's IK puts it on the camera relative to RightHandProp.

Output: channel data for the Workbench TxaExporter (tools/anim plugin WP_ExportAnimPlugin), one channel per track of
the export profile, as model-space matrices: the target pose (key) and the base pose (diff). The exporter turns the
difference into an additive animation.

Usage: python make_face_pose.py <pose dump> <export profile .apr> <out .txt>
"""

import math
import sys

PROFILE = "154_FullBodyADD_HipsADD"
KEYFRAMES = 2
FPS = 30

# Camera model (tools/blender/make_camera.py), camera space: x right, y up, z forward (lens), origin = RightHandProp
EYEPIECE = (0.0, 0.0105, -0.09)  # centre of the eyepiece's back face
EYE_GAP = 0.03  # eyepiece this far in front of the eyeball centre (eye bone)
WRIST_FROM_CAMERA = (0.09, -0.09, -0.10)  # model space: right of, below and behind the camera origin
ELBOW_POLE = (0.6, -0.8, 0.0)  # elbow points down and out to the right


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
    base, _ = load_dump(dump_path)
    tracks = load_profile(profile_path)
    children = {}
    for name, parent in tracks:
        children.setdefault(parent, []).append(name)

    pose = {k: v.copy() for k, v in base.items()}

    shoulder = pose["RightArm"].pos
    elbow = pose["RightForeArm"].pos
    wrist = pose["RightHand"].pos
    upper = length(sub(elbow, shoulder))
    lower = length(sub(wrist, elbow))

    # Where the camera goes: upright and facing the aim like now, eyepiece just in front of the right eye
    cam_axes = pose["RightHandProp"].axes
    eye = pose["rightEye"].pos
    cam_pos = sub(add(eye, (0, 0, EYE_GAP)), vec_mat(EYEPIECE, cam_axes))
    wrist_target = add(cam_pos, WRIST_FROM_CAMERA)

    # Two-bone solve for the elbow
    to_wrist = sub(wrist_target, shoulder)
    d = min(length(to_wrist), upper + lower - 1e-4)
    u = norm(to_wrist)
    v = norm(sub(ELBOW_POLE, mul(u, dot(ELBOW_POLE, u))))
    cos_a = max(-1.0, min(1.0, (upper * upper + d * d - lower * lower) / (2 * upper * d)))
    sin_a = math.sqrt(1 - cos_a * cos_a)
    elbow_target = add(shoulder, mul(add(mul(u, cos_a), mul(v, sin_a)), upper))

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
    a = sub(wrist_now, elbow_now)
    b = sub(wrist_target, elbow_now)
    r2 = rotation_between_frames(frame(a, new_normal), frame(b, new_normal))
    for name in subtree("RightForeArm", children):
        if name in pose:
            pose[name].rotate(r2, elbow_now)

    # Camera hang point: set in model space (its local offset from the hand changes)
    pose["RightHandProp"] = Bone(cam_axes, cam_pos)

    print("upper %.3f lower %.3f reach %.3f" % (upper, lower, length(to_wrist)))
    print("wrist target %s got %s" % (fmt(wrist_target), fmt(pose["RightHand"].pos)))
    print("elbow %s -> %s" % (fmt(elbow), fmt(pose["RightForeArm"].pos)))
    print("camera %s -> %s (eye %s)" % (fmt(base["RightHandProp"].pos), fmt(cam_pos), fmt(eye)))
    print("check lengths: upper %.4f lower %.4f" % (length(sub(pose["RightForeArm"].pos, pose["RightArm"].pos)), length(sub(pose["RightHand"].pos, pose["RightForeArm"].pos))))

    identity = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
    with open(out_path, "w") as f:
        f.write("profile %s\nchannels %d\nkeyframes %d\nfps %d\n" % (PROFILE, len(tracks), KEYFRAMES, FPS))
        for name, _ in tracks:
            key = pose[name].floats() if name in pose else identity
            diff = base[name].floats() if name in base else identity
            f.write("channel %s\n" % name)
            for _ in range(KEYFRAMES):
                f.write(" ".join("%.6f" % x for x in key) + "\n")
            f.write(" ".join("%.6f" % x for x in diff) + "\n")


def fmt(v):
    return "(%.3f %.3f %.3f)" % v


if __name__ == "__main__":
    main()
