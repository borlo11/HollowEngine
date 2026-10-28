# Hollow Engine / Ash Valley — milestone progress

## Verified cycle: Ash Valley 1.02-dev — 2026-10-22

Verified starting point: **Ash Valley 1.01-dev / Hollow Engine 1.01**. The game marker is now
**Ash Valley 1.02-dev** after content verification; engine capabilities remain unchanged. Engine 1.01 is retained;
no renderer version bump is claimed merely for new scene content. Save format remains **1**.
The branch and pre-existing local changes are preserved; no commit or push is part of the cycle.

The actual previous overhaul already delivered terrain patches, aligned creek/banks, corrected
low crowns/Far tree apexes, five species with three LODs, alpha-cutout shadow/color paths,
hemisphere ambient, animated water, frustum culling, renderer counters and asynchronous GPU
profiling. Golden-hour settings and approved terrain/tree geometry are frozen in this cycle.
The playable area remains **120×156 m**, with the same 27 town sites and five original objectives.

Baseline validation: **43/43 CTest suites Debug and Release**, **45.76 s / 11.77 s**,
`build/overhaul-final-{debug,release}-tests.log`. Previous 1080p captures:
`build/overhaul-third-captures/`; nine-view/quality benchmark cases:
`build/overhaul-final-benchmark/`. High means CPU/GPU in ms: Main Street **1.649/1.633**,
elevated **1.423/1.417**, river **1.412/1.409** on the recorded GTX 1080 Ti / Ryzen 7 9800X3D.
Those samples are not a world-wide frame-rate guarantee.

Implemented and verified in Debug/Release: five closed residential annexes (three roof silhouettes,
geometric clapboard/recessed glazing), eight road signs, five side fences, six asphalt repairs,
seven gravel aprons, three original window displays and 35 fence-foot grass clumps. A real
map is generated from all 27 sites/five roads and reuses the existing Blender frame/roof;
front-only E interaction within 2.8m provides 12-second directions without changing quest/save.
No new Blender execution is claimed. NeighborhoodGeometry/StreetDetailGeometry/TownDetailPlan
add five meaningful CPU cases each, passing locally; **46 total CTest suites are registered**.
The runtime adds map proximity/back-side/collision/save coverage, passing in both configurations.

<!-- RELEASE_102_VALIDATED_2026_10_22 -->
Final **Debug/Release builds have zero warnings; 46/46 suites pass in both**, **60.42 / 13.39 s**.
Ash Valley Debug/Release and HollowGame Release each complete 120 smoke frames, exit 0.
Thirteen final 1080p GPU captures were inspected, preserving seven baseline cameras. Debug layer
is available in the Debug capture audit: initialization + 13 views, 14 checks, zero warnings/errors.
Release benchmark has no debug layer; no diagnostics claim is made for that run.

Corrected shared clapboard course alignment, recessed skin against trim z-fighting, shop-panel
aspect ratio and pole/collider alignment. Added siding regression brings new CPU cases to 16.
High CPU/GPU means (ms): Main **1.659/1.578**, elevated **1.696/1.653**, river **1.534/1.436**.
Maximum measured High mean increase: **+0.273 CPU / +0.237 GPU ms**, elevated; its GPU p95 increases
by **0.934 ms**. Up to +50 color/+69 shadow draws in High views buys visible scene detail;
these sampled comparisons do not establish a world-wide absence of performance regression.

Final evidence: [Docs/VisualMilestone1.02/](Docs/VisualMilestone1.02/),
[report](Docs/VISUAL_MILESTONE_1.02.md), [changelog](CHANGELOG.md).
`preservation-check.json` verifies six frozen game sources and 121 Engine files unchanged.
Engine remains 1.01; no commit/push. Residuals: thin siding-edge aliasing at oblique angles
(shadow contribution not isolated), empty interiors, no NPC/traffic,
audio/HUD/puzzle work, and unprofiled VRAM/per-frame allocations.

## Historical records

Everything below records its own earlier local source state. In particular 36/36 tests,
32/384-byte material/frame buffers and descriptions of missing LOD/cutout are superseded by
the baseline above. Current buffers are **64/416 bytes**, post-process **32 bytes**.

# Historical Hollow Engine milestone progress

Current versions: **Ash Valley 1.01 (in sviluppo)** and **Hollow Engine 1.01 (in sviluppo)**.
This continues the historical `1.00 → 1.01` display convention (CMake `1.1.0`); it is not a
stability/completion claim. Save format remains version 1. See `VERSIONE.md` for the short status.

