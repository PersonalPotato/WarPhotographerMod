# Film out / film in / lens change. exec'd inside anim_poses.py (shares its helpers).
# Left-hand contact poses are solved once with the grip solver (grip_lab.Hand) against the real meshes and cached in
# anim/actions/keyposes_<stance>_<lens>.json; the motion chains them. While the hand holds something (crank, knob,
# cassette, door, lens) it is rigidly attached to that part, so the contact cannot drift.

KP_PATH = os.path.join(AOUT, f'keyposes_{stance}_{lens_mm}.json')
KP = json.load(open(KP_PATH)) if os.path.exists(KP_PATH) else {}
for k in [a for a in ARGS if a.startswith('resolve=')]:
    for n in k.split('=')[1].split(','): KP.pop(n, None)
L_FING = [k for k in CTRL if k.endswith('.L') and k.startswith(('thumb', 'f_', 'palm'))]
GRIP_F = {k: list(BASEQ[k]) for k in L_FING}
GRIP_REL = Matrix(G['hand_ik']['L'])
IDQ = [1.0, 0.0, 0.0, 0.0]
ELBOW_OPT = 'noelbow' not in ARGS
FA_K = 0.0


def M2L(M): return [list(r) for r in M]


def C3(v): return Vector(v)


# ------------------------------------------------------------------ camera states
def pitched(p, deg):
    return T(p) @ (CAM0.to_3x3() @ Rx(deg).to_3x3()).to_4x4()


CAM_FILM = pitched(CAM0.translation + Vector((0.0, -0.06, -0.30)), -45)
# lens change: camera in close at the chest, turned so the lens points up and to the player's left (mount in view)
CAM_LENS = T(CAM0.translation + Vector((0.00, -0.07, -0.29))) @ (CAM0.to_3x3() @ Rz(70).to_3x3() @ Rx(10).to_3x3()).to_4x4()
# where the left hand takes a cassette / lens out of sight: the belt, left front. Relative to the left thigh joint so
# it follows the stance (standing value (0.215, -0.10, 1.02) world)
upd(); HIP = wbone('DEF-thigh.L').translation + Vector((0.151, -0.138, 0.132))
HEAD_F, HEAD_L = 30, 18
if stance == 'prone':
    # lying on the elbows: the camera can't drop to the chest, it comes down just under the face and tips back;
    # things are put down on the ground beside the left shoulder instead of the belt
    CAM_FILM = pitched(CAM0.translation + Vector((0.0, -0.11, -0.12)), -32); print('PRONE eye z', round(CAM0.translation.z, 3))
    CAM_LENS = T(CAM0.translation + Vector((0.0, -0.12, -0.10))) @ (CAM0.to_3x3() @ Rz(70).to_3x3() @ Rx(5).to_3x3()).to_4x4()
    HIP = wbone('DEF-upper_arm.L').translation + Vector((0.16, -0.10, -0.06))
    HEAD_F, HEAD_L = 12, 8

# cassette: simple 35 mm cartridge in the chamber (centre on the rewind fork axis)
CAS_C = Vector((-0.0465, -0.0720, -0.0300))
CAS_PIV = Vector((-0.0465, -0.0720, -0.0125))  # tilts about its top end (under the fork)


def make_cassette(name):
    import bmesh
    bm = bmesh.new()
    def cyl(r, z0, z1, seg=40):
        g = bmesh.ops.create_cone(bm, cap_ends=True, segments=seg, radius1=r, radius2=r, depth=z1 - z0)
        bmesh.ops.translate(bm, verts=g['verts'], vec=(0, 0, (z0 + z1) / 2))
        return g['verts']
    v_shell = cyl(0.0122, -0.0175, 0.0165)
    v_caps = cyl(0.0127, -0.0190, -0.0175) + cyl(0.0127, 0.0165, 0.0180)
    v_hub = cyl(0.0042, 0.0180, 0.0200, 20) + cyl(0.0042, -0.0205, -0.0190, 20)
    g = bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=(0.0050, 0.0080, 0.0300), verts=g['verts'])
    bmesh.ops.translate(bm, verts=g['verts'], vec=(0.0130, -0.0040, -0.0005))
    v_lip = g['verts']
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    o = bpy.data.objects.new(name, me); sc.collection.objects.link(o)
    mats = []
    for mn, col, rough, met in (('cas_shell', (0.55, 0.06, 0.03, 1), 0.35, 0.0), ('cas_cap', (0.62, 0.62, 0.6, 1), 0.3, 1.0),
                                ('cas_lip', (0.02, 0.02, 0.02, 1), 0.6, 0.0)):
        m = bpy.data.materials.get(mn) or bpy.data.materials.new(mn); m.use_nodes = True
        b = m.node_tree.nodes['Principled BSDF']; b.inputs['Base Color'].default_value = col
        b.inputs['Roughness'].default_value = rough; b.inputs['Metallic'].default_value = met
        me.materials.append(m)
    zc = np.array([v.co.z for v in me.vertices]); rr = np.array([math.hypot(v.co.x, v.co.y) for v in me.vertices])
    for p in me.polygons:
        c = p.center; r = math.hypot(c.x, c.y)
        p.material_index = 2 if c.x > 0.0105 and abs(c.z) < 0.0158 and r > 0.0118 else (0 if (abs(c.z) < 0.0170 and r > 0.0110) else 1)
        p.use_smooth = r > 0.011 and abs(c.z) < 0.0170
    o.rotation_mode = 'QUATERNION'
    return o


# film leader: a 24 mm ribbon (2D poly curve extruded across the film width) running from the cassette lip along the
# rails behind the gate to the take-up spool. Points are in the cassette's frame, so it rides with the cassette.
LEAD_Z = 0.0032                       # film centre above the cassette centre (lens axis)
LEAD_N = 16
LIP = Vector((0.0155, -0.0040))
RAIL_Y = -0.0110                      # film plane (cassette local y), just behind the gate plate
SPOOL = Vector((0.0930, -0.0010)); SPOOL_R = 0.0081


def make_leader():
    cu = bpy.data.curves.new('KE100_Leader', 'CURVE'); cu.dimensions = '2D'; cu.extrude = 0.012; cu.fill_mode = 'BOTH'
    sp = cu.splines.new('POLY'); sp.points.add(LEAD_N - 1)
    o = bpy.data.objects.new('KE100_Leader', cu); sc.collection.objects.link(o); o.rotation_mode = 'QUATERNION'
    m = bpy.data.materials.get('film_base') or bpy.data.materials.new('film_base'); m.use_nodes = True
    b = m.node_tree.nodes['Principled BSDF']; b.inputs['Base Color'].default_value = (0.09, 0.035, 0.012, 1)
    b.inputs['Roughness'].default_value = 0.25
    cu.materials.append(m)
    return o


