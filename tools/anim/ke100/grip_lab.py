# Grip lab: one hold pose at a time, built from contacts (see anim/GRIP_RULES.md).
#   blender42 -b reforger_ref/Character_AnimationRig_Example.blend -P grip_lab.py -- <pose> [norender]
# The camera is placed first (eyepiece 30 mm in front of the right eye), then each hand: the wrist is searched so the
# palm rests on its surface, and every finger is solved so its pad lands on its contact point without passing through
# the camera or lens. Finger kinematics are computed directly (the finger controls copy 1:1 onto the DEF bones) and the
# hand skin is checked with linear-blend skinning of Hands_LOD0, so the collision test is against the real skin.
import bpy, math, os, sys, json, time, random
import numpy as np
from mathutils import Matrix, Vector, Quaternion, Euler
from mathutils.bvhtree import BVHTree

ARGS = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
POSE = ARGS[0] if ARGS else 'stand_50'
RENDER = 'norender' not in ARGS
HERE = next((os.path.dirname(os.path.abspath(p)) for p in sys.argv if p.endswith('grip_lab.py')), os.getcwd())
REF = os.path.join(HERE, 'reforger_ref')
OUT = os.path.join(HERE, 'anim', 'grip')
os.makedirs(OUT, exist_ok=True)
R = math.radians
sc = bpy.context.scene; vl = bpy.context.view_layer
rig = bpy.data.objects['rig']; ch = bpy.data.objects['Character']
random.seed(7)


def upd():
    vl.update()


def T(v):
    return Matrix.Translation(Vector(v))


def Rz(d):
    return Matrix.Rotation(R(d), 4, 'Z')


def Rx(d):
    return Matrix.Rotation(R(d), 4, 'X')


def Ry(d):
    return Matrix.Rotation(R(d), 4, 'Y')


# ------------------------------------------------------------------ item frame (= RightHandProp): +X right, +Y lens, +Z up, m
MM = 0.001
NEW_ORIGIN = Vector((0.0, 0.0704, 0.0603))          # agreed origin, in the turned bottom-centre frame
MODEL_TO_ITEM = T(-NEW_ORIGIN) @ Rz(180) @ Matrix.Diagonal((MM, MM, MM, 1))
EYEPIECE = Vector((0.0, -0.0900, 0.0105))
MOUNT = Vector((0.0, -0.0379, -0.0268))             # lens flange centre on the camera
EYE_GAP = 0.030

# ------------------------------------------------------------------ rest data for the hands (skinning + finger chains)
rig.animation_data_create()
rig.animation_data.action = None
for pb in rig.pose.bones:
    pb.location = (0, 0, 0); pb.rotation_quaternion = Quaternion(); pb.rotation_euler = (0, 0, 0); pb.scale = (1, 1, 1)
upd()
AW = rig.matrix_world
REST = {pb.name: (AW @ pb.matrix).copy() for pb in rig.pose.bones if pb.name.startswith(('DEF-', 'ORG-palm', 'ORG-hand'))}
hands = bpy.data.objects['Hands_LOD0']
dg = bpy.context.evaluated_depsgraph_get()
_he = hands.evaluated_get(dg)
_hm = _he.to_mesh()
V_REST = np.array([(hands.matrix_world @ v.co)[:] for v in _hm.vertices])
_he.to_mesh_clear()
DEFS = [n for n in REST if n.startswith('DEF-')]


def group_bone(gname):
    """Character bone -> the DEF bone it copies (same head at rest)."""
    cb = ch.pose.bones.get(gname)
    if cb is None:
        return None
    h = (ch.matrix_world @ cb.matrix).translation
    return min(DEFS, key=lambda d: (REST[d].translation - h).length)


GROUP_DEF = {g.name: group_bone(g.name) for g in hands.vertex_groups}
_w = {}
for v in hands.data.vertices:
    for ge in v.groups:
        if ge.weight > 0.01:
            _w.setdefault(v.index, []).append((hands.vertex_groups[ge.group].name, ge.weight))


