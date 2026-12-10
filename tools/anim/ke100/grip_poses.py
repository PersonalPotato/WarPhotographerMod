# Pose definitions for grip_lab.py (exec'd inside it). Item frame: +X right, +Y lens, +Z up (metres).
if POSE == 'probe':
    lr, lens_obj = lens_of('50')
    cam_w = place_eye(EYE_R)
    set_world('prop.R', cam_w)
    solid_cam = Solid([bpy.data.objects['KE100_LOD0']])
    solid_all = Solid([bpy.data.objects['KE100_LOD0'], lens_obj])
    inv = cam_w.inverted()
    def it(p):
        return tuple(round(v, 4) for v in (inv @ p))
    def ray(o, d, s=solid_cam):
        loc, n = s.hit(cam_w @ Vector(o), cam_w.to_3x3() @ Vector(d))
        return it(loc) if loc else None
    print('RIGHT END (from +X) at z:', {z: ray((0.3, -0.06, z), (-1, 0, 0)) for z in (-0.05, -0.03, -0.01, 0.01)})
    print('BACK (from -Y) at x,z:', {(x, z): ray((x, -0.4, z), (0, 1, 0)) for x in (0.06, 0.04, 0.02, 0.0) for z in (-0.03, 0.0, 0.02)})
    print('FRONT (from +Y) at x,z:', {(x, z): ray((x, 0.4, z), (0, -1, 0)) for x in (0.065, 0.05, 0.04, 0.03) for z in (-0.045, -0.03, -0.01)})
    print('TOP (from +Z) at x,y:', {(x, y): ray((x, y, 0.3), (0, 0, -1)) for x in (0.065, 0.055, 0.0475, 0.03) for y in (-0.085, -0.07, -0.06, -0.05)})
    print('BOTTOM (from -Z) at x:', {x: ray((x, -0.06, -0.3), (0, 0, 1)) for x in (0.06, 0.0, -0.06)})
    print('LEFT END (from -X):', ray((-0.3, -0.06, -0.02), (1, 0, 0)))
    for y in np.arange(-0.035, 0.03, 0.005):
        r = ray((0.0, y, 0.3), (0, 0, -1), solid_all); rb = ray((0.0, y, -0.3), (0, 0, 1), solid_all)
        rs = ray((0.3, y, -0.0268), (-1, 0, 0), solid_all)
        print('LENS y=%.3f top %s bottom %s side %s' % (y, r, rb, rs))
    # FK check against the rig
    clear_hand_controls('R')
    hw = wbone('DEF-hand.R')
    a = [30, 8, 45, 25]
    pred = finger_world('R', 'f_index', hw, a)
    for c, M in zip(['f_index.01.R', 'f_index.02.R', 'f_index.03.R'], finger_rot('f_index', a)):
        rig.pose.bones[c].rotation_quaternion = M.to_quaternion()
    upd()
    for n, M in pred.items():
        g = wbone(n)
        print('FKCHECK', n, round((g.translation - M.translation).length * 1000, 3), 'mm', round(math.degrees(g.to_quaternion().rotation_difference(M.to_quaternion()).angle), 3), 'deg')
    V = SKIN['R'].pose({**hand_static('R', hw), **pred, **finger_world('R', 'f_middle', hw, [0, 0, 0, 0]),
                        **finger_world('R', 'f_ring', hw, [0, 0, 0, 0]), **finger_world('R', 'f_pinky', hw, [0, 0, 0, 0]),
                        **finger_world('R', 'thumb', hw, [0, 0, 0, 0, 0])})
    dg = bpy.context.evaluated_depsgraph_get(); e = hands.evaluated_get(dg); me = e.to_mesh()
    real = np.array([(hands.matrix_world @ me.vertices[i].co)[:] for i in SKIN['R'].idx]); e.to_mesh_clear()
    d = np.linalg.norm(real - V, axis=1)
    print('SKINCHECK max %.2f mm mean %.2f mm' % (d.max() * 1000, d.mean() * 1000))
    S = palmar_sets('R')
    print('SETS', {k: len(v['pad']) if 'pad' in v else len(v['disk']) for k, v in S.items()})
    print('EYE_R', tuple(round(v, 4) for v in EYE_R), 'CAM_ORIGIN_W', tuple(round(v, 4) for v in cam_w.translation))
    from collections import defaultdict
    agg = defaultdict(list)
    for k, b in enumerate(SKIN['R'].dom):
        agg[b].append(d[k])
    print('SKINBY', {b: (len(v), round(max(v) * 1000, 1)) for b, v in agg.items()})