## Historical town expansion and graphics pass — 2026-10-22

Contemporary West Virginia remains the approved direction. The playable rectangle grows from
36×90 to **120×156 metres** (X −60..60, Z −38..118), shared by collision boundaries and save-pose
validation. `Game/TownPlan.cpp` defines **27 additional buildings**, including **17 houses**
(3 Maple Street, 7 Riverbend, 7 Cedar Lane), 4 stores, 1 diner, 3 garage/service buildings and
2 civic buildings. Five roads, pavements, door access paths, street markings and two additional
creek bridges expand the existing route and original bridge. The new bridges are 9.4 metres wide,
keeping both roadway and pavement routes traversable. District names appear in the title.

Five new original Blender props — pickup truck, fuel pump, bench, trash bin and diner sign —
are imported through the OBJ/MTL pipeline and placed in the real scene, alongside the existing
ranger noticeboard. Editable source: `ArtSource/AshValley/town_props.blend`; reproducible generator:
`Tools/Blender/generate_town_props.py`. Vehicles remain static scenery.

Five new opaque 1024×1024 town albedos and thirteen 1024×1024 tangent-space normal maps complement
the eight existing 512×512 nature albedos. New building shells and roofs use metre-based UVs to
retain consistent detail density across object scales. Hollow Engine accepts optional `normalMap` and
`normalStrength` parameters after the original `CreateMaterial` arguments. Maps are linear data;
the shader derives tangent frames from position/UV gradients with mirrored and degenerate UV
handling. No map/zero strength preserves the existing path; shadow casting remains geometry-only.
Material `b1` remains **32 bytes**, frame `b2` **384 bytes**, post-process `b0` is now 32 bytes.
FXAA is opt-in and defaults off in the engine; **Ash Valley enables it** through the appended
`PostProcessSettings::antiAliasing` flag, preserving old aggregate initializers.

<!-- TOWN_VERIFIED_2026_10_22 -->
Final source verification: **Debug/Release builds succeeded without warnings; all 36/36 CTest
suites passed in both**, taking **41.39 s Debug** and **9.84 s Release**. Coverage includes
NormalMapRender (9 GPU cases), AntiAliasRender (4 GPU cases), TownGeometry (6 cases), TownPlan
(2 cases) and AshValleyRuntime (7 cases). Production controller checks cover all five original
objectives, Main Street, both bridge roadways and four pavement approaches, a shop doorway,
remote/boundary/creek-bed saves. Ash Valley Debug/Release and HollowGame Release each completed
two smoke-test frames from the parent directory with exit code 0.

Source verification logs: [Debug build](build/town-debug-build.log),
[Debug tests](build/town-debug-tests.log), [Release build](build/town-release-build.log),
[Release tests](build/town-release-tests.log); smoke logs:
`build/town-smoke-{debug,release,engine}.log`.
Final GPU readbacks were visually inspected: [Main Street](Docs/AshValley-town-main-street.png),
[panorama](Docs/AshValley-town-panorama.png), [outpost](Docs/AshValley-town-outpost.png),
[bridge](Docs/AshValley-town-bridge.png), [valley](Docs/AshValley-town.png).
The panorama uses an elevated verification camera, not player flight. Historical results below
apply to their own source state.

This is still a stylized art pass, below the naturalistic reference. Full PBR, LOD/culling,
alpha-cutout foliage, furnished interiors, NPCs and traffic remain absent. Gameplay still needs
HUD/inventory, actual puzzle mechanics, audio and usable exploration tools. Pre-existing engine
issues described in `STATO_PROGETTO.md` remain open. No commit is part of this increment.

## Historical first visual environment pass — 2026-10-22

The current art direction is contemporary rural West Virginia, informed by the author's landscape
reference. See `ART_DIRECTION.md` and the first section of `STATO_PROGETTO.md` for authoritative status.
Delivered real scenery meshes/materials, rolling outer terrain, creek/bridge separation, broadleaf
foliage, understory, rural buildings, a Blender-authored imported ranger noticeboard, and opt-in
sky/fog renderer passes. FrameConstants is now 384 bytes; older byte sizes below are historical.
Both Debug and Release builds succeeded without warnings; all 32 CTest suites passed on final
sources (21.50 s Debug, 5.52 s Release). Runtime has five integration cases including all objectives,
doorway traversal, lower creek-bed save/load, and actual imported Blender mesh submission.
GPU captures were visually inspected and saved in `Docs/AshValley-west-virginia*.png`.
This remains a first art pass with visible stylization, not the finished reference-quality scene.
Pre-existing physics filter/sensor, animation, audio and editor limits remain unchanged.

