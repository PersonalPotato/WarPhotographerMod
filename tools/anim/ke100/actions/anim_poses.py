# KE-100 action animations on the approved grip (anim/GRIP_RULES.md, section G). exec'd by grip_poses.py:
#   blender42 -b reforger_ref/Character_AnimationRig_Example.blend -P grip_lab.py -- <stance>_<lens> anim <name> [norender]
# names: finger_out, finger_in, shutter, wind
# Every frame starts from grip_v1_rig.json (the approved hands) and adds only the moving parts. The thumb on the advance
# lever is contact-solved each frame against the real camera mesh (pad on the lever's push face, nothing inside).
ANIM = ARGS[ARGS.index('anim') + 1]
stance, lens_mm = POSE.split('_')
AOUT = os.path.join(HERE, 'anim', 'actions'); os.makedirs(AOUT, exist_ok=True)
G = json.load(open(os.path.join(OUT, 'grip_v1_rig.json')))
lr, lens_obj = lens_of(lens_mm)
CAM0 = place_eye(EYE_R)
crig = bpy.data.objects['KE100_Rig']
camo = bpy.data.objects['KE100_LOD0']

# body: freeze the stance at frame 0 (the inspection loops move otherwise)
def _nan(tag):
    bad = [pb.name for pb in rig.pose.bones if pb.name.startswith('DEF-') and np.isnan(np.array(pb.matrix)).any()]
    print('NANCHK', tag, len(bad), bad[:4])
for fc in ([] if 'nofreeze' in ARGS else WORK.fcurves):
    v = fc.evaluate(0)
    for kp in fc.keyframe_points:
        kp.co[1] = v; kp.handle_left[1] = v; kp.handle_right[1] = v
    fc.update()


def q_of(v):
    if v['mode'] == 'QUATERNION': return Quaternion(v['q'])
    return Euler(v['e'], v['mode']).to_quaternion()


BASEQ = {k: q_of(v) for k, v in G['local'].items() if not k.startswith('props.')}
CTRL = list(BASEQ)
CR_BONES = ('AdvanceLever', 'ShutterRelease', 'Mirror', 'ShutterDial', 'RewindKnob', 'BackDoor')
for n in CR_BONES: crig.pose.bones[n].rotation_mode = 'XYZ'


def qx(d): return Quaternion((1, 0, 0), math.radians(d))
def qe(x, y, z): return Euler((math.radians(x), math.radians(y), math.radians(z)), 'XYZ').to_quaternion()
def ease(t): t = min(max(t, 0.0), 1.0); return t * t * (3 - 2 * t)


def pole_of(s):
    return Vector(G['pole'][s]) if stance == 'stand' else Vector(POLES[stance][s])


def set_state(cam_w, fd=None, cr=None):
    fd = fd or {}; cr = cr or {}
    set_world('prop.R', cam_w)
    for s in 'RL':
        pb = rig.pose.bones['upper_arm_parent.' + s]
        for kk, vv in G['local']['props.' + s].items(): pb[kk] = vv
    for k in CTRL:
        pb = rig.pose.bones[k]; v = G['local'][k]
        pb.rotation_mode = v['mode']
        if v['mode'] == 'QUATERNION': pb.rotation_quaternion = BASEQ[k] @ fd.get(k, Quaternion())
        else: pb.rotation_euler = v['e']
        pb.location = v['l']; pb.scale = v['s']
    for n in CR_BONES:
        pb = crig.pose.bones[n]; pb.location = (0, 0, 0); pb.rotation_euler = (0, 0, 0)
    if 'lever' in cr: crig.pose.bones['AdvanceLever'].rotation_euler[1] = cr['lever']
    if 'button' in cr: crig.pose.bones['ShutterRelease'].location[1] = -cr['button'] * 1000
    if 'mirror' in cr: crig.pose.bones['Mirror'].rotation_euler[1] = cr['mirror']
    upd()
    for s in 'RL':
        set_world(f'upper_arm_ik_target.{s}', cam_w @ T(pole_of(s)))
        set_world(f'hand_ik.{s}', cam_w @ Matrix(G['hand_ik'][s]))


def set_fingers(fd):
    """only finger controls (fast path inside solvers)"""
    for k, d in fd.items():
        rig.pose.bones[k].rotation_quaternion = BASEQ[k] @ d
    upd()


