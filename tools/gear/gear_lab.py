"""PASGT helmet + ALICE belt for War Photographer, built and fitted on Bohemia's soldier (Blender 4.2).
run: blender42 -b <soldier or pose .blend> -P gear_lab.py -- [norender]"""
import bpy, bmesh, math, os, sys
import numpy as np
from mathutils import Vector, Matrix
from mathutils.bvhtree import BVHTree

HERE = os.path.dirname(os.path.abspath(__file__))
ARGS = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
OUT = os.path.join(HERE, 'gear'); os.makedirs(OUT, exist_ok=True)
TAG = os.path.splitext(os.path.basename(bpy.data.filepath))[0]
sc = bpy.context.scene
CH = bpy.data.objects['Character']
GEAR = bpy.data.collections.new('WP_Gear'); sc.collection.children.link(GEAR)


# ------------------------------------------------------------------ rest-space sampling of the soldier
def rest_mesh(name):
    o = bpy.data.objects[name]; M = np.array(o.matrix_world)
    V = np.array([v.co[:] for v in o.data.vertices]); V = V @ M[:3, :3].T + M[:3, 3]
    return V, [tuple(p.vertices) for p in o.data.polygons]


def bvh(names):
    V, F = [], []
    for n in names:
        v, f = rest_mesh(n); off = len(V); V += [tuple(x) for x in v]; F += [tuple(i + off for i in p) for p in f]
    return BVHTree.FromPolygons(V, F), np.array(V)


HEAD_T, HEAD_V = bvh(['Head_LOD0'])
BODY_T, BODY_V = bvh(['Jacket_LOD0', 'Pants_LOD0'])


def onto(t, p, off):
    loc, n, _, _ = t.find_nearest(Vector(p))
    return np.array(loc + n * off), np.array(n)


def contour(V, z0, z1, cy, nb=72, rmax=0.30):
    s = V[(V[:, 2] > z0) & (V[:, 2] < z1)]
    a = np.arctan2(s[:, 0], -(s[:, 1] - cy)) % (2 * np.pi); r = np.hypot(s[:, 0], s[:, 1] - cy)
    keep = r < rmax; a, r = a[keep], r[keep]
    R = np.full(nb, np.nan); b = (a / (2 * np.pi) * nb).astype(int) % nb
    for i in range(nb):
        if (b == i).any(): R[i] = r[b == i].max()
    ok = ~np.isnan(R); idx = np.arange(nb)
    R = np.interp(idx, np.r_[idx[ok] - nb, idx[ok], idx[ok] + nb], np.r_[R[ok], R[ok], R[ok]])
    Rs = sum(np.roll(R, k) for k in range(-3, 4)) / 7
    return np.maximum(R, Rs)


def ring_fn(R, cy):
    nb = len(R)
    def f(th, z, off=0.0):
        x = (th % (2 * np.pi)) / (2 * np.pi) * nb
        r = np.interp(x, np.arange(nb + 1), np.r_[R, R[0]]) + off
        return np.stack([np.sin(th) * r, cy - np.cos(th) * r, np.full_like(np.asarray(th, float), z)], -1)
    return f


# ------------------------------------------------------------------ mesh helpers
def mk(name, V, F, mat, UV=None, attrs=None, smooth=True, merge=0.00002):
    me = bpy.data.meshes.new(name); me.from_pydata([tuple(map(float, v)) for v in V], [], F)
    if UV is not None:
        uvl = me.uv_layers.new(name='UVMap'); vi = np.zeros(len(me.loops), int); me.loops.foreach_get('vertex_index', vi)
        uvl.data.foreach_set('uv', np.asarray(UV, np.float32)[vi].ravel())
    for k, vals in (attrs or {}).items():
        at = me.attributes.new(k, 'FLOAT', 'POINT'); at.data.foreach_set('value', np.asarray(vals, np.float32))
    bm = bmesh.new(); bm.from_mesh(me)
    if merge: bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=merge)
    bmesh.ops.dissolve_degenerate(bm, edges=bm.edges, dist=1e-7)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(me); bm.free()
    if smooth: me.shade_smooth()
    o = bpy.data.objects.new(name, me); GEAR.objects.link(o); me.materials.append(mat)
    return o


def grid_faces(rows, cols, wrap=True, off=0):
    F = []
    for r in range(rows - 1):
        for c in range(cols if wrap else cols - 1):
            a, b = off + r * cols + c, off + r * cols + (c + 1) % cols
            F.append((a, b, b + cols, a + cols))
    return F


def sweep(path, prof, ups, closed_path=False, caps=True):
    path = np.asarray(path, float); N = len(path); prof = np.asarray(prof, float); M = len(prof)
    V, UV = [], []; arc = 0.0
    perim = np.r_[0, np.cumsum(np.linalg.norm(np.diff(np.r_[prof, prof[:1]], axis=0), axis=1))]
    for i in range(N):
        t = (path[(i + 1) % N] - path[i - 1]) if closed_path else (path[min(i + 1, N - 1)] - path[max(i - 1, 0)])
        t /= np.linalg.norm(t); u = np.asarray(ups[i], float); u = u - t * u.dot(t); u /= np.linalg.norm(u); s = np.cross(t, u)
        if i: arc += np.linalg.norm(path[i] - path[i - 1])
        for j, (a, b) in enumerate(prof):
            V.append(path[i] + s * a + u * b); UV.append((arc, perim[j]))
    F = []
    for i in range(N if closed_path else N - 1):
        i2 = (i + 1) % N
        for j in range(M):
            j2 = (j + 1) % M
            F.append((i * M + j, i * M + j2, i2 * M + j2, i2 * M + j))
    if caps and not closed_path:
        F.append(tuple(range(M))[::-1]); F.append(tuple((N - 1) * M + j for j in range(M)))
    return V, F, UV


def rrect(w, h, r, n=6):
    """closed rounded-rectangle profile, (a, b) = (width, thickness) axes"""
    P = []
    for cx, cy, a0 in ((w / 2 - r, h / 2 - r, 0), (-w / 2 + r, h / 2 - r, 90), (-w / 2 + r, -h / 2 + r, 180), (w / 2 - r, -h / 2 + r, 270)):
        for k in range(n):
            a = math.radians(a0 + 90 * k / (n - 1)); P.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return P