def leader_pts(u, lift=0.0, tuck=0.0):
    """u: how far the tip has been drawn across (0 = 14 mm out of the lip, 1 = at the spool);
    lift: tip end raised off the rails toward the back (m); tuck: 0..1 tip wrapped onto the spool"""
    x0 = 0.0300; tip_x = LIP.x + 0.014 + (SPOOL.x - SPOOL_R * 0.6 - LIP.x - 0.014) * u
    pts = []
    for i in range(LEAD_N):
        t = i / (LEAD_N - 1)
        x = LIP.x + (tip_x - LIP.x) * t
        if x < x0: y = LIP.y + (RAIL_Y - LIP.y) * ease((x - LIP.x) / (x0 - LIP.x))
        else: y = RAIL_Y
        y -= lift * ease(max(0.0, (x - (tip_x - 0.025)) / 0.025))
        pts.append(Vector((x, y)))
    if tuck > 0:            # last points curl into the spool slot
        for k, i in enumerate(range(LEAD_N - 4, LEAD_N)):
            a = math.radians(200 - 40 * k * tuck)
            q = SPOOL + Vector((math.cos(a), math.sin(a))) * SPOOL_R
            pts[i] = pts[i].lerp(q, tuck * (k + 1) / 4)
    return pts


def tip_local(u, lift=0.0, tuck=0.0):
    p = leader_pts(u, lift, tuck); a, b = p[-2], p[-1]
    c = b + (a - b).normalized() * 0.005          # pinch 5 mm back from the end
    return Vector((c.x, c.y, LEAD_Z))


def set_leader(cas_w, u, lift=0.0, tuck=0.0, f=None, show=True):
    LEAD.hide_render = LEAD.hide_viewport = not show
    set_obj(LEAD, cas_w @ T(Vector((0, 0, LEAD_Z))))
    for pt, q in zip(LEAD.data.splines[0].points, leader_pts(u, lift, tuck)):
        pt.co = (q.x, q.y, 0.0, 1.0)
        if f is not None: pt.keyframe_insert('co', frame=f)
    if f is not None: key_obj(LEAD, f)


def set_obj(o, W):
    l, r, s = W.decompose(); o.location = l; o.rotation_quaternion = r; o.scale = s


def key_obj(o, f):
    for p in ('location', 'rotation_quaternion', 'scale', 'hide_render', 'hide_viewport'):
        o.keyframe_insert(p, frame=f)


# lens: drop the Child Of so it can leave the camera; mounted = item frame @ LENS_TO_MOUNT
for c in list(lr.constraints): lr.constraints.remove(c)
lr.rotation_mode = 'QUATERNION'


def lens_frame(cam_w, twist=0.0, out=0.0):
    return cam_w @ T(MOUNT + Vector((0, out, 0))) @ Ry(twist) @ T(-MOUNT)


# ------------------------------------------------------------------ camera rig parts in the item frame
def crig_bone_item(n, cam_w):
    upd(); Wb = crig.matrix_world @ crig.pose.bones[n].matrix
    Mi = cam_w.inverted() @ Wb
    return Mi.translation.copy(), (Mi.to_3x3() @ Vector((0, 1, 0))).normalized()


def set_cr(st):
    pbs = crig.pose.bones
    pbs['RewindKnob'].rotation_euler[1] = st.get('knob_rot', 0.0)
    pbs['RewindKnob'].location[1] = st.get('knob_up', 0.0)
    pbs['BackDoor'].rotation_euler[1] = st.get('door', 0.0)


def door_w():
    """door bone frame in world, without the camera rig's millimetre scale"""
    upd(); l, r, _ = (crig.matrix_world @ crig.pose.bones['BackDoor'].matrix).decompose()
    return Matrix.LocRotScale(l, r, Vector((1, 1, 1)))


def door_hold_w(cam):
    """hand on the door: position follows the door's contact point, orientation turns only 35% of the door angle"""
    ang = crig.pose.bones['BackDoor'].rotation_euler[1]
    cr0 = ang; crig.pose.bones['BackDoor'].rotation_euler[1] = 0.0; D0 = door_w()
    crig.pose.bones['BackDoor'].rotation_euler[1] = cr0; D1 = door_w()
    H0 = D0 @ KM('door')
    Pc0 = cam @ Vector((0.012, -0.0874, -0.028))          # finger contact on the door's outer face
    Pc1 = D1 @ (D0.inverted() @ Pc0)
    dq = D0.to_quaternion().slerp(D1.to_quaternion(), 0.35) @ D0.to_quaternion().inverted()
    pos = Pc1 + dq @ (H0.translation - Pc0)
    return Matrix.LocRotScale(pos, dq @ H0.to_quaternion(), Vector((1, 1, 1)))


DOOR_OPEN = -1.745

# head looks down at the camera while it is low: find which local sign of the neck/head bend tilts the face down
HEADB = [n for n in ('neck', 'head') if n in rig.pose.bones]
for n in HEADB: rig.pose.bones[n].rotation_mode = 'QUATERNION'
HEAD0 = {n: rig.pose.bones[n].rotation_quaternion.copy() for n in HEADB}


def set_head(deg):
    for n, share in zip(HEADB, (0.45, 0.55)):
        rig.pose.bones[n].rotation_quaternion = HEAD0[n] @ qx(deg * share)


upd(); y0 = (wbone('DEF-head') if 'DEF-head' in rig.pose.bones else wbone('head')).to_3x3() @ Vector((0, 1, 0))
set_head(20); upd(); y1 = (wbone('DEF-head') if 'DEF-head' in rig.pose.bones else wbone('head')).to_3x3() @ Vector((0, 1, 0))
HEAD_SIGN = 1.0 if y1.y < y0.y else -1.0      # character faces -Y: looking down tips the head axis toward -Y
set_head(0); upd()
KEYED += HEADB

# ------------------------------------------------------------------ keypose solver (left hand)
def read_fing():
    out = {}
    for k in L_FING:
        pb = rig.pose.bones[k]
        q = pb.rotation_quaternion.copy() if pb.rotation_mode == 'QUATERNION' else pb.rotation_euler.to_quaternion()
        out[k] = list(q)
    return out


