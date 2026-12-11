"""Checks a model before it goes to Workbench, fixes what is safe to fix, and exports it with the mod's FBX settings.

Runs inside Blender (4.2 or later) with no add-ons, or with the `bpy` Python module (`pip install bpy`, which is how CI
runs it). It catches what cost PR 19 several Workbench round trips:

  * a visual mesh not named *_LOD<n> (Workbench imports an empty model);
  * animation takes in the file (the camera body imported empty), leaf bones, more than 4 bone weights on a vertex;
  * colliders with no `usage` property, non-uniform or unapplied scale;
  * UCX convex colliders that are open, non-manifold, not convex, have non-planar faces, or have sliver or tiny faces
    (Workbench: "Collider is not valid", and in game "Trying to create RigidBodyComponent ... without geometry");
  * required bones missing (for example the film advance lever);
  * material slots with no matching .emat next to the FBX.

Usage (Blender):
  blender -b <file.blend> --factory-startup -P tools/blender/wp_asset_check.py -- [options]
  blender -b --factory-startup -P tools/blender/wp_asset_check.py -- --fbx <file.fbx> [options]
Usage (bpy module, no Blender install):
  python tools/blender/wp_asset_check.py --fbx <file.fbx> [options]

Options:
  --fbx PATH                 check an FBX instead of the open .blend (imports it into an empty scene)
  --blend PATH               open this .blend first (for the bpy module, which has no file on its command line)
  --require-bones A,B        fail if these bones are missing (e.g. i_advance_lever_WPCamera)
  --rebuild-colliders        rebuild every UCX hull that fails or warns, from fewer, well-spread points
  --rebuild-all-colliders    rebuild every UCX hull, even ones that pass
  --collider-max-verts N     points a rebuilt hull keeps at most (default 64; fewer is cheaper and more robust)
  --export PATH.fbx          export with the mod's settings if there are no errors (after fixes)
  --save PATH.blend          save the fixed scene
  --force                    export even with errors
  --emat-dir DIR             where to look for <material>.emat (default: the export or input FBX folder and its data/)

Exit code 0 = no errors, 1 = errors, 2 = bad arguments.
"""

import argparse
import math
import os
import re
import sys

import bpy  # first: with the bpy module, bmesh only exists after bpy is imported
import bmesh
from mathutils import Vector

COLLIDER_PREFIXES = ("UBX_", "UCX_", "USP_", "UCS_", "UCL_", "UTM_")
LOD_RE = re.compile(r"_LOD\d+$", re.I)

# Convex hull quality limits, in metres and degrees, in export space (after object transforms).
# Enfusion doesn't publish its convex validation rules. These are conservative: every hull Workbench rejected on PR 19
# breaks at least one of the warnings below, and hulls rebuilt with --rebuild-colliders pass all of them.
MIN_EDGE = 0.001            # 1 mm
MIN_AREA = 1e-6             # 1 mm2
MIN_ANGLE = 1.0             # smallest corner of a triangle (sliver)
CONVEX_TOL = 1e-5           # 0.01 mm: how far a vertex may sit in front of a face plane
PLANAR_TOL = 1e-5           # 0.01 mm: how far an n-gon's corner may sit off its plane
NEAR_COPLANAR = 2.0         # neighbouring faces closer than this (but not coplanar) are ambiguous to merge
MAX_HULL_VERTS = 255
WELD_DIST = 0.002           # 2 mm: rebuild welds points closer than this
MAX_VOLUME_LOSS = 0.04      # rebuild stops before the hull loses more than 4% of its volume
MAX_WEIGHTS = 4

# The FBX export settings the mod uses (tools/blender/README.md). bake_anim=False: animation takes make Workbench
# import an empty model.
EXPORT_SETTINGS = dict(
    use_selection=False, object_types={'ARMATURE', 'MESH', 'EMPTY'}, axis_forward='-Z', axis_up='Y',
    apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS', mesh_smooth_type='FACE', use_custom_props=True,
    bake_anim=False, add_leaf_bones=False, use_armature_deform_only=False,
)


class Report:
    def __init__(self):
        self.lines = []
        self.errors = 0
        self.warnings = 0

    def error(self, obj, msg):
        self.errors += 1
        self.lines.append("ERROR   %s: %s" % (obj, msg))

    def warn(self, obj, msg):
        self.warnings += 1
        self.lines.append("WARNING %s: %s" % (obj, msg))

    def info(self, obj, msg):
        self.lines.append("INFO    %s: %s" % (obj, msg))


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    p = argparse.ArgumentParser(prog="wp_asset_check.py")
    p.add_argument("--fbx")
    p.add_argument("--blend")
    p.add_argument("--require-bones", default="")
    p.add_argument("--rebuild-colliders", action="store_true")
    p.add_argument("--rebuild-all-colliders", action="store_true")
    p.add_argument("--collider-max-verts", type=int, default=64)
    p.add_argument("--export")
    p.add_argument("--save")
    p.add_argument("--force", action="store_true")
    p.add_argument("--emat-dir")
    return p.parse_args(argv)


