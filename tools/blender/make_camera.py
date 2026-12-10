# Builds a low-poly 1980s-style 35mm SLR (original generic design) and exports FBX for Enfusion.
# Blender: Z up, lens points +Y.  Enfusion after FBX export (forward -Z, up Y): Y up, lens +Z.
# Helper E(x, y, z) takes Enfusion coordinates and returns Blender ones.
import bpy, bmesh, sys, math
from mathutils import Vector

out_fbx = sys.argv[sys.argv.index("--") + 1]
out_blend = sys.argv[sys.argv.index("--") + 2]

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.scale_length = 1.0

def E(x, y, z):
    return Vector((x, z, y))

def mat(name, rgb, metal=0.0, rough=0.6):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    bsdf = m.node_tree.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = (*rgb, 1)
    bsdf.inputs["Metallic"].default_value = metal
    bsdf.inputs["Roughness"].default_value = rough
    m.diffuse_color = (*rgb, 1)
    m.metallic = metal
    m.roughness = rough
    return m

M_BODY = mat("WP_Camera_Body", (0.02, 0.02, 0.02), 0.0, 0.8)
M_CHROME = mat("WP_Camera_Chrome", (0.55, 0.55, 0.55), 1.0, 0.3)
M_GLASS = mat("WP_Camera_Glass", (0.05, 0.07, 0.1), 0.0, 0.05)

parts = []

def finish(obj, material, bevel=0.0):
    obj.data.materials.append(material)
    if bevel > 0:
        mod = obj.modifiers.new("bevel", 'BEVEL')
        mod.width = bevel
        mod.segments = 1
        mod.limit_method = 'ANGLE'
    parts.append(obj)
    return obj

def box(name, mn, mx, material, bevel=0.0):
    """Box from Enfusion-space min/max corners."""
    bmn, bmx = E(*mn), E(*mx)
    centre = (bmn + bmx) / 2
    size = Vector([abs(a - b) for a, b in zip(bmx, bmn)])
    bpy.ops.mesh.primitive_cube_add(size=1, location=centre)
    o = bpy.context.active_object
    o.name = name
    o.scale = size
    bpy.ops.object.transform_apply(scale=True)
    return finish(o, material, bevel)

def cyl_z(name, x, y, z0, z1, r, material, verts=16):
    """Cylinder along Enfusion Z (lens axis)."""
    c = (E(x, y, z0) + E(x, y, z1)) / 2
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=r, depth=abs(z1 - z0), location=c, rotation=(math.radians(90), 0, 0))
    o = bpy.context.active_object
    o.name = name
    return finish(o, material)

def cyl_y(name, x, y0, y1, z, r, material, verts=12):
    """Cylinder along Enfusion Y (up)."""
    c = (E(x, y0, z) + E(x, y1, z)) / 2
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=r, depth=abs(y1 - y0), location=c)
    o = bpy.context.active_object
    o.name = name
    return finish(o, material)

# --- Body: black lower shell, chrome top plate ---
box("body", (-0.068, -0.080, -0.084), (0.068, -0.004, -0.036), M_BODY, 0.003)
box("top_plate", (-0.068, -0.004, -0.083), (0.068, 0.004, -0.037), M_CHROME, 0.002)

# --- Pentaprism hump (tapered) ---
bm = bmesh.new()
pts_e = [(-0.026, 0.004, -0.080), (0.026, 0.004, -0.080), (0.026, 0.004, -0.040), (-0.026, 0.004, -0.040),
         (-0.014, 0.030, -0.074), (0.014, 0.030, -0.074), (0.014, 0.030, -0.052), (-0.014, 0.030, -0.052)]
vs = [bm.verts.new(E(*p)) for p in pts_e]
for f in [(0, 1, 2, 3), (4, 7, 6, 5), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)]:
    bm.faces.new([vs[i] for i in f])
bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
me = bpy.data.meshes.new("prism")
bm.to_mesh(me)
bm.free()
prism = bpy.data.objects.new("prism", me)
scene.collection.objects.link(prism)
finish(prism, M_CHROME)

# --- Eyepiece on the back of the prism, centred on the sight line (y 0.01) ---
box("eyepiece", (-0.011, 0.0, -0.090), (0.011, 0.021, -0.080), M_BODY, 0.002)

# --- Lens: mount ring, barrel, focus ring, front ring, glass ---
LY = -0.036
cyl_z("lens_mount", 0, LY, -0.037, -0.030, 0.030, M_CHROME, 20)
cyl_z("lens_barrel", 0, LY, -0.030, 0.022, 0.028, M_BODY, 20)
cyl_z("focus_ring", 0, LY, -0.018, 0.002, 0.031, M_BODY, 20)
cyl_z("front_ring", 0, LY, 0.016, 0.026, 0.030, M_CHROME, 20)
cyl_z("lens_glass", 0, LY, 0.024, 0.027, 0.024, M_GLASS, 20)

# --- Top controls ---
cyl_y("shutter_dial", 0.045, 0.004, 0.010, -0.056, 0.011, M_CHROME)
cyl_y("shutter_button", 0.056, 0.012, 0.016, -0.066, 0.004, M_CHROME, 8)
cyl_y("rewind_knob", -0.047, 0.004, 0.013, -0.058, 0.010, M_BODY)

# --- Strap lugs on the body ends ---
for side in (-1, 1):
    bpy.ops.mesh.primitive_torus_add(major_radius=0.005, minor_radius=0.0015, major_segments=8, minor_segments=4,
                                     location=E(side * 0.071, -0.006, -0.060), rotation=(0, math.radians(90), 0))
    lug = bpy.context.active_object
    lug.name = "strap_lug_%s" % ("L" if side < 0 else "R")
    finish(lug, M_CHROME)

