# Secondary integration and evidence review — 2026-10-23

**Result:** no material remaining integration defect identified in the reviewed profiler, benchmark, calibration or OBJ warning corrections. This is a code/data review by the GPU profiling specialist, not external artistic approval. No source changes or additional GPU workloads were performed during this review.

## Preservation and scope

- Independently compared all **435 baseline manifest entries** with the verified backup archive: every archived SHA-256 matches the manifest; no baseline file is missing from the working tree.
- Eighteen baseline source/asset/test files differ: the five corrected OBJs and two asset manifests, three Blender exporters, profiler/renderer instrumentation, and test/QA integration. This count excludes the documentation updates added during final delivery. New files add tests, calibration, measurement analysis and evidence packaging.
- All baseline `Game/` sources, shaders, textures, lighting, terrain, vegetation, collision/gameplay/save sources and version declarations remain byte-identical. Displayed versions remain **Ash Valley 1.02-dev / Hollow Engine 1.01**. “1.04” names this investigation/package; no release promotion occurred.
- Branch remains `hollow-0.13-0.17`, HEAD `56c8b6bcf2391f6c0c1e34959f1181c8bca60b85`.
- For every corrected OBJ, independently confirmed that original position records, normal records and MTL bytes are unchanged. The production-parser regression suite verifies warning-free imports, original rendered triangle counts, materials, components and bounds. Export finalization addresses serialized degenerates/missing UVs without weakening importer diagnostics.

## Profiler and measurement integrity

Reviewed completion retention, slot reuse, timestamp/disjoint decoding, failure handling, source frame IDs, phase boundaries, queue overflow/backpressure reporting and enabled-session lifecycle. The harness consumes every completion, joins samples to their originating CPU records, excludes warmup by ID, drains the tail without requiring another frame, checks the actual 1080p viewport and rejects unresolved query/error outcomes. Production timestamp boundaries still finish before `Present`; rendering passes are unchanged.

Independently audited **all 99 cases**: 59,400 measured CPU records and 53,207 associated GPU samples. All **64,790 raw completions including warmup** have unique per-case IDs, monotonic timestamps and frequency **1,000,000,000 Hz**. Their raw tick conversion reproduces exported GPU milliseconds. Nonempty draw/triangle counts match exactly for each camera/quality across the new modes and repeats. No query errors, disjoint/invalid samples, overflow, pending/queued leftovers, duplicate samples or association errors were found.

The **6,193 missing measured samples** occur exclusively in unpaced offscreen runs and are accounted for by six-slot query backpressure. Those partial runs must remain diagnostic evidence, not the canonical performance distribution. Presented, serialized and paced runs retain all 600 requested samples per case.

## Interpretation and remaining limits

VSync-on reproduces roughly **4.16 ms elapsed GPU intervals** with the same geometry that measures approximately **1.24–1.36 ms median** in the VSync-off presented repetitions. The standalone calibration independently demonstrates the distinction: 120/120 valid samples per mode; GPU medians are **0.032 ms without sleep, 4.572 ms with a measured 4.484 ms CPU sleep inside the timestamp interval, and 0.060 ms with a measured 4.455 ms sleep outside it**. No draw/shader workload or swap chain is involved.

Consequently `gpu_ms` is an **elapsed GPU timeline interval**, which can include idle/submission gaps; it is not physical GPU busy time. Present CPU wait overlaps other work and must not be subtracted from GPU time. The precise cause of the historical VSync-off 4.16 ms plateau remains unisolated. Clock changes, cold-run behavior and P95 variation remain visible; neither universal timing stability nor a rendering speedup over the old profiler is established.

## Validation logs inspected

- Final complete Debug/Release CTest (`debug-ctest-final.log` / `release-ctest-final.log`): **49/49 passed**, respectively **59.16 s / 14.82 s**. Earlier complete runs also passed and remain preserved as historical logs.
- Final Debug/Release build logs: no compiler/linker warnings or errors found; both include the standalone calibration target.
- Ash Valley Debug/Release and HollowGame Release smoke logs: clean shutdowns, no warning/error entries. The root execution record reports 120-frame invocations and exit code 0; the application logs themselves do not print the requested frame count.
- Final 13-capture Debug audit and serialized Debug profiling audit: debug layer available, **zero D3D11 warning/error messages**; the latter retains all **120/120** measured samples with no pending queries.

Evidence reviewed under `build/gpu-qa-investigation/`, with reconciled distributions in `profiling/all-results.csv`. No artistic acceptance decision is made by this review.