# --- hull analysis ---------------------------------------------------------------------------------------------------

def world_bmesh(obj):
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bm.transform(obj.matrix_world)
    bm.normal_update()
    bm.verts.ensure_lookup_table()
    bm.faces.ensure_lookup_table()
    return bm


def hull_problems(obj):
    """Returns (errors, warnings, stats) for a UCX object, measured in world space."""
    errors, warnings = [], []
    bm = world_bmesh(obj)
    stats = {"verts": len(bm.verts), "faces": len(bm.faces)}

    open_edges = sum(1 for e in bm.edges if len(e.link_faces) != 2)
    if open_edges:
        errors.append("%d open or non-manifold edges (a hull must be closed: every edge shared by exactly two faces)"
                      % open_edges)
    euler = len(bm.verts) - len(bm.edges) + len(bm.faces)
    if euler != 2 and not open_edges:
        errors.append("not one closed shell (V-E+F = %d, should be 2)" % euler)
    if len(bm.verts) > MAX_HULL_VERTS:
        warnings.append("%d vertices; keep a hull under %d" % (len(bm.verts), MAX_HULL_VERTS))

    # Convex: no vertex in front of any face plane.
    worst = 0.0
    for f in bm.faces:
        p, n = f.verts[0].co, f.normal
        for v in bm.verts:
            worst = max(worst, (v.co - p).dot(n))
    if worst > CONVEX_TOL:
        errors.append("not convex: a vertex sits %.3f mm in front of a face" % (worst * 1000))

    # Non-planar n-gons.
    bent = 0
    for f in bm.faces:
        if len(f.verts) > 3:
            p, n = f.verts[0].co, f.normal
            if max(abs((v.co - p).dot(n)) for v in f.verts) > PLANAR_TOL:
                bent += 1
    if bent:
        errors.append("%d non-planar n-gons (triangulate them or rebuild the hull)" % bent)

    # Tiny faces, short edges and slivers, on the triangulated hull (that's what the engine gets).
    tri = bm.copy()
    bmesh.ops.triangulate(tri, faces=tri.faces[:])
    tri.normal_update()
    small = [f for f in tri.faces if f.calc_area() < MIN_AREA]
    short = [e for e in tri.edges if e.calc_length() < MIN_EDGE]
    slivers = 0
    min_angle = 180.0
    for f in tri.faces:
        vs = [v.co for v in f.verts]
        for i in range(3):
            a, b = vs[i - 1] - vs[i], vs[(i + 1) % 3] - vs[i]
            if a.length > 0 and b.length > 0:
                ang = math.degrees(a.angle(b))
                min_angle = min(min_angle, ang)
                if ang < MIN_ANGLE:
                    slivers += 1
                    break
    near = 0
    for e in tri.edges:
        if len(e.link_faces) == 2:
            f, g = e.link_faces
            if f.normal.length and g.normal.length:
                ang = math.degrees(f.normal.angle(g.normal))
                if 0.01 < ang < NEAR_COPLANAR:
                    near += 1
    stats.update(min_area_mm2=min(f.calc_area() for f in tri.faces) * 1e6 if tri.faces else 0,
                 min_edge_mm=min(e.calc_length() for e in tri.edges) * 1000 if tri.edges else 0,
                 min_angle=min_angle, near_coplanar=near, tris=len(tri.faces))
    if small:
        errors.append("%d faces under %.0f mm2 (degenerate)" % (len(small), MIN_AREA * 1e6))
    if short:
        errors.append("%d edges under %.0f mm" % (len(short), MIN_EDGE * 1000))
    if slivers:
        errors.append("%d sliver triangles (a corner under %.0f degrees)" % (slivers, MIN_ANGLE))
    if near:
        warnings.append("%d pairs of neighbouring faces bend by less than %.0f degrees; Workbench may treat them as one "
                        "bent face (--rebuild-colliders merges them)" % (near, NEAR_COPLANAR))
    tri.free()
    bm.free()
    return errors, warnings, stats


def hull_volume(bm):
    tri = bm.copy()
    bmesh.ops.triangulate(tri, faces=tri.faces[:])
    vol = 0.0
    for f in tri.faces:
        a, b, c = (v.co for v in f.verts)
        vol += a.dot(b.cross(c)) / 6.0
    tri.free()
    return abs(vol)