# ======================================================================== hold poses
def run_hold(lens_mm, stance, search=True):
    lr, lens_obj = lens_of(lens_mm)
    cam_w = place_eye(EYE_R)
    set_world('prop.R', cam_w)
    cam_obj = bpy.data.objects['KE100_LOD0']
    s_tgt = Solid([cam_obj, lens_obj])
    s_col = Solid([cam_obj, lens_obj, bpy.data.objects['Head_LOD0']])
    on = specs(s_tgt, lens_mm)
    def W(p):
        return np.array((cam_w @ Vector(p))[:])
    def surf(o, d, lift=0.0):
        loc = on(o, d, cam_w)
        n = cam_w.to_3x3() @ Vector(d)
        return np.array((loc - n.normalized() * lift)[:])
    G = GRIPS[(stance, lens_mm)](surf)
    out = {}
    for side in G['order']:
        g = G[side]
        h = Hand(side, s_col, g)
        w0 = g['wrist']
        prev = os.path.join(OUT, POSE + '.json')
        if 'warm' in ARGS and os.path.exists(prev):
            pw = json.load(open(prev))[side]
            w0 = pw['wrist'][:6] + w0[6:]
            for fn in FINGERS:
                h.ang[fn] = pw['report'][fn]['ang']
        if search:
            w = solve_wrist(h, cam_w, w0, rounds=1 if 'warm' in ARGS else 2)
        else:
            w = list(w0)
            hw = hand_world(side, cam_w, w)
            for _ in range(2):
                for fn in FINGERS:
                    h.solve_finger(fn, hw, iters=2)
        hw = hand_world(side, cam_w, w)
        for fn in FINGERS:   # final polish at full collision resolution
            h.STRIDE = 1
            h.solve_finger(fn, hw, iters=2, step0=4.0)
        rep = {}
        for fn in FINGERS:
            c, info = h.finger_cost(fn, hw, h.ang[fn], detail=True)
            rep[fn] = dict(info, ang=[round(x, 1) for x in h.ang[fn]])
        rep['palm'] = h.palm_cost(hw, detail=True)[1]
        pole = cam_w @ Vector(g['pole'])
        rep['ik'] = apply_hand(h, hw, pole)
        out[side] = dict(wrist=[round(x, 4) for x in w[:6]], report=rep)
        for k, v in rep.items():
            print('REPORT', side, k, v)
    # anatomy checks on the live rig
    for s in 'RL':
        fa0 = wbone(f'DEF-forearm.{s}').translation; hd = wbone(f'DEF-hand.{s}')
        fdir_f = (hd.translation - fa0).normalized()
        p2 = wbone(f'DEF-palm.02.{s}')
        kn = p2 @ Vector((0, rig.data.bones[f'DEF-palm.02.{s}'].length, 0))
        fdir_h = (kn - hd.translation).normalized()
        lat = (wbone(chain(s, 'f_index')[0]).translation - wbone(chain(s, 'f_pinky')[0]).translation).normalized()
        pn = (lat.cross(fdir_h) if s == 'R' else fdir_h.cross(lat)).normalized()
        b1 = wbone(chain(s, 'f_middle')[0])
        fl = (b1 @ Rx(40) @ Vector((0, 0.03, 0))) - (b1 @ Vector((0, 0.03, 0)))
        if fl.dot(pn) < 0:
            pn = -pn
        flex = math.degrees(math.asin(max(-1, min(1, -fdir_f.dot(pn)))))   # + = palm flexion, - = extension
        dev = math.degrees(math.asin(max(-1, min(1, fdir_f.dot(lat)))))
        up = wbone(f'DEF-upper_arm.{s}').translation; el = wbone(f'DEF-forearm.{s}').translation
        ea = math.degrees((el - up).angle(hd.translation - el))
        print('ANATOMY', s, 'wrist flex(+)/ext(-) %.0f deg, deviation %.0f deg' % (flex, dev),
              '| elbow bend %.0f deg | upper arm from vertical %.0f deg' % (ea, math.degrees((el - up).angle(Vector((0, 0, -1))))))
    return out, cam_w, lens_obj