def side_verts(side):
    pre = 'Right' if side == 'R' else 'Left'
    return [i for i, gs in _w.items() if any(g.startswith(pre + 'Hand') for g, _ in gs) or
            (any(g.startswith(pre + 'ForeArm') for g, _ in gs) and False)]


class Skin:
    """Linear-blend skinning of one hand's vertices with DEF bone matrices (world)."""
    def __init__(self, side):
        self.idx = np.array(side_verts(side))
        bones = sorted({GROUP_DEF[g] for i in self.idx for g, _ in _w[i] if GROUP_DEF.get(g)})
        self.bones = bones
        bi = {b: k for k, b in enumerate(bones)}
        W = np.zeros((len(self.idx), len(bones)))
        for r, i in enumerate(self.idx):
            tot = sum(w for g, w in _w[i] if GROUP_DEF.get(g) in bi)
            for g, w in _w[i]:
                if GROUP_DEF.get(g) in bi:
                    W[r, bi[GROUP_DEF[g]]] += w / tot
        self.W = W
        self.vr = np.c_[V_REST[self.idx], np.ones(len(self.idx))]
        self.rest_inv = [np.array(REST[b].inverted()) for b in bones]
        self.dom = [bones[k] for k in W.argmax(1)]

    def pose(self, M):
        """M: dict bone -> world Matrix. Returns (n,3)."""
        out = np.zeros((len(self.idx), 3))
        for k, b in enumerate(self.bones):
            w = self.W[:, k]
            nz = w > 0
            if not nz.any():
                continue
            S = np.array(M[b]) @ self.rest_inv[k]
            out[nz] += (self.vr[nz] @ S.T)[:, :3] * w[nz, None]
        return out


# ------------------------------------------------------------------ base stance and IK
STANCE_BASE = {'stand': 'p_m9_ik', 'crouch': 'p_pst_M9_weapon_inspection_cro_right_loop',
               'prone': 'p_pst_M9_weapon_inspection_pne_right_loop'}
STANCE = POSE.split('_')[0] if POSE.split('_')[0] in STANCE_BASE else 'stand'
_bn = STANCE_BASE[STANCE]
if _bn not in bpy.data.actions:
    with bpy.data.libraries.load(os.path.join(REF, 'Handgun_M9.blend'), link=False) as (_s, _d):
        _d.actions = [_bn]
BASE = bpy.data.actions[_bn]
# a working copy of the stance without the bones this tool poses (else every frame change snaps them back)
OWNED_PRE = ('prop.', 'hand_ik.', 'upper_arm_ik_target.', 'thumb.', 'f_index.', 'f_middle.', 'f_ring.', 'f_pinky.', 'palm.',
             'hand_fk.', 'MCH-', 'upper_arm_parent.', 'upper_arm_fk.', 'forearm_fk.', 'hand_tweak.', 'forearm_tweak.',
             'upper_arm_tweak.')
WORK = BASE.copy(); WORK.name = 'hold_work'
for fc in list(WORK.fcurves):
    if '"' in fc.data_path and fc.data_path.split('"')[1].startswith(OWNED_PRE):
        WORK.fcurves.remove(fc)
rig.animation_data.action = WORK
sc.frame_set(0); upd()
for s in 'RL':
    pb = rig.pose.bones['upper_arm_parent.' + s]
    pb['IK_FK'] = 0.0; pb['IK_Stretch'] = 0.0; pb['pole_vector'] = 1
upd()


def wbone(n):
    return (AW @ rig.pose.bones[n].matrix).copy()


def set_world(bn, Mw):
    rig.pose.bones[bn].matrix = AW.inverted() @ Mw
    upd()


EYE_R = (ch.matrix_world @ ch.pose.bones['EyeRight'].matrix).translation.copy()
FWD = Vector((0, -1, 0))
CAM_ROT = Rz(180)


def place_eye(eye):
    want = eye + FWD * EYE_GAP
    return T(want - CAM_ROT.to_3x3() @ EYEPIECE) @ CAM_ROT