def _hull(points):
    bm = bmesh.new()
    for p in points:
        bm.verts.new(p)
    res = bmesh.ops.convex_hull(bm, input=bm.verts[:], use_existing_faces=False)
    bmesh.ops.delete(bm, geom=[g for g in res["geom_interior"] + res["geom_unused"] if isinstance(g, bmesh.types.BMVert)],
                     context='VERTS')
    bm.normal_update()
    return bm


def _near_coplanar_verts(bm):
    """Vertices on an edge whose two triangles bend by less than NEAR_COPLANAR (but aren't exactly coplanar)."""
    tri = bm.copy()
    bmesh.ops.triangulate(tri, faces=tri.faces[:])
    tri.normal_update()
    out = set()
    for e in tri.edges:
        if len(e.link_faces) == 2:
            f, g = e.link_faces
            if f.normal.length and g.normal.length and 0.01 < math.degrees(f.normal.angle(g.normal)) < NEAR_COPLANAR:
                for face in (f, g):
                    out.update(v.co.to_tuple(7) for v in face.verts)
    tri.free()
    return out


def rebuild_hull(obj, max_verts):
    """Rebuilds a UCX hull in place from fewer, well-spread points: weld points closer than WELD_DIST, take the convex
    hull, then drop one point at a time (the one whose removal loses the least volume) while the hull has more than
    max_verts points or neighbouring faces that bend by less than NEAR_COPLANAR. Stops before it loses more than
    MAX_VOLUME_LOSS of the volume. Exactly coplanar triangles end up as one planar n-gon. Keeps the object's transform,
    parent and custom properties. Returns (old volume, new volume)."""
    src = world_bmesh(obj)
    old_volume = hull_volume(src)
    src.free()

    bm = world_bmesh(obj)
    bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=WELD_DIST)
    points = [v.co.copy() for v in bm.verts]
    bm.free()
    hull = _hull(points)
    points = [v.co.copy() for v in hull.verts]

    while True:
        bent = _near_coplanar_verts(hull)
        if len(points) <= max_verts and not bent:
            break
        candidates = [p for p in points if p.to_tuple(7) in bent] if len(points) <= max_verts else points
        best = None
        for p in candidates:
            rest = [q for q in points if q is not p]
            trial = _hull(rest)
            vol = hull_volume(trial)
            trial.free()
            if best is None or vol > best[0]:
                best = (vol, p)
        if best is None or (old_volume and 1 - best[0] / old_volume > MAX_VOLUME_LOSS):
            break
        points = [q for q in points if q is not best[1]]
        hull.free()
        hull = _hull(points)
        points = [v.co.copy() for v in hull.verts]

    bmesh.ops.dissolve_limit(hull, angle_limit=math.radians(0.01), verts=hull.verts[:], edges=hull.edges[:])
    bmesh.ops.recalc_face_normals(hull, faces=hull.faces[:])
    new_volume = hull_volume(hull)
    hull.transform(obj.matrix_world.inverted())
    hull.to_mesh(obj.data)
    hull.free()
    obj.data.update()
    return old_volume, new_volume


# --- checks ----------------------------------------------------------------------------------------------------------