GRIPS = {}


def grip_stand_50(surf):
    # targets on the real surfaces (item frame rays), lifted by nothing: the solver keeps pads 0.5 mm off
    R_ = dict(
        wrist=[0.100, -0.138, -0.078, 0, 0, 0, 0.0, 0.82, 0.57, -1.0, 0.0, 0.0],
        pole=[0.35, -0.10, -0.75],
        palm_gap=0.002,
        fingers=dict(
            thumb=F([10, 0, 0, 10, 15], [10, 0, 0, 10, 15], TH_LO, TH_HI, target=surf((0.050, -0.3, -0.004), (0, 1, 0)), w_pref=0.2),
            f_index=F([25, 0, 45, 25], [25, 0, 45, 25], FL_LO, FL_HI, target=surf((0.0475, -0.0604, 0.3), (0, 0, -1)), gap=0.0003, pressed=True),
            f_middle=F([55, 0, 65, 40], [55, 0, 65, 42], FL_LO, FL_HI, target=surf((0.040, 0.3, -0.016), (0, -1, 0))),
            f_ring=F([45, -4, 60, 40], [45, -4, 62, 41], FL_LO, FL_HI, target=None, gap=0.001, w_pref=2.5),
            f_pinky=F([52, -8, 66, 44], [52, -8, 68, 45], FL_LO, FL_HI, target=None, gap=0.002, w_pref=2.5),
        ))
    L_ = dict(
        wrist=[-0.080, -0.067, -0.085, 0, 0, 0, 0.95, 0.30, 0.0, 0.0, 0.0, 1.0],
        pole=[0.10, -0.15, -0.75],
        palm_gap=0.002,
        fingers=dict(
            thumb=F([10, 0, 0, 10, 15], [10, 0, 0, 10, 15], TH_LO, TH_HI, target=surf((-0.3, -0.018, -0.040), (1, 0, 0)), w_pref=0.2),
            f_index=F([45, 0, 55, 35], [45, 0, 55, 37], FL_LO, FL_HI, target=surf((0.3, -0.016, -0.036), (-1, 0, 0))),
            f_middle=F([50, 0, 60, 40], [50, 0, 62, 41], FL_LO, FL_HI, target=surf((0.3, -0.030, -0.040), (-1, 0, 0))),
            f_ring=F([40, 4, 52, 35], [40, 4, 54, 36], FL_LO, FL_HI, target=None, gap=0.002, w_pref=2.5),
            f_pinky=F([45, 8, 58, 39], [45, 8, 60, 40], FL_LO, FL_HI, target=None, gap=0.003, w_pref=2.5),
        ))
    return dict(R=R_, L=L_, order=['R', 'L'])


GRIPS[('stand', '50')] = grip_stand_50


def render_hold(name, cam_w):
    setup_render()
    c = cam_w.translation
    views = [
        ('front', c + Vector((0.08, -0.75, 0.04)), 85, ()),
        ('right', c + Vector((-0.70, -0.05, 0.03)), 85, ()),
        ('back_right', c + Vector((-0.42, 0.42, 0.18)), 85, ('Head_LOD0', 'eyeLeft_LOD0', 'eyeRight_LOD0')),
        ('below_left', c + Vector((0.38, -0.55, -0.32)), 85, ()),
        ('top', c + Vector((-0.04, -0.12, 0.65)), 85, ('Head_LOD0', 'eyeLeft_LOD0', 'eyeRight_LOD0')),
        ('full', c + Vector((1.0, -2.4, -0.35)), 50, ()),
    ]
    paths = []
    for vn, loc, lens, hide in views:
        tgt = c if vn != 'full' else c + Vector((0.12, 0.25, -0.55))
        paths.append(shot(vn, loc, tgt, lens, hide, os.path.join(OUT, f'_{name}_{vn}.png')))
    sheet(paths, os.path.join(OUT, f'{name}.png'), cols=3)


if POSE.startswith('stand_') and 'apply' not in ARGS and 'rig' not in ARGS:
    lens_mm = POSE.split('_')[1]
    res, cam_w, lens_obj = run_hold(lens_mm, 'stand', search='nosearch' not in ARGS)
    json.dump(res, open(os.path.join(OUT, POSE + '.json'), 'w'), indent=1)
    if RENDER:
        render_hold(POSE, cam_w)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, POSE + '.blend'))