## Historical playable runtime resumption — 2026-10-22

The earlier sections below are a historical session log. Their "1.00" labels and broad milestone
claims are not a certificate that Ash Valley or every subsystem was complete. At the beginning
of this resumption, both executables constructed `HollowGame`: `ValleyWorld` was linked but never
used by the runtime, and the supposed game was still the crate/free-camera demonstration.

This increment delivers a separate `AshValleyGame` runtime with a five-stop authored blockout,
kinematic first-person movement, gravity/jump/solid collisions, interpolated camera presentation,
ordered proximity interactions and inventory/world flags. F5/F9 now write and restore the live
game from a versioned disk save, including authoritative player pose. The missing Saves directory
is created; corrupt/off-map saves preserve the live game; legitimate saves at the physical map
boundary load successfully. `HollowGame` remains available as the original engine demonstration.

Fixed the known fullscreen post-process UV defect: the optional pass samples the entire upright
frame. GPU regressions compare every pixel, non-default exposure/contrast, toggling and odd resize.
At that point post-process remained optional and off by default in the game. The current town
pass above enables identity tone controls with FXAA for Ash Valley.

Verification actually run on the final sources:
- Debug and Release builds: successful; no warnings in either build log.
- Debug CTest: 27/27 passed, 19.48 seconds.
- Release CTest: 27/27 passed, 4.63 seconds.
- Added `Hollow.PlayerControllerTests` (9 cases) and `Hollow.AshValleyRuntimeTests` (3 cases);
  expanded `Hollow.AshValleyGameTests` to 11 cases and `Hollow.PostProcessTests` to 5 cases.
- Runtime integration walks the entire route using the production controller and colliders,
  completes all objectives, saves/loads actual player and inventory state, presents a D3D11 frame
  and checks GPU diagnostics. It also covers boundary saves and rejected malformed/off-map loads.
- A real GPU readback of the valley was saved and visually inspected:
  `Docs/AshValley-playable-blockout.png`. This is a blockout, not final art.
- Original local source snapshot, including untracked files, is in the sibling `Backups/` folder.
  Existing branch and uncommitted work are preserved.
- Executable smoke runs from the parent working directory: AshValley Debug, AshValley Release
  and HollowGame Release each rendered two frames and exited successfully.

The actual next work is documented in `STATO_PROGETTO.md`. In particular, sensor/filter consistency
through static sweeps and impulse solving, animation rotation evaluation and the declared-only
raycast API remain engine issues. The playable prototype uses ordinary solid colliders and does
not depend on those unfinished features. Audio, GPU skinning, terrain heightfields and an editor
UI are still absent. In-game HUD/inventory, genuine puzzle mechanics and finished world assets
are future gameplay work.

## Historical log (superseded by the status above)

## Completed in this session
- 0.18: cached hierarchical world transforms with recursive dirty invalidation; regression coverage for local and ancestor changes.
- 0.19: deterministic Scene queries by layer, tag, name, and active hierarchy state; metadata accessors and tests.
- 0.20-0.25 foundation: CPU `RenderQueue` submission stage with stable material/mesh ordering and batch statistics; CMake registration and test suite.
- Collision filtering foundation: `CollisionFilter`, body/static filter storage, runtime filter mutation API, and solver-side pair filtering.

## Current version marker
- Project and engine version: 1.00.
- 0.48–0.50: final version markers, changelog, profiling/configuration APIs, and final verification preparation.
- 0.26–0.40: validated animation CPU data/evaluator, collision filtering, sensor contacts, contact event stream, and kinematic controller API.
- 0.41–0.47: runtime configuration parser and lightweight frame profiler APIs.
- Branch: `hollow-0.13-0.17`.

## Verification actually run
- Debug build with CMake preset `vs2026-debug`.
- Debug CTest at that time: 19/19 passed (superseded: 25 suites are registered now, see below).
- FXC shader compilation completed during builds.

## Next milestone
- 0.51: runtime lifecycle consolidation, configuration bootstrap, safe quit request, and corrected cached-transform documentation.

## 0.51 delivered in current session
- Added `Application(Logger&, RuntimeConfig)` startup path.
- Added idempotent `RequestQuit`/`QuitRequested` state consumed by the main loop.
- Corrected Scene cached-transform contract documentation.
- Added runtime configuration parser coverage for dimensions, vsync, clear color, unknown keys and invalid values.