# ------------------------------------------------------------------ props in the scene
def append_collection(path, name):
    with bpy.data.libraries.load(path, link=False) as (src, dst):
        dst.collections = [name]
    c = dst.collections[0]
    sc.collection.children.link(c)
    return c


def attach(obj, sub, basis):
    obj.matrix_world = Matrix()
    c = obj.constraints.new('CHILD_OF'); c.target = rig; c.subtarget = sub
    c.inverse_matrix = Matrix()
    obj.matrix_basis = basis


camc = append_collection(os.path.join(HERE, 'game', 'Pentra_KE100_game.blend'), 'Pentra_KE100_LOD0')
for o in list(camc.objects):
    if o.name.startswith(('KE100_LOD1', 'KE100_LOD2', 'UCX_')):
        bpy.data.objects.remove(o, do_unlink=True)
crig = bpy.data.objects['KE100_Rig']
attach(crig, 'prop.R', MODEL_TO_ITEM)
LENS = {'28': ('Lens_28mm.001', 'PM28'), '50': ('Lens_50mm.001', 'PM50'), '200': ('Lens_200mm.001', 'PM200')}
LENS_TO_MOUNT = T(MOUNT) @ Rz(180) @ Matrix.Diagonal((MM, MM, MM, 1))


def lens_of(mm):
    cname, pre = LENS[mm]
    lc = append_collection(os.path.join(HERE, 'game', 'Pentra_M_Lenses_game.blend'), cname)
    for o in list(lc.objects):
        if o.name.startswith((pre + '_LOD1', pre + '_LOD2', 'UCX_')):
            bpy.data.objects.remove(o, do_unlink=True)
    lr = bpy.data.objects[pre + '_Rig']
    attach(lr, 'prop.R', LENS_TO_MOUNT)
    return lr, bpy.data.objects[pre + '_LOD0']


# ------------------------------------------------------------------ finger kinematics
FINGERS = ('thumb', 'f_index', 'f_middle', 'f_ring', 'f_pinky')
PALM_OF = {'f_index': 'palm.01', 'f_middle': 'palm.02', 'f_ring': 'palm.03', 'f_pinky': 'palm.04', 'thumb': 'palm.01'}


def chain(side, fn):
    return [f'DEF-{fn}.0{i}.{side}' for i in (1, 2, 3)]


def rest_rel(side):
    """per finger: rest matrices of each chain bone relative to its parent (palm for .01)."""
    out = {}
    for fn in FINGERS:
        par = REST[f'ORG-{PALM_OF[fn]}.{side}']
        bs = chain(side, fn)
        rels = [par.inverted() @ REST[bs[0]], REST[bs[0]].inverted() @ REST[bs[1]], REST[bs[1]].inverted() @ REST[bs[2]]]
        out[fn] = rels
    return out


RELS = {s: rest_rel(s) for s in 'RL'}
HAND_REL = {s: {n: REST[f'DEF-hand.{s}'].inverted() @ REST[n] for n in REST
                if n.endswith('.' + s) and ('palm' in n or n == f'DEF-hand.{s}' or 'thumb' in n or 'f_' in n)} for s in 'RL'}


def finger_rot(fn, a):
    """a: joint angles in degrees. Fingers: (mcp_flex, spread, pip, dip). Thumb: (x, z, y, mcp, ip)."""
    if fn == 'thumb':
        q1 = Euler((R(a[0]), R(a[2]), R(a[1])), 'XYZ').to_matrix().to_4x4()
        return [q1, Rx(a[3]), Rx(a[4])]
    return [(Rz(a[1]) @ Rx(a[0])), Rx(a[2]), Rx(a[3])]


LIVE = {}


def live_rel(side):
    """bones that ride on the hand, relative to DEF-hand, measured on the live rig (finger controls zeroed)."""
    if side not in LIVE:
        clear_hand_controls(side)
        hw = wbone(f'DEF-hand.{side}')
        LIVE[side] = {n: hw.inverted() @ wbone(n) for n in REST
                      if (n.startswith('DEF-') or n.startswith('ORG-palm')) and ('.' + side) in n
                      and ('hand' in n or 'palm' in n or 'forearm' in n)}
    return LIVE[side]


