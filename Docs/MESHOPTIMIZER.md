# meshoptimizer in Hollow Engine

Hollow uses the native C++ meshoptimizer library in its CPU-side OBJ import path. It is not a
Claude/OpenCode skill and it does not add a Godot dependency.

`LoadModelData` validates each OBJ part, optimizes it independently, and then computes its bounds.
The existing `AssetManager::LoadModel` therefore uploads optimized vertex/index data to D3D11.
Material assignments and part order stay the same. `ParseObj` remains a format parser and keeps
its original ordering. Procedural game meshes are unchanged; tools can explicitly call
`OptimizeMeshData` before upload when their draw ranges permit triangle reordering.

The pass merges byte-identical complete vertices, improves vertex-cache locality and optimizes
vertex fetch/removes unused vertices. It preserves every referenced position, color, UV, normal,
triangle orientation and duplicate triangle. It can reorder triangles and vertices. UV seams and
hard edges remain distinct. No lossy operation or unsupported asset format is introduced: the GPU
still receives `ColoredVertex` (48 bytes) and 32-bit indices, and the loader still accepts OBJ/MTL.
No LOD, quantization, mesh compression, glTF extension, overdraw pass or GPU speedup is promised.

For a CPU tool that needs the parser's original triangle order:

```cpp
hollow::ModelLoadOptions options;
options.optimizeMeshes = false;
auto model = hollow::LoadModelData(resolver, objPath, options);
```

Optimization runs once during model loading, before GPU upload and before the existing model
cache retains the result. It adds temporary CPU memory and import time; compare representative
assets before expanding its use to procedural geometry. Order-dependent draws must opt out.
The current OBJ materials are rendered opaque. Future transparency support must revisit this
default before reusing the pass for blended surfaces.

## Dependency and license

Source: https://github.com/zeux/meshoptimizer/tree/v1.3

Tag `v1.3`, commit `9e1f07b159d3cb777f1c67ed31fc11fd117986f4`, MIT license. The vendored source,
original license and provenance are in `ThirdParty/meshoptimizer`. No global package install or
network fetch is needed for meshoptimizer. SDL's pre-existing CMake download is independent.
`THIRD_PARTY_NOTICES.md` is copied beside the runtime executables by `HollowAssets`.

## Verification

Use the existing CMake presets (`vs2026` or `vs2022`):

```text
cmake --preset vs2026
cmake --build --preset vs2026-debug --target HollowMeshOptimizerTests HollowMeshTests HollowModelRenderTests
ctest --preset vs2026-debug -R "Hollow\.(MeshOptimizerTests|MeshTests|ModelRenderTests)$"
```

To validate a real Blender OBJ export without copying it into the repository, run
`<build>/bin/Debug/HollowMeshOptimizerTests.exe --import "C:/path/to/export.obj"`. Its MTL and
textures must use paths beneath the OBJ's folder for this standalone check. It compares the
optimized import against the unoptimized import, including all oriented vertex attributes,
part bounds and material references. This does not load textures or create a GPU device.

`HollowMeshOptimizerTests` checks byte-exact oriented triangle preservation (all attributes and
duplicate faces), duplicate/unused vertex removal, UV/normal/color seams, invalid inputs,
determinism, simulated vertex-cache locality on a shuffled grid, and the actual shipped OBJ
and fixtures through `LoadModelData` with optimization enabled and disabled. The existing mesh
and GPU model-render suites check parser/import compatibility and actual D3D11 rendering.