## 0.52–0.60 groundwork delivered in current session
- Added typed `RuntimeEventBus` with token unsubscribe and snapshot-safe publish iteration.
- Added `InputActionMap` pressed/held/released state layer over SDL keyboard polling.
- Both remain header-only CPU facilities and are ready for runtime/game integration without replacing existing callbacks.

## 0.61–0.70 groundwork delivered in current session
- Added versioned-in-memory `AssetManifest` with dependency entries, duplicate detection, parse/save round-trip and tests.
- Connected the existing `RenderQueue` to `HollowGame::PrepareFrame`, so normal runtime frames now pass through the submission stage before D3D11 rendering.
- AssetManager remains the authoritative GPU cache; no unsafe background GPU upload was introduced.

## 0.71–1.00 status
- 0.71–0.84: the AshValley executable target, five-zone state model, deterministic objective/inventory progression and save/load serialization are integrated in the game module.
- 0.85–0.92: runtime configuration bootstrap, VSync control, command-line smoke/export modes, asset polling and the Ash Valley game test suite are wired into the executable/build.
- 0.93–1.00: release metadata is aligned to 1.00; Debug build and 25-suite CTest verification pass in the current working tree.
- Audio, GPU skinning, terrain heightfields and full editor UI remain outside the implemented D3D11 scope; no CPU-only placeholder is presented as those features.
- Implemented and wired the real D3D11 instancing path: RenderQueue batches mesh/material-compatible indexed items, D3D11Renderer uploads per-instance world/WVP/normal data to a dynamic buffer, binds the instanced input layout/shader, and calls DrawIndexedInstanced; unit batches and non-indexed meshes use the existing fallback.
- Directional shadow mapping is completed end to end; details, tests and limits in the section "Directional shadow mapping" below.
- Added a real post-process path: scene color is rendered to an intermediate RTV/SRV, then a fullscreen-triangle FXC shader applies configurable exposure/contrast and writes to the swap-chain back buffer; resize recreates the intermediate resources and disabling/failure keeps the direct path.
- Added `PostProcessTests`. The fullscreen-triangle UV defect reported at that time was fixed and covered by GPU pixel regressions on 2026-10-22; see the current status above.

## Directional shadow mapping (completed and verified)
Runtime path actually executed: `Application::RunLoop` -> `D3D11Renderer::RenderFrame` -> `PrepareFrameConstants` (`BuildFrameConstants` + `ApplyDirectionalShadow`) -> `DrawFrame`.
- Matrix: `BuildDirectionalShadowMatrix(lightDirection, frame, maxDistance, resolution)` fits an orthographic light volume to the camera of the frame (position and view direction from the view matrix; field of view, aspect, near and far from the perspective projection): bounding sphere of the frustum slice [near, min(far, maxDistance)], centre snapped to whole texels, radius padded by 2/resolution, depth range 3 radii. Same row-vector, left-handed, z in [0, 1] convention as the rest of the renderer. The light direction is normalized in double like the lighting; light volumes that cannot be represented in floats are refused with InvalidArgument (no DirectXMath assert).
- Constants: `FrameConstants` (b2, 240 bytes) carries `shadowViewProjection` and `shadowParams` (enabled flag, bias in depth units, texel size in world and UV units); b3 carries the light matrix to the shadow vertex shaders. Zero (no shadow) whenever the frame has no shadow map.
- `DrawFrame`: builds the draw groups once, uploads all instance data with one Map, then (if shadowed) `RenderShadowPass`, then the color pass, then the optional post-process.
- Shadow pass: unbinds PS t1, binds only the shadow DSV (D24_UNORM_S8_UINT view of a 2048x2048 R24G8_TYPELESS texture), 2048 viewport, clear, rasterizer with back-face culling, DepthBias 1000, slope bias 1.5 and depth clamp (DepthClipEnable FALSE), no pixel shader. Shaders really used: `ShadowInstancedVertex.hlsl` with `DrawIndexedInstanced` for every indexed run of >= 2 items with the same mesh and material (world from INSTANCE_WORLD of the shared instance buffer, per-group byte offset); `ShadowVertex.hlsl` with `DrawIndexed` / `Draw` for single items and non-indexed meshes (world from b0).
- Color pass: every state is set explicitly (RTV/DSV, viewport, depth and rasterizer state, shaders, input layouts, b0/b1/b2, t1 = shadow SRV only when the shadow pass ran, s1 = comparison sampler, which belongs to the color pipeline and exists even without shadow resources). An RAII guard clears t1 at the end of `DrawFrame`, exceptions included. The renderer uses no blend state.
- Pixel shader (`ColoredPixel.hlsl`, `ShadowVisibility`): normal offset (up to 1.5 texels) plus constant bias, 3x3 PCF over a bilinear comparison sampler, applied only to the diffuse and specular of light 0.
- Fallback without shadows (no error): shadows disabled, no directional light, projection not left-handed perspective, maxDistance not past the near plane, unrepresentable light volume, shadow resources not created (warning logged). Invalid matrices or lights still reject the whole frame with std::invalid_argument, as before.
- Game: `HollowGame` enables shadows with maxDistance 40.

