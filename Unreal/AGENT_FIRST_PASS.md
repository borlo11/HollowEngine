# Agent task — Ash Valley UE5.9 First Playable Slice

You are operating on the separate `Unreal/AshValleyUE59` project. Build and verify a real playable UE5.9 preview slice, not a plan-only response.

## Non-negotiable safety
- Do not touch, clean, reset, rebase, overwrite or delete the original HollowEngine source/worktrees. Do not delete source art or save files.
- Start with read-only inspection and print a concise source/asset coverage table. Local newest changes may differ from the GitHub snapshot.
- Use Unreal MCP tool discovery; **do not invent tool names**. If AllToolsets unavailable, stop editor operations and report how to enable it.
- One MCP editor tool call at a time, with save/checkpoints. Avoid known Preview operations that crash (e.g. scripted Blueprint root swaps).
- No paid downloads, purchases, distribution or license violations.
- Do not claim screenshots, performance metrics or tests unless actually run.

## 1. Inspect the real world
- Read `ART_DIRECTION.md`, `Assets/README.md`, `THIRD_PARTY_NOTICES.md`.
- Inspect `Game/TownPlan.cpp`, `Game/TownPlan.h`, `Game/ValleyLandscape.cpp`, `Game/VegetationPlan.cpp`, `Game/AshValleyWorld.cpp`, `Game/VisualSettings.cpp` and relevant actual local additions.
- Identify a connected Main Street–forest–bridge subarea of ~80×80 m. Use the real world placement; do not invent street/bridge/building coordinates.
- Inventory real OBJ/MTL, textures and .blend files; trace which C++ procedural geometry must be rebuilt.
- Make an explicit conversion plan: HollowEngine meters → Unreal cm, axes and pivots checked empirically on import, texture sRGB and normal map linear, foliage alpha masking/two-sided, PBR approximations disclosed.

## 2. Create the actual Unreal map
- Use the MCP toolsets / Unreal Python (when verified) to create `/Game/Maps/L_AshValley_Slice` and a minimal prototype player start / controller.
- Set up terrain and stream/creek/bridge route at source-compatible scale. For unexportable geometry make labeled placeholders only, then replace before visual evaluation.
- Bring in available original models from `ArtSource` / `Assets`; when conversion from Blender/OBJ is required, automate locally with Blender while keeping raw originals unchanged.
- Make a small readable contemporary Appalachian Main Street, damp mixed-species forest edge, constrained atmospheric fog and authentic warm/cool lighting. Avoid generic game-template look, excessive bloom/saturation or orange cast.
- Populate only the slice. Do not attempt 27 buildings, full forest, NPCs or quests yet.
- Configure input (WASD, mouse look, space) and basic collision. Test Play-In-Editor, not just editor viewport.

## 3. Validate visually and technically
- Save a checkpoint and capture four **actual** 1920×1080 frames: Main Street, forest trail, bridge and aerial.
- Check real-world scale, normal directions, masked foliage, shadows, missing materials, collisions, ground contact and repetition.
- Record GPU hardware, target RHI, rendering features, scalability, actual average/1% low FPS if measured and GPU frame time. Run on GTX 1080 Ti if available. Hardware ray tracing is not available on that GPU; test software-only settings as optional.
- Compare actual frames with HollowEngine reference shots from `Docs/VisualMilestone1.02/` using similar angles, lighting and coverage; note source reference age.
- Deliver a brief `Unreal/PROTOTYPE_REPORT.md` with what is built, what is missing, exact files, proof links and next 3 changes. A dry run or setup-only action is not a completed playable slice.

## Success = editor opens + map exists + player can traverse real visible world + 4 captures + verified performance data. No silent fallback to a decorative empty level.