def rbox(w, d, h, r, e=0.3, bulge=0.0, n=40, nmid=6):
    """rounded padded box/cylinder (e=1 -> cylinder). local: x width, y depth (+y front), z up. UV = front projection"""
    ang = np.linspace(0, 2 * np.pi, n, endpoint=False); c, s = np.cos(ang), np.sin(ang)
    ex, ey = np.sign(c) * np.abs(c) ** e, np.sign(s) * np.abs(s) ** e
    rows = []
    def ring(hw, hd, z, front=1.0):
        return np.stack([ex * hw, ey * hd * np.where(ey > 0, front, 1.0), np.full(n, z)], 1)
    rows.append(ring(0, 0, -h / 2)); rows.append(ring((w / 2 - r) * .5, (d / 2 - r) * .5, -h / 2))
    for p in np.linspace(0, np.pi / 2, 5):
        rows.append(ring(w / 2 - r + r * math.sin(p), d / 2 - r + r * math.sin(p), -h / 2 + r - r * math.cos(p)))
    for t in np.linspace(0, 1, nmid + 2)[1:-1]:
        rows.append(ring(w / 2, d / 2, -h / 2 + r + (h - 2 * r) * t, 1 + bulge * math.sin(math.pi * t)))
    for p in np.linspace(np.pi / 2, 0, 5):
        rows.append(ring(w / 2 - r + r * math.sin(p), d / 2 - r + r * math.sin(p), h / 2 - r + r * math.cos(p)))
    rows.append(ring((w / 2 - r) * .5, (d / 2 - r) * .5, h / 2)); rows.append(ring(0, 0, h / 2))
    V = np.concatenate(rows); F = grid_faces(len(rows), n)
    UV = np.stack([0.5 - V[:, 0] / w, V[:, 2] / h + 0.5], 1)
    return V, F, UV


def xf(V, M):
    V = np.asarray(V, float); return V @ np.asarray(M)[:3, :3].T + np.asarray(M)[:3, 3]


def frame(origin, x, y, z):
    M = np.eye(4); M[:3, 0], M[:3, 1], M[:3, 2], M[:3, 3] = x, y, z, origin; return M


def rotx(a):
    c, s = math.cos(a), math.sin(a); return np.array([[1, 0, 0, 0], [0, c, -s, 0], [0, s, c, 0], [0, 0, 0, 1.]])


def dome(center, normal, r, h, n=20, rows=6):
    nrm = np.asarray(normal, float); nrm /= np.linalg.norm(nrm)
    a = np.cross(nrm, [0, 0, 1] if abs(nrm[2]) < .9 else [1, 0, 0]); a /= np.linalg.norm(a); b = np.cross(nrm, a)
    V = []
    for k in range(rows + 1):
        p = (math.pi / 2) * k / rows; rr = r * math.cos(p); hh = h * math.sin(p) + 0.0004
        for i in range(n):
            t = 2 * math.pi * i / n; V.append(center + (a * math.cos(t) + b * math.sin(t)) * rr + nrm * hh)
    V += [center + (a * math.cos(2 * math.pi * i / n) + b * math.sin(2 * math.pi * i / n)) * r - nrm * 0.0015 for i in range(n)]
    V = V[-n:] + V[:-n]
    return V, grid_faces(rows + 2, n), np.zeros((len(V), 2))


# ------------------------------------------------------------------ node helpers
class NB:
    def __init__(s, name):
        s.m = bpy.data.materials.new(name); s.m.use_nodes = True; s.t = s.m.node_tree; s.t.nodes.clear()

    def n(s, typ, **kw):
        nd = s.t.nodes.new(typ)
        for k, v in kw.items(): setattr(nd, k, v)
        return nd

    def put(s, sock, v):
        if isinstance(v, bpy.types.NodeSocket): s.t.links.new(v, sock)
        elif isinstance(v, (tuple, list)) and len(v) == 3 and sock.type == 'RGBA': sock.default_value = (*v, 1)
        else: sock.default_value = v

    def math(s, op, a, b=0.0, clamp=False):
        nd = s.n('ShaderNodeMath', operation=op, use_clamp=clamp); s.put(nd.inputs[0], a); s.put(nd.inputs[1], b); return nd.outputs[0]

    def mr(s, x, a, b, c=0.0, d=1.0):
        nd = s.n('ShaderNodeMapRange', interpolation_type='SMOOTHSTEP'); s.put(nd.inputs['Value'], x)
        for k, v in zip(('From Min', 'From Max', 'To Min', 'To Max'), (a, b, c, d)): s.put(nd.inputs[k], v)
        return nd.outputs[0]

    def noise(s, vec, scale, detail=4.0, rough=0.55, dist=0.0, col=False):
        nd = s.n('ShaderNodeTexNoise'); s.put(nd.inputs['Vector'], vec)
        for k, v in (('Scale', scale), ('Detail', detail), ('Roughness', rough), ('Distortion', dist)): s.put(nd.inputs[k], v)
        return nd.outputs['Color' if col else 'Fac']

    def wave(s, vec, scale, kind='BANDS', direction='X', dist=0.0):
        nd = s.n('ShaderNodeTexWave', wave_type=kind); nd.bands_direction = direction
        s.put(nd.inputs['Vector'], vec); s.put(nd.inputs['Scale'], scale); s.put(nd.inputs['Distortion'], dist); return nd.outputs['Fac']

    def mix(s, f, a, b):
        nd = s.n('ShaderNodeMix', data_type='RGBA'); s.put(nd.inputs[0], f); s.put(nd.inputs[6], a); s.put(nd.inputs[7], b); return nd.outputs[2]

    def coord(s, k='Object'): return s.n('ShaderNodeTexCoord').outputs[k]

    def scale(s, vec, f):
        nd = s.n('ShaderNodeVectorMath', operation='SCALE'); s.put(nd.inputs[0], vec); nd.inputs['Scale'].default_value = f; return nd.outputs[0]

    def sep(s, vec):
        nd = s.n('ShaderNodeSeparateXYZ'); s.put(nd.inputs[0], vec); return nd.outputs

    def comb(s, x, y, z=0.0):
        nd = s.n('ShaderNodeCombineXYZ'); s.put(nd.inputs[0], x); s.put(nd.inputs[1], y); s.put(nd.inputs[2], z); return nd.outputs[0]

    def attr(s, name): return s.n('ShaderNodeAttribute', attribute_name=name).outputs['Fac']

    def img(s, image, vec):
        nd = s.n('ShaderNodeTexImage', image=image, extension='CLIP'); s.put(nd.inputs[0], vec); return nd.outputs['Color']

    def out(s, base, rough, height=None, strength=0.3, metal=0.0, dist=0.002, sheen=0.0):
        b = s.n('ShaderNodeBsdfPrincipled'); s.put(b.inputs['Base Color'], base); s.put(b.inputs['Roughness'], rough); s.put(b.inputs['Metallic'], metal)
        if sheen: b.inputs['Sheen Weight'].default_value = sheen; b.inputs['Sheen Roughness'].default_value = 0.6
        if height is not None:
            bp = s.n('ShaderNodeBump'); bp.inputs['Strength'].default_value = strength; bp.inputs['Distance'].default_value = dist
            s.put(bp.inputs['Height'], height); s.t.links.new(bp.outputs[0], b.inputs['Normal'])
        o = s.n('ShaderNodeOutputMaterial'); s.t.links.new(b.outputs[0], o.inputs[0]); return s.m