KEYED = ['prop.R', 'hand_ik.R', 'hand_ik.L', 'upper_arm_ik_target.R', 'upper_arm_ik_target.L'] + CTRL


def key(f):
    for n in KEYED:
        pb = rig.pose.bones[n]
        pb.keyframe_insert('location', frame=f, group=n)
        pb.keyframe_insert('rotation_quaternion' if pb.rotation_mode == 'QUATERNION' else 'rotation_euler', frame=f, group=n)
    for n in CR_BONES:
        pb = crig.pose.bones[n]; pb.keyframe_insert('location', frame=f, group=n); pb.keyframe_insert('rotation_euler', frame=f, group=n)


# ------------------------------------------------------------------ measuring
PAL = palmar_sets('R')
SK = SKIN['R']
_gi = camo.vertex_groups['AdvanceLever'].index
LEVER_V = np.array([any(g.group == _gi and g.weight > 0.5 for g in v.groups) for v in camo.data.vertices])


def eval_mesh(o):
    dg = bpy.context.evaluated_depsgraph_get(); e = o.evaluated_get(dg); me = e.to_mesh(); M = e.matrix_world
    V = [M @ v.co for v in me.vertices]; F = [tuple(p.vertices) for p in me.polygons]; e.to_mesh_clear()
    return V, F


EXTRA_SOLIDS = []


def solids():
    """camera body without the lever (+lens +head), and the lever alone, at the current pose"""
    V, F = eval_mesh(camo)
    body = [f for f in F if not LEVER_V[list(f)].any()]
    lev = [f for f in F if LEVER_V[list(f)].all()]
    allV = list(V); allF = list(body)
    for o in [lens_obj, bpy.data.objects['Head_LOD0']] + [e for e in EXTRA_SOLIDS if not e.hide_viewport]:
        Vo, Fo = eval_mesh(o); off = len(allV); allV += Vo; allF += [tuple(i + off for i in f) for f in Fo]
    return BVHTree.FromPolygons(allV, allF), BVHTree.FromPolygons(V, lev)


def sd(bvh, p, cap=0.008):
    loc, n, i, d = bvh.find_nearest(Vector(p), cap)
    if loc is None: return cap
    return d if (Vector(p) - loc).dot(n) >= 0 else -d


def skin_R():
    return SK.pose({b: wbone(b) for b in SK.bones})


def cam_local(cam_w, p):
    return np.array((cam_w.inverted() @ Vector(p))[:])


def hand_report(bvh_body, bvh_lev=None):
    worst = 0.0
    for s in 'RL':
        sk = SKIN[s]; V = sk.pose({b: wbone(b) for b in sk.bones})
        for p in V[::2]:
            worst = max(worst, -sd(bvh_body, p))
            if bvh_lev is not None: worst = max(worst, -sd(bvh_lev, p))
    return worst * 1000


# ------------------------------------------------------------------ index finger: press and lift (calibrated on the pad)
IDX = ['f_index.01.R', 'f_index.02.R', 'f_index.03.R']


def index_delta(a, mix):
    return {b: qx(a * m) for b, m in zip(IDX, mix)}


def pad_z(a, mix, cam_w):
    set_fingers(index_delta(a, mix)); V = skin_R()
    return cam_local(cam_w, V[PAL['f_index']['pad']].mean(0))


def solve_index(dz, mix, cam_w):
    """angle a with pad height change dz (camera frame, metres)"""
    z0 = pad_z(0, mix, cam_w)[2]
    lo, hi = -40.0, 40.0
    flo = pad_z(lo, mix, cam_w)[2] - z0 - dz; fhi = pad_z(hi, mix, cam_w)[2] - z0 - dz
    if flo * fhi > 0: raise RuntimeError('index solve not bracketed')
    for _ in range(40):
        m = (lo + hi) / 2; fm = pad_z(m, mix, cam_w)[2] - z0 - dz
        if fm * flo > 0: lo, flo = m, fm
        else: hi = m
    p0 = pad_z(0, mix, cam_w); p1 = pad_z((lo + hi) / 2, mix, cam_w)
    print('INDEX dz %.1f mm -> a %.2f deg, pad moved (%.1f, %.1f, %.1f) mm' % (dz * 1000, (lo + hi) / 2, *((p1 - p0) * 1000)))
    set_fingers(index_delta(0, mix))
    return (lo + hi) / 2