if POSE == 'handprobe':
    for side in 'RL':
        HA = hand_axes(side)                       # columns: x, y=finger dir, z=palm normal (hand-local)
        hr = REST[f'DEF-hand.{side}']
        toH = (hr @ HA).inverted()                 # world(rest) -> hand frame (x, fdir, palm normal)
        def hp(v):
            return tuple(round(c * 1000, 1) for c in (toH @ v))
        print('HAND', side, 'frame: x, y=fingers, z=palm normal (mm from wrist)')
        for fn in FINGERS:
            pal = PALM_OF[fn]
            pb = rig.data.bones[f'DEF-{pal}.{side}']
            ch_ = chain(side, fn)
            segs = [round(rig.data.bones[b].length * 1000, 1) for b in ch_]
            base = REST[ch_[0]].translation
            print(' ', fn, 'root', hp(base), 'segments mm', segs)
        sk = SKIN[side]; S = palmar_sets(side)
        V = sk.vr[:, :3]
        P = np.array([toH @ Vector(v) for v in V])
        disk = P[S['palm']['disk']]
        print('  palm disk centre', tuple(np.round(disk.mean(0) * 1000, 1)), 'palm skin z range', round(P[S['palm']['all']][:, 2].min() * 1000, 1), round(P[S['palm']['all']][:, 2].max() * 1000, 1))
        for fn in FINGERS:
            pad = P[S[fn]['pad']]
            print('  pad', fn, tuple(np.round(pad.mean(0) * 1000, 1)))

if POSE == 'lensprobe':
    cam_w = place_eye(EYE_R); set_world('prop.R', cam_w); inv = cam_w.inverted()
    for mm in ('28', '200'):
        lr, lo = lens_of(mm); upd()
        dg = bpy.context.evaluated_depsgraph_get(); e = lo.evaluated_get(dg); me = e.to_mesh()
        P = np.array([(inv @ (lo.matrix_world @ v.co))[:] for v in me.vertices]); e.to_mesh_clear()
        r = np.hypot(P[:, 0], P[:, 2] + 0.0268)
        print('LENS', mm, 'y %.4f..%.4f' % (P[:, 1].min(), P[:, 1].max()), 'max r %.4f' % r.max())
        for y in np.linspace(P[:, 1].min(), P[:, 1].max(), 9):
            sel = np.abs(P[:, 1] - y) < 0.004
            print('   y %.4f r %.4f' % (y, r[sel].max() if sel.any() else 0))
        for o in list(lr.children) + [lr]:
            o.hide_render = True; o.hide_viewport = True
            if o.type == 'MESH': o.name = o.name + '_hidden'


# ======================================================================== the v1 grip carried into every stance / lens
POLES = {  # elbow direction per stance, item frame (camera-relative)
    'stand': {'R': [0.45, -0.30, -0.55], 'L': [-0.10, -0.30, -0.60]},
    'crouch': {'R': [0.45, -0.30, -0.55], 'L': [-0.10, -0.30, -0.60]},
    'prone': {'R': [0.30, -0.05, -0.80], 'L': [-0.25, -0.05, -0.80]},
}


def grip_stand_28(surf):
    g = grip_stand_50(surf)
    L = g['L']; L['palm_gap'] = 0.004
    L['fingers']['thumb']['target'] = surf((-0.3, -0.016, -0.036), (1, 0, 0))
    L['fingers']['f_index']['target'] = surf((0.3, -0.014, -0.034), (-1, 0, 0))
    L['fingers']['f_middle']['target'] = surf((0.3, -0.026, -0.044), (-1, 0, 0))
    return dict(L=L, order=['L'])


def grip_stand_200(surf):
    g = grip_stand_50(surf)
    L = g['L']; L['palm_gap'] = 0.0015
    L['wrist'] = [-0.075, 0.000, -0.090, 0, 0, 0, 0.95, 0.30, 0.0, 0.0, 0.0, 1.0]
    L['fingers']['thumb']['target'] = surf((-0.3, 0.050, -0.030), (1, 0, 0))
    L['fingers']['f_index']['target'] = surf((0.3, 0.056, -0.034), (-1, 0, 0))
    L['fingers']['f_middle']['target'] = surf((0.3, 0.040, -0.040), (-1, 0, 0))
    return dict(L=L, order=['L'])


