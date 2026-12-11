# Per-frame plain-text dump of a KE-100 action animation, in the format of the hold poses
# (repo tools/anim/ke100/poses/*.txt):
#   blender42 -b anim/actions/<anim>_<stance>_<lens>.blend -P tools/export_actions.py
# Blender world space: +X character right, -Y character forward, +Z up, metres. Matrices 4x4 row-major.
import bpy, os
sc = bpy.context.scene
name = os.path.splitext(os.path.basename(bpy.data.filepath))[0]
out_dir = os.path.join(os.path.dirname(bpy.data.filepath), 'export'); os.makedirs(out_dir, exist_ok=True)
A = bpy.data.objects['Character']; rig = bpy.data.objects['rig']; crig = bpy.data.objects['KE100_Rig']
fl = lambda M: ' '.join('%.5f' % M[r][c] for r in range(4) for c in range(4))
PARTS = (('AdvanceLever', 'rot', 1), ('ShutterRelease', 'loc', 1), ('Mirror', 'rot', 1), ('RewindKnob', 'rot', 1),
         ('RewindKnob', 'loc', 1), ('BackDoor', 'rot', 1))
objs = [o for o in (bpy.data.objects.get('KE100_Cassette'), bpy.data.objects.get('KE100_Leader')) if o]
objs += [o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('PM') and o.name.endswith('_Rig')][:1]   # lens (its rig = model origin)
p = os.path.join(out_dir, f'WP_KE100_{name}.txt')
with open(p, 'w') as f:
    f.write(f'# KE-100 action {name}. Blender world space: +X character right, -Y character forward, +Z up, metres.\n')
    f.write('# header: fps, frames; then "rest <bone> <4x4>" once per Character deform bone.\n')
    f.write('# per frame: "frame N", "camera <4x4>" (KE100.fbx origin = RightHandProp item frame),\n')
    f.write('#   "part <bone> rot|loc <value>" camera rig parts (rot in radians about the bone Y axis, loc in mm along bone Y),\n')
    f.write('#   "object <name> <4x4> visible 0|1" for the cassette, leader and lens, "leader <x y ...>" leader curve points\n')
    f.write('#   in the leader object space, and "<bone> <4x4>" posed Character bones.\n')
    f.write(f'fps {sc.render.fps} frames {sc.frame_end - sc.frame_start + 1}\n')
    for pb in A.pose.bones:
        f.write('rest %s %s\n' % (pb.name, fl(A.matrix_world @ pb.bone.matrix_local)))
    for fr in range(sc.frame_start, sc.frame_end + 1):
        sc.frame_set(fr)
        f.write(f'frame {fr}\n')
        f.write('camera %s\n' % fl(rig.matrix_world @ rig.pose.bones['prop.R'].matrix))
        for b, kind, ax in PARTS:
            pb = crig.pose.bones[b]
            f.write('part %s %s %.5f\n' % (b, kind, pb.rotation_euler[ax] if kind == 'rot' else pb.location[ax]))
        for o in objs:
            f.write('object %s %s visible %d\n' % (o.name, fl(o.matrix_world), 0 if o.hide_render else 1))
            if o.type == 'CURVE':
                f.write('leader %s\n' % ' '.join('%.5f %.5f' % (q.co[0], q.co[1]) for q in o.data.splines[0].points))
        for pb in A.pose.bones:
            f.write('%s %s\n' % (pb.name, fl(A.matrix_world @ pb.matrix)))
print('EXPORTED', p, os.path.getsize(p))
