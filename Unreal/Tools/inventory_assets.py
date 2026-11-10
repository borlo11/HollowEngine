"""Read-only Ash Valley asset inventory; writes only Unreal/Generated/source_asset_inventory.json.

Run from any directory: python Unreal/Tools/inventory_assets.py
No Blender/Unreal dependencies. Does NOT convert/import files.
"""
from __future__ import annotations

import json
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
TARGETS = {
    "models": REPO / "Assets" / "Models" / "AshValley",
    "textures": REPO / "Assets" / "Textures" / "AshValley",
    "blender": REPO / "ArtSource" / "AshValley",
}
SUFFIXES = {".obj", ".mtl", ".fbx", ".glb", ".gltf", ".blend", ".png", ".jpg", ".jpeg", ".tif", ".tiff", ".exr", ".json"}
IGNORE_SOURCE_DIRS = {"References"}
entries = []
missing = []
for category, root in TARGETS.items():
    if not root.exists():
        missing.append(str(root.relative_to(REPO)))
        continue
    for path in sorted(root.rglob("*")):
        if not path.is_file() or path.suffix.lower() not in SUFFIXES:
            continue
        if category == "blender" and any(part in IGNORE_SOURCE_DIRS for part in path.relative_to(root).parts):
            continue
        entries.append({
            "category": category,
            "relative_path": path.relative_to(REPO).as_posix(),
            "extension": path.suffix.lower(),
            "bytes": path.stat().st_size,
        })
out = {
    "schema": 1,
    "generated_utc": datetime.now(timezone.utc).isoformat(),
    "repository": str(REPO),
    "warnings": ["Inventory only: C++ procedural meshes and newest uncommitted local assets need separate auditing."],
    "missing_directories": missing,
    "counts_by_extension": dict(sorted(Counter(e["extension"] for e in entries).items())),
    "assets": entries,
}
dest = REPO / "Unreal" / "Generated" / "source_asset_inventory.json"
dest.parent.mkdir(parents=True, exist_ok=True)
dest.write_text(json.dumps(out, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
print(f"Wrote {len(entries)} inventory rows: {dest}")
if missing:
    print("Missing source directories:", ", ".join(missing))
