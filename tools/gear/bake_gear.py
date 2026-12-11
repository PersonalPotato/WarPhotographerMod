# PASGT helmet + ALICE belt -> game assets (Blender 4.2, Cycles).
#   blender42 -b gear/gear_Character_AnimationRig_Example.blend -P tools/bake_gear.py -- [size] [helmet|belt]
# For each piece: the fitted high-poly parts (bone-parented to Head / Hips) are merged, a decimated copy becomes LOD0,
# unwrapped, and colour / roughness / metallic / normal / AO are baked high -> low and packed Enfusion-style
# (BCR = colour + roughness in A, NMO = normal XY + metallic + AO). LOD1/LOD2 by decimation, a UCX convex hull,
# rigid skinning to the bone, FBX with the character skeleton.
import bpy, bmesh, os, sys, math
import numpy as np
from mathutils import Matrix

ARGS = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
SIZE = next((int(a) for a in ARGS if a.isdigit()), 1024)
ONLY = [a for a in ARGS if a in ('helmet', 'belt')]
ctx = bpy.context; sc = ctx.scene
HERE = os.path.dirname(os.path.dirname(bpy.data.filepath))       # PentraKE100/
OUT = os.path.join(HERE, 'gear', 'game'); TEX = os.path.join(OUT, 'textures'); os.makedirs(TEX, exist_ok=True)
CH = bpy.data.objects['Character']
R = math.radians

ASSETS = {'helmet': dict(prefix='WP_PASGT_Helmet', bone='Head', lod0=9000, lods=(0.5, 0.2)),
          'belt': dict(prefix='WP_ALICE_Belt', bone='Hips', lod0=9000, lods=(0.5, 0.2))}

# GPU if there is one
sc.render.engine = 'CYCLES'
try:
    pr = ctx.preferences.addons['cycles'].preferences; pr.compute_device_type = 'OPTIX'; pr.get_devices()
    for d in pr.devices: d.use = d.type != 'CPU'
    sc.cycles.device = 'GPU'
except Exception as e:
    print('GPU setup failed', e)
if sc.world is None: sc.world = bpy.data.worlds.new('W')
sc.world.light_settings.distance = 0.04          # AO reach: 4 cm (helmet scale)