def finger_world(side, fn, hand_w, a):
    palm = hand_w @ live_rel(side)[f'ORG-{PALM_OF[fn]}.{side}']
    rels = RELS[side][fn]; rots = finger_rot(fn, a)
    m1 = palm @ rels[0] @ rots[0]
    m2 = m1 @ rels[1] @ rots[1]
    m3 = m2 @ rels[2] @ rots[2]
    return dict(zip(chain(side, fn), (m1, m2, m3)))


def hand_static(side, hand_w):
    """DEF bones that move rigidly with the hand (hand, palms, thumb/finger roots at rest)."""
    return {n: hand_w @ M for n, M in live_rel(side).items() if n.startswith('DEF-')}


# ------------------------------------------------------------------ geometry queries
class Solid:
    def __init__(self, objs):
        dg = bpy.context.evaluated_depsgraph_get()
        verts, polys = [], []
        for o in objs:
            e = o.evaluated_get(dg); me = e.to_mesh()
            off = len(verts)
            mw = o.matrix_world
            verts += [mw @ v.co for v in me.vertices]
            polys += [[off + i for i in p.vertices] for p in me.polygons]
            e.to_mesh_clear()
        self.bvh = BVHTree.FromPolygons(verts, polys, epsilon=0.0)

    def sd(self, p):
        loc, n, i, d = self.bvh.find_nearest(Vector(p))
        if loc is None:
            return 1.0, None, None
        s = 1.0 if (Vector(p) - loc).dot(n) >= 0 else -1.0
        return s * d, loc, n

    def hit(self, origin, direction):
        loc, n, i, d = self.bvh.ray_cast(Vector(origin), Vector(direction).normalized(), 1.0)
        return loc, n


# ------------------------------------------------------------------ cost pieces
SKIN = {s: Skin(s) for s in 'RL'}
PALMAR = {}


def palmar_sets(side):
    """vertex index sets (into SKIN rows): finger pads (distal, palm side), proximal finger, palm disk."""
    sk = SKIN[side]
    P = REST
    hand = P[f'DEF-hand.{side}']
    out = {}
    rows = np.arange(len(sk.idx))
    vr = sk.vr[:, :3]
    # palm normal at rest from the palm bones (DEF-hand local): the direction fingers curl toward
    i_h, p_h = P[f'DEF-palm.01.{side}'].translation, P[f'DEF-palm.04.{side}'].translation
    flex_dir = {}
    for fn in FINGERS:
        b2 = P[chain(side, fn)[2]]
        # local +X rotation curls the finger: the palm side of the distal bone is where its tail goes when curled
        curled = b2 @ Rx(40) @ Vector((0, b2.to_3x3().col[1].length * 0 + 0.026, 0))
        flex_dir[fn] = ((b2 @ Rx(40) @ Vector((0, 0.02, 0))) - (b2 @ Vector((0, 0.02, 0)))).normalized()
    for fn in FINGERS:
        bs = chain(side, fn)
        dist = np.array([sk.dom[r] == bs[2] for r in rows])
        allf = np.array([sk.dom[r] in bs for r in rows])
        b3 = P[bs[2]]
        c = np.array(b3.translation[:])
        d = np.array(flex_dir[fn][:])
        ax = np.array(b3.to_3x3().col[1].normalized()[:])
        rel = vr - c
        along = rel @ ax
        side_ = rel @ d
        pad = dist & (side_ > 0.002) & (along > 0.006)
        out[fn] = dict(pad=rows[pad], all=rows[allf], flex=d)
    hb = [f'DEF-hand.{side}'] + [f'DEF-palm.0{i}.{side}' for i in range(1, 5)]
    palm_rows = np.array([sk.dom[r] in hb for r in rows])
    # palm surface normal at rest: toward where the fingers curl
    # palm normal from the knuckle row and the finger direction; sign: the way the proximal middle bone flexes
    wr = P[f'DEF-hand.{side}'].translation
    p2 = P[f'DEF-palm.02.{side}']
    knuckle = p2 @ Vector((0, rig.data.bones[f'DEF-palm.02.{side}'].length, 0))
    fd = (knuckle - wr).normalized()
    lat = (P[chain(side, 'f_index')[0]].translation - P[chain(side, 'f_pinky')[0]].translation)
    n = lat.cross(fd).normalized()
    b1 = P[chain(side, 'f_middle')[0]]
    fl = (b1 @ Rx(40) @ Vector((0, 0.03, 0))) - (b1 @ Vector((0, 0.03, 0)))
    if fl.dot(n) < 0:
        n = -n
    pn = np.array(n[:])
    pc = np.mean([(P[f'DEF-palm.0{i}.{side}'] @ Vector((0, rig.data.bones[f'DEF-palm.0{i}.{side}'].length * 0.5, 0)))[:]
                  for i in range(1, 5)], axis=0)
    pc = pc + 0.5 * (np.array(P[f'DEF-palm.02.{side}'].tail_local[:]) if False else 0)
    rel = vr - pc
    disk = palm_rows & ((rel @ pn) > 0.010) & (np.linalg.norm(rel - np.outer(rel @ pn, pn), axis=1) < 0.03)
    out['palm'] = dict(disk=rows[disk], all=rows[palm_rows], normal=pn)
    return out


