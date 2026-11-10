# Ash Valley — Unreal Engine 5.9 prototype

> This is a **separate experimental UE project**. Do not replace or convert HollowEngine. UE 5.9 MegaJam Preview (9 Nov 2026) is experimental; do not treat it as a shipping baseline.

## Why this exists
Prototype an **80 × 80 m** Main Street → mixed Appalachian forest → Hollow Creek bridge playable slice to determine whether UE provides materially better visual quality, iteration speed and stable performance than the original C++20/SDL3/D3D11 HollowEngine.

## Baseline and source of truth
- Source branch: `collaboration/hollow-0.13-0.17-blob`, commit `09a09d5433e5841f4e51df123a8675070595390a`. This GitHub snapshot reflects **October 2026**, not necessarily the newest uncommitted local changes. Before importing, reconcile with the user's current local worktree and back it up.
- Original source code: `Game/TownPlan.cpp`, `Game/VegetationPlan.cpp`, `Game/AshValleyWorld.cpp`, `Game/ValleyLandscape.cpp`, `Game/VisualSettings.cpp`, `Game/PlayerController.cpp`. Never guess building locations, dimensions, axes, or quest logic; extract them.
- Existing meshes/material sources: `ArtSource/AshValley/*.blend`, `Assets/Models/AshValley/**/*.obj`, `Assets/Textures/AshValley/**`; see `Assets/README.md` and `THIRD_PARTY_NOTICES.md`.
- Artistic direction: `ART_DIRECTION.md`; contemporary West Virginia, muted Appalachian realism, naturally warm golden hour, not horror. Preserve the identity of Main Street, Riverbend, Cedar Lane, Hollow Creek, bridges and narrative landmarks.
- Original contains procedural C++ geometry that **cannot** be migrated merely by importing OBJ files. Export or reconstruct that geometry separately.

## Open locally
1. Install **Unreal Engine 5.9 MegaJam Preview** from Epic Games Launcher. This project references EngineAssociation `5.9`; if your installation registers a different identifier, select that installation using the Unreal Engine version selector. Keep the original project untouched.
2. Open `Unreal/AshValleyUE59/AshValleyUE59.uproject`. It is a deliberately empty Blueprint project; **no playable map, assets, or migration has yet been created**.
3. Verify Edit → Plugins: `Unreal MCP`, `All Toolsets`, `Python Editor Script Plugin` and `PCG` enabled; restart. Unreal MCP server should auto-start at `http://127.0.0.1:8000/mcp`.
4. Fastest agent setup (Claude Code): install official ACP adapter `npm.cmd install -g @agentclientprotocol/claude-agent-acp`; restart editor; Window → Unreal Assistant; Edit → Editor Preferences → Unreal Assistant → External Agent: Claude Code → Use External Agent; approve.
   - Alternative CLI: Editor Preferences → Agentic Workflows → Model Context Protocol → Client Selection: Claude Code → Generate Client Config; run `claude` from the folder with the generated `.mcp.json`.
   - The server has **no authentication**; leave it bound to localhost only, do not expose port 8000 on the network, and don't trust arbitrary local browser pages/scripts while connected.
5. Run `python Unreal/Tools/inventory_assets.py` from repository root for a source inventory. This script only reads assets and writes an ignored JSON report; it imports nothing into Unreal.
6. Give your connected agent the contents of `Unreal/AGENT_FIRST_PASS.md` and let it create the first scene, **inside Unreal**, using MCP tools.

## Prototype target / acceptance
- `/Game/Maps/L_AshValley_Slice` exists, saves and opens without errors; editor Play-In-Editor works.
- Character can walk from Main Street to a forest edge and a bridge, with collision, ground contact and usable controls.
- At least 3 real source-asset families have been imported and inspected (e.g. store, bridge, props/foliage). Materials and scale are visually checked. Measure the 180 cm character against a door; original geometry uses meters, Unreal uses centimeters.
- Real reference-matched screenshots: Main Street, bridge, forest path, overhead. No fabricated screenshot or FPS claims.
- Test 1920×1080 on **GTX 1080 Ti / Ryzen 7 9800X3D / 32 GB**. Do not require hardware RT; benchmark default renderer, then optional software Lumen. Record actual FPS, GPU frame time, scalability and crashes.
- Compare with HollowEngine. Decide whether to port production only after quality, time-to-iterate, and performance are demonstrated.

## Constraints
- UE5.9 Preview contains known editor/MCP issues. If MCP shows no editor tools, enable **All Toolsets** (the plugin can be off in new projects). Avoid scripted Blueprint-root swaps and destructive unreviewed bulk edits.
- Save before and after each MCP batch; serialize Unreal MCP calls; checkpoint after each successful slice.
- No purchases or paid Fab assets without approval; verify every asset license in `THIRD_PARTY_NOTICES.md`.
- No bulk replacement of the original C++ game, no checkout/reset/clean of active HollowEngine worktrees.
- Do not exaggerate the prototype: no claim of AAA quality until judged from **actual captures**.

## Official documentation
- https://dev.epicgames.com/documentation/unreal-engine/unreal-mcp-in-unreal-editor
- https://dev.epicgames.com/documentation/unreal-engine/run-external-ai-agents-in-the-unreal-assistant-panel-in-unreal-engine
- https://forums.unrealengine.com/t/unreal-engine-5-9-megajam-preview/2852840