def principled(m): return next((n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED'), None) if m.use_nodes else None
def output(m): return next(n for n in m.node_tree.nodes if n.type == 'OUTPUT_MATERIAL' and n.is_active_output)


def deselect():
    for o in ctx.view_layer.objects: o.select_set(False)


def join(objs, name):
    deselect()
    with ctx.temp_override(active_object=objs[0], object=objs[0], selected_objects=objs, selected_editable_objects=objs):
        bpy.ops.object.join()
    objs[0].name = name; objs[0].data.name = name
    return objs[0]


def world_copy(o, col, name):
    dg = ctx.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(o.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)
    me.transform(o.matrix_world)
    c = bpy.data.objects.new(name, me); col.objects.link(c)
    return c


def tris(o):
    me = o.data; return sum(len(p.vertices) - 2 for p in me.polygons)


def build(key, a):
    pre, bone = a['prefix'], a['bone']
    parts = [o for o in bpy.data.collections['WP_Gear'].objects if o.type == 'MESH' and o.parent_bone == bone]
    print('ASSET', key, len(parts), 'parts', sum(tris(o) for o in parts), 'tris high')
    col = bpy.data.collections.new(pre); sc.collection.children.link(col)
    hc = bpy.data.collections.new(pre + '_bake_high'); sc.collection.children.link(hc)
    high = join([world_copy(o, hc, o.name + '_hi') for o in parts], pre + '_HIGH')
    for o in parts: o.hide_render = True

    # ---- LOD0: decimated copy of the high mesh (attributes/materials dropped)
    low = bpy.data.objects.new(pre + '_LOD0', high.data.copy()); col.objects.link(low)
    low.data.name = pre + '_LOD0'
    for at in [x.name for x in low.data.attributes if not x.name.startswith('.') and x.name not in ('position', 'sharp_face', 'material_index')]:
        try: low.data.attributes.remove(low.data.attributes[at])
        except Exception: pass
    while low.data.uv_layers: low.data.uv_layers.remove(low.data.uv_layers[0])
    bm = bmesh.new(); bm.from_mesh(low.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.00005)
    bm.to_mesh(low.data); bm.free()
    ratio = min(1.0, a['lod0'] / max(1, tris(low)))
    d = low.modifiers.new('Dec', 'DECIMATE'); d.ratio = ratio; d.use_collapse_triangulate = True
    deselect(); ctx.view_layer.objects.active = low; low.select_set(True)
    bpy.ops.object.modifier_apply(modifier='Dec')
    print('LOD0', key, tris(low), 'tris (ratio %.3f)' % ratio)
    for p in low.data.polygons: p.use_smooth = True
    # ---- UVs
    bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.smart_project(angle_limit=R(60), island_margin=0.004, area_weight=0.0, correct_aspect=True, scale_to_bounds=False)
    bpy.ops.uv.pack_islands(rotate=True, margin=0.004)
    bpy.ops.object.mode_set(mode='OBJECT')
    # ---- bake setup
    bmat = bpy.data.materials.new(pre + '_bake'); bmat.use_nodes = True
    low.data.materials.clear(); low.data.materials.append(bmat)
    tnode = bmat.node_tree.nodes.new('ShaderNodeTexImage'); bmat.node_tree.nodes.active = tnode
    for at in ('visible_diffuse', 'visible_glossy', 'visible_transmission', 'visible_shadow', 'visible_volume_scatter', 'visible_camera'):
        setattr(low, at, False)
    bk = sc.render.bake; bk.use_selected_to_active = True; bk.cage_extrusion = 0.004; bk.max_ray_distance = 0.012; bk.margin = 8
    # everything except the high and the low out of the bake (character meshes would shadow the AO)
    hidden = []
    for o in sc.objects:
        if o.type == 'MESH' and o not in (high, low) and not o.hide_render:
            o.hide_render = True; hidden.append(o)

    def sel():
        deselect(); high.select_set(True); low.select_set(True); ctx.view_layer.objects.active = low

    def img(name, noncolor):
        im = bpy.data.images.new(name, SIZE, SIZE, alpha=False); im.colorspace_settings.name = 'Non-Color' if noncolor else 'sRGB'
        return im

    def save(im, name):
        im.filepath_raw = os.path.join(TEX, name); im.file_format = 'PNG'; im.save(); print('SAVED', name)

    mats = {s.material for s in high.material_slots if s.material}

    def emit_bake(prop, im):
        saved = []
        for m in mats:
            nt = m.node_tree; b = principled(m); out = output(m)
            prev = out.inputs[0].links[0].from_socket if out.inputs[0].is_linked else None
            em = nt.nodes.new('ShaderNodeEmission')
            if b is None:
                em.inputs['Color'].default_value = (0.05, 0.05, 0.05, 1) if prop == 'Base Color' else ((0.5,) * 3 + (1,) if prop == 'Roughness' else (0, 0, 0, 1))
            else:
                inp = b.inputs[prop]
                if inp.is_linked: nt.links.new(inp.links[0].from_socket, em.inputs['Color'])
                else:
                    v = inp.default_value; em.inputs['Color'].default_value = (v, v, v, 1) if isinstance(v, float) else tuple(v)
            nt.links.new(em.outputs[0], out.inputs[0]); saved.append((m, em, prev))
        tnode.image = im; sc.cycles.samples = 4; sel(); bpy.ops.object.bake(type='EMIT')
        for m, em, prev in saved:
            m.node_tree.nodes.remove(em)
            if prev: m.node_tree.links.new(prev, output(m).inputs[0])

    maps = {}
    maps['normal'] = img(pre + '_N', True); tnode.image = maps['normal']; sc.cycles.samples = 4; sel()
    bpy.ops.object.bake(type='NORMAL', normal_space='TANGENT'); save(maps['normal'], pre + '_Normal_GL.png')
    maps['ao'] = img(pre + '_AO', True); tnode.image = maps['ao']; sc.cycles.samples = 64; sel()
    bpy.ops.object.bake(type='AO'); save(maps['ao'], pre + '_AO.png')
    maps['base'] = img(pre + '_BC', False); emit_bake('Base Color', maps['base']); save(maps['base'], pre + '_BaseColor.png')
    maps['rough'] = img(pre + '_R', True); emit_bake('Roughness', maps['rough']); save(maps['rough'], pre + '_Roughness.png')
    maps['metal'] = img(pre + '_M', True); emit_bake('Metallic', maps['metal']); save(maps['metal'], pre + '_Metallic.png')
    for o in hidden: o.hide_render = False

    def arr(im):
        x = np.empty(SIZE * SIZE * 4, np.float32); im.pixels.foreach_get(x); return x.reshape(SIZE, SIZE, 4)

    def write(name, x):
        im = bpy.data.images.new(name, SIZE, SIZE, alpha=True); im.colorspace_settings.name = 'Non-Color'; im.alpha_mode = 'CHANNEL_PACKED'
        im.pixels.foreach_set(x.ravel()); save(im, name + '.png'); return im
    B, Rg, M, N, A = (arr(maps[k]) for k in ('base', 'rough', 'metal', 'normal', 'ao'))
    nd = N.copy(); nd[..., 1] = 1.0 - nd[..., 1]; nd[..., 3] = 1.0; write(pre + '_Normal_DX', nd)
    bcr = B.copy(); bcr[..., 3] = Rg[..., 0]; write(pre + '_BCR', bcr)
    write(pre + '_NMO', np.stack([N[..., 0], 1.0 - N[..., 1], M[..., 0], A[..., 0]], axis=-1))   # DirectX green

    # ---- preview material from the baked maps
    gm = bpy.data.materials.new('M_' + pre); gm.use_nodes = True; nt = gm.node_tree; b = principled(gm)
    def tex(im): n = nt.nodes.new('ShaderNodeTexImage'); n.image = im; return n
    tb, tr, tm, tn, ta = (tex(maps[k]) for k in ('base', 'rough', 'metal', 'normal', 'ao'))
    mul = nt.nodes.new('ShaderNodeMixRGB'); mul.blend_type = 'MULTIPLY'; mul.inputs[0].default_value = 1.0
    nt.links.new(tb.outputs[0], mul.inputs[1]); nt.links.new(ta.outputs[0], mul.inputs[2]); nt.links.new(mul.outputs[0], b.inputs['Base Color'])
    nt.links.new(tr.outputs[0], b.inputs['Roughness']); nt.links.new(tm.outputs[0], b.inputs['Metallic'])
    nm = nt.nodes.new('ShaderNodeNormalMap'); nt.links.new(tn.outputs[0], nm.inputs['Color']); nt.links.new(nm.outputs[0], b.inputs['Normal'])
    low.data.materials.clear(); low.data.materials.append(gm)
    for at in ('visible_diffuse', 'visible_glossy', 'visible_transmission', 'visible_shadow', 'visible_volume_scatter', 'visible_camera'):
        setattr(low, at, True)

    # ---- LODs, collider, skinning
    out = [low]
    for i, r in enumerate(a['lods'], 1):
        o = bpy.data.objects.new(f'{pre}_LOD{i}', low.data.copy()); o.data.name = o.name; col.objects.link(o)
        dd = o.modifiers.new('Dec', 'DECIMATE'); dd.ratio = r; dd.use_collapse_triangulate = True
        deselect(); ctx.view_layer.objects.active = o; o.select_set(True); bpy.ops.object.modifier_apply(modifier='Dec')
        out.append(o)
    bmc = bmesh.new()
    for v in low.data.vertices: bmc.verts.new(v.co)
    res = bmesh.ops.convex_hull(bmc, input=bmc.verts)
    bmesh.ops.delete(bmc, geom=[g for g in res['geom_interior'] if isinstance(g, bmesh.types.BMVert)], context='VERTS')
    bmesh.ops.dissolve_limit(bmc, angle_limit=R(10), verts=bmc.verts, edges=bmc.edges)
    bmesh.ops.triangulate(bmc, faces=bmc.faces)
    cme = bpy.data.meshes.new(f'UCX_{pre}_LOD0'); bmc.to_mesh(cme); bmc.free()
    ucx = bpy.data.objects.new(f'UCX_{pre}_LOD0', cme); col.objects.link(ucx); ucx.display_type = 'WIRE'; ucx.hide_render = True
    out.append(ucx)
    inv = CH.matrix_world.inverted()
    for o in out:
        o.data.transform(inv); o.matrix_world = Matrix()          # mesh in armature space
        o.parent = CH
        vg = o.vertex_groups.new(name=bone); vg.add(list(range(len(o.data.vertices))), 1.0, 'REPLACE')
        o.modifiers.new('Armature', 'ARMATURE').object = CH
        print('GAME_TRIS', o.name, tris(o))
    bpy.data.objects.remove(high, do_unlink=True); bpy.data.collections.remove(hc)
    # ---- FBX (character skeleton + this piece)
    deselect(); CH.select_set(True)
    for o in out: o.select_set(True)
    ctx.view_layer.objects.active = CH
    fbx = os.path.join(OUT, pre + '.fbx')
    bpy.ops.export_scene.fbx(filepath=fbx, use_selection=True, object_types={'ARMATURE', 'MESH'}, apply_unit_scale=True,
                             apply_scale_options='FBX_SCALE_ALL', use_mesh_modifiers=False, mesh_smooth_type='OFF', use_tspace=True,
                             add_leaf_bones=False, primary_bone_axis='Y', secondary_bone_axis='X', armature_nodetype='NULL',
                             bake_anim=False, path_mode='STRIP')
    print('EXPORTED', fbx)
    return out


GAMEOBJS = {}
for k, a in ASSETS.items():
    if ONLY and k not in ONLY: continue
    GAMEOBJS[k] = build(k, a)
for o in bpy.data.collections['WP_Gear'].objects: o.hide_render = True; o.hide_viewport = True
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'WP_Gear_game.blend'))
print('DONE')