GRIPS[('stand', '28')] = grip_stand_28
GRIPS[('stand', '200')] = grip_stand_200


def load_grip(lens_mm):
    g = json.load(open(os.path.join(OUT, f'grip_{lens_mm}.json')))
    if 'R' not in g:   # left-only solves reuse the v1 right hand
        g['R'] = json.load(open(os.path.join(OUT, 'grip_50.json')))['R']
    return g


def apply_grip(stance, lens_mm):
    lr, lens_obj = lens_of(lens_mm)
    cam_w = place_eye(EYE_R)
    set_world('prop.R', cam_w)
    s_col = Solid([bpy.data.objects['KE100_LOD0'], lens_obj, bpy.data.objects['Head_LOD0']])
    G = load_grip(lens_mm)
    for side in 'RL':
        h = Hand(side, s_col, {'fingers': {fn: F([0] * 5, [0] * 5, [0] * 5, [0] * 5) for fn in FINGERS}})
        w = G[side]['wrist'][:6]
        base = GRIPS[('stand', '50')](lambda o, d, lift=0.0: np.zeros(3))[side]['wrist']
        if lens_mm == '200' and side == 'L':
            base = grip_stand_200(lambda o, d, lift=0.0: np.zeros(3))['L']['wrist']
        hw = hand_world(side, cam_w, w + base[6:])
        for fn in FINGERS:
            h.ang[fn] = G[side]['report'][fn]['ang']
        apply_hand(h, hw, cam_w @ Vector(POLES[stance][side]))
        V = h.verts(hw)
        sds = h.sd_rows(V, np.arange(len(V)))
        print('CHECK', stance, lens_mm, side, 'deepest skin into camera/lens/head %.1f mm' % max(0, -sds.min() * 1000))
    return cam_w


def tile_shots(name, cam_w, label):
    setup_render() if not bpy.data.objects.get('key') else None
    sc.render.resolution_x = 700; sc.render.resolution_y = 700
    sc.render.use_stamp = True
    for a in ('use_stamp_date', 'use_stamp_time', 'use_stamp_render_time', 'use_stamp_frame', 'use_stamp_frame_range',
              'use_stamp_memory', 'use_stamp_hostname', 'use_stamp_camera', 'use_stamp_lens', 'use_stamp_scene',
              'use_stamp_marker', 'use_stamp_filename', 'use_stamp_sequencer_strip', 'use_stamp_peak_memory'):
        if hasattr(sc.render, a):
            setattr(sc.render, a, False)
    sc.render.use_stamp_note = True; sc.render.stamp_font_size = 22
    c = cam_w.translation
    fwd = cam_w.to_3x3() @ Vector((0, 1, 0)); right = cam_w.to_3x3() @ Vector((1, 0, 0)); up = Vector((0, 0, 1))
    views = [('front', c + fwd * 0.70 + right * -0.10 + up * 0.04, c, 85, ()),
             ('right', c + right * 0.62 + fwd * 0.10 + up * 0.05, c, 85, ()),
             ('back', c - fwd * 0.40 + right * 0.40 + up * 0.20, c, 85, ('Head_LOD0', 'eyeLeft_LOD0', 'eyeRight_LOD0')),
             ('below', c + fwd * 0.50 - right * 0.30 - up * 0.35, c, 85, ()),
             ('full', c + fwd * 2.4 - right * 1.0 + up * (0.2 if STANCE != 'prone' else 0.9), None, 50, ())]
    paths = []
    for vn, loc, tgt, lens, hide in views:
        if tgt is None:
            tgt = Vector((c.x, c.y, max(0.3, c.z * 0.55))) - fwd * 0.25
        sc.render.stamp_note_text = f'{label} - {vn}'
        paths.append(shot(f'{name}_{vn}', loc, tgt, lens, hide, os.path.join(OUT, f'_{name}_{vn}.png')))
    return paths


if '_' in POSE and 'apply' in ARGS:
    stance, lens_mm = POSE.split('_')
    cam_w = apply_grip(stance, lens_mm)
    if RENDER:
        paths = tile_shots(POSE, cam_w, f'{stance.upper()}  {lens_mm}mm')
        sheet(paths, os.path.join(OUT, f'pose_{POSE}.png'), cols=5)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, f'pose_{POSE}.blend'))


