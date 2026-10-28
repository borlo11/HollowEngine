# Independent technical review — Realism V3

Reviewed on 2026-10-24 by an internal Codex subagent through direct Codex collaboration. No external AI service was called. This pass inspected source only; no build, GPU workload, capture, or benchmark was run by this reviewer.

## Finding corrected after review

**Glass re-enters the shadow pass when frustum culling is enabled.** In `Engine/Renderer/D3D11Renderer.cpp`, the shadow path filters `alphaBlend` materials into `opaqueCasters_`, but the light-frustum branch subsequently iterates `submitted` instead of filtered `casters`. Assigning `shadowItems_` back to `casters` restores blended panes. Their shadow draw lacks alpha cutout and writes opaque depth. Iterate the filtered caster span and run the glass-shadow regression with culling enabled and disabled. The parent agent corrected the loop to iterate `casters` and added explicit culling-on assertions, including a glass-only shadow submission. Follow-up source inspection confirms that change. Execution results remain separate evidence.

## Smaller integration observation

`Game/AshValleyGame.cpp::AddEnvironmentLod` sets its distance reference to `position.y + scale.y * .5`, appropriate for unit-height procedural trees. `Game/NatureScenery.cpp` supplies `plannedHeight / authoredHeight` as authored scale, placing this reference close to the root instead of the procedural mid-height reference. Placement, height, and colliders remain correct; LOD/distance transitions have a modest offset when approaching from above or below. The parent agent subsequently added `sourceHeight` to the helper and supplies authored height for this calculation. Follow-up source inspection confirms the correction; runtime assertions now cover selected tree centers.

## Confirmed by inspection

- Pilot selection preserves plan species, position, terrain elevation, dimensions, yaw and fallback variant. Collider creation remains in the common path after visual replacement.
- A silhouette is installed only after all three LODs and required textures load; incomplete silhouettes remain procedural. Null far-LOD bark is correctly skipped during frame preparation.
- Forest and store import warnings now reach the logger; the earlier forest warning-loss observation is resolved.
- Material-prefix matching accepts far-material variant suffixes; runtime chooses the corresponding variant-specific impostor texture.
- Color submission puts glass after opaque surfaces and sorts model-part centers far to near. Glass tests depth without writing depth; blend/depth states are restored afterward.
- Cutout foliage uses alpha-tested, two-sided shadow rasterization. Authored foliage retains crown normals on back faces and applies shadow-attenuated transmitted light.

## Proof limits

The new runtime regression genuinely captures renderer output, requires authored store placement, six loaded tree silhouettes, all selected replacements, no fallback reason, and submitted glass. It compares a storefront image with explicit procedural overrides and checks equal final positions after walking through the central entrance. These are visibility and collision regressions, not artistic scores.

One storefront camera toggles both store and forest options. Its changed-pixel check proves aggregate visible change, not that every tree, silhouette, or LOD contributes pixels. Entry traversal covers one central approach, not all collision boundaries. Passing status must come from the parent agent's execution evidence.

Transparent sorting is per model part, not per pane/triangle inside a merged glass group; overlapping internal panes retain ordinary order-dependent transparency limitations. Reflection approximates the sky and ground procedurally rather than capturing neighboring geometry. Neither limitation alone proves a defect in approved views.

This review did not inspect final screenshots, establish visual acceptance, measure performance, verify full-suite results, or validate Blender round trips. Those require the parent agent's separately recorded evidence. No version promotion or Git mutation was performed.

## Supplemental isolated-asset evidence tool

Added `Tests/AshValleyAuthoredAssetAudit.cpp` and an additive test-only library accessor. The tool submits only a shared ground plane and one production tree at a time, producing 18 full-resolution PPM captures per mode with fixed camera, lighting, scale and time. Authored mode uses production library handles; procedural mode reproduces existing species, seeds and materials. CSV metadata records actual capture dimensions, draw/triangle statistics and debug-layer availability. Creation of the tool is not evidence of successful execution or visual approval; those require the parent agent to run and inspect both sets.

## Final export and build-log audit (2026-10-24)

Read-only inspection of `build/realism-v3/debug-build-final.log` and `release-build-delivery.log` found no warning/error/failed diagnostics. Both logs show final executable outputs for the game, runtime tests, visual audit, and isolated authored-asset audit. This reviewer did not rerun compilation; the logs alone do not independently provide the shell exit status or establish successful test execution.

All 19 current source OBJ SHA-256 hashes match `build/realism-v3/all-final-export-validation.json`. Independently hashed runtime copies under both `build/vs2026/bin/Debug/Assets` and `build/vs2026/bin/Release/Assets` also match all 19 final exports. Thus the later export-finalization timestamp does not indicate stale model copies beside these executables. Texture-copy hashes were not checked in this pass.