PRESS_MIX = (0.30, 0.55, 0.35)   # knuckle, middle, tip joint share of a press: a roll, mostly the two distal joints
LIFT_MIX = (1.0, 0.55, 0.30)     # lift: mostly from the knuckle, the finger opens a little

FRAMES = {}


def build_finger(direction):
    set_state(CAM0)
    a_off = solve_index(0.009, LIFT_MIX, CAM0)
    n = 6
    for f in range(n + 1):
        t = ease(f / n); a = a_off * (t if direction == 'out' else 1 - t)
        set_state(CAM0, index_delta(a, LIFT_MIX)); key(f); FRAMES[f] = 'lift %.0f%%' % (100 * a / a_off)
    return n


def build_shutter():
    set_state(CAM0)
    a_p = solve_index(-0.0014, PRESS_MIX, CAM0)
    prof = [0, .15, .6, 1, 1, 1, .85, .45, .15, .03, 0, 0, 0, 0, 0]
    mirror = {3: 0.0, 4: -0.785, 5: -0.785, 6: -0.785, 7: 0.0}
    pitch = {}  # no camera jolt (Dan)
    for f, k in enumerate(prof):
        cam_w = CAM0 @ Rx(pitch.get(f, 0.0))
        down = min(max(k * 0.0014 - 0.0002, 0.0), 0.0012)
        set_state(cam_w, index_delta(a_p * k, PRESS_MIX), {'button': down, 'mirror': mirror.get(f, 0.0)})
        key(f); FRAMES[f] = 'press %.0f%%, button %.1f mm' % (k * 100, down * 1000)
    return len(prof) - 1


# ------------------------------------------------------------------ wind-on: thumb on the advance lever
TH = ['thumb.01.R', 'thumb.02.R', 'thumb.03.R']
LO = np.array([-35, -35, -35, -25, -30.]); HI = np.array([35, 35, 35, 50, 60.])


def thumb_delta(p):
    return {'thumb.01.R': qe(p[0], p[1], p[2]), 'thumb.02.R': qx(p[3]), 'thumb.03.R': qx(p[4])}


def lever_tip(theta):
    """push contact on the lever tip at angle theta (world), and the tip's direction of travel"""
    pb = crig.pose.bones['AdvanceLever']
    pb.rotation_euler[1] = theta; upd()
    V, F = eval_mesh(camo); Vl = np.array([V[i][:] for i in np.where(LEVER_V)[0]])
    piv = np.array((crig.matrix_world @ pb.head)[:]) if False else np.array((crig.matrix_world @ crig.data.bones['AdvanceLever'].head_local)[:])
    up = np.array((crig.matrix_world.to_3x3() @ Vector((0, 0, 1))).normalized()[:])
    rel = Vl - piv; rel_h = rel - np.outer(rel @ up, up); r = np.linalg.norm(rel_h, axis=1)
    tipset = Vl[r > r.max() - 0.008]
    tip_c = tipset.mean(0); rh = tip_c - piv; rh -= up * (rh @ up)
    mdir = np.cross(up, rh); mdir /= np.linalg.norm(mdir)
    if crig.data.bones['AdvanceLever'] and False: pass
    return tip_c, mdir, tipset, piv, up


def thumb_solve(target, mdir, bvh_body, bvh_lev, p0, iters=5):
    pad_rows = PAL['thumb']['pad']; all_rows = PAL['thumb']['all']
    def cost(p):
        set_fingers(thumb_delta(p)); V = skin_R()
        pad = V[pad_rows].mean(0)
        e = np.linalg.norm(pad - target)
        d3 = np.array((wbone('DEF-thumb.03.R').to_3x3() @ Vector((0, 1, 0))).normalized()[:])
        c = V[pad_rows].mean(0) - V[all_rows].mean(0); c -= d3 * (c @ d3); c /= max(np.linalg.norm(c), 1e-9)
        face = 1 - float(c @ mdir)
        pen = 0.0
        for q in V[all_rows][::2]:
            pen += max(0.0, -sd(bvh_body, q) - 0.0005) ** 2 + max(0.0, -sd(bvh_lev, q) - 0.0003) ** 2
        lim = np.sum(np.maximum(0, p - HI) ** 2 + np.maximum(0, LO - p) ** 2)
        return 1e6 * e * e + 3.0 * face + 4e6 * pen + 0.02 * float(np.sum((p - p0) ** 2)) / 25 + lim, e, pen
    p = np.array(p0, float); best = cost(p)
    for step in (6.0, 3.0, 1.5, 0.75, 0.35)[:iters]:
        improved = True
        while improved:
            improved = False
            for i in range(5):
                for sgn in (1, -1):
                    q = p.copy(); q[i] += sgn * step; c = cost(q)
                    if c[0] < best[0]: p, best, improved = q, c, True
    set_fingers(thumb_delta(p))
    return p, best[1], best[2]