def solve_key(name, frame, tgt_objs, col_objs, spec):
    if name in KP: return
    t0 = time.time()
    s_t = Solid(tgt_objs); s_c = Solid(col_objs)
    on = specs(s_t, None)
    def surf(o, d, lift=0.0):
        loc = on(o, d, frame); n = frame.to_3x3() @ Vector(d)
        return np.array((loc - n.normalized() * lift)[:])
    g = spec(surf)
    g.setdefault('w_wrist', 0.04)
    h = Hand('L', s_c, g)
    # start the wrist where the hand's own shape puts the contact pads on their targets (rotation from the spec)
    w = list(g['wrist'])
    def place_pos(w):
        for it in range(3):
            V = h.verts(hand_world('L', frame, w)); offs = []
            for fn in FINGERS:
                t = g['fingers'][fn]['target']
                if t is not None: offs.append(np.array(t) - V[h.sets[fn]['pad']].mean(0))
            off = frame.inverted().to_3x3() @ Vector(np.mean(offs, 0))
            w[0:3] = list(Vector(w[0:3]) + off)
    place_pos(w)
    # turn the hand toward the line of the forearm the arm would naturally give it (elbow low), so the wrist is
    # never bent more than ~STRAIGHT degrees past rest; contacts are then re-placed and the solver closes the grip
    ctrl_off0 = REST['DEF-hand.L'].inverted() @ (AW @ rig.pose.bones['hand_ik.L'].bone.matrix_local)
    for it in range(4):
        set_world('hand_ik.L', hand_world('L', frame, w) @ ctrl_off0)
        POLE_TH.pop('L', None); place_elbow('L'); POLE_TH.pop('L', None)
        P = [wbone(n).translation for n in _JN('L')]
        fa = (P[1] - P[0]).normalized(); hd = (P[2] - P[1]).normalized()
        a = math.degrees(fa.angle(hd)) - REST_ANG
        print('STRAIGHTEN', name, it, round(a, 1))
        if a <= STRAIGHT + 3: break
        Rw = Matrix.Rotation(math.radians(a - STRAIGHT), 3, hd.cross(fa).normalized())
        Rf = frame.to_3x3(); Ri = Rf.inverted()
        w[6:9] = list((Ri @ (Rw @ (Rf @ Vector(w[6:9])))).normalized()); w[9:12] = list((Ri @ (Rw @ (Rf @ Vector(w[9:12])))).normalized())
        place_pos(w)
    # back off along the palm normal so the hand starts outside the part, the solver then closes in
    w[0:3] = list(Vector(w[0:3]) - Vector(w[9:12]).normalized() * 0.004)
    g['wrist'] = w
    w = solve_wrist(h, frame, w, rounds=3)
    hw = hand_world('L', frame, w)
    for fn in FINGERS:
        h.STRIDE = 1; h.solve_finger(fn, hw, iters=2, step0=4.0)
    rep = {fn: {k: round(v, 1) for k, v in h.finger_cost(fn, hw, h.ang[fn], detail=True)[1].items()} for fn in FINGERS}
    rep['palm'] = h.palm_cost(hw, detail=True)[1]
    ctrl_off = REST['DEF-hand.L'].inverted() @ (AW @ rig.pose.bones['hand_ik.L'].bone.matrix_local)
    ik = apply_hand(h, hw, frame @ Vector(g.get('pole', (-0.30, -0.25, -0.50))))
    KP[name] = dict(rel=M2L(frame.inverted() @ hw @ ctrl_off), fing=read_fing(), rep=rep, ik=ik)
    print('KEY %s %.0fs ik %.1fmm' % (name, time.time() - t0, ik[0]), json.dumps(rep))
    json.dump(KP, open(KP_PATH, 'w'), indent=1)


def thumb_side():
    """which way the left thumb sits for a hand frame (finger dir f, palm normal n): +1 means along f x n"""
    hw = hand_world('L', Matrix(), [0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1])
    th = (hw @ (REST['DEF-hand.L'].inverted() @ REST['DEF-thumb.02.L'])).translation
    return 1.0 if th.x > 0 else -1.0


TS = thumb_side()
print('THUMB SIDE (left hand) %+d' % TS)


def hand_frame(f, n):
    """wrist 6-12: finger dir, palm normal"""
    return list(Vector(f).normalized()) + list(Vector(n).normalized())


FREE = lambda st: F(st, st, FL_LO, FL_HI, target=None, touch=False, w_pref=2.5)
TFREE = lambda st: F(st, st, TH_LO, TH_HI, target=None, touch=False, w_pref=2.5)


