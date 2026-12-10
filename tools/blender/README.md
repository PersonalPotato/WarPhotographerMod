# Blender sources

`make_camera.py` builds the camera model from scratch and exports the FBX that Workbench imports:

```
blender.exe -b --factory-startup -P tools/blender/make_camera.py -- <addon>/Assets/Items/WarPhotographer/Camera_SLR/WP_Camera_SLR.fbx tools/blender/WP_Camera_SLR.blend
```

Notes learned the hard way:
- Visual meshes must end in `_LOD0`, or Workbench imports an empty `.xob`.
- Collider boxes are `UBX_*` objects with a custom property `usage` (the layer preset, e.g. `ItemFireView`).
- Blender coordinates: Z up, lens along +Y. The FBX export uses forward -Z, up Y, which lands as Enfusion Y up, lens +Z.
- `advance_lever_LOD0` is a separate mesh with its origin on the pivot (the shutter-dial axis) so it can be animated later. It needs a bone before an animation can drive it.

## Checking, exporting and importing

The full pipeline, with a checklist for new models, is in [docs/ASSET_PIPELINE.md](../../docs/ASSET_PIPELINE.md):

- `wp_asset_check.py` checks a .blend or FBX (LOD names, animation takes, colliders, bones, materials), can rebuild bad
  convex colliders, and exports with the settings above.
- `tools/check_assets.py` checks `.meta` files, built files and GUID references from any Python.
- `tools/ingest.ps1` registers and builds everything in Workbench in the right order (it drives
  `scripts/WorkbenchGame/WarPhotographer/WP_RegisterResourcesPlugin.c`).