def apply_rig_grip(stance, lens_mm, src='grip_v1_rig.json', left_src=None):
    """the approved grip, exactly: hand controls camera-relative + every finger control's local value."""
    lr, lens_obj = lens_of(lens_mm)
    cam_w = place_eye(EYE_R)
    set_world('prop.R', cam_w)
    G = json.load(open(os.path.join(OUT, src)))
    GL = json.load(open(os.path.join(OUT, left_src))) if left_src else G
    for s in 'RL':
        g = G if s == 'R' else GL
        for k, v in g['local'].items():
            if k.startswith('props.') and k.endswith(s):
                pb = rig.pose.bones[f'upper_arm_parent.{s}']
                for kk, vv in v.items():
                    pb[kk] = vv
            elif k.endswith('.' + s):
                pb = rig.pose.bones[k]
                pb.rotation_mode = v['mode']
                pb.rotation_quaternion = v['q']; pb.rotation_euler = v['e']; pb.location = v['l']; pb.scale = v['s']
        upd()
        pole = Vector(POLES[stance][s]) if stance != 'stand' else Vector(g['pole'][s])
        set_world(f'upper_arm_ik_target.{s}', cam_w @ T(pole))
        set_world(f'hand_ik.{s}', cam_w @ Matrix(g['hand_ik'][s]))
        got = cam_w.inverted() @ wbone(f'DEF-hand.{s}')
        want = Matrix(g['def_hand'][s])
        print('MATCH', stance, lens_mm, s, 'DEF-hand off by %.2f mm, %.2f deg' % (
            (got.translation - want.translation).length * 1000,
            math.degrees(got.to_quaternion().rotation_difference(want.to_quaternion()).angle)))
    s_col = Solid([bpy.data.objects['KE100_LOD0'], lens_obj, bpy.data.objects['Head_LOD0']])
    dg = bpy.context.evaluated_depsgraph_get(); e = hands.evaluated_get(dg); me = e.to_mesh()
    V = [hands.matrix_world @ v.co for v in me.vertices]; e.to_mesh_clear()
    worst = max(0.0, -min(s_col.sd(v)[0] for v in V))
    print('CHECK', stance, lens_mm, 'deepest real skin into camera/lens/head %.1f mm' % (worst * 1000))
    return cam_w


if '_' in POSE and 'rig' in ARGS:
    stance, lens_mm = POSE.split('_')
    left = None if lens_mm == '50' else f'grip_{lens_mm}_rig.json'
    if left and not os.path.exists(os.path.join(OUT, left)):
        left = None
        print('NOTE no left grip for', lens_mm, 'yet: using the 50mm left hand')
    cam_w = apply_rig_grip(stance, lens_mm, left_src=left)
    if RENDER:
        paths = tile_shots(POSE, cam_w, f'{stance.upper()}  {lens_mm}mm')
        sheet(paths, os.path.join(OUT, f'pose_{POSE}.png'), cols=5)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, f'pose_{POSE}.blend'))


# ------------------------------------------------------------------ plain data dump for the repo (rig mode)
if '_' in POSE and 'rig' in ARGS:
    os.makedirs(os.path.join(OUT, 'export'), exist_ok=True)
    upd()
    A = bpy.data.objects['Character']; AW = A.matrix_world
    fl = lambda M: ' '.join('%.6f' % M[r][c] for r in range(4) for c in range(4))
    with open(os.path.join(OUT, 'export', f'WP_KE100_{POSE}.txt'), 'w') as f:
        f.write('# KE-100 hold pose %s. Blender world space: +X character right, -Y character forward, +Z up, metres.\n' % POSE)
        f.write('# camera <4x4 row-major>: KE100.fbx model origin (RightHandProp item frame) in world\n')
        f.write('# <bone> pose <4x4> rest <4x4>: Character deform bone, posed and rest, world space (Blender bone axes, Y along bone)\n')
        f.write('camera %s\n' % fl(cam_w))
        for pb in A.pose.bones:
            f.write('%s pose %s rest %s\n' % (pb.name, fl(AW @ pb.matrix), fl(AW @ pb.bone.matrix_local)))
    print('DUMPED', POSE, len(A.pose.bones), 'bones')