def build_wind():
    set_state(CAM0)
    bvh_body, _ = solids()
    stroke = math.radians(135)
    # timeline (frames): approach 0-4, push 4-13, hold 13-14, ride back 14-18, leave 18-24
    push = {f: stroke * ease((f - 4) / 9) for f in range(4, 14)}
    back = {14: stroke, 15: stroke * 0.80, 16: stroke * 0.45, 17: stroke * 0.15, 18: 0.0}
    sol = {}
    p = np.zeros(5)
    tip0, md0, _, piv, up = lever_tip(0.0)
    print('LEVER pivot (cam) %s tip (cam) %s travel dir (cam) %s' % (np.round(cam_local(CAM0, piv) * 1000, 1), np.round(cam_local(CAM0, tip0) * 1000, 1),
          np.round(np.array((CAM0.inverted().to_3x3() @ Vector(md0))[:]), 2)))
    sign = 1.0
    t1, _, _, _, _ = lever_tip(math.radians(10))
    if np.dot(t1 - tip0, md0) < 0: sign = -1.0
    for f in sorted(set(push) | set(back)):
        th = push.get(f, back.get(f))
        tip, md, tipset, _, _ = lever_tip(th * sign)
        md = md * sign
        _, bvh_lev = solids()
        face_pt = tipset[np.argmin(tipset @ md)]
        target = 0.5 * (face_pt + tip) - md * 0.0007
        target = target + (face_pt - target) * 0 - md * 0.0
        p, e, pen = thumb_solve(target, md, bvh_body, bvh_lev, p)
        sol[f] = (p.copy(), th * sign)
        print('WIND f%02d lever %5.1f deg  thumb pad err %.1f mm  pen %.2e' % (f, math.degrees(th), e * 1000, pen))
    # approach and leave: blend thumb from rest, lifting clear of the top plate
    pc = sol[4][0]
    for f in range(0, 4):
        t = ease(f / 4); sol[f] = (pc * t, 0.0)
    for f in range(19, 25):
        t = ease((f - 18) / 6); sol[f] = (sol[18][0] * (1 - t), 0.0)
    for f in range(0, 25):
        pp, th = sol[f]
        set_state(CAM0, thumb_delta(pp), {'lever': th}); key(f)
        FRAMES[f] = 'lever %.0f deg' % math.degrees(abs(th))
    return 24


REP_CAM = None
BUILD = {'finger_out': lambda: build_finger('out'), 'finger_in': lambda: build_finger('in'), 'shutter': build_shutter, 'wind': build_wind}
if ANIM in ('film_out', 'film_in', 'lens', 'keystills'):
    exec(open(os.path.join(HERE, 'anim_film.py'), encoding='utf8').read())
t0 = time.time()
LAST = BUILD[ANIM]()
if globals().get("POLEREC"): smooth_poles(LAST)
if ANIM == 'keystills':
    raise SystemExit(0)
print('BUILT', ANIM, stance, lens_mm, 'frames 0-%d in %.0f s' % (LAST, time.time() - t0))

# ------------------------------------------------------------------ per-frame checks
worst_all = 0.0; base = None
for f in range(LAST + 1):
    sc.frame_set(f); upd()
    bb, bl = solids()
    w = hand_report(bb, bl); base = w if base is None else base; worst_all = max(worst_all, w - base)
    print('CHECKF f%02d deepest skin into camera/lens/head/lever %.1f mm (%+.1f vs approved pose)  %s' % (f, w, w - base, FRAMES.get(f, '')))