def solve_all():
    """Left-hand contact poses. Hand orientation is given in WORLD terms at the posed camera (as the player sees it):
    back of the hand toward the eye or outward, palm toward the part, forearm reaching forward from the body.
    FWD = away from the body, IN = toward the body midline (character faces -Y, its right is -X)."""
    FWD, IN, UPW = Vector((0, -1, 0)), Vector((-1, 0, 0)), Vector((0, 0, 1))
    head_ = bpy.data.objects['Head_LOD0']

    SH = REST['DEF-upper_arm.L'].translation
    def orient(frame, f_w, n_w, k=FA_K):
        # lean the finger direction toward the forearm's line (elbow low beside the body -> part), so the wrist stays
        # near straight; the palm normal keeps its sense
        elb = SH + Vector((0.07, -0.06, -0.26))
        fa = (frame.translation - elb).normalized()
        f_w = (Vector(f_w).normalized() + fa * k).normalized(); n_w = Vector(n_w); n_w = (n_w - f_w * n_w.dot(f_w)).normalized()
        Ri = frame.inverted().to_3x3()
        return list((Ri @ f_w).normalized()) + list((Ri @ n_w).normalized()), f_w, n_w

    def thumb_dir_w(f_w, n_w):
        return (TS * f_w.cross(n_w)).normalized()

    def wsurf_fn(surf, frame):
        Fi = frame.inverted()
        return lambda o_w, d_w: surf(tuple(Fi @ Vector(o_w)), tuple(Fi.to_3x3() @ Vector(d_w)))

    # ---------------- film: camera low, back toward the eyes
    cam = CAM_FILM
    set_state(cam); set_cr({}); upd()
    IX, IY, IZ = (cam.to_3x3() @ Vector(a) for a in ((1, 0, 0), (0, 1, 0), (0, 0, 1)))
    piv, ax = crig_bone_item('RewindKnob', cam)
    Kw = cam @ Vector((piv.x, piv.y, 0.0112))
    print('FILM axes world: lens', np.round(np.array(IY[:]), 2), 'top', np.round(np.array(IZ[:]), 2))

    # rewind knob pinch: hand reaches forward-down onto the knob, palm facing inward (handshake), thumb on the knob's
    # far side from the index; pinch axis = thumb direction
    def sp_knob(surf):
        ws = wsurf_fn(surf, cam)
        fr, f_w, n_w = orient(cam, FWD + IN * 0.45, -UPW)
        td = thumb_dir_w(f_w, n_w); td = (td - ax_w * td.dot(ax_w)).normalized()
        return dict(wrist=[0, 0, 0, 0, 0, 0] + fr, palm_touch=False,
                    fingers=dict(thumb=F([10, 0, 0, 20, 20], [10, 0, 0, 20, 20], TH_LO, TH_HI, target=ws(Kw + td * 0.03, -td), gap=0.0003),
                                 f_index=F([45, 0, 60, 40], [45, 0, 60, 40], FL_LO, FL_HI, target=ws(Kw - td * 0.03, td), gap=0.0003),
                                 f_middle=FREE([60, 0, 75, 50]), f_ring=FREE([65, 0, 80, 55]), f_pinky=FREE([70, 0, 80, 55])))
    ax_w = (cam.to_3x3() @ ax).normalized()
    solve_key('knob', cam, [camo], [camo, lens_obj, head_], sp_knob)

    # cassette hook (door open): fingers flat-ish down the open back, palm onto the cassette's back face,
    # back of the hand toward the eye
    set_state(cam); set_cr({'door': DOOR_OPEN, 'knob_up': 4.5}); upd()
    CASW = cam @ T(CAS_C); set_obj(CAS, CASW); CAS.hide_render = CAS.hide_viewport = False; upd()
    def sp_hook(surf):
        ws = wsurf_fn(surf, CASW)
        fr, f_w, n_w = orient(CASW, FWD + IN * 0.45, -UPW)
        c = CASW.translation
        return dict(wrist=[0, 0, 0, 0, 0, 0] + fr, palm_touch=False,
                    fingers=dict(thumb=TFREE([20, 10, 0, 20, 20]),
                                 f_index=F([40, 0, 50, 30], [40, 0, 50, 30], FL_LO, FL_HI, target=ws(c - IZ * 0.008 - IY * 0.1, IY), gap=0.0003),
                                 f_middle=F([45, 0, 55, 35], [45, 0, 55, 35], FL_LO, FL_HI, target=None, gap=0.0006),
                                 f_ring=FREE([60, 0, 75, 50]), f_pinky=FREE([65, 0, 80, 55])))
    solve_key('cas_hook', CASW, [CAS], [CAS, camo, lens_obj], sp_hook)

    # cassette pinch, out of the camera (same hand orientation, thumb closes on the far side)
    CASF = cam @ T(Vector((CAS_C.x, -0.16, 0.06))) @ Rx(-38)
    set_obj(CAS, CASF); upd()
    def sp_pinch(surf):
        ws = wsurf_fn(surf, CASF)
        CI = CASF.to_3x3() @ Vector((0, 1, 0)); CZ = CASF.to_3x3() @ Vector((0, 0, 1))
        fr, f_w, n_w = orient(CASF, FWD + IN * 0.45, -UPW)
        td = thumb_dir_w(f_w, n_w); td = (td - CZ * td.dot(CZ)).normalized(); c = CASF.translation
        return dict(wrist=[0, 0, 0, 0, 0, 0] + fr, palm_touch=False,
                    fingers=dict(thumb=F([10, 0, 0, 20, 20], [10, 0, 0, 20, 20], TH_LO, TH_HI, target=ws(c + td * 0.05 - CZ * 0.004, -td), gap=0.0003),
                                 f_index=F([35, 0, 45, 25], [35, 0, 45, 25], FL_LO, FL_HI, target=ws(c - td * 0.05 + CZ * 0.004, td), gap=0.0003),
                                 f_middle=F([45, 0, 55, 35], [45, 0, 55, 35], FL_LO, FL_HI, target=None, gap=0.0006),
                                 f_ring=FREE([60, 0, 75, 50]), f_pinky=FREE([65, 0, 80, 55])))
    solve_key('cas_pinch', CASF, [CAS], [CAS], sp_pinch)
    CAS.hide_render = CAS.hide_viewport = True

    # leader pinch: thumb on the outside face of the leader tip (toward the eye), index behind it; fingertips point
    # down toward the camera's bottom plate, hand coming from the left
    set_state(cam); set_cr({'door': DOOR_OPEN}); upd()
    CASW = cam @ T(CAS_C); set_obj(CAS, CASW); CAS.hide_render = CAS.hide_viewport = False
    TIP = tip_local(0.5, 0.008)
    import bmesh
    bm = bmesh.new(); g = bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=(0.014, 0.0012, 0.024), verts=g['verts'])
    me = bpy.data.meshes.new('_tipbox'); bm.to_mesh(me); bm.free()
    tipo = bpy.data.objects.new('_tipbox', me); sc.collection.objects.link(tipo)
    TIPW = CASW @ T(TIP); tipo.matrix_world = TIPW; upd()
    def sp_leader(surf):
        ws = wsurf_fn(surf, TIPW)
        td = -IY
        f0 = (IX - IZ * 0.35).normalized()                  # fingers across the camera back from the left, slightly down
        f0 = (f0 - td * f0.dot(td)).normalized()
        fr, f_w, n_w = orient(TIPW, f0, TS * td.cross(f0), k=0.0)
        td = thumb_dir_w(f_w, n_w); c = TIPW.translation
        return dict(wrist=[0, 0, 0, 0, 0, 0] + fr, palm_touch=False,
                    fingers=dict(thumb=F([10, 0, 0, 20, 20], [10, 0, 0, 20, 20], TH_LO, TH_HI, target=ws(c + td * 0.05, -td), gap=0.0002),
                                 f_index=F([35, 0, 45, 25], [35, 0, 45, 25], FL_LO, FL_HI, target=ws(c - td * 0.05, td), gap=0.0002),
                                 f_middle=FREE([55, 0, 70, 45]), f_ring=FREE([65, 0, 80, 55]), f_pinky=FREE([70, 0, 80, 55])))
    solve_key('leader', TIPW, [tipo], [tipo, camo, CAS], sp_leader)
    bpy.data.objects.remove(tipo); CAS.hide_render = CAS.hide_viewport = True

    # door push: palm onto the outside of the back door, fingers pointing inward across it
    set_state(cam); set_cr({}); upd(); DW = door_w()
    def sp_door(surf):
        ws = wsurf_fn(surf, DW)
        fr, f_w, n_w = orient(DW, IX, IY)
        p = lambda x, z: cam @ Vector((x, -0.2, z))
        return dict(wrist=[0, 0, 0, 0, 0, 0] + fr, palm_gap=0.006, palm_touch=False,
                    fingers=dict(thumb=TFREE([10, 0, 0, 10, 10]),
                                 f_index=F([10, 0, 10, 5], [10, 0, 10, 5], FL_LO, FL_HI, target=ws(p(0.0, -0.018), IY), gap=0.0003),
                                 f_middle=F([10, 0, 10, 5], [10, 0, 10, 5], FL_LO, FL_HI, target=None, gap=0.0003),
                                 f_ring=F([10, 0, 10, 5], [10, 0, 10, 5], FL_LO, FL_HI, target=None, gap=0.0005),
                                 f_pinky=FREE([20, 0, 20, 10])))
    solve_key('door', DW, [camo], [camo, lens_obj], sp_door)

    # ---------------- lens: camera at the chest, lens up-left toward the face. Classic lens grip: hand from the left,
    # palm facing in toward the barrel, thumb over the top, fingers wrapping underneath
    cam = CAM_LENS; set_state(cam); set_cr({}); set_obj(lr, lens_frame(cam) @ LENS_TO_MOUNT); upd()
    LF = lens_frame(cam)
    Vl = np.array([(cam.inverted() @ (lens_obj.matrix_world @ v.co))[:] for v in lens_obj.data.vertices])
    y0, y1 = Vl[:, 1].min(), Vl[:, 1].max(); ym = y0 + 0.55 * (y1 - y0)
    A = (cam.to_3x3() @ Vector((0, 1, 0))).normalized(); C = cam @ Vector((0, ym, MOUNT.z))
    def sp_lens(surf):
        ws = wsurf_fn(surf, LF)
        fwd_p = (FWD - A * FWD.dot(A)).normalized()          # fingers reach across the barrel, away from the body
        fr, f_w, n_w = orient(LF, fwd_p, IN)
        td = thumb_dir_w(f_w, n_w); td = (td - A * td.dot(A)).normalized()
        down = -td
        return dict(wrist=[0, 0, 0, 0, 0, 0] + fr, palm_gap=0.004,
                    fingers=dict(thumb=F([20, 0, 0, 20, 20], [20, 0, 0, 20, 20], TH_LO, TH_HI, target=ws(C + td * 0.1, -td), gap=0.0003),
                                 f_index=F([30, 0, 40, 25], [30, 0, 40, 25], FL_LO, FL_HI, target=ws(C + (down + fwd_p).normalized() * 0.1 + A * 0.006, -(down + fwd_p).normalized()), gap=0.0003),
                                 f_middle=F([35, 0, 45, 30], [35, 0, 45, 30], FL_LO, FL_HI, target=None, gap=0.0004),
                                 f_ring=F([40, 0, 50, 35], [40, 0, 50, 35], FL_LO, FL_HI, target=None, gap=0.0008, w_pref=1.5),
                                 f_pinky=FREE([55, 0, 65, 45])))
    solve_key('lens', LF, [lens_obj], [lens_obj, camo], sp_lens)
    set_state(CAM0)