# --- Join visual parts into one mesh ---
bpy.ops.object.select_all(action='DESELECT')
for p in parts:
    p.select_set(True)
bpy.context.view_layer.objects.active = parts[0]
for p in parts:
    bpy.context.view_layer.objects.active = p
    for m in list(p.modifiers):
        bpy.ops.object.modifier_apply(modifier=m.name)
bpy.ops.object.select_all(action='DESELECT')
for p in parts:
    p.select_set(True)
bpy.context.view_layer.objects.active = parts[0]
bpy.ops.object.join()
camera = bpy.context.active_object
camera.name = "WP_Camera_SLR_LOD0"
bpy.ops.object.shade_flat()
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

# Simple box UVs so materials with textures still map
bpy.ops.object.mode_set(mode='EDIT')
bpy.ops.mesh.select_all(action='SELECT')
bpy.ops.uv.cube_project(cube_size=0.2)
bpy.ops.object.mode_set(mode='OBJECT')

# --- Film advance lever: separate object so it can pivot. Origin = pivot on the shutter dial axis. ---
PIVOT = E(0.045, 0.011, -0.056)
lever_parts = []
bpy.ops.mesh.primitive_cylinder_add(vertices=10, radius=0.006, depth=0.003, location=PIVOT)
lever_parts.append(bpy.context.active_object)
arm_mn, arm_mx = E(0.044, 0.0105, -0.082), E(0.050, 0.0135, -0.056)
bpy.ops.mesh.primitive_cube_add(size=1, location=(arm_mn + arm_mx) / 2)
arm = bpy.context.active_object
arm.scale = Vector([abs(a - b) for a, b in zip(arm_mx, arm_mn)])
lever_parts.append(arm)
tip_mn, tip_mx = E(0.042, 0.0105, -0.088), E(0.054, 0.018, -0.082)
bpy.ops.mesh.primitive_cube_add(size=1, location=(tip_mn + tip_mx) / 2)
tip = bpy.context.active_object
tip.scale = Vector([abs(a - b) for a, b in zip(tip_mx, tip_mn)])
lever_parts.append(tip)
bpy.ops.object.select_all(action='DESELECT')
for p in lever_parts:
    p.select_set(True)
bpy.context.view_layer.objects.active = lever_parts[0]
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
bpy.ops.object.join()
lever = bpy.context.active_object
lever.name = "advance_lever_LOD0"
lever.data.materials.clear()
lever.data.materials.append(M_CHROME)
scene.cursor.location = PIVOT
bpy.ops.object.origin_set(type='ORIGIN_CURSOR')
bpy.ops.object.shade_flat()

# --- Skeleton: a root bone and a lever bone whose head is the lever's pivot. ---
# Enfusion only moves parts that are skinned to bones, so both meshes are skinned 100% to one bone each.
# Script turns the lever with Animation.SetBone (WP_AdvanceLever), about the vertical axis through the pivot.
ROOT_BONE = "i_root_WPCamera"
LEVER_BONE = "i_advance_lever_WPCamera"
arm_data = bpy.data.armatures.new("WP_Camera_SLR_skeleton")
rig = bpy.data.objects.new("WP_Camera_SLR_rig", arm_data)
scene.collection.objects.link(rig)
bpy.ops.object.select_all(action='DESELECT')
bpy.context.view_layer.objects.active = rig
rig.select_set(True)
bpy.ops.object.mode_set(mode='EDIT')
root_bone = arm_data.edit_bones.new(ROOT_BONE)
root_bone.head = Vector((0, 0, 0))
root_bone.tail = Vector((0, 0, 0.03))
lever_bone = arm_data.edit_bones.new(LEVER_BONE)
lever_bone.head = PIVOT
lever_bone.tail = PIVOT + Vector((0, 0, 0.02))
lever_bone.parent = root_bone
bpy.ops.object.mode_set(mode='OBJECT')

for mesh_obj, bone_name in ((camera, ROOT_BONE), (lever, LEVER_BONE)):
    group = mesh_obj.vertex_groups.new(name=bone_name)
    group.add([v.index for v in mesh_obj.data.vertices], 1.0, 'REPLACE')
    mod = mesh_obj.modifiers.new("Armature", 'ARMATURE')
    mod.object = rig
    mesh_obj.parent = rig
    mesh_obj.matrix_parent_inverse = rig.matrix_world.inverted()

# --- Physics collider (box) ---
bpy.ops.mesh.primitive_cube_add(size=1)
col = bpy.context.active_object
col.name = "UBX_camera"
mn, mx = E(-0.072, -0.080, -0.090), E(0.072, 0.030, 0.027)
col.location = (mn + mx) / 2
col.scale = Vector([abs(a - b) for a, b in zip(mx, mn)])
bpy.ops.object.transform_apply(location=True, scale=True)
col["usage"] = "ItemFireView"

dims = camera.dimensions
print("CAMERA_DIMS_M", tuple(round(d, 4) for d in dims), "TRIS", sum(len(p.vertices) - 2 for p in camera.data.polygons))

bpy.ops.wm.save_as_mainfile(filepath=out_blend)
bpy.ops.object.select_all(action='SELECT')
bpy.ops.export_scene.fbx(filepath=out_fbx, use_selection=True, object_types={'ARMATURE', 'MESH', 'EMPTY'}, axis_forward='-Z', axis_up='Y',
                         apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS', mesh_smooth_type='FACE',
                         use_custom_props=True, bake_anim=False, add_leaf_bones=False)
print("EXPORTED", out_fbx)