# ------------------------------------------------------------------ PRESS stencil (own raster of Arial Black + cut bridges)
def stencil_image(text='PRESS', W=1024, H=256):
    font = bpy.data.fonts.load('C:/Windows/Fonts/ariblk.ttf')
    glyphs, x = [], 0.0
    dg = bpy.context.evaluated_depsgraph_get()
    for ch in text:
        cu = bpy.data.curves.new('g', 'FONT'); cu.body = ch; cu.font = font; cu.fill_mode = 'BOTH'
        ob = bpy.data.objects.new('g', cu); sc.collection.objects.link(ob); dg.update()
        me = ob.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh(); me.calc_loop_triangles()
        P = np.array([v.co[:2] for v in me.vertices]); T = np.array([t.vertices[:] for t in me.loop_triangles])
        x0, x1 = P[:, 0].min(), P[:, 0].max(); P[:, 0] += x - x0; glyphs.append((P, T, x, x + x1 - x0)); x += (x1 - x0) + 0.09
        ob.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh_clear(); bpy.data.objects.remove(ob)
    allP = np.concatenate([g[0] for g in glyphs]); y0, y1 = allP[:, 1].min(), allP[:, 1].max(); xt = x - 0.09
    sc_ = min((W * 0.94) / xt, (H * 0.84) / (y1 - y0)); ox = (W - xt * sc_) / 2; oy = (H - (y1 - y0) * sc_) / 2
    A = np.zeros((H, W), np.float32); yy, xx = np.mgrid[0:H, 0:W] + 0.5
    for P, T, gx0, gx1 in glyphs:
        Q = np.c_[(P[:, 0]) * sc_ + ox, (P[:, 1] - y0) * sc_ + oy]
        for t in T:
            a, b, c = Q[t]; lo = np.floor(np.minimum(np.minimum(a, b), c)).astype(int); hi = np.ceil(np.maximum(np.maximum(a, b), c)).astype(int)
            X, Y = xx[lo[1]:hi[1], lo[0]:hi[0]], yy[lo[1]:hi[1], lo[0]:hi[0]]
            d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
            if abs(d) < 1e-9: continue
            l1 = ((b[1] - c[1]) * (X - c[0]) + (c[0] - b[0]) * (Y - c[1])) / d; l2 = ((c[1] - a[1]) * (X - c[0]) + (a[0] - c[0]) * (Y - c[1])) / d
            A[lo[1]:hi[1], lo[0]:hi[0]][(l1 >= 0) & (l2 >= 0) & (l1 + l2 <= 1)] = 1
    # stencil bridges
    gap = int(0.05 * H); top, bot = int(oy + (y1 - y0) * sc_), int(oy)
    for ch, (P, T, gx0, gx1) in zip(text, glyphs):
        L, R = int(gx0 * sc_ + ox), int(gx1 * sc_ + ox)
        if ch in 'PRE':
            row = A[int(bot + 0.28 * (top - bot)), L:R]; on = np.where(row > 0)[0]
            run_end = L + on[0] + np.argmax(np.diff(np.r_[on, 10 ** 6]) > 1) + 1
            z0 = bot if ch == 'E' else int(bot + (0.36 if ch == 'P' else 0.42) * (top - bot))
            A[z0:top + 2, run_end:run_end + gap] = 0
        if ch == 'S':
            m = (L + R) // 2; h4 = (top - bot) // 4
            A[top - h4:top + 2, m - gap // 2:m + gap // 2] = 0; A[bot - 2:bot + h4, m - gap // 2:m + gap // 2] = 0
    for _ in range(2):  # soft spray edge
        A = sum(np.roll(np.roll(A, i, 0), j, 1) for i in (-2, -1, 0, 1, 2) for j in (-2, -1, 0, 1, 2)) / 25
    print('STENCIL coverage %.3f' % A.mean())
    im = bpy.data.images.new('PRESS_stencil', W, H, alpha=False)
    px = np.repeat(A.ravel(), 4).astype(np.float32); px[3::4] = 1; im.pixels.foreach_set(px)
    im.filepath_raw = os.path.join(OUT, 'press_stencil.png'); im.file_format = 'PNG'; im.save()
    im.source = 'FILE'; im.reload(); im.colorspace_settings.name = 'Non-Color'
    return im


STENCIL = stencil_image()


# ------------------------------------------------------------------ materials
def mat_helmet():
    s = NB('M_PASGT_Shell'); P = s.coord('Object'); N = s.coord('Normal'); nx, ny, nz = s.sep(N); x, y, z = s.sep(P)
    wear, outer = s.attr('wear'), s.attr('outer')
    var = s.noise(P, 7, 6, 0.6); streak = s.noise(s.n('ShaderNodeMapping', vector_type='POINT').outputs[0], 1, 1)
    mp = s.t.nodes[-1].inputs[0].links and None
    mpn = [n for n in s.t.nodes if n.bl_idname == 'ShaderNodeMapping'][0]; s.put(mpn.inputs['Vector'], P); mpn.inputs['Scale'].default_value = (90, 90, 9)
    brush = s.noise(mpn.outputs[0], 1.0, 3, 0.5)
    chipn = s.noise(P, 38, 7, 0.62); chipn2 = s.noise(P, 120, 3, 0.5)
    chip = s.mr(s.math('ADD', s.math('ADD', chipn, s.math('MULTIPLY', wear, 0.22)), s.math('MULTIPLY', chipn2, 0.08)), 0.845, 0.87)
    deep = s.math('MULTIPLY', chip, s.mr(chipn2, 0.66, 0.72))
    # decals
    def dec(u, v, w):
        return s.math('MULTIPLY', s.sep(s.img(STENCIL, s.comb(u, v)))[0], w)
    vf = s.math('ADD', s.math('DIVIDE', s.math('SUBTRACT', z, 1.772), 0.036), 0.5)
    vs = s.math('ADD', s.math('DIVIDE', s.math('SUBTRACT', z, 1.757), 0.034), 0.5)
    yy = s.math('SUBTRACT', y, 0.028)
    m1 = dec(s.math('ADD', s.math('DIVIDE', x, 0.145), 0.5), vf, s.mr(s.math('MULTIPLY', ny, -1), 0.55, 0.75))
    m2 = dec(s.math('ADD', s.math('DIVIDE', yy, 0.135), 0.5), vs, s.mr(nx, 0.55, 0.75))
    m3 = dec(s.math('ADD', s.math('DIVIDE', yy, -0.135), 0.5), vs, s.mr(s.math('MULTIPLY', nx, -1), 0.55, 0.75))
    md = s.math('MAXIMUM', s.math('MAXIMUM', m1, m2), m3)
    spray = s.noise(P, 900, 2, 0.5)
    press = s.math('MULTIPLY', s.mr(s.math('ADD', md, s.math('MULTIPLY', s.math('SUBTRACT', spray, 0.5), 0.55)), 0.42, 0.5), outer)
    over = s.math('MULTIPLY', s.math('MULTIPLY', s.mr(md, 0.05, 0.3), s.mr(spray, 0.62, 0.66)), outer)
    press = s.math('MAXIMUM', press, s.math('MULTIPLY', over, 0.7))
    blue = s.mix(var, (0.016, 0.052, 0.170), (0.026, 0.075, 0.225)); blue = s.mix(s.math('MULTIPLY', brush, 0.35), blue, (0.030, 0.065, 0.170))
    od = s.mix(var, (0.050, 0.055, 0.030), (0.075, 0.078, 0.045))
    col = s.mix(outer, od, blue)
    col = s.mix(press, col, s.mix(var, (0.62, 0.62, 0.58), (0.75, 0.74, 0.70)))
    col = s.mix(chip, col, (0.060, 0.064, 0.034)); col = s.mix(deep, col, (0.20, 0.16, 0.09))
    dust = s.math('MULTIPLY', s.mr(nz, 0.3, 0.95), s.mr(s.noise(P, 55, 8, 0.7), 0.52, 0.72, 0, 0.30))
    rimdirt = s.math('MULTIPLY', wear, s.mr(s.noise(P, 25, 4), 0.35, 0.65, 0, 0.6))
    col = s.mix(dust, col, (0.16, 0.13, 0.085)); col = s.mix(rimdirt, col, (0.045, 0.037, 0.026))
    rough = s.math('ADD', s.math('ADD', 0.52, s.math('MULTIPLY', var, 0.12)), s.math('ADD', s.math('MULTIPLY', chip, 0.2), s.math('MULTIPLY', dust, 0.35)))
    h = s.math('ADD', s.math('MULTIPLY', chip, -0.5), s.math('ADD', s.math('MULTIPLY', s.noise(P, 450, 2), 0.10), s.math('MULTIPLY', brush, 0.12)))
    h = s.math('ADD', h, s.math('MULTIPLY', press, 0.08))
    return s.out(col, rough, h, 0.25, dist=0.0008)


def mat_webbing(name, c0, c1, scale=1.0, diag=True):
    s = NB(name); uv = s.coord('UV'); P = s.coord('Object')
    w1 = s.wave(s.scale(uv, scale), 520, 'BANDS', 'DIAGONAL' if diag else 'X'); w2 = s.wave(s.scale(uv, scale), 1300, 'BANDS', 'Y')
    weave = s.math('ADD', s.math('MULTIPLY', w1, 0.6), s.math('MULTIPLY', w2, 0.4))
    var = s.noise(P, 9, 6); fuzz = s.noise(P, 700, 3)
    col = s.mix(s.math('ADD', s.math('MULTIPLY', var, 0.7), s.math('MULTIPLY', weave, 0.3)), c0, c1)
    dirt = s.mr(s.noise(P, 6, 5), 0.5, 0.75, 0, 0.5); col = s.mix(dirt, col, (0.08, 0.065, 0.045))
    return s.out(col, s.math('ADD', 0.78, s.math('MULTIPLY', fuzz, 0.15)), s.math('ADD', weave, s.math('MULTIPLY', fuzz, 0.3)), 0.35, dist=0.0005, sheen=0.25)


def mat_cordura(name, c0, c1, patch_text=False):
    s = NB(name); P = s.coord('Object'); x, y, z = s.sep(P)
    g = s.math('MULTIPLY', s.wave(P, 900, 'BANDS', 'X'), s.wave(P, 900, 'BANDS', 'Z'))
    var = s.noise(P, 11, 6); fuzz = s.noise(P, 1100, 2)
    col = s.mix(var, c0, c1)
    dirt = s.mr(s.noise(P, 5, 5), 0.5, 0.78, 0, 0.55); col = s.mix(dirt, col, (0.085, 0.07, 0.05))
    low = s.mr(z, 1.00, 0.88, 0, 0.35); col = s.mix(low, col, (0.11, 0.09, 0.065))
    h = s.math('ADD', s.math('MULTIPLY', g, 0.5), s.math('MULTIPLY', fuzz, 0.5))
    if patch_text:
        uv = s.coord('UV'); u, v, _ = s.sep(uv)
        t = s.sep(s.img(STENCIL, s.comb(s.math('ADD', s.math('MULTIPLY', s.math('SUBTRACT', u, 0.5), 1.12), 0.5), s.math('ADD', s.math('MULTIPLY', s.math('SUBTRACT', v, 0.5), 1.15), 0.5))))[0]
        t = s.mr(t, 0.45, 0.55); col = s.mix(t, col, (0.70, 0.70, 0.66)); h = s.math('ADD', h, s.math('MULTIPLY', t, 0.6))
    return s.out(col, s.math('ADD', 0.80, s.math('MULTIPLY', fuzz, 0.12)), h, 0.3, dist=0.0004, sheen=0.3)


def mat_metal(name, c, edge=(0.35, 0.33, 0.30), rough=0.42):
    s = NB(name); P = s.coord('Object'); n1 = s.noise(P, 60, 6, 0.6)
    w = s.mr(n1, 0.62, 0.68); col = s.mix(w, c, edge)
    return s.out(col, s.math('SUBTRACT', rough, s.math('MULTIPLY', w, 0.15)), s.math('MULTIPLY', s.noise(P, 500, 2), 0.3), 0.1, metal=s.math('ADD', 0.35, s.math('MULTIPLY', w, 0.6)), dist=0.0003)


def mat_leather():
    s = NB('M_PASGT_Sweatband'); P = s.coord('Object'); g = s.n('ShaderNodeTexVoronoi'); s.put(g.inputs[0], P); g.inputs['Scale'].default_value = 900
    var = s.noise(P, 20, 5); col = s.mix(var, (0.018, 0.016, 0.014), (0.035, 0.030, 0.025))
    return s.out(col, s.math('ADD', 0.38, s.math('MULTIPLY', var, 0.2)), g.outputs['Distance'], 0.15, dist=0.0004)


OD_A, OD_B = (0.060, 0.062, 0.034), (0.090, 0.090, 0.052)
M_SHELL = mat_helmet()
M_WEB = mat_webbing('M_ODWebbing', OD_A, OD_B)
M_WEB_BELT = mat_webbing('M_ALICE_Belt', (0.058, 0.060, 0.034), (0.085, 0.086, 0.050))
M_CORD = mat_cordura('M_ODCordura', (0.055, 0.058, 0.032), (0.085, 0.085, 0.050))
M_CORD2 = mat_cordura('M_ODCordura_Faded', (0.075, 0.074, 0.045), (0.105, 0.100, 0.062))
M_PATCH = mat_cordura('M_PressPatch', (0.025, 0.085, 0.27), (0.04, 0.12, 0.34), patch_text=True)
M_STEEL = mat_metal('M_PaintedSteel', (0.035, 0.036, 0.026))
M_BRASS = mat_metal('M_BlackBrass', (0.030, 0.026, 0.018), edge=(0.45, 0.36, 0.18), rough=0.38)
M_LEATHER = mat_leather()
M_PLASTIC = NB('M_BlackPlastic').out((0.02, 0.02, 0.018), 0.5)

# ================================================================== PASGT helmet
CYH = 0.004
NT = 192
th = np.linspace(0, 2 * np.pi, NT, endpoint=False); dg_ = np.degrees(np.minimum(th, 2 * np.pi - th))
RIM = np.interp(dg_, [0, 25, 55, 85, 115, 150, 180], [1.724, 1.716, 1.690, 1.664, 1.640, 1.624, 1.618])
FLARE = np.interp(dg_, [0, 25, 55, 85, 115, 150, 180], [0.006, 0.005, 0.004, 0.006, 0.009, 0.012, 0.013])
RX, RYF, RYR, Z0, TOP, PEXP, TH = 0.116, 0.126, 0.130, 1.738, 1.840, 2.25, 0.0085
RY = np.where(np.cos(th) > 0, RYF, RYR)
RM = 1 / np.sqrt((np.sin(th) / RX) ** 2 + (np.cos(th) / RY) ** 2)
D2 = np.stack([np.sin(th), -np.cos(th)], 1)

rows = []
for a in np.linspace(0, np.pi / 2, 46):
    R = RM * np.sin(a) ** (2 / PEXP); zz = Z0 + (TOP - Z0) * np.cos(a) ** (2 / PEXP)
    rows.append(np.c_[D2 * R[:, None] + [0, CYH], np.full(NT, zz)])
for t in np.linspace(0, 1, 18)[1:]:
    zz = Z0 - (Z0 - RIM) * t; R = RM + FLARE * t ** 1.8
    rows.append(np.c_[D2 * R[:, None] + [0, CYH], zz])
O = np.array(rows)  # rows x NT x 3
tu = np.roll(O, -1, 1) - np.roll(O, 1, 1); tv = np.empty_like(O); tv[1:-1] = O[2:] - O[:-2]; tv[0] = O[1] - O[0]; tv[-1] = O[-1] - O[-2]
NRM = np.cross(tu, tv); ln = np.linalg.norm(NRM, axis=2, keepdims=True); NRM = np.where(ln > 1e-9, NRM / np.maximum(ln, 1e-12), [0, 0, 1])
out_c = O - np.array([0, CYH, 1.70]); NRM *= np.sign((NRM * out_c).sum(2, keepdims=True) + 1e-9); NRM[0] = [0, 0, 1]
I = O - NRM * TH
dn = O[-1] - O[-2]; dn /= np.linalg.norm(dn, axis=1, keepdims=True); C = O[-1] - NRM[-1] * TH / 2
roll = [C + (NRM[-1] * math.cos(p) + dn * math.sin(p)) * TH / 2 for p in np.linspace(0, np.pi, 9)[1:-1]]
allrows = list(O) + roll + list(I[::-1]); nr = len(allrows)
V = np.concatenate(allrows); F = grid_faces(nr, NT)
zrel = V[:, 2] - np.tile(RIM, nr)
wear = np.exp(-np.maximum(zrel, 0) / 0.010)
outer = np.r_[np.ones(len(O) * NT), np.full(len(roll) * NT, 1.0), np.zeros(len(I) * NT)]
UVh = np.c_[np.tile(th / (2 * np.pi), nr), np.repeat(np.linspace(0, 1, nr), NT)]
shell = mk('PASGT_Shell', V, F, M_SHELL, UVh, {'wear': wear, 'outer': outer})
helmet_parts = [shell]


def surf_at(deg, dz):
    c = int(round((deg % 360) / 360 * NT)) % NT; zt = RIM[c] + dz
    r = np.argmin(np.abs(O[:, c, 2] - zt) + (O[:, c, 2] < RIM[c] - 1e-4) * 9)
    return O[r, c], NRM[r, c], I[r, c]


# bolts (painted with the shell)
BOLTS = [(62, 0.030), (-62, 0.030), (118, 0.026), (-118, 0.026), (180, 0.032)]
for k, (deg, dz) in enumerate(BOLTS):
    p, n, _ = surf_at(deg, dz)
    v, f, uv = dome(p, n, 0.0068, 0.0026)
    helmet_parts.append(mk(f'PASGT_Bolt{k}', v, f, M_SHELL, uv, {'wear': np.full(len(v), 0.7), 'outer': np.ones(len(v))}))

# suspension: headband ring around the head, crown straps, crown pad, nape strap, hangers to the bolts
HR = contour(HEAD_V, 1.722, 1.752, CYH, nb=72, rmax=0.2); hring = ring_fn(HR, CYH)
tt = np.linspace(0, 2 * np.pi, 96, endpoint=False)
v, f, uv = sweep(hring(tt, 1.735, 0.0045), rrect(0.0055, 0.034, 0.0022), [(0, 0, 1)] * 96, closed_path=True)
v = [p + 0 for p in v]
helmet_parts.append(mk('PASGT_Headband', v, f, M_LEATHER, uv))


def head_path(pts, off, n=40):
    pts = np.asarray(pts, float); s_ = np.r_[0, np.cumsum(np.linalg.norm(np.diff(pts, axis=0), axis=1))]
    t = np.linspace(0, s_[-1], n); Q = np.stack([np.interp(t, s_, pts[:, i]) for i in range(3)], 1)
    P, N = zip(*[onto(HEAD_T, q, off) for q in Q]); P = np.array(P)
    for _ in range(3): P[1:-1] = (P[:-2] + 2 * P[1:-1] + P[2:]) / 4
    return P, np.array(N)


for k, deg in enumerate((45, 135)):
    a = math.radians(deg); pts = []
    for sgn in np.linspace(-1, 1, 21):
        aa = a if sgn >= 0 else a + math.pi; r = abs(sgn)
        q = hring(np.array([aa]), 1.735 + (1 - r ** 2) * 0.075, 0.0)[0]; q[:2] = [0, CYH] + (q[:2] - [0, CYH]) * (0.35 + 0.65 * r)
        pts.append(q)
    P, N = head_path(pts, 0.0065 + 0.001 * k, 44)
    v, f, uv = sweep(P, rrect(0.026, 0.0018, 0.0008, 3), N)
    helmet_parts.append(mk(f'PASGT_CrownStrap{k}', v, f, M_WEB, uv))
cp, cn = onto(HEAD_T, (0, CYH + 0.005, 1.82), 0.0045)
v, f, uv = rbox(0.085, 0.095, 0.009, 0.0045, e=0.8, n=32)
helmet_parts.append(mk('PASGT_CrownPad', xf(v, frame(cp, [1, 0, 0], [0, 1, 0], [0, 0, 1])), f, M_CORD, uv))
nape = [hring(np.array([math.radians(d)]), 1.690 + 0.006 * math.cos(math.radians(d - 180)) * 0, 0)[0] for d in np.linspace(125, 235, 12)]
P, N = head_path(nape, 0.004, 30)
v, f, uv = sweep(P, rrect(0.022, 0.003, 0.0012, 3), N); helmet_parts.append(mk('PASGT_NapeStrap', v, f, M_LEATHER, uv))
for k, (deg, dz) in enumerate(BOLTS[:4]):
    _, n, pin = surf_at(deg, dz)
    hb = hring(np.array([math.radians(deg)]), 1.748, 0.004)[0]
    path = np.array([pin - n * 0.0012 + (hb - pin) * t + np.array([0, 0, 0.008]) * math.sin(math.pi * t) for t in np.linspace(0, 1, 10)])
    side = np.cross(path[-1] - path[0], [0, 0, 1]); side /= np.linalg.norm(side)
    up = [np.cross(side, path[-1] - path[0]) / np.linalg.norm(path[-1] - path[0])] * 10
    v, f, uv = sweep(path, rrect(0.020, 0.002, 0.0008, 3), up); helmet_parts.append(mk(f'PASGT_Hanger{k}', v, f, M_WEB, uv))

# two-point chinstrap with chin cup and buckle
for sg in (1, -1):
    pts = [(sg * 0.100, -0.006, 1.712), (sg * 0.090, -0.018, 1.675), (sg * 0.080, -0.030, 1.630), (sg * 0.066, -0.045, 1.598),
           (sg * 0.045, -0.062, 1.575), (sg * 0.020, -0.074, 1.566), (0.0, -0.078, 1.564)]
    P, N = head_path(pts, 0.0032, 46)
    _, _, pin = surf_at(90 if sg > 0 else -90, 0.040)
    P = np.r_[[pin - np.array([sg * 0.002, 0, 0])], P]; N = np.r_[[N[0]], N]
    v, f, uv = sweep(P, rrect(0.019, 0.0022, 0.0009, 3), N); helmet_parts.append(mk(f'PASGT_Chinstrap{"R" if sg > 0 else "L"}', v, f, M_WEB, uv))
    if sg < 0:  # ladder-lock buckle on the left jaw
        i = 18; t = P[i + 1] - P[i - 1]; t /= np.linalg.norm(t); n_ = N[i]; s_ = np.cross(t, n_)
        loop = [P[i] + n_ * 0.0028 + s_ * a + t * b for a, b in rrect(0.027, 0.020, 0.004, 4)]
        v, f, uv = sweep(loop, rrect(0.0022, 0.0022, 0.001, 3), [n_] * len(loop), closed_path=True)
        helmet_parts.append(mk('PASGT_ChinBuckle', v, f, M_STEEL, uv))
cpts = [(0.026, -0.073, 1.566), (0.0, -0.079, 1.563), (-0.026, -0.073, 1.566)]
P, N = head_path(cpts, 0.0045, 16)
v, f, uv = sweep(P, rrect(0.034, 0.006, 0.0028, 4), N); helmet_parts.append(mk('PASGT_ChinCup', v, f, M_PLASTIC, uv))

# ================================================================== ALICE pistol belt
CYB = 0.015
def ray_contour(T, zs, cy, nb=90, start=0.26):
    R = np.zeros(nb)
    for i in range(nb):
        a = 2 * np.pi * i / nb; d = Vector((math.sin(a), -math.cos(a), 0))
        for z in zs:
            hit = T.ray_cast(Vector((0, cy, z)) + d * start, -d)
            if hit[0] is not None and hit[3] > 0.02: R[i] = max(R[i], start - hit[3])
    Rs = sum(np.roll(R, k) for k in range(-2, 3)) / 5
    return np.maximum(R, Rs)


BR = ray_contour(BODY_T, np.linspace(1.066, 1.128, 9), CYB) + 0.0035
bring = ring_fn(BR, CYB)
ZB0, ZB1, BT = 1.069, 1.1255, 0.0045
ZM = (ZB0 + ZB1) / 2
tb = np.linspace(0, 2 * np.pi, 180, endpoint=False)
v, f, uv = sweep(bring(tb, ZM, BT / 2), rrect(BT, ZB1 - ZB0, 0.0016, 4), [(0, 0, 1)] * 180, closed_path=True)
belt_parts = [mk('ALICE_Belt', v, f, M_WEB_BELT, uv)]


def bframe(deg, z, out=0.0, tilt=0.0):
    a = math.radians(deg); p = bring(np.array([a]), z, out)[0]
    p2 = bring(np.array([a + 0.01]), z, out)[0]; t = (p2 - p) / np.linalg.norm(p2 - p)
    n = np.cross(t, [0, 0, 1]); n /= np.linalg.norm(n)
    return frame(p, -t, n, [0, 0, 1]) @ rotx(tilt)


# eyelets along the lower edge
arc = 0.0; last = -1
pts = bring(tb, ZB0 + 0.0085, BT); seg = np.linalg.norm(np.roll(pts, -1, 0) - pts, axis=1); cum = np.cumsum(seg)
spots = [i for i in range(180) if abs(((tb[i] + np.pi) % (2 * np.pi)) - np.pi) > math.radians(16)]
ev, ef = [], []
k0 = None
for i in spots:
    if k0 is not None and cum[i] - cum[k0] < 0.024: continue
    k0 = i
    M = bframe(math.degrees(tb[i]), ZB0 + 0.0085, BT)
    ring = [xf([[math.cos(q) * 0.0042, 0.0, math.sin(q) * 0.0042]], M)[0] for q in np.linspace(0, 2 * np.pi, 18, endpoint=False)]
    vv, ff, _ = sweep(ring, [(math.cos(q) * 0.0013, math.sin(q) * 0.0013) for q in np.linspace(0, 2 * np.pi, 8, endpoint=False)],
                      [M[:3, 1]] * 18, closed_path=True)
    o = len(ev); ev += list(vv); ef += [tuple(x + o for x in q) for q in ff]
belt_parts.append(mk('ALICE_Eyelets', ev, ef, M_BRASS, np.zeros((len(ev), 2))))

# LC-2 quick-release buckle
M0 = bframe(0, ZM, BT)
for name, (w, h, d, yo, mat) in {'ALICE_BuckleFemale': (0.066, 0.060, 0.0045, 0.0022, M_STEEL),
                                 'ALICE_BuckleMale': (0.038, 0.044, 0.0040, 0.0060, M_STEEL)}.items():
    v, f, uv = rbox(w, d, h, 0.0018, e=0.22, n=48, nmid=4)
    belt_parts.append(mk(name, xf(v, M0 @ np.array(Matrix.Translation((0, yo, 0)))), f, mat, uv))
for sx in (-1, 1):
    v, f, uv = rbox(0.0045, 0.006, 0.062, 0.002, e=0.6, n=16, nmid=3)
    belt_parts.append(mk(f'ALICE_BuckleBar{sx}', xf(v, M0 @ np.array(Matrix.Translation((sx * 0.036, 0.0015, 0)))), f, M_STEEL, uv))
for deg in (24, -24):
    M = bframe(deg, ZM, BT / 2)
    loop = [xf([[0, a, b]], M)[0] for a, b in rrect(BT + 0.0035, ZB1 - ZB0 + 0.0035, 0.0012, 4)]
    v, f, uv = sweep(loop, rrect(0.010, 0.0016, 0.0006, 3), [M[:3, 0]] * len(loop), closed_path=True)
    belt_parts.append(mk(f'ALICE_Keeper{deg}', v, f, M_PLASTIC, uv))


def belt_loop(M, top, name, back=0.0028):
    """webbing loop from pouch back, over the belt top, down inside (local z relative to top)"""
    zt = ZB1 - top
    loc = [(0, back, -0.040), (0, back, zt - 0.004), (0, 0.0028, zt - 0.002), (0, 0.0012, zt + 0.0024), (0, -BT - 0.0011, zt - 0.003), (0, -BT - 0.0011, zt - 0.034)]
    P = []
    for a, b in zip(loc[:-1], loc[1:]):
        for t in np.linspace(0, 1, 6)[:-1]: P.append(np.array(a) * (1 - t) + np.array(b) * t)
    P.append(np.array(loc[-1])); P = np.array(P)
    for _ in range(2): P[1:-1] = (P[:-2] + 2 * P[1:-1] + P[2:]) / 4
    W = xf(P, M); v, f, uv = sweep(W, rrect(0.024, 0.0022, 0.0009, 3), [M[:3, 0]] * len(W))
    return mk(name, v, f, M_WEB, uv)


def min_sd(V):
    m = 1.0
    for v in V:
        loc, n, _, _ = BODY_T.find_nearest(Vector(v))
        if math.hypot(loc.x, loc.y - CYB) > 0.24: continue
        m = min(m, (Vector(v) - loc).dot(n))
    return m


def clear_frame(M, build, need=0.003):
    """push a pouch frame outward until its geometry clears the body"""
    off = 0.0
    for _ in range(4):
        V = build(M @ np.array(Matrix.Translation((0, off, 0))))
        m = min_sd(V[::3])
        if m >= need - 0.0005: break
        off += need - m
    return off


def lens_case(name, deg, dia, hb, tilt, mat):
    top = ZB1 + 0.016; M = bframe(deg, top, BT) @ rotx(tilt)
    off = clear_frame(M, lambda MM: xf(rbox(dia, dia, hb, 0.010, e=1.0, n=24)[0], MM @ np.array(Matrix.Translation((0, 0.004 + dia / 2 + 0.002, -0.022 - hb / 2)))))
    print('POUCH', name, 'pushed out %.1f mm' % (off * 1000))
    base = M @ np.array(Matrix.Translation((0, off + 0.004 + dia / 2 + 0.002, 0)))
    top = 0.0
    parts = []
    v, f, uv = rbox(dia, dia, hb, 0.010, e=1.0, bulge=0.03, n=48)
    parts.append(mk(name + '_Body', xf(v, base @ np.array(Matrix.Translation((0, 0, top - 0.022 - hb / 2)))), f, mat, uv))
    v, f, uv = rbox(dia + 0.007, dia + 0.007, 0.030, 0.009, e=1.0, n=48)
    parts.append(mk(name + '_Lid', xf(v, base @ np.array(Matrix.Translation((0, 0, top - 0.012)))), f, mat, uv))
    for zz in (top - 0.0255, top - 0.022 - hb + 0.004):
        ring = xf([[math.cos(q) * (dia / 2 + (0.0045 if zz > top - 0.03 else 0.0008)), math.sin(q) * (dia / 2 + (0.0045 if zz > top - 0.03 else 0.0008)), zz]
                   for q in np.linspace(0, 2 * np.pi, 48, endpoint=False)], base)
        v, f, uv = sweep(ring, [(math.cos(q) * 0.0022, math.sin(q) * 0.0022) for q in np.linspace(0, 2 * np.pi, 8, endpoint=False)], [base[:3, 2]] * 48, closed_path=True)
        parts.append(mk(name + '_Piping', v, f, M_WEB, uv))
    tab = [xf([[0, dia / 2 + 0.0045 + 0.0012 * math.sin(math.pi * t), top - 0.004 - 0.040 * t]], base)[0] for t in np.linspace(0, 1, 10)]
    tab = [xf([[0, 0, 0.003]], np.eye(4))[0] * 0 + p for p in tab]
    v, f, uv = sweep(tab, rrect(0.022, 0.003, 0.0012, 3), [base[:3, 1]] * 10); parts.append(mk(name + '_Tab', v, f, mat, uv))
    sp = xf([[0, dia / 2 + 0.0085, top - 0.036]], base)[0]
    v, f, uv = dome(sp, base[:3, 1], 0.0065, 0.003); parts.append(mk(name + '_Snap', v, f, M_BRASS, uv))
    parts.append(belt_loop(M, ZB1 + 0.016, name + '_Loop', back=off + 0.0028))
    return parts


belt_parts += lens_case('Case200', -100, 0.080, 0.150, math.radians(-6), M_CORD)
belt_parts += lens_case('Case50', 98, 0.076, 0.080, math.radians(-4), M_CORD2)

# film pouch, 3 rolls, with sewn PRESS patch on the flap
TOPF = ZB1 + 0.014; M = bframe(36, TOPF, BT) @ rotx(math.radians(-5))
w, d, h = 0.118, 0.046, 0.080
offf = clear_frame(M, lambda MM: xf(rbox(w, d, h, 0.009, e=0.28, n=28)[0], MM @ np.array(Matrix.Translation((0, 0.004 + d / 2 + 0.002, -h / 2 - 0.004)))))
print('POUCH film pushed out %.1f mm' % (offf * 1000))
body = M @ np.array(Matrix.Translation((0, offf + 0.004 + d / 2 + 0.002, -h / 2 - 0.004)))
v, f, uv = rbox(w, d, h, 0.009, e=0.28, bulge=0.06, n=56)
belt_parts.append(mk('FilmPouch_Body', xf(v, body), f, M_CORD, uv))
prof = []
for t in np.linspace(0, 1, 14):  # flap cross-section: back-top -> over -> down front
    a = math.pi / 2 * t
    prof.append((-(d / 2 + 0.003) + (d + 0.006) * (1 - math.cos(a)) * 0.5 if t < 0.5 else 0, 0))
pp = []
for t in np.linspace(0, 1, 18):
    if t < 0.55:
        q = t / 0.55; pp.append((-(d / 2) + d * q, h / 2 + 0.0035 + 0.002 * math.sin(math.pi * q)))
    else:
        q = (t - 0.55) / 0.45; ang = math.pi / 2 * min(q * 3, 1)
        pp.append((d / 2 + 0.0035 * math.sin(ang) + 0.0015 * q, h / 2 + 0.0035 - 0.004 * (1 - math.cos(ang)) - 0.038 * max(0, q - 0.3) / 0.7))
pp = np.array(pp); tn = np.gradient(pp, axis=0); nn = np.c_[-tn[:, 1], tn[:, 0]]; nn /= np.linalg.norm(nn, axis=1, keepdims=True)
outline = list(pp + nn * 0.0018) + list((pp - nn * 0.0018)[::-1])
path = [xf([[x, 0, 0]], body)[0] for x in np.linspace(-(w / 2 + 0.003), w / 2 + 0.003, 3)]
v, f, uv = sweep(path, [(-a, b) for a, b in outline], [body[:3, 2]] * 3)
v = xf(xf(v, np.linalg.inv(body)) * [1, -1, 1], body)  # sweep's side axis is -y in this frame
belt_parts.append(mk('FilmPouch_Flap', v, f, M_CORD, np.asarray(uv) * 0))
sp = xf([[0, d / 2 + 0.0055, h / 2 - 0.034]], body)[0]
v, f, uv = dome(sp, body[:3, 1], 0.0065, 0.003); belt_parts.append(mk('FilmPouch_Snap', v, f, M_BRASS, uv))
v, f, uv = rbox(0.078, 0.0024, 0.022, 0.0011, e=0.2, n=40, nmid=2)
belt_parts.append(mk('FilmPouch_PressPatch', xf(v, body @ np.array(Matrix.Translation((0, d / 2 + 0.0058, h / 2 - 0.016)))), f, M_PATCH, uv))
belt_parts.append(belt_loop(M, TOPF, 'FilmPouch_Loop', back=offf + 0.0028))


# ------------------------------------------------------------------ bind to bones and fit report
def bind(objs, bone):
    b = CH.data.bones[bone]
    inv = (CH.matrix_world @ b.matrix_local @ Matrix.Translation((0, b.length, 0))).inverted()
    for o in objs:
        o.parent = CH; o.parent_type = 'BONE'; o.parent_bone = bone; o.matrix_parent_inverse = inv


def clearance(objs, T):
    worst, deep = 1.0, 0
    for o in objs:
        for v in o.data.vertices:
            loc, n, _, _ = T.find_nearest(v.co)
            sd = (v.co - loc).dot(n); worst = min(worst, sd); deep += sd < -0.0015
    return worst * 1000, deep


print('FIT helmet shell to head: min clearance %.1f mm, %d verts inside >1.5mm' % clearance([shell], HEAD_T))
print('FIT suspension/chinstrap: min %.1f mm, %d verts inside' % clearance([o for o in helmet_parts if 'Strap' in o.name or 'Band' in o.name or 'Cup' in o.name], HEAD_T))
print('FIT belt to body: min %.1f mm, %d inside' % clearance([belt_parts[0]], BODY_T))
print('FIT pouches to body: min %.1f mm, %d inside' % clearance([o for o in belt_parts if o.name.startswith(('Case', 'Film'))], BODY_T))
tris = lambda objs: sum(sum(len(p.vertices) - 2 for p in o.data.polygons) for o in objs)
print('TRIS helmet high', tris(helmet_parts), 'belt high', tris(belt_parts))
bind(helmet_parts, 'Head'); bind(belt_parts, 'Hips')
for n in ('Helmet_LOD0', 'Pouches_LOD0', 'Suspenders_LOD0', 'BreadBag_LOD0', 'Canteen_LOD0', 'Shovel_LOD0'):
    if n in bpy.data.objects: bpy.data.objects[n].hide_render = True; bpy.data.objects[n].hide_viewport = True


# ------------------------------------------------------------------ preview render
def setup():
    sc.render.engine = 'BLENDER_EEVEE_NEXT'; sc.eevee.taa_render_samples = 48
    sc.render.resolution_x = sc.render.resolution_y = 1000
    sc.view_settings.view_transform = 'AgX'; sc.view_settings.look = 'AgX - Medium High Contrast'
    w = sc.world or bpy.data.worlds.new('W'); sc.world = w; w.use_nodes = True
    w.node_tree.nodes['Background'].inputs[0].default_value = (0.55, 0.57, 0.6, 1); w.node_tree.nodes['Background'].inputs[1].default_value = 0.35
    if not bpy.data.objects.get('key'):
        for n, loc, en in (('key', (-1.2, -1.6, 2.4), 160), ('fill', (1.4, -0.8, 1.8), 50), ('rim', (0.4, 1.6, 2.2), 90)):
            ld = bpy.data.lights.new(n, 'AREA'); ld.energy = en; ld.size = 1.2
            lo = bpy.data.objects.new(n, ld); sc.collection.objects.link(lo); lo.location = loc
            lo.rotation_euler = (Vector((0, 0, 1.4)) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
    if not bpy.data.materials.get('clay'):
        clay = NB('clay').out((0.36, 0.38, 0.33), 0.8); skin = NB('skin').out((0.72, 0.52, 0.42), 0.55)
        for o in bpy.data.objects:
            if o.type == 'MESH' and o.parent is CH and o.name.endswith('_LOD0') and o.users_collection[0] is not GEAR:
                o.data.materials.clear(); o.data.materials.append(skin if o.name.startswith(('Head', 'Hands', 'eye')) else clay)
        for o in bpy.data.objects:
            if o.name.startswith(('WGT-', 'eyeLeftSpec', 'eyeRightSpec')) or o.name == 'EntityPositionReference': o.hide_render = True
    for o in bpy.data.objects:
        if o.name.startswith('FAK'): o.hide_render = True


def shot(name, loc, tgt, lens, hide=()):
    cd = bpy.data.cameras.new(name); cd.lens = lens; cd.clip_start = 0.01
    co = bpy.data.objects.new(name, cd); sc.collection.objects.link(co); co.location = loc
    co.rotation_euler = (Vector(tgt) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler(); sc.camera = co
    hid = [bpy.data.objects[n] for n in hide if n in bpy.data.objects and not bpy.data.objects[n].hide_render]
    for o in hid: o.hide_render = True
    p = os.path.join(OUT, f'_{name}.png'); sc.render.filepath = p; bpy.ops.render.render(write_still=True)
    for o in hid: o.hide_render = False
    return p


def sheet(paths, out, cols=3):
    ims = [bpy.data.images.load(p) for p in paths]; w, h = ims[0].size; rows = (len(ims) + cols - 1) // cols
    A = np.ones((h * rows, w * cols, 4), np.float32)
    for i, im in enumerate(ims):
        a = np.array(im.pixels[:], np.float32).reshape(h, w, 4); r, c = i // cols, i % cols
        A[(rows - 1 - r) * h:(rows - r) * h, c * w:(c + 1) * w] = a
    img = bpy.data.images.new('sheet', w * cols, h * rows, alpha=True); img.pixels = A.ravel()
    img.filepath_raw = out; img.file_format = 'PNG'; img.save()
    for im, p in zip(ims, paths): bpy.data.images.remove(im); os.remove(p)
    print('SHEET', out)


bpy.context.view_layer.update()
if 'norender' not in ARGS:
    setup()
    hb = CH.matrix_world @ CH.pose.bones['Head'].matrix @ Vector((0, 0, 0)); hp = CH.matrix_world @ CH.pose.bones['Hips'].matrix @ Vector((0, 0, 0))
    hc = Vector((hb.x, hb.y - 0.03, hb.z + 0.09)); bc = Vector((hp.x, hp.y, hp.z + 0.08))
    P = [shot('g_full', bc + Vector((1.5, -2.9, 0.55)), bc + Vector((0, 0, 0.12)), 50),
         shot('g_helm34', hc + Vector((0.42, -0.72, 0.16)), hc, 85),
         shot('g_helmside', hc + Vector((-0.82, 0.02, 0.05)), hc, 85),
         shot('g_helmunder', hc + Vector((0.22, -0.40, -0.42)), hc + Vector((0, 0, 0.03)), 55, ('Head_LOD0', 'eyeLeft_LOD0', 'eyeRight_LOD0')),
         shot('g_belt34', bc + Vector((0.62, -0.95, 0.10)), bc + Vector((0.03, 0, -0.04)), 60),
         shot('g_beltback', bc + Vector((-0.85, 0.80, 0.18)), bc + Vector((-0.03, 0, -0.05)), 60)]
    sheet(P, os.path.join(OUT, f'gear_{TAG}.png'))
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, f'gear_{TAG}.blend'))
print('DONE')