def key_stills():
    """first-person + side still of each contact pose in place, for review before animating"""
    setup_render(); sc.render.resolution_x = 700; sc.render.resolution_y = 700
    eye = EYE_R + Vector((0.0, -0.01, 0.02)); paths = []
    def place(cam, Lw, Lf, cr):
        set_state(cam); set_cr(cr); upd()
        d = cam.translation - CAM0.translation
        for s in 'RL': set_world(f'upper_arm_ik_target.{s}', T(CAM0 @ pole_of(s) + d * 0.8 + Vector((0, 0, -0.10))))
        set_head(HEAD_SIGN * 25); set_world('hand_ik.L', Lw); POLE_TH.clear(); place_elbow('L'); POLE_TH.clear()
        for k, q in Lf.items():
            pb = rig.pose.bones[k]
            if pb.rotation_mode == 'QUATERNION': pb.rotation_quaternion = Quaternion(q)
            else: pb.rotation_euler = Quaternion(q).to_euler(pb.rotation_mode)
        upd()
    cam = CAM_FILM
    cases = [('knob', cam, lambda: cam @ KM('knob'), {}, None),
             ('cas_hook', cam, lambda: cam @ T(CAS_C) @ KM('cas_hook'), {'door': DOOR_OPEN, 'knob_up': 4.5}, cam @ T(CAS_C)),
             ('cas_pinch', cam, lambda: tilt_frame(cam, -38, CAS_OUT) @ KM('cas_pinch'), {'door': DOOR_OPEN, 'knob_up': 4.5}, 'pinch'),
             ('leader', cam, lambda: cam @ T(CAS_C) @ T(tip_local(0.5, 0.008)) @ KM('leader'), {'door': DOOR_OPEN}, cam @ T(CAS_C)),
             ('door', cam, None, {'door': 0.0}, None),
             ('lens', CAM_LENS, lambda: lens_frame(CAM_LENS) @ KM('lens'), {}, None)]
    for name, c, Lfn, cr, cas in cases:
        set_cr(cr); upd()
        Lw = door_hold_w(c) if name == 'door' else Lfn()
        place(c, Lw, KF(name), cr)
        if cas == 'pinch': set_obj(CAS, Lw @ KM('cas_pinch').inverted()); CAS.hide_render = False
        elif cas is not None: set_obj(CAS, cas); CAS.hide_render = False
        else: CAS.hide_render = True
        set_obj(lr, lens_frame(c) @ LENS_TO_MOUNT)
        tgt = c.translation
        sc.render.use_stamp = True; sc.render.use_stamp_note = True; sc.render.stamp_note_text = name
        paths.append(shot('fp_' + name, eye + (eye - tgt).normalized() * 0.03, tgt, 30, ('Head_LOD0', 'eyeLeft_LOD0', 'eyeRight_LOD0'), os.path.join(AOUT, f'_k_{name}_fp.png')))
        paths.append(shot('sd_' + name, tgt + Vector((0.30, -0.42, 0.06)), tgt, 50, (), os.path.join(AOUT, f'_k_{name}_side.png')))
    sheet(paths, os.path.join(AOUT, 'keyposes_sheet.png'), cols=4)
    print('KEYSTILLS done')


# ------------------------------------------------------------------ motion helpers
def KM(name): return Matrix(KP[name]['rel'])
def KF(name): return KP[name]['fing'] if name != 'grip' else GRIP_F


def bez(a, b, na, nb, t, lift=0.05):
    p1 = a + na * lift; p2 = b + nb * lift
    u = 1 - t
    return a * u ** 3 + p1 * 3 * u * u * t + p2 * 3 * u * t * t + b * t ** 3


def travel(A, B, t, na, nb, lift=0.05):
    """world hand_ik matrix between A and B (both world), leaving along na and arriving along nb"""
    te = ease(t)
    la, ra, _ = A.decompose(); lb, rb, _ = B.decompose()
    p = bez(la, lb, na, nb, te, lift)
    return Matrix.LocRotScale(p, ra.slerp(rb, ease(min(1, t * 1.15))), Vector((1, 1, 1)))


