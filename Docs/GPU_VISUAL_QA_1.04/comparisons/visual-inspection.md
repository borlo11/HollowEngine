# Actual image inspection — candidate 1.04 investigation

Review date: 2026-10-23. Source labels remain **Ash Valley 1.02-dev / Hollow Engine 1.01**. No version promotion is implied by this folder name.

Image inspection is supported and was performed directly on lossless PNG exports of real GPU readbacks. The export verifies that every decoded RGB byte is identical to the original 1920 × 1080 PPM. Screenshots are evidence for review, not artistic approval.

## Source sets and limits

- Historical before: `build/1.03-release-captures`, archived before the completed visual correction batches. The run directory is a historical label; its log reports game version 1.02-dev.
- Corrected scene before investigation: `build/gpu-qa-investigation/baseline-captures`, captured before this investigation's profiler and asset edits.
- Final: `build/gpu-qa-investigation/final-captures`, captured after integration with the Direct3D Debug layer available. All 13 capture stages and initialization report zero warning/error messages in the preserved runtime log.

The source CSVs establish matching camera position/orientation, resolution, quality and named lighting preset. Historical CSVs do not record simulation time, projection or the actual parameter values behind a lighting preset. The historical comparison therefore documents cumulative changes and cannot isolate a single rendering effect. Unknown parameters are retained as unknown in the package manifest.

## Inspected before investigation

All 13 corrected baseline perspectives were opened and inspected: Main Street daylight and golden hour, elevated town view, Hollow Creek from the road bridge, valley panorama, covered bridge, Community Hall, Riverbend residential, General Store close-up, riverbank vegetation, town map, residential side wing and neighborhood signage. The six requested historical counterparts were also opened directly: Main Street golden hour, panorama, vegetation, creek, covered bridge and storefront.

| Perspective | Observations from actual baseline images |
|---|---|
| Main Street | Street, sidewalks, storefronts, parked pickups and hydrant remain readable. No broad missing mesh or missing texture is visible. Thin trim and distant detail show jagged edges. |
| Valley panorama | Surrounding hills and forest cover the horizon; the town, river and road bridges remain spatially legible. Distant tree silhouettes are visibly repetitive. |
| Riverbank vegetation | Riparian rocks and grass remain grounded in the sampled view. Leaf cards read as large clusters; distant forest repetition remains visible. A still image cannot establish temporal LOD stability. |
| Hollow Creek | The covered bridge, banks, rocks, road bridge railing and channel are present. Strong parallel surface stripes remain conspicuous on the water. |
| Covered bridge | Deck, roof, posts, rails and the route through the bridge are continuous in the sampled view. Roof/deck grain and river striping repeat noticeably. |
| Storefront | General Store lettering and hardware poster remain readable; the corrected awning exposes the sign. Glass remains a stylized opaque surface and the visible entry recess is sparsely furnished. |
| Other views | Residential porches and side wing remain present; map board, stop sign and street furniture are visible. The Community Hall camera is very close and cuts off the upper facade; it is preserved for matching comparison. |

No general artistic correction was undertaken during this technical investigation. Existing visual shortcomings are disclosed rather than hidden through new lighting, post-processing, cropping or retouching.

## Final preservation check

All 13 final captures were opened and directly inspected, including the six requested subjects and the seven supplementary perspectives. Scene framing, general lighting, valid asset silhouettes, facade materials, bridge geometry, map readability and vegetation placement remain visually consistent with the pre-investigation capture. No new large missing surface, gross material replacement, suspended prop or broad geometry displacement was observed in these sampled stills.

The final CSV records simulation time 5 seconds, vertical FOV approximately 1.0472 radians, aspect approximately 1.77778, near plane 0.1 m and far plane 1100 m. The older baseline CSV omits these fields; its session metadata explicitly corroborates them from the source snapshot, rather than presenting them as newly measured historical runtime values. Both sessions record the same SHA-256 fingerprint across 51 frozen visual source files: `f91a6c27c066ef62c6bf3c6c93c23c101cff617c85a72a15f2f629479bce3267`.

The comparison is not pixel-identical in 12 of 13 perspectives. The changed-pixel counts are disclosed below; no difference pixels were removed or retouched. The largest changed fraction is 0.093895% in the panorama. Community Hall is byte-identical. Small differences are compatible with the geometry cleanup but the image comparison alone does not establish the cause of every differing pixel.

| Final versus corrected baseline | Changed pixels / 2,073,600 | Changed fraction |
|---|---:|---:|
| Main Street daylight | 610 | 0.029417% |
| Main Street golden hour | 573 | 0.027633% |
| Elevated town view | 1,841 | 0.088783% |
| Hollow Creek / road bridge | 216 | 0.010417% |
| Valley panorama | 1,947 | 0.093895% |
| Covered bridge | 314 | 0.015143% |
| Community Hall | 0 | 0.000000% |
| Riverbend residential | 15 | 0.000723% |
| General Store close-up | 42 | 0.002025% |
| Riverbank vegetation | 127 | 0.006125% |
| Town map | 12 | 0.000579% |
| Residential side wing | 13 | 0.000627% |
| Neighborhood signage | 241 | 0.011622% |

The baseline shortcomings listed above remain visible in the final images: water striping, repeated distant forest silhouettes, large leaf-card clusters, aliasing on thin details and sparsely furnished entry recesses. This technical preservation check does not approve the artistic result or establish temporal stability, collision accessibility or performance. Those conclusions require their separate runtime and profiling checks.