Direct text inspection independently confirms each OBJ face count matches the manifest, every position record has RGB components, and all 19 associated MTL files contain only comments and supported `newmtl`/`Kd` statements. The finalizer report records zero degenerate triangles and zero missing UV corners in every export; these geometric classifications were not recomputed independently in this pass.

| Asset family | LOD0 triangles | LOD1 triangles | LOD2 triangles |
| --- | ---: | ---: | ---: |
| Oak, each of a and b | 5,320 | 2,560 | 4 |
| Maple, each of a and b | 5,808 | 2,790 | 4 |
| Beech, each of a and b | 6,296 | 3,020 | 4 |

General Store has 41,208 final triangles across the expected 16 material names. Its raw export report records 1,864 removed degenerate triangles. These are explicitly reported export repairs, not silently suppressed importer diagnostics.

Exporter inspection confirms evaluated Blender geometry, transformed custom normals, UVs and point colors are copied into an export mesh before Blender's native OBJ export. Export-only non-node material descriptors avoid the reported native MTL node-topology crash without modifying source material node graphs. The finalizer removes the temporary material-name suffix and writes the supported diffuse MTL subset. The common validator checks preservation of positions, normals, object count, valid triangle count, material allocation, bounds and visible-geometry digest during geometric repair. Stable-name cleanup occurs afterward, so the before/after material names intentionally differ by the export-only suffix.

No GPU workload, test suite, Blender invocation, performance claim, or visual approval was added by this audit. Final performance analysis awaits the parent's final benchmark data.

## Presented benchmark and final-test evidence review

Reviewed the parent's completed `profiling/analysis.json`, both output CSVs, per-repeat case statistics, and the presented benchmark summary schema. The analyzer reports 54 cases, 18 pooled content/view groups, and zero reconciliation errors. Each group contains 1,800 valid GPU samples from 1,800 requested frames; each content mode totals 16,200/16,200. Missing samples, no-slot skips, disjoint/invalid queries, query errors, overflow, pending/queued remainder, duplicate/unassociated samples and invalid phases are all zero. Consequently the observed distribution difference is not explained by selective loss of slow frames.

Source review found no pooling or percentile error affecting this dataset. Percentiles operate on concatenated frame values rather than averaging run percentiles. Per-run summary statistics, timestamp conversion and phase sums, raw-to-frame associations, and telemetry identities are checked; repeat geometry equivalence is scoped to the same content. Paced runs are kept in another family. Full case statistics and raw evidence remain available; no trimming is applied. The `cpu_ms` work measurement includes Present and excludes explicit diagnostic/pacing waits; it must not be described as pure CPU computation time. GPU timestamp elapsed time likewise is not a physical GPU utilization measurement.

**The apparent pooled P95 improvement is confounded by a presentation/scheduling regime change.** Every view in `before-repeat-2` has GPU median around 4.159–4.165 ms and Present median 2.746–2.932 ms. Other before repeats and the after repeats generally operate around 1–1.6 ms GPU median. All summary files still specify presented mode, vsync off and cap zero. The association with Present is visible in the evidence; the exact driver/compositor cause is not established. Keep this repeat in reported results, but do not attribute the reduction from approximately 4.20 ms pooled before-P95 to authored-content optimization.

Across views the pooled GPU median increases by approximately 0.005–0.200 ms (0.34–15.82%); CPU work medians increase approximately 0.110–0.191 ms. These remain descriptive comparisons with the above run-regime caveat, not isolated causal costs. Color submissions increase by 6–21 calls and 33,084–58,890 triangles depending on view. These intentional content changes are not rejected as a validation mismatch.

Tails are preserved: before has 2,805/16,200 samples at or above 4.16 ms, after has 9/16,200. Before maximum is 11.000832 ms; after maximum is 12.457984 ms. Before has one sample at or above 8.33 ms, after has two. Thus a lower pooled P95 does not mean all outliers disappeared. Separate controlled offscreen measurements are pending and must not be pooled with presented runs.

Direct inspection of `build/realism-v3/ctest-debug-final.log` and `ctest-release-final.log` confirms both record 51/51 passing tests: Debug 87.64 seconds, Release 18.87 seconds. This reviewer did not execute those tests. The parent reports zero D3D11 messages in four world and two library Debug capture runs; this pass did not independently enumerate their logs. The legacy bridge's seven unsupported MTL property categories remain explicit warnings and are not described as a warning-free global asset library.