def blend_f(fa, fb, t, open_=0.45):
    out = {}
    o = open_ * math.sin(math.pi * min(max(t, 0), 1))
    for k in L_FING:
        q = Quaternion(fa[k]).slerp(Quaternion(fb[k]), ease(t))
        out[k] = list(q.slerp(Quaternion(), o)) if not k.startswith('palm') else list(q)
    return out


def seg(f, a, b): return min(max((f - a) / float(b - a), 0.0), 1.0)


# ------------------------------------------------------------------ elbow placement: keep the wrist straight
def _bend(s, P):
    fa = (P[1] - P[0]).normalized(); hd = (P[2] - P[1]).normalized()
    side = P[3] - P[4]; side = (side - fa * side.dot(fa)).normalized(); pn = fa.cross(side).normalized()
    if (P[5] - P[1]).dot(pn) < 0: pn = -pn
    return math.degrees(math.atan2(hd.dot(pn), hd.dot(fa))), math.degrees(math.atan2(hd.dot(side), hd.dot(fa)))


_JN = lambda s: [f'DEF-forearm.{s}', f'DEF-hand.{s}', f'DEF-f_middle.01.{s}', f'DEF-f_index.01.{s}', f'DEF-f_pinky.01.{s}', f'DEF-thumb.01.{s}']
BEND0 = {s: _bend(s, [REST[n].translation for n in _JN(s)]) for s in 'LR'}
_P0 = [REST[n].translation for n in _JN('L')]
REST_ANG = math.degrees((_P0[1] - _P0[0]).angle(_P0[2] - _P0[1]))
STRAIGHT = 22.0


def wrist_bend(s):
    b = _bend(s, [wbone(n).translation for n in _JN(s)])
    return b[0] - BEND0[s][0], b[1] - BEND0[s][1]


POLE_TH = {}


def place_elbow(s):
    """swing the elbow about the shoulder-wrist line to the angle with the least wrist bend (flex + deviation),
    elbow kept low and moving smoothly frame to frame"""
    S = wbone(f'DEF-upper_arm.{s}').translation; W = wbone(f'hand_ik.{s}').translation
    ax = (W - S).normalized(); dn = Vector((0, 0, -1)); base = (dn - ax * dn.dot(ax)).normalized()
    mid = (S + W) * 0.5
    def pole(th): return mid + (Matrix.Rotation(math.radians(th), 3, ax) @ base) * 0.5
    prev = POLE_TH.get(s)
    def cost(th):
        set_world(f'upper_arm_ik_target.{s}', T(pole(th)))
        fl, dv = wrist_bend(s)
        c = max(0.0, abs(fl) - 25) ** 2 + 2.0 * max(0.0, abs(dv) - 12) ** 2 + 0.02 * th ** 2
        e = wbone(f'DEF-forearm.{s}').translation
        c += 20 * max(0.0, (e - mid).dot(Vector((0, 0, 1))) * 100) ** 2        # elbow not above the arm line
        c += 6 * max(0.0, (e.z - (W.z - 0.03)) * 100) ** 2                    # and kept below the wrist
        if prev is not None: c += 3.0 * (th - prev) ** 2
        return c
    cands = list(range(-120, 121, 15)) if prev is None else [prev + k for k in (-24, -12, -6, 0, 6, 12, 24)]
    best = min(cands, key=cost)
    for dd in (6, 3, 1.5):
        best = min((best - dd, best, best + dd), key=cost)
    POLE_TH[s] = best
    set_world(f'upper_arm_ik_target.{s}', T(pole(best)))
    LAST_POLE[s] = (mid, ax, base, best)
    return wrist_bend(s)


LAST_POLE = {}
POLEREC = {}


def pole_angle(s, mid, ax, base, P):
    v = P - mid; v = v - ax * v.dot(ax)
    return math.degrees(math.atan2(ax.dot(base.cross(v)), base.dot(v)))


def smooth_poles(last):
    """elbows: approved pole while the hand is in the approved hold, optimised pole while it works, with the switch
    ramped over ~8 frames and the angle path smoothed, then re-keyed"""
    for s in 'LR':
        fr = sorted(POLEREC)
        wf = np.array([POLEREC[f][s][5] for f in fr], float)
        k = np.ones(9) / 9.0
        wf = np.convolve(np.pad(wf, 4, mode='edge'), k, mode='valid')
        th = np.array([POLEREC[f][s][4] + wf[i] * (POLEREC[f][s][3] - POLEREC[f][s][4]) for i, f in enumerate(fr)])
        g = np.exp(-0.5 * (np.arange(-6, 7) / 2.5) ** 2); g /= g.sum()
        ths = np.convolve(np.pad(th, 6, mode='edge'), g, mode='valid')
        for i, f in enumerate(fr):
            mid, ax, base = POLEREC[f][s][:3]
            if wf[i] < 1e-3: continue          # untouched approved pole stays exactly as keyed
            P = mid + (Matrix.Rotation(math.radians(ths[i]), 3, ax) @ base) * 0.5
            sc.frame_set(f); set_world(f'upper_arm_ik_target.{s}', T(P))
            rig.pose.bones[f'upper_arm_ik_target.{s}'].keyframe_insert('location', frame=f, group=f'upper_arm_ik_target.{s}')
    bl = []
    for f in sorted(POLEREC):
        sc.frame_set(f); b = [round(x) for s in 'LR' for x in wrist_bend(s)]; bl.append(b)
        if f % 4 == 0: print('BEND2', f, b)
    return bl


BENDLOG = []


# ------------------------------------------------------------------ one frame
def apply(f, st):
    cam = st['cam']
    set_state(cam); set_cr(st.get('cr', {})); upd()
    d = cam.translation - CAM0.translation
    for s in 'RL':
        set_world(f'upper_arm_ik_target.{s}', T(CAM0 @ pole_of(s) + d * 0.8 + Vector((0, 0, -0.10)) * (d.length > 0.01)))
    set_head(HEAD_SIGN * st.get('head', 0.0))
    if st.get('L') is not None: set_world('hand_ik.L', st['L'])
    bl = {}
    if ELBOW_OPT:
        rec = {}
        for s in 'LR':
            Pa = wbone(f'upper_arm_ik_target.{s}').translation.copy()
            bl[s] = place_elbow(s); mid, ax, base, best = LAST_POLE[s]
            free = (st.get('L') is not None) if s == 'L' else (d.length > 0.005)
            rec[s] = (mid, ax, base, best, pole_angle(s, mid, ax, base, Pa), 1.0 if free else 0.0)
            if not free: set_world(f'upper_arm_ik_target.{s}', T(Pa))
        POLEREC[f] = rec
    else:
        bl = {s: wrist_bend(s) for s in 'LR'}
    BENDLOG.append((f, [round(x) for s in 'LR' for x in bl[s]]))
    if f % 4 == 0: print('BEND', f, BENDLOG[-1][1], 'th', {k: round(v) for k, v in POLE_TH.items()})
    for k, q in (st.get('Lf') or {}).items():
        pb = rig.pose.bones[k]
        if pb.rotation_mode == 'QUATERNION': pb.rotation_quaternion = Quaternion(q)
        else: pb.rotation_euler = Quaternion(q).to_euler(pb.rotation_mode)
    if st.get('cas') is not None:
        set_obj(CAS, st['cas']); CAS.hide_render = CAS.hide_viewport = False
    else: CAS.hide_render = CAS.hide_viewport = True
    set_obj(lr, st.get('lens') if st.get('lens') is not None else lens_frame(cam) @ LENS_TO_MOUNT)
    upd(); key(f); key_obj(CAS, f); key_obj(lr, f)
    for n in HEADB: rig.pose.bones[n].keyframe_insert('rotation_quaternion', frame=f, group=n)
    FRAMES[f] = st.get('note', '')


