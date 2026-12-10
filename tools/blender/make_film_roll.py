# Builds a low-poly 35mm film canister (generic, unbranded) and exports FBX for Enfusion.
# Same conventions as make_camera.py: meshes end in _LOD0, colliders are UBX_* with a "usage" property.
import bpy, sys, math
from mathutils import Vector

out_fbx = sys.argv[sys.argv.index("--") + 1]
out_blend = sys.argv[sys.argv.index("--") + 2]

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene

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
    return m

M_LABEL = mat("WP_FilmRoll_Label", (0.85, 0.65, 0.05), 0.0, 0.5)
M_METAL = mat("WP_FilmRoll_Metal", (0.5, 0.5, 0.5), 1.0, 0.35)
M_FILM = mat("WP_FilmRoll_Film", (0.08, 0.05, 0.03), 0.0, 0.3)

parts = []

def cyl_y(name, x, y0, y1, z, r, material, verts=14):
    c = (E(x, y0, z) + E(x, y1, z)) / 2
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=r, depth=abs(y1 - y0), location=c)
    o = bpy.context.active_object
    o.name = name
    o.data.materials.append(material)
    parts.append(o)
    return o

# Canister standing upright, centred on the origin
cyl_y("shell", 0, -0.022, 0.022, 0, 0.0125, M_LABEL)
cyl_y("cap_bottom", 0, -0.025, -0.022, 0, 0.0128, M_METAL)
cyl_y("cap_top", 0, 0.022, 0.025, 0, 0.0128, M_METAL)
cyl_y("spool", 0, 0.025, 0.031, 0, 0.004, M_FILM, 8)

# Film leader sticking out of the felt slot
bpy.ops.mesh.primitive_cube_add(size=1, location=(E(0.0125, 0.0, 0.006) + E(0.024, 0.0, 0.006)) / 2)
leader = bpy.context.active_object
leader.scale = Vector((0.0115, 0.0005, 0.035))
leader.name = "leader"
leader.data.materials.append(M_FILM)
parts.append(leader)

bpy.ops.object.select_all(action='DESELECT')
for p in parts:
    p.select_set(True)
bpy.context.view_layer.objects.active = parts[0]
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
bpy.ops.object.join()
roll = bpy.context.active_object
roll.name = "WP_FilmRoll_LOD0"
bpy.ops.object.shade_flat()

bpy.ops.object.mode_set(mode='EDIT')
bpy.ops.mesh.select_all(action='SELECT')
bpy.ops.uv.cube_project(cube_size=0.05)
bpy.ops.object.mode_set(mode='OBJECT')

bpy.ops.mesh.primitive_cube_add(size=1)
col = bpy.context.active_object
col.name = "UBX_roll"
mn, mx = E(-0.013, -0.025, -0.013), E(0.013, 0.031, 0.013)
col.location = (mn + mx) / 2
col.scale = Vector([abs(a - b) for a, b in zip(mx, mn)])
bpy.ops.object.transform_apply(location=True, scale=True)
col["usage"] = "ItemFireView"

print("ROLL_DIMS_M", tuple(round(d, 4) for d in roll.dimensions), "TRIS", sum(len(p.vertices) - 2 for p in roll.data.polygons))
bpy.ops.wm.save_as_mainfile(filepath=out_blend)
bpy.ops.object.select_all(action='SELECT')
bpy.ops.export_scene.fbx(filepath=out_fbx, use_selection=True, axis_forward='-Z', axis_up='Y',
                         apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS', mesh_smooth_type='FACE',
                         use_custom_props=True, bake_anim=False, add_leaf_bones=False)
print("EXPORTED", out_fbx)
