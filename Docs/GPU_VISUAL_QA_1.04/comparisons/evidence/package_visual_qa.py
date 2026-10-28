"""Package original GPU captures for offline review, without changing image pixels.

Three capture sets distinguish historical art changes from the current investigation.
Only rows with equivalent recorded camera/preset/settings are paired. Missing historical
parameters stay explicitly unknown. Pillow is used solely for lossless PPM-to-PNG export.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import html
import json
import math
from pathlib import Path
import shutil
import zipfile

from PIL import Image, ImageChops, ImageStat


CAMERA_FIELDS = ("eye_x", "eye_y", "eye_z", "yaw", "pitch")
SETTING_FIELDS = ("time_seconds", "fov_radians", "aspect_ratio", "near_plane", "far_plane")
SESSION_FIELDS = {
    "time_seconds": "scene_visual_time_seconds", "fov_radians": "projection_fov_radians",
    "aspect_ratio": "projection_aspect", "near_plane": "near_plane", "far_plane": "far_plane",
    "visual_parameters_sha256": "visual_source_parameters_sha256",
}
REQUIRED_VIEWS = {
    "main-street": "Main Street",
    "valley-panorama": "Valley panorama",
    "riverbank-vegetation": "Vegetation",
    "river-road": "Hollow Creek",
    "old-covered-bridge": "Covered bridge",
    "commercial-storefront": "Storefront details",
}
LABELS = {
    **REQUIRED_VIEWS,
    "elevated-survey": "Town overview",
    "community-hall": "Community Hall",
    "residential-riverbend": "Riverbend residential street",
    "town-map": "Town map",
    "residential-side-wing": "Residential side wing",
    "neighborhood-signage": "Neighborhood signage",
}


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def escape(value: object) -> str:
    return html.escape(str(value), quote=True)


def read_rows(source: Path) -> dict[tuple[str, str], dict[str, str]]:
    with (source / "captures.csv").open(newline="", encoding="utf-8-sig") as stream:
        rows = list(csv.DictReader(stream))
    if not rows:
        raise ValueError(f"Empty capture manifest: {source}")
    result = {}
    required = ("file", "view", "lighting", "quality", "width", "height", *CAMERA_FIELDS)
    for row in rows:
        for field in required:
            if field not in row or not row[field]:
                raise ValueError(f"Missing {field!r} in {source}")
        if (int(row["width"]), int(row["height"])) != (1920, 1080):
            raise ValueError(f"Capture is not 1920x1080: {source / row['file']}")
        for field in CAMERA_FIELDS:
            if not math.isfinite(float(row[field])):
                raise ValueError(f"Invalid camera {field}: {source}")
        key = (row["view"], row["lighting"])
        if key in result:
            raise ValueError(f"Ambiguous duplicate view/lighting: {source}: {key}")
        result[key] = row
    missing = set(REQUIRED_VIEWS) - {key[0] for key in result}
    if missing:
        raise ValueError(f"Required review perspectives absent from {source}: {sorted(missing)}")
    return result


def find_capture(source: Path, filename: str) -> Path:
    relative = Path(filename)
    if relative.is_absolute() or ".." in relative.parts:
        raise ValueError(f"Capture filename must stay within its source set: {filename}")
    path = source / relative
    if path.is_file():
        return path
    png = path.with_suffix(".png")
    if png.is_file():
        return png
    raise FileNotFoundError(path)


def export_set(source: Path, destination: Path, name: str, label: str) -> dict:
    rows = read_rows(source)
    target = destination / "images" / name
    evidence = destination / "evidence" / name
    target.mkdir(parents=True, exist_ok=True)
    evidence.mkdir(parents=True, exist_ok=True)
    exported = []
    for key, row in rows.items():
        original = find_capture(source, row["file"])
        with Image.open(original) as image:
            if image.size != (1920, 1080):
                raise ValueError(f"Actual image dimensions disagree with metadata: {original}")
            if image.mode != "RGB":
                raise ValueError(f"Unexpected capture pixel mode {image.mode}; no implicit color conversion: {original}")
            pixels = image.tobytes()
            filename = Path(row["file"]).with_suffix(".png").name
            output = target / filename
            image.save(output, format="PNG", compress_level=6)
        with Image.open(output) as check:
            if check.mode != "RGB" or check.size != (1920, 1080) or check.tobytes() != pixels:
                raise RuntimeError(f"Lossless export verification failed: {output}")
        exported.append({
            "key": list(key), "metadata": row,
            "image": output.relative_to(destination).as_posix(),
            "original_path": str(original.resolve()),
            "original_sha256": digest(original.read_bytes()),
            "rgb_sha256": digest(pixels),
            "png_sha256": digest(output.read_bytes()),
        })
    evidence_files = []
    for filename in ("captures.csv", "runtime-hardware.log", "capture-session.json", "capture-settings.json"):
        original = source / filename
        if original.is_file():
            copied = evidence / filename
            shutil.copyfile(original, copied)
            evidence_files.append({"file": copied.relative_to(destination).as_posix(), "sha256": digest(copied.read_bytes())})
    session_file = source / "capture-session.json"
    session = json.loads(session_file.read_text(encoding="utf-8-sig")) if session_file.is_file() else {}
    return {"name": name, "label": label, "source": str(source.resolve()), "captures": exported, "evidence": evidence_files, "session_metadata": session}


def recorded_parameter(dataset: dict, row: dict, field: str) -> tuple[object | None, str]:
    if row.get(field):
        return row[field], "capture CSV"
    session = dataset.get("session_metadata", {})
    key = SESSION_FIELDS[field]
    if key in session:
        return session[key], "capture-session.json; " + session.get("parameter_provenance", "session metadata")
    return None, "unknown; not recorded or corroborated"


def pair_sets(before: dict, after: dict, name: str, purpose: str) -> dict:
    left = {tuple(item["key"]): item for item in before["captures"]}
    right = {tuple(item["key"]): item for item in after["captures"]}
    paired = []
    rejected = []
    for key in sorted(left.keys() & right.keys()):
        a, b = left[key], right[key]
        ma, mb = a["metadata"], b["metadata"]
        mismatches = []
        unknown = []
        parameter_evidence = {}
        for field in ("quality", "width", "height"):
            if ma[field] != mb[field]:
                mismatches.append(field)
        for field in CAMERA_FIELDS:
            if not math.isclose(float(ma[field]), float(mb[field]), rel_tol=0, abs_tol=1e-5):
                mismatches.append(field)
        for field in SETTING_FIELDS:
            va, pa = recorded_parameter(before, ma, field)
            vb, pb = recorded_parameter(after, mb, field)
            parameter_evidence[field] = {"before": va, "before_provenance": pa, "after": vb, "after_provenance": pb}
            if va is None or vb is None:
                unknown.append(field)
            elif not math.isclose(float(va), float(vb), rel_tol=0, abs_tol=1e-5):
                mismatches.append(field)
        parameter_hash = "visual_parameters_sha256"
        va, pa = recorded_parameter(before, ma, parameter_hash)
        vb, pb = recorded_parameter(after, mb, parameter_hash)
        parameter_evidence[parameter_hash] = {"before": va, "before_provenance": pa, "after": vb, "after_provenance": pb}
        if va is not None and vb is not None:
            if va != vb:
                mismatches.append(parameter_hash)
        else:
            unknown.append(parameter_hash)
        item = {
            "view": key[0], "lighting": key[1], "before": a["image"], "after": b["image"],
            "camera_and_named_settings_match": not any(field not in SETTING_FIELDS and field != parameter_hash for field in mismatches),
            "recorded_parameters_match": not mismatches,
            "unrecorded_parameters": unknown, "mismatches": mismatches,
            "rgb_identical": a["rgb_sha256"] == b["rgb_sha256"],
            "before_metadata": ma, "after_metadata": mb,
            "extra_parameter_evidence": parameter_evidence,
        }
        (rejected if mismatches else paired).append(item)
    unmatched = [{"set": before["name"], "key": list(key)} for key in sorted(left.keys() - right.keys())]
    unmatched += [{"set": after["name"], "key": list(key)} for key in sorted(right.keys() - left.keys())]
    return {"name": name, "purpose": purpose, "before_label": before["label"], "after_label": after["label"], "pairs": paired, "rejected_parameter_mismatches": rejected, "unmatched": unmatched}


def pixel_statistics(destination: Path, pair: dict) -> dict:
    """Measure preservation; never create, save or display a retouched/difference image."""
    if pair["rgb_identical"]:
        return {"changed_pixels": 0, "changed_percent": 0.0, "mean_absolute_rgb_difference": 0.0, "max_channel_difference": 0}
    with Image.open(destination / pair["before"]) as before, Image.open(destination / pair["after"]) as after:
        difference = ImageChops.difference(before, after)
        red, green, blue = difference.split()
        maximum = ImageChops.lighter(ImageChops.lighter(red, green), blue)
        histogram = maximum.histogram()
        changed = before.width * before.height - histogram[0]
        return {
            "changed_pixels": changed,
            "changed_percent": 100.0 * changed / (before.width * before.height),
            "mean_absolute_rgb_difference": sum(ImageStat.Stat(difference).mean) / 3.0,
            "max_channel_difference": max(index for index, count in enumerate(histogram) if count),
        }


def html_report(manifest: dict) -> str:
    sections = []
    for comparison in manifest["comparisons"]:
        cards = []
        for item in comparison["pairs"]:
            title = LABELS.get(item["view"], item["view"]) + " — " + item["lighting"]
            same = "Pixels identical" if item["rgb_identical"] else "Pixel differences present"
            pixel_change = item["pixel_comparison"]
            same += f"; {pixel_change['changed_percent']:.5f}% of pixels differ"
            status = "Recorded camera, resolution, quality and lighting preset match."
            if not item["camera_and_named_settings_match"]:
                status = "NOT A MATCHED PAIR: " + ", ".join(item["mismatches"])
            elif item["mismatches"]:
                status += " Other recorded parameter differences: " + ", ".join(item["mismatches"])
            if item["unrecorded_parameters"]:
                status += " Not recorded in one or both source CSVs: " + ", ".join(item["unrecorded_parameters"]) + "."
            images = "".join(
                f'<figure><figcaption>{escape(label)}</figcaption><a href="{escape(item[side])}"><img loading="lazy" width="1920" height="1080" src="{escape(item[side])}" alt="{escape(title + ": " + label)}"></a></figure>'
                for side, label in (("before", comparison["before_label"]), ("after", comparison["after_label"]))
            )
            metadata = {"before": item["before_metadata"], "after": item["after_metadata"], "extra_parameter_evidence": item["extra_parameter_evidence"]}
            cards.append(f'<article><h3>{escape(title)}</h3><p>{escape(status)} <strong>{same}.</strong></p><div class="pair">{images}</div><details><summary>Recorded capture metadata</summary><pre>{escape(json.dumps(metadata, indent=2))}</pre></details></article>')
        rejected = comparison["rejected_parameter_mismatches"]
        unmatched = comparison["unmatched"]
        exceptions = ""
        if rejected or unmatched:
            exceptions = '<p class="note">Unmatched or incompatible views are excluded from matched comparisons and retained in the manifest: ' + escape(json.dumps({"parameter_mismatches": [{"view": item["view"], "lighting": item["lighting"], "mismatches": item["mismatches"]} for item in rejected], "unmatched": unmatched})) + "</p>"
        sections.append(f'<section id="{escape(comparison["name"])}"><h2>{escape(comparison["purpose"])}</h2>{exceptions}{"".join(cards)}</section>')
    return """<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Ash Valley — 1.04 investigation visual review</title><style>