print('CHECK', ANIM, stance, 'worst extra penetration vs approved pose %.1f mm' % worst_all)
rig.animation_data.action.name = f'p_KE100_{ANIM}_{stance}'
if crig.animation_data and crig.animation_data.action: crig.animation_data.action.name = f'w_KE100_{ANIM}'

# ------------------------------------------------------------------ previews: two angles, mp4 + strip
if RENDER:
    setup_render() if not bpy.data.objects.get('key') else None
    sc.render.resolution_x = 800; sc.render.resolution_y = 800; sc.eevee.taa_render_samples = 24
    sc.render.use_stamp = True; sc.render.use_stamp_note = True; sc.render.stamp_font_size = 20
    for a in ('use_stamp_date', 'use_stamp_time', 'use_stamp_render_time', 'use_stamp_frame_range', 'use_stamp_memory',
              'use_stamp_hostname', 'use_stamp_camera', 'use_stamp_lens', 'use_stamp_scene', 'use_stamp_marker',
              'use_stamp_filename', 'use_stamp_sequencer_strip', 'use_stamp_peak_memory'):
        if hasattr(sc.render, a): setattr(sc.render, a, False)
    sc.render.use_stamp_frame = True
    sc.render.fps = 30; sc.frame_start = 0; sc.frame_end = LAST
    c = CAM0.translation; fwd = CAM0.to_3x3() @ Vector((0, 1, 0)); right = CAM0.to_3x3() @ Vector((1, 0, 0)); upv = Vector((0, 0, 1))
    tgt = c + right * 0.03 + upv * 0.01
    if ANIM in ('film_out', 'film_in', 'lens'):
        RC = CAM_LENS if ANIM == 'lens' else CAM_FILM
        tgt = RC.translation.copy(); eye = EYE_R + Vector((0.0, -0.01, 0.02))
        views = {'fp': (eye + (eye - tgt).normalized() * 0.03, 30, ('Head_LOD0', 'eyeLeft_LOD0', 'eyeRight_LOD0', 'Helmet_LOD0')),
                 'side': (tgt + Vector((0.55, -0.75, 0.10)), 50, ())}
    else:
      views = {'close': (tgt - fwd * 0.26 + right * 0.24 + upv * 0.20, 60, ('Head_LOD0', 'eyeLeft_LOD0', 'eyeRight_LOD0')),
             'side': (tgt + fwd * 0.40 + right * 0.42 + upv * 0.10, 70, ())}
    for vn, (loc, lens, hide) in views.items():
        cd = bpy.data.cameras.new(vn); cd.lens = lens; cd.clip_start = 0.01
        co = bpy.data.objects.new(vn, cd); sc.collection.objects.link(co); co.location = loc
        co.rotation_euler = (tgt - loc).to_track_quat('-Z', 'Y').to_euler(); sc.camera = co
        hid = [bpy.data.objects[n] for n in hide if n in bpy.data.objects]
        for o in hid: o.hide_render = True
        sc.render.stamp_note_text = f'{ANIM}  {stance} {lens_mm}mm  {vn}'
        sc.render.image_settings.file_format = 'FFMPEG'; sc.render.ffmpeg.format = 'MPEG4'; sc.render.ffmpeg.codec = 'H264'
        sc.render.ffmpeg.constant_rate_factor = 'HIGH'
        sc.render.filepath = os.path.join(AOUT, f'{ANIM}_{stance}_{lens_mm}_{vn}.mp4')
        bpy.ops.render.render(animation=True)
        if vn in ('close', 'fp'):
            sc.render.image_settings.file_format = 'PNG'
            picks = sorted(set(int(round(x)) for x in np.linspace(0, LAST, 6)))
            paths = []
            for f in picks:
                sc.frame_set(f); p = os.path.join(AOUT, f'_s_{ANIM}_{f}.png'); sc.render.filepath = p
                bpy.ops.render.render(write_still=True); paths.append(p)
            sheet(paths, os.path.join(AOUT, f'{ANIM}_{stance}_{lens_mm}_strip.png'), cols=len(paths))
        for o in hid: o.hide_render = False
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(AOUT, f'{ANIM}_{stance}_{lens_mm}.blend'))
print('SAVED')