# ------------------------------------------------------------------ hand state and evaluation
class Hand:
    def __init__(self, side, solid, spec):
        self.side = side; self.solid = solid; self.spec = spec
        self.sets = palmar_sets(side)
        self.ang = {fn: list(spec['fingers'][fn]['start']) for fn in FINGERS}

    def bones(self, hand_w, ang=None):
        ang = ang or self.ang
        M = hand_static(self.side, hand_w)
        for fn in FINGERS:
            M.update(finger_world(self.side, fn, hand_w, ang[fn]))
        return M

    def verts(self, hand_w, ang=None):
        return SKIN[self.side].pose(self.bones(hand_w, ang))

    def sd_rows(self, V, rows):
        return np.array([self.solid.sd(V[r])[0] for r in rows]) if len(rows) else np.zeros(0)

    STRIDE = 3

    def finger_cost(self, fn, hand_w, a, V=None, detail=False):
        sp = self.spec['fingers'][fn]
        ang = dict(self.ang); ang[fn] = a
        M = hand_static(self.side, hand_w); M.update(finger_world(self.side, fn, hand_w, a))
        sk = SKIN[self.side]
        S = self.sets[fn]
        rows = S['all'] if detail else S['all'][::self.STRIDE]
        Vf = np.zeros((len(sk.idx), 3))
        part = sk.pose({**self.bones(hand_w, ang)}) if V is None else V
        sds = self.sd_rows(part, rows)
        pen = np.clip(-sds - 0.0008, 0, None)
        c = 4e6 * float((pen ** 2).sum())
        pad = part[S['pad']].mean(axis=0) if len(S['pad']) else part[rows].mean(axis=0)
        info = {}
        if sp.get('target') is not None:
            t = np.array(sp['target'])
            e = np.linalg.norm(pad - t)
            c += 1e5 * e * e
            info['err_mm'] = e * 1000
        padsd = self.sd_rows(part, S['pad'])
        if len(padsd):
            gap = padsd.min()
            want = sp.get('gap', 0.0005)
            if sp.get('touch', True):
                c += 3e5 * (gap - want) ** 2
            info['pad_gap_mm'] = gap * 1000
        info['pen_mm'] = float(max(0.0, -sds.min()) * 1000) if len(sds) else 0.0
        # prior: preferred shape, tendon coupling, limits
        pref = sp['pref']
        for k, (x, p) in enumerate(zip(a, pref)):
            c += sp.get('w_pref', 0.6) * ((x - p) / 30.0) ** 2
        if fn != 'thumb':
            c += 25.0 * ((a[3] - 0.67 * a[2]) / 30.0) ** 2 * (0.4 if sp.get('pressed') else 1.0)
            c += 4.0 * (a[1] / 30.0) ** 2   # fingers fan only a little
        if detail:
            return c, info
        return c

    def solve_finger(self, fn, hand_w, iters=3, step0=12.0):
        sp = self.spec['fingers'][fn]
        lo, hi = sp['lo'], sp['hi']
        best = list(self.ang[fn]); bc = self.finger_cost(fn, hand_w, best)
        for restart in range(iters):
            step = step0
            cur, cc = list(best), bc
            if restart:
                cur = [min(h, max(l, x + random.uniform(-15, 15))) for x, l, h in zip(best, lo, hi)]
                cc = self.finger_cost(fn, hand_w, cur)
            while step > 0.4:
                improved = False
                for k in range(len(cur)):
                    for sgn in (1, -1):
                        trial = list(cur); trial[k] = min(hi[k], max(lo[k], trial[k] + sgn * step))
                        tc = self.finger_cost(fn, hand_w, trial)
                        if tc < cc:
                            cur, cc, improved = trial, tc, True
                if not improved:
                    step *= 0.5
            if cc < bc:
                best, bc = cur, cc
        self.ang[fn] = best
        return bc

    def palm_cost(self, hand_w, detail=False):
        V = self.verts(hand_w)
        S = self.sets['palm']
        sds = self.sd_rows(V, S['all'] if detail else S['all'][::self.STRIDE])
        pen = np.clip(-sds - 0.0015, 0, None)
        c = 4e6 * float((pen ** 2).sum())
        disk = self.sd_rows(V, S['disk'])
        want = self.spec.get('palm_gap', 0.002)
        if self.spec.get('palm_touch', True) and len(disk):
            c += 3e5 * (disk.min() - want) ** 2
        if detail:
            return c, dict(palm_gap_mm=float(disk.min() * 1000) if len(disk) else None, palm_pen_mm=float(max(0, -sds.min()) * 1000))
        return c