def check_scene(args, report):
    objs = [o for o in bpy.context.scene.objects]
    meshes = [o for o in objs if o.type == 'MESH']
    armatures = [o for o in objs if o.type == 'ARMATURE']

    # Animation.
    if bpy.data.actions:
        report.warn("file", "%d actions/takes (%s). They are not exported (bake_anim=False); an FBX with takes "
                            "imports as an empty model" % (len(bpy.data.actions),
                                                           ", ".join(a.name for a in bpy.data.actions[:5])))

    visual = [o for o in meshes if not o.name.upper().startswith(COLLIDER_PREFIXES)]
    colliders = [o for o in meshes if o.name.upper().startswith(COLLIDER_PREFIXES)]
    if not visual:
        report.error("file", "no visual mesh")
    for o in visual:
        if not LOD_RE.search(o.name):
            report.error(o.name, "visual meshes must end in _LOD0 (_LOD1, ...), or Workbench imports an empty model")
    if visual and not any(o.name.upper().endswith("_LOD0") for o in visual):
        report.error("file", "no *_LOD0 mesh")
    for o in objs:
        if o.type == 'MESH' and len(o.data.polygons) == 0:
            report.error(o.name, "mesh has no faces")

    # Colliders.
    for o in colliders:
        usage = o.get("usage")
        if not usage:
            report.error(o.name, "no 'usage' custom property (the layer preset, e.g. ItemFireView)")
        s = o.matrix_world.to_scale()
        if max(s) - min(s) > 1e-4 * max(s) and not o.name.upper().startswith(("UBX_", "UTM_")):
            report.error(o.name, "non-uniform scale %s; apply scale (Ctrl+A) before export" % tuple(round(x, 4) for x in s))
        deforms = o.parent is not None and o.parent.type == 'ARMATURE' and o.parent_type != 'BONE'
        if deforms and not o.vertex_groups:
            report.warn(o.name, "static collider parented to armature %s; Bohemia's FBX Import page says static "
                                "colliders have no parent (only animated parts go under their bone)" % o.parent.name)
        if o.name.upper().startswith("UCX_"):
            errors, warnings, stats = hull_problems(o)
            failed = bool(errors) or bool(warnings)
            if (args.rebuild_colliders and failed) or args.rebuild_all_colliders:
                old_v, new_v = rebuild_hull(o, args.collider_max_verts)
                errors, warnings, stats = hull_problems(o)
                report.info(o.name, "rebuilt: %d verts, %d faces, volume %+.1f%%"
                            % (stats["verts"], stats["faces"], (new_v / old_v - 1) * 100 if old_v else 0))
            for e in errors:
                report.error(o.name, e)
            for w in warnings:
                report.warn(o.name, w)
            report.info(o.name, "hull: %(verts)d verts, %(tris)d tris, smallest face %(min_area_mm2).2f mm2, shortest "
                                "edge %(min_edge_mm).2f mm, smallest corner %(min_angle).2f deg" % stats)

    # Bones.
    bones = set()
    for a in armatures:
        for b in a.data.bones:
            bones.add(b.name)
            if b.name.endswith("_end") and not b.children:
                report.error(b.name, "leaf bone; export with add_leaf_bones=False and delete it")
    for name in filter(None, (s.strip() for s in args.require_bones.split(","))):
        if name not in bones:
            report.error("bones", "required bone %s is missing (has: %s)" % (name, ", ".join(sorted(bones)) or "none"))

    # Skin weights.
    for o in visual:
        if not o.vertex_groups:
            continue
        over = sum(1 for v in o.data.vertices if sum(1 for g in v.groups if g.weight > 0) > MAX_WEIGHTS)
        if over:
            report.error(o.name, "%d vertices have more than %d bone weights" % (over, MAX_WEIGHTS))
        deform = [g.name for g in o.vertex_groups if g.name not in bones]
        if deform and armatures:
            report.warn(o.name, "vertex groups with no matching bone: %s" % ", ".join(deform[:6]))

    # Materials and their .emat.
    emat_dirs = []
    if args.emat_dir:
        emat_dirs.append(args.emat_dir)
    base = args.export or args.fbx
    if base:
        d = os.path.dirname(os.path.abspath(base))
        emat_dirs += [d, os.path.join(d, "data"), os.path.join(d, "Data")]
    mats = sorted({m.name for o in visual for m in o.data.materials if m})
    for o in visual:
        if not any(o.data.materials):
            report.error(o.name, "no material slot")
    for m in mats:
        if emat_dirs and not any(os.path.exists(os.path.join(d, m + ".emat")) for d in emat_dirs):
            report.warn(m, "no %s.emat next to the FBX or in data/; Workbench won't auto-assign it" % m)

    report.info("file", "%d visual meshes, %d colliders, %d bones, materials: %s"
                % (len(visual), len(colliders), len(bones), ", ".join(mats) or "none"))


def main():
    args = parse_args()
    report = Report()
    if args.blend:
        bpy.ops.wm.open_mainfile(filepath=os.path.abspath(args.blend))
    if args.fbx:
        bpy.ops.wm.read_factory_settings(use_empty=True)
        bpy.ops.import_scene.fbx(filepath=os.path.abspath(args.fbx))
        source = args.fbx
    else:
        source = bpy.data.filepath or "(unsaved scene)"

    check_scene(args, report)
    print("wp_asset_check: " + source)
    for line in report.lines:
        print("  " + line)

    if args.save:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(args.save))
        print("  SAVED   " + args.save)
    if args.export:
        if report.errors and not args.force:
            print("  NOT EXPORTED: fix the errors or pass --force")
        else:
            for a in bpy.data.actions[:]:
                bpy.data.actions.remove(a)
            for o in bpy.context.scene.objects:
                if o.animation_data:
                    o.animation_data_clear()
            bpy.ops.export_scene.fbx(filepath=os.path.abspath(args.export), **EXPORT_SETTINGS)
            print("  EXPORTED " + args.export)

    print("wp_asset_check: %d errors, %d warnings" % (report.errors, report.warnings))
    return 1 if report.errors else 0


if __name__ == "__main__":
    code = main()
    sys.stdout.flush()
    if bpy.app.background:
        # Blender ignores sys.exit from -P scripts unless we leave explicitly.
        os._exit(code)
    sys.exit(code)