def cam_path(f, a, b, A, B):
    t = ease(seg(f, a, b)); la, ra, _ = A.decompose(); lb, rb, _ = B.decompose()
    mid = Vector((0, 0, 0.03)) * math.sin(math.pi * t) if A != B else Vector()
    return Matrix.LocRotScale(la.lerp(lb, t) - mid, ra.slerp(rb, t), Vector((1, 1, 1)))


def hold_w(name, frame): return frame @ KM(name)


# ------------------------------------------------------------------ film out (rewind, open the back, cassette out)
def tilt_frame(cam, phi, out=Vector()):
    return cam @ T(out) @ T(CAS_PIV) @ Rx(phi) @ T(-CAS_PIV) @ T(CAS_C)


CAS_OUT = Vector((0.0, -0.040, 0.012))   # slide (item frame) after tilting


def build_film_out():
    solve_all()
    cam = CAM_FILM
    piv, ax = crig_bone_item('RewindKnob', cam)
    LAST = 100
    for f in range(LAST + 1):
        st = {}
        c = cam_path(f, 0, 16, CAM0, cam); st['cam'] = c
        st['head'] = HEAD_F * ease(seg(f, 2, 18))
        cr = {}
        crank_t = seg(f, 20, 50); cr['knob_rot'] = -18.85 * ease(crank_t)
        up = 4.5 * ease(seg(f, 54, 60)); cr['knob_up'] = up
        dt = seg(f, 60, 72); cr['door'] = DOOR_OPEN * (1 - (1 - dt) ** 3) * (1 + 0.04 * math.sin(math.pi * dt))
        st['cr'] = cr
        # crank end orbit (translation only): rotate the fingertip point about the knob axis
        v0 = ax.orthogonal().normalized() * 0.0035
        def crank_w(th):
            off = (Matrix.Rotation(th, 3, ax) @ v0) - v0
            return T(c.to_3x3() @ off) @ hold_w('knob', c)
        knob_w = T(c.to_3x3() @ (ax * up * 0.001)) @ hold_w('knob', c)
        cas = None
        phi = -38 * ease(seg(f, 74, 84))
        outv = CAS_OUT * ease(seg(f, 88, 94))
        CF = tilt_frame(c, phi, outv)
        hook_w = CF @ KM('cas_hook'); pinch_w = CF @ KM('cas_pinch')
        up_n = c.to_3x3() @ Vector((0, 0, 1)); back_n = c.to_3x3() @ Vector((0, -1, 0))
        if f <= 4:
            L, Lf, note = None, None, 'lower'
        elif f <= 20:
            t = seg(f, 4, 20); L = travel(c @ GRIP_REL, crank_w(0), t, -up_n, up_n, 0.06); Lf = blend_f(GRIP_F, KF('knob'), t); note = 'to rewind knob'
        elif f <= 50:
            L = crank_w(cr['knob_rot']); Lf = KF('knob'); note = 'rewind %.1f turns' % (-cr['knob_rot'] / 6.2832)
        elif f <= 54:
            t = seg(f, 50, 54); L = travel(crank_w(-18.85), knob_w, t, up_n, up_n, 0.0); Lf = KF('knob'); note = 'settle'
        elif f <= 62:
            L = knob_w; Lf = KF('knob'); note = 'pull knob, back pops'
        elif f <= 76:
            t = seg(f, 62, 76); L = travel(knob_w, hook_w, t, up_n, back_n, 0.05); Lf = blend_f(KF('knob'), KF('cas_hook'), t); note = 'to cassette'
        elif f <= 84:
            L = hook_w; Lf = KF('cas_hook'); note = 'tip cassette out'
        elif f <= 88:
            t = seg(f, 84, 88); L = travel(hook_w, pinch_w, t, back_n, back_n, 0.005); Lf = blend_f(KF('cas_hook'), KF('cas_pinch'), t, 0.1); note = 'pinch'
        else:
            t = seg(f, 94, LAST)
            hip = Matrix.LocRotScale(HIP, (c @ KM('cas_pinch')).to_quaternion(), Vector((1, 1, 1)))
            L = pinch_w if f <= 94 else travel(pinch_w, hip, t, back_n, Vector((0, 0, -1)), 0.06)
            Lf = KF('cas_pinch'); note = 'cassette out' if f <= 94 else 'stow'
        if f >= 74:
            cas = CF if f <= 88 else (L @ KM('cas_pinch').inverted())
        else:
            cas = tilt_frame(c, 0)
        st.update(L=L, Lf=Lf, cas=cas, note=note)
        apply(f, st)
    return LAST