def wrist_matrix(side, frame, w):
    """w = (x, y, z, rx, ry, rz) in the item frame: hand frame built from finger dir/palm normal, then small rotations."""
    pos, fdir, pn = Vector(w[0:3]), Vector(w[6:9]), Vector(w[9:12])
    y = fdir.normalized(); z = (pn - y * pn.dot(y)).normalized(); x = y.cross(z)
    B = Matrix((x, y, z)).transposed().to_4x4()
    B = Euler((R(w[3]), R(w[4]), R(w[5])), 'XYZ').to_matrix().to_4x4() @ B
    return frame @ T(pos) @ B


HAND_AXES = {}


def hand_axes(side):
    """rest-pose hand bone frame expressed as (finger dir, palm normal) so a target frame can be mapped onto it."""
    hr = REST[f'DEF-hand.{side}']
    p2 = REST[f'DEF-palm.02.{side}']
    tail = p2 @ Vector((0, rig.data.bones[f'DEF-palm.02.{side}'].length, 0))
    fdir = tail - hr.translation
    fdir = hr.to_3x3().inverted() @ fdir
    pn = Vector(palmar_sets(side)['palm']['normal'])
    pn = hr.to_3x3().inverted() @ pn
    y = fdir.normalized(); z = (pn - y * pn.dot(y)).normalized(); x = y.cross(z)
    return Matrix((x, y, z)).transposed().to_4x4()


def hand_world(side, frame, w):
    """DEF-hand world matrix whose finger dir / palm normal match the requested ones."""
    if side not in HAND_AXES:
        HAND_AXES[side] = hand_axes(side)
    Wt = wrist_matrix(side, frame, w)
    return Wt @ HAND_AXES[side].inverted()