:root{color-scheme:dark}body{font:16px/1.55 system-ui,sans-serif;background:#111713;color:#e9e8df;margin:0 auto;padding:32px;max-width:1900px}h1,h2,h3{line-height:1.2}a{color:#b8dcb4}header{max-width:1050px}nav{display:flex;gap:24px;flex-wrap:wrap}article{margin:28px 0 55px;border-top:1px solid #455044;padding-top:20px}.pair{display:grid;grid-template-columns:1fr 1fr;gap:18px}figure{margin:0;min-width:0}img{display:block;width:100%;height:auto}figcaption{font-weight:650;margin-bottom:8px}details{margin-top:18px}pre{white-space:pre-wrap;font-size:12px}.note{background:#283128;padding:20px}section{margin-top:64px}@media(max-width:900px){body{padding:16px}.pair{grid-template-columns:1fr}}
</style><header><h1>Ash Valley — GPU and visual QA investigation</h1>
<p>1920 × 1080 original GPU captures. Candidate 1.04 review only; source version is not promoted. Open any image for the full resolution original pixels.</p>
<p class="note">The historical comparison shows cumulative visual changes. Camera coordinates, named lighting preset and quality are recorded; missing historical time, projection and lighting-parameter hashes are explicitly unknown. It cannot isolate individual rendering changes. The investigation comparison checks visual preservation while profiler and asset warnings are corrected. This package is evidence for external review, not artistic approval.</p>
<nav><a href="#historical-correction">Historical visual changes</a><a href="#investigation-preservation">Investigation preservation</a><a href="manifest.json">Hashes and provenance</a><a href="comparisons.csv">Comparison CSV</a><a href="README.md">Method and limitations</a><a href="visual-inspection.md">Actual image inspection</a></nav></header>""" + "".join(sections) + "</html>\n"


def verify_archive(path: Path, source: Path) -> int:
    with zipfile.ZipFile(path) as archive:
        broken = archive.testzip()
        if broken:
            raise RuntimeError(f"ZIP CRC failure: {broken}")
        for name in archive.namelist():
            if digest(archive.read(name)) != digest((source / name).read_bytes()):
                raise RuntimeError(f"ZIP content hash mismatch: {name}")
        return len(archive.namelist())


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--historical", required=True, type=Path)
    parser.add_argument("--before", required=True, type=Path)
    parser.add_argument("--after", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--zip", type=Path, help="Write an external review ZIP only when final capture/inspection are complete.")
    args = parser.parse_args()
    destination = args.output.resolve()
    destination.mkdir(parents=True, exist_ok=True)
    sets = [
        export_set(args.historical.resolve(), destination, "historical-before", "Historical pre-correction archive"),
        export_set(args.before.resolve(), destination, "corrected-before-profiling", "Corrected scene before investigation"),
        export_set(args.after.resolve(), destination, "final", "Final investigation capture"),
    ]
    manifest = {
        "title": "Ash Valley — candidate 1.04 GPU profiling and final visual QA",
        "version_promotion": False,
        "method": "Original GPU readback RGB pixels, lossless PNG export verified byte-for-byte. No crop, resize, color adjustment or retouching.",
        "approval": "External review evidence; package generation does not certify artistic acceptance.",
        "historical_limitations": "Only recorded fields can be compared. Matching a named lighting preset does not prove identical historical shader, lighting values, time or projection. Unrecorded parameters remain unknown.",
        "sets": sets,
        "comparisons": [
            pair_sets(sets[0], sets[1], "historical-correction", "Historical archive → completed visual correction"),
            pair_sets(sets[1], sets[2], "investigation-preservation", "Corrected scene → final profiler / asset QA"),
        ],
    }
    for comparison in manifest["comparisons"]:
        for pair in comparison["pairs"]:
            pair["pixel_comparison"] = pixel_statistics(destination, pair)
    tool_copy = destination / "evidence" / "package_visual_qa.py"
    shutil.copyfile(Path(__file__).resolve(), tool_copy)
    manifest["packaging_tool"] = {"file": tool_copy.relative_to(destination).as_posix(), "sha256": digest(tool_copy.read_bytes())}
    (destination / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    (destination / "index.html").write_text(html_report(manifest), encoding="utf-8")
    with (destination / "comparisons.csv").open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream)
        writer.writerow(("comparison", "status", "view", "lighting", "before", "after", "camera_named_settings_match", "recorded_parameters_match", "rgb_identical", "mismatches", "unrecorded_parameters"))
        for comparison in manifest["comparisons"]:
            for status, collection in (("matched_recorded_fields", comparison["pairs"]), ("excluded_parameter_mismatch", comparison["rejected_parameter_mismatches"])):
                for item in collection:
                    writer.writerow((comparison["name"], status, item["view"], item["lighting"], item["before"], item["after"], item["camera_and_named_settings_match"], item["recorded_parameters_match"], item["rgb_identical"], ";".join(item["mismatches"]), ";".join(item["unrecorded_parameters"])))
    readme = """# Ash Valley — candidate 1.04 visual review

Open `index.html` in a browser. No server or external resources are required. Click an image to examine its original 1920 × 1080 pixels.

The package contains three distinct sets:

- `historical-before`: archived scene from before the completed visual correction batches.
- `corrected-before-profiling`: the corrected scene captured before this profiler/asset investigation.
- `final`: current GPU captures after the investigation.

The first comparison documents cumulative art changes; the second checks visual preservation through this technical investigation. Neither package generation nor automated matching constitutes artistic approval. The separate visual inspection notes record what was actually inspected and any residual issues.

Each pair is matched by view, named lighting preset, quality, resolution and camera position/orientation. Extra recorded projection/time parameters are compared when available. Session metadata may corroborate source-snapshot constants absent from an older CSV; this is distinguished from actual runtime CSV fields in every pair's `extra_parameter_evidence`. Missing historical parameters are not guessed. A preset name alone does not establish identical historical parameter values, shaders or simulation time. Historical captures were not regenerated from an old source checkout. Unmatched views and parameter differences are retained in `manifest.json` / `comparisons.csv` rather than hidden.

All exported PNGs preserve source RGB bytes exactly. There is no cropping, resizing, retouching, tone adjustment, AI imagery or photographic substitute. `manifest.json` records source paths, source file SHA-256, decoded RGB SHA-256 and exported PNG SHA-256. Original capture CSVs, runtime logs and available session metadata are copied into `evidence/`. Absolute source paths describe provenance on the development machine; the gallery itself uses portable relative paths.

Version 1.04 is not promoted, tagged or committed by this packaging tool. The directory names of historical runs are evidence labels, not proof of a released game version.
"""
    (destination / "README.md").write_text(readme, encoding="utf-8")
    if args.zip:
        archive_path = args.zip.resolve()
        if archive_path.is_relative_to(destination):
            raise ValueError("Place ZIP outside its input directory to prevent self-inclusion.")
        archive_path.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(archive_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
            for file in sorted(destination.rglob("*")):
                if file.is_file():
                    archive.write(file, file.relative_to(destination).as_posix())
        count = verify_archive(archive_path, destination)
        print(f"Verified review ZIP: {archive_path} ({count} files; {archive_path.stat().st_size:,} bytes)")
    print(f"Packaged {sum(len(item['captures']) for item in sets)} original-pixel 1080p images; "
          f"{sum(len(item['pairs']) for item in manifest['comparisons'])} recorded-camera pairs into {destination}")


if __name__ == "__main__":
    main()