def build_film_in():
    """cassette in with the leader out, seat it, push the rewind knob down, draw the leader across the rails and
    tuck it into the take-up spool, close the back, hand back to the grip, raise"""
    solve_all()
    cam = CAM_FILM
    piv, ax = crig_bone_item('RewindKnob', cam)
    LAST = 126
    for f in range(LAST + 1):
        st = {}
        c = cam_path(f, 108, 126, cam, CAM0); st['cam'] = c
        st['head'] = HEAD_F * (1 - ease(seg(f, 106, 124)))
        cr = {}
        down = 4.5 * (1 - ease(seg(f, 42, 47))); cr['knob_up'] = down
        dt = ease(seg(f, 86, 98)); cr['door'] = DOOR_OPEN * (1 - dt)
        st['cr'] = cr
        up_n = c.to_3x3() @ Vector((0, 0, 1)); back_n = c.to_3x3() @ Vector((0, -1, 0))
        phi = -38 * (1 - ease(seg(f, 24, 32)))
        outv = CAS_OUT * (1 - ease(seg(f, 12, 18)))
        CF = tilt_frame(c, phi, outv)
        hook_w = CF @ KM('cas_hook'); pinch_w = CF @ KM('cas_pinch')
        knob_w = T(c.to_3x3() @ (ax * down * 0.001)) @ hold_w('knob', c)
        # leader: tip lifted while drawn across, laid down and tucked at the spool
        u = ease(seg(f, 58, 74)); lift = 0.008 * (1 - ease(seg(f, 74, 80))); tuck = ease(seg(f, 74, 80))
        tipw = lambda cf: cf @ T(tip_local(u, lift, tuck)) @ KM('leader')
        upd(); set_cr(cr); door_hold = door_hold_w(c)
        if f <= 12:
            hip = Matrix.LocRotScale(HIP, (c @ KM('cas_pinch')).to_quaternion(), Vector((1, 1, 1)))
            t = seg(f, 0, 12); L = travel(hip, pinch_w, t, Vector((0, 0, -1)), back_n, 0.06); Lf = KF('cas_pinch'); note = 'bring cassette'
        elif f <= 18:
            L = pinch_w; Lf = KF('cas_pinch'); note = 'slide in'
        elif f <= 22:
            t = seg(f, 18, 22); L = travel(pinch_w, hook_w, t, back_n, back_n, 0.005); Lf = blend_f(KF('cas_pinch'), KF('cas_hook'), t, 0.1); note = 'regrip'
        elif f <= 32:
            L = hook_w; Lf = KF('cas_hook'); note = 'seat cassette'
        elif f <= 42:
            t = seg(f, 32, 42); kw = T(c.to_3x3() @ (ax * 4.5 * 0.001)) @ hold_w('knob', c)
            L = travel(hook_w, kw, t, back_n, up_n, 0.04); Lf = blend_f(KF('cas_hook'), KF('knob'), t); note = 'to knob'
        elif f <= 47:
            L = knob_w; Lf = KF('knob'); note = 'knob down'
        elif f <= 56:
            t = seg(f, 47, 56); L = travel(knob_w, tipw(CF), t, up_n, back_n, 0.03); Lf = blend_f(KF('knob'), KF('leader'), t); note = 'to leader'
        elif f <= 80:
            L = tipw(CF); Lf = KF('leader'); note = 'draw leader' if f <= 74 else 'tuck leader'
        elif f <= 86:
            t = seg(f, 80, 86); L = travel(tipw(CF), door_hold, t, back_n, c.to_3x3() @ Vector((-1, 0, 0)), 0.04)
            Lf = blend_f(KF('leader'), KF('door'), t); note = 'to door'
        elif f <= 100:
            L = door_hold; Lf = KF('door'); note = 'close back'
        else:
            t = seg(f, 100, 116); L = travel(door_hold, c @ GRIP_REL, t, back_n, -up_n, 0.06); Lf = blend_f(KF('door'), GRIP_F, t); note = 'back to grip, raise'
        cas = (L @ KM('cas_pinch').inverted()) if f <= 12 else CF
        # lift so the leader is seen moving out of the cassette before the hand reaches it
        if f < 56: u_, l_, k_ = 0.0, 0.0, 0.0
        else: u_, l_, k_ = u, lift, tuck
        st.update(L=L if f < 116 else None, Lf=Lf if f < 116 else None, cas=cas, note=note)
        apply(f, st)
        set_leader(cas, u_, l_, k_, f=f, show=cr['door'] < -0.2 or f < 92)
    return LAST


def build_lens():
    solve_all()
    cam = CAM_LENS
    LAST = 112
    for f in range(LAST + 1):
        st = {}
        c = cam_path(f, 0, 14, CAM0, cam) if f <= 14 else cam_path(f, 96, 112, cam, CAM0); st['cam'] = c
        st['head'] = HEAD_L * ease(seg(f, 2, 16)) * (1 - ease(seg(f, 94, 110)))
        tw = 60 * ease(seg(f, 18, 30)) * (1 - ease(seg(f, 80, 92)))
        out = 0.028 * ease(seg(f, 30, 38)) * (1 - ease(seg(f, 72, 80)))
        LFm = lens_frame(c, tw, out)
        lens_hold = LFm @ KM('lens')
        fwd = c.to_3x3() @ Vector((0, 1, 0)); left = c.to_3x3() @ Vector((-1, 0, 0)); upv = c.to_3x3() @ Vector((0, 0, 1))
        hip = Matrix.LocRotScale(HIP + Vector((0.0, -0.04, 0.03)), (lens_frame(c, 60, 0.028) @ KM('lens')).to_quaternion(), Vector((1, 1, 1)))
        lens = None
        if f <= 4:
            L, Lf, note = None, None, 'lower'
        elif f <= 18:
            t = seg(f, 4, 18); L = travel(c @ GRIP_REL, lens_frame(c) @ KM('lens'), t, -upv, (left + upv).normalized(), 0.05)
            Lf = blend_f(GRIP_F, KF('lens'), t); note = 'to lens'
        elif f <= 38:
            L = lens_hold; Lf = KF('lens'); note = 'unlock %.0f deg' % tw if f <= 30 else 'off the mount'
        elif f <= 54:
            t = seg(f, 38, 54); L = travel(lens_hold, hip, t, fwd, Vector((0, 0, -1)), 0.07); Lf = KF('lens'); note = 'stow'
        elif f <= 58:
            L = hip; Lf = KF('lens'); note = 'swap'
        elif f <= 72:
            t = seg(f, 58, 72); L = travel(hip, lens_hold, t, Vector((0, 0, -1)), fwd, 0.07); Lf = KF('lens'); note = 'new lens'
        elif f <= 92:
            L = lens_hold; Lf = KF('lens'); note = 'mount' if f <= 80 else 'lock %.0f deg' % tw
        elif f <= 106:
            t = seg(f, 92, 106); L = travel(lens_hold, c @ GRIP_REL, t, (left + upv).normalized(), -upv, 0.05); Lf = blend_f(KF('lens'), GRIP_F, t); note = 'back to grip, raise'
        else:
            L, Lf, note = None, None, 'raise'
        if 38 < f < 72: lens = L @ KM('lens').inverted() @ LENS_TO_MOUNT
        else: lens = LFm @ LENS_TO_MOUNT
        st.update(L=L, Lf=Lf, lens=lens, note=note)
        apply(f, st)
    return LAST


CAS = make_cassette('KE100_Cassette'); CAS.hide_render = CAS.hide_viewport = True
EXTRA_SOLIDS.append(CAS)
LEAD = make_leader(); LEAD.hide_render = LEAD.hide_viewport = True
BUILD.update({'keystills': lambda: (solve_all(), key_stills(), 0)[2], 'film_out': build_film_out, 'film_in': build_film_in, 'lens': build_lens})