def solve_wrist(hand, frame, w0, rounds=2, steps=(0.006, 4.0)):
    w = list(w0)

    def total(wv, fine=False):
        hw = hand_world(hand.side, frame, wv)
        c = hand.palm_cost(hw)
        for fn in FINGERS:
            c += hand.solve_finger(fn, hw, iters=1 if not fine else 2, step0=8.0)
        c += hand.spec.get('w_wrist', 0.3) * sum((wv[k] - w0[k]) ** 2 for k in range(3)) / 0.01 ** 2
        c += 0.5 * sum(((wv[k] - w0[k]) / 15.0) ** 2 for k in range(3, 6))
        return c
    best = total(w)
    for r in range(rounds):
        dp, da = steps
        while dp > 0.0008:
            improved = False
            for k in range(6):
                for sgn in (1, -1):
                    t = list(w); t[k] += sgn * (dp if k < 3 else da)
                    c = total(t)
                    if c < best:
                        best, w, improved = c, t, True
            if not improved:
                dp *= 0.5; da *= 0.5
        print('WRIST round', r, [round(x, 4) for x in w[:6]], 'cost', round(best, 2))
    total(w, fine=True)
    return w


def clear_hand_controls(side):
    """zero every finger control that is not solved here (masters, palm spread), so the DEF chain = rest @ our rotations"""
    for fn in FINGERS:
        for n in (f'{fn}.01_master.{side}', f'{fn}.01.{side}', f'{fn}.02.{side}', f'{fn}.03.{side}'):
            pb = rig.pose.bones.get(n)
            if pb:
                pb.rotation_mode = 'QUATERNION'; pb.rotation_quaternion = Quaternion(); pb.location = (0, 0, 0); pb.scale = (1, 1, 1)
    for n in (f'palm.{side}',):
        pb = rig.pose.bones.get(n)
        if pb:
            pb.rotation_euler = (0, 0, 0); pb.rotation_quaternion = Quaternion(); pb.scale = (1, 1, 1)
    upd()


# ------------------------------------------------------------------ apply to the rig
def apply_hand(hand, hw, pole):
    s = hand.side
    # hand_ik is the IK control: its world matrix = DEF-hand rest offset applied
    ctrl_off = REST[f'DEF-hand.{s}'].inverted() @ (AW @ rig.pose.bones[f'hand_ik.{s}'].bone.matrix_local)
    set_world(f'hand_ik.{s}', hw @ ctrl_off)
    pt = rig.pose.bones[f'upper_arm_ik_target.{s}']
    set_world(f'upper_arm_ik_target.{s}', T(pole) @ Matrix(((1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 1, 0), (0, 0, 0, 1))))
    clear_hand_controls(s)
    for fn in FINGERS:
        a = hand.ang[fn]
        rots = finger_rot(fn, a)
        ctrl = [f'{fn}.0{i}.{s}' for i in (1, 2, 3)]
        for c, M in zip(ctrl, rots):
            pb = rig.pose.bones[c]
            pb.rotation_mode = 'QUATERNION'
            pb.rotation_quaternion = M.to_quaternion()
    m = rig.pose.bones.get(f'thumb.01_master.{s}')
    for fn in FINGERS:
        mb = rig.pose.bones.get(f'{fn}.01_master.{s}')
        if mb:
            mb.rotation_quaternion = Quaternion()
    upd()
    got = wbone(f'DEF-hand.{s}')
    err = (got.translation - hw.translation).length * 1000
    aerr = math.degrees(got.to_quaternion().rotation_difference(hw.to_quaternion()).angle)
    print(f'IK {s}: wrist error {err:.1f} mm, {aerr:.1f} deg')
    return err, aerr


# ------------------------------------------------------------------ pose specs (item frame, metres / degrees)
def F(start, pref, lo, hi, target=None, **kw):
    d = dict(start=start, pref=pref, lo=lo, hi=hi, target=target); d.update(kw); return d


FL_LO, FL_HI = [-8, -18, 0, 0], [90, 18, 105, 80]
TH_LO, TH_HI = [-40, -50, -40, -10, -10], [60, 50, 40, 55, 80]


