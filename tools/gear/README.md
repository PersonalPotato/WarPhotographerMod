# Press helmet (PASGT) and ALICE belt: game assets

Built by `tools/bake_gear.py` from the fitted high-poly in `gear/gear_Character_AnimationRig_Example.blend`
(Blender 4.2, Cycles, 1024 textures; `gear_lab.py` builds that file). Assets are in `Assets/Characters/WarPhotographer/PressHelmet` and
`.../PressBelt`. `preview_game_vs_high.png`: game LOD0 (top) vs high-poly (bottom).

| Piece | LOD0 | LOD1 | LOD2 | Collider | Skinned to |
|---|---|---|---|---|---|
| `WP_PASGT_Helmet` | 9,000 tris | 4,500 | 1,800 | `UCX_WP_PASGT_Helmet_LOD0`, 790-tri convex hull | `Head`, weight 1 |
| `WP_ALICE_Belt` | 9,000 tris | 4,500 | 1,800 | `UCX_WP_ALICE_Belt_LOD0`, 266-tri convex hull | `Hips`, weight 1 |

Textures, packed like the KE-100:
- `_BCR`: base colour RGB, roughness A.
- `_NMO`: DirectX normal XY in RG, metallic B, AO A.

The FBX holds the soldier skeleton from Bohemia's `Character_AnimationRig_Example` plus the piece's meshes, Z up,
metres.

## Still to do in Workbench
- Import both FBX files to `.xob` and assign the BCR/NMO materials.
- Make the wearable prefabs. The helmet goes in the headgear slot; the belt in a belt/vest slot, or inherit the vanilla
  ALICE belt prefab and swap its mesh.

## Known limits
- The belt follows only `Hips`. When the thighs come up (crouch, prone) the front pouches can clip into them. If
  that shows in game, add thigh weights to the lower pouch edges.
- The chinstrap edges lost some smoothness in the decimation. They're small on screen.
