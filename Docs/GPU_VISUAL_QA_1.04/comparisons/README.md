# Ash Valley — candidate 1.04 visual review

Open `index.html` in a browser. No server or external resources are required. Click an image to examine its original 1920 × 1080 pixels.

The package contains three distinct sets:

- `historical-before`: archived scene from before the completed visual correction batches.
- `corrected-before-profiling`: the corrected scene captured before this profiler/asset investigation.
- `final`: current GPU captures after the investigation.

The first comparison documents cumulative art changes; the second checks visual preservation through this technical investigation. Neither package generation nor automated matching constitutes artistic approval. The separate visual inspection notes record what was actually inspected and any residual issues.

Each pair is matched by view, named lighting preset, quality, resolution and camera position/orientation. Extra recorded projection/time parameters are compared when available. Session metadata may corroborate source-snapshot constants absent from an older CSV; this is distinguished from actual runtime CSV fields in every pair's `extra_parameter_evidence`. Missing historical parameters are not guessed. A preset name alone does not establish identical historical parameter values, shaders or simulation time. Historical captures were not regenerated from an old source checkout. Unmatched views and parameter differences are retained in `manifest.json` / `comparisons.csv` rather than hidden.

All exported PNGs preserve source RGB bytes exactly. There is no cropping, resizing, retouching, tone adjustment, AI imagery or photographic substitute. `manifest.json` records source paths, source file SHA-256, decoded RGB SHA-256 and exported PNG SHA-256. Original capture CSVs, runtime logs and available session metadata are copied into `evidence/`. Absolute source paths describe provenance on the development machine; the gallery itself uses portable relative paths.

Version 1.04 is not promoted, tagged or committed by this packaging tool. The directory names of historical runs are evidence labels, not proof of a released game version.