def specs(solid, lens_mm):
    """contact targets come from ray hits on the real meshes, so they sit exactly on the surface."""
    def on(origin, direction, frame):
        o = frame @ Vector(origin); d = frame.to_3x3() @ Vector(direction)
        loc, n = solid.hit(o, d)
        if loc is None:
            raise RuntimeError(f'no hit from {origin} along {direction}')
        return loc
    return on


# ------------------------------------------------------------------ render
def setup_render():
    sc.render.engine = 'BLENDER_EEVEE_NEXT'
    sc.render.resolution_x = 900; sc.render.resolution_y = 900
    sc.render.film_transparent = False
    sc.eevee.taa_render_samples = 32
    w = sc.world or bpy.data.worlds.new('W'); sc.world = w; w.use_nodes = True
    w.node_tree.nodes['Background'].inputs[0].default_value = (0.55, 0.57, 0.6, 1)
    sc.view_settings.view_transform = 'AgX'; sc.view_settings.look = 'AgX - Medium High Contrast'
    w.node_tree.nodes['Background'].inputs[1].default_value = 0.35
    for n, loc, en in (('key', (-1.2, -1.6, 2.4), 160), ('fill', (1.4, -0.8, 1.8), 50), ('rim', (0.4, 1.6, 2.2), 90)):
        ld = bpy.data.lights.new(n, 'AREA'); ld.energy = en; ld.size = 1.2
        lo = bpy.data.objects.new(n, ld); sc.collection.objects.link(lo); lo.location = loc
        lo.rotation_euler = (Vector((0, 0, 1.4)) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
    clay = bpy.data.materials.new('clay'); clay.use_nodes = True
    clay.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (0.36, 0.38, 0.33, 1)
    skin = bpy.data.materials.new('skin'); skin.use_nodes = True
    b = skin.node_tree.nodes['Principled BSDF']
    b.inputs['Base Color'].default_value = (0.72, 0.52, 0.42, 1); b.inputs['Roughness'].default_value = 0.55
    for o in list(bpy.data.objects):
        if o.type != 'MESH' or o.parent is not ch:
            continue
        if o.name.startswith(('Helmet', 'BreadBag', 'Canteen', 'Shovel', 'FAK', 'Pouches', 'eyeLeftSpec', 'eyeRightSpec')):
            o.hide_render = True
            continue
        o.data.materials.clear(); o.data.materials.append(skin if o.name.startswith(('Head', 'Hands', 'eye')) else clay)
    for o in bpy.data.objects:
        if o.name.startswith('WGT-') or o.name == 'EntityPositionReference':
            o.hide_render = True


def shot(name, loc, target, lens=50, hide=(), path=None):
    cd = bpy.data.cameras.new(name); cd.lens = lens; cd.clip_start = 0.01
    co = bpy.data.objects.new(name, cd); sc.collection.objects.link(co)
    co.location = loc; co.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
    sc.camera = co
    hidden = []
    for n in hide:
        o = bpy.data.objects.get(n)
        if o and not o.hide_render:
            o.hide_render = True; hidden.append(o)
    sc.render.filepath = path
    bpy.ops.render.render(write_still=True)
    for o in hidden:
        o.hide_render = False
    return path


def sheet(paths, out, cols=3):
    ims = [bpy.data.images.load(p) for p in paths]
    w, h = ims[0].size
    rows = (len(ims) + cols - 1) // cols
    A = np.ones((h * rows, w * cols, 4), dtype=np.float32)
    for i, im in enumerate(ims):
        a = np.array(im.pixels[:], dtype=np.float32).reshape(h, w, 4)
        r, c = i // cols, i % cols
        A[(rows - 1 - r) * h:(rows - r) * h, c * w:(c + 1) * w] = a
    img = bpy.data.images.new('sheet', w * cols, h * rows, alpha=True)
    img.pixels = A.ravel(); img.filepath_raw = out; img.file_format = 'PNG'; img.save()
    for im, p in zip(ims, paths):
        bpy.data.images.remove(im); os.remove(p)
    print('SHEET', out)


# ------------------------------------------------------------------ main
exec(open(os.path.join(HERE, 'grip_poses.py'), encoding='utf8').read())
