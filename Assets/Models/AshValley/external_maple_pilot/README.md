# External Maple pilot

Opt-in conversion of the Sketchfab pack "Maple trees pack (lowpoly, game ready, LODs)" by
LOLIPOP, licensed under CC BY 4.0 (attribution required; see `THIRD_PARTY_NOTICES.md`). The
original GLB stays outside the repository and is never modified; its SHA-256, the license
evidence and the conversion settings are recorded in `provenance.json`.

Runtime integration is opt-in through `ContentOptions::enableExternalMaplePilot` (visual audit:
`--external-maple`). The default authored ForestPilot and the procedural fallback are unchanged.

| File | Pack tree | Height | Notes |
| --- | --- | --- | --- |
| `maple_a_lod0..2.obj` | `Acer_large_2` | 24.1 m | upright woodland silhouette |
| `maple_b_lod0..2.obj` | `Acer_medium_2` | 13.5 m | slender medium maple |

Each OBJ keeps the pack's own LOD mesh pair: material group `fp_maple_bark` (GLB `Bark_Mat`) and
`fp_maple_leaves` (GLB `Cluster_Mat`, alpha-cut leaf-cluster cards). The trunk root of LOD0 is at
the origin with the height on +Y, and every LOD of a variant uses that same offset. The MTL keeps
only `newmtl`/`Kd`; the textures in `Textures/AshValley/ExternalMaple/` are bound by material
name in `Game/ForestPilotScenery.cpp`:

- `maple_bark.png` (sRGB) + `maple_bark_normal.png` (linear, OpenGL/glTF convention);
- `maple_leaves.png` (sRGB, alpha = card cutout) + `maple_leaves_normal.png` (linear).

The pack has no vertex colours. Regenerate with:

```
blender --background --factory-startup --disable-autoexec --python Tools/Blender/convert_external_maple.py -- \
    --source "D:/Andrea/Pacchetto Modelli/maple_trees_pack_lowpoly_game_ready_lods.glb" \
    --output Assets/Models/AshValley/external_maple_pilot --report build/external-maple-conversion.json
python -I Tools/extract_external_maple_textures.py --source "D:/Andrea/Pacchetto Modelli/maple_trees_pack_lowpoly_game_ready_lods.glb" \
    --output Assets/Textures/AshValley/ExternalMaple --report build/external-maple-textures.json
```

The first conversion (v1) centred every axis on the bounding box, so half of each tree was
underground and the untextured leaf cards formed large flat polygons at eye level; it also
exported no textures although the GLB embeds them. `Hollow.AuthoredContentTests` now rejects a
conversion whose root is not at the origin, and the game refuses such a variant at load time.