Verification actually run (Debug, preset `vs2026-debug`, Windows 11, MSVC, GTX 1080 Ti with the D3D11 debug layer):
- `cmake --build --preset vs2026-debug --parallel 4`: success, no warnings; FXC compiled every shader with /WX.
- `ctest --preset vs2026-debug --output-on-failure`: 25/25 passed on the final sources (fresh rebuild after the last edit).
- `Hollow.LightingMathTests` 34 tests (shadow matrix coverage of the frustum slice, depth linearity, texel size, texel snapping, light directions along the axes and of any length, extreme cameras, narrow field of view, constants packing with non-default settings, deterministic fallbacks, validation, HLSL/C++ layout cross-check).
- `Hollow.ShadowRenderTests` 17 GPU tests through the production draw path: shadow map read back (casters at their own depth, instanced batches and single draws give bit-identical maps and frames, non-indexed meshes cast and are never instanced), lit pixels compared with the independent lighting oracle (ambient only in the shadow, full sun outside, fill light and ambient never shadowed, the highlight of the shadowed light removed), PCF edge, no acne with a grazing sun, tall caster beyond the near plane (depth clamp), surfaces beyond the depth range lit, depth bias setting observed (0.3 shadowed, 0.9 detached), no depth pass and identical pixels when shadows are off/unavailable/unusable, no bound shadow SRV and correct RTV/DSV/viewport after every frame, no D3D11 debug-layer message (shadowed frames, fallback without resources, resize), at least one frame presented through the public `RenderFrame`.
- Before this work the working tree failed `Hollow.LightingMathTests`, `Hollow.LightingRenderTests` (19 of 29) and `Hollow.ModelRenderTests` (2 of 19): the partial shadow code sampled an unbound map through an identity matrix. All three pass now.
- Mutation testing of the shadow path (one defect at a time, rebuild and rerun, sources restored byte for byte): 51 distinct mutants in renderer, shaders and matrix code; all killed except two judged equivalent (swapping tanX/tanY, whose squared sum is all that is used; removing the explicit inside-map test, made redundant by the border sampler and D3D's clamping of the comparison value) and one partial (removing only the lateral part of the float-representability guard).
- Independent review (four lenses, findings checked by skeptics): fixed findings were the null comparison sampler without shadow resources, casters clipped by the light near plane, the instance-buffer growth on failure, light directions shorter than 1e-6 or longer than 1.8e19, DirectXMath asserts for extreme cameras, a vacuous RenderFrame check, untested specular shadowing and settings, and several wrong sentences in the docs.
- Real runs of the demo: `build/vs2026/bin/Debug/HollowGame.exe` (debug layer enabled, log line "Directional shadow map created: 2048 x 2048") captured with PrintWindow after 3 and 5.5 s, once before and once after the review fixes; the captures show soft shadows of the crates and platforms on the ground and on the platforms, falling away from the sun. This is a visual inspection of a few frames, not a measured comparison (the measured checks are the GPU tests above).
- Not run for this feature: Release build and Release CTest (left for the final campaign, as agreed).

Open limits: one shadow-casting light and one 2048 map (no cascades), all items are casters (no opt-out, no alpha test), back-face culling in the depth pass, shadows end at the bounding sphere of the slice, the far plane is recovered from a float matrix entry, the debug-layer checks only bite where the D3D11 debug layer is installed.

## Verification for release campaign
- Debug build: passed with FXC shader compilation.
- Debug CTest: 25/25 passed, including `Hollow.AshValleyGameTests`.
- AshValley smoke run: `build/vs2026/bin/Debug/AshValley.exe --smoke-test --frames 2 --export-assets` completed with clean D3D11/SDL3 shutdown.
- Release build and Release CTest remain the final environment-dependent verification step.

## Important state
- Existing local 0.13-0.17 changes were preserved.
- No commit, reset, clean, stash, branch switch, or push was performed.
