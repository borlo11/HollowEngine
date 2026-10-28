# Vendored source provenance

- Upstream: https://github.com/zeux/meshoptimizer
- Release tag: `v1.3`
- Resolved tag commit: `9e1f07b159d3cb777f1c67ed31fc11fd117986f4`
- Download: https://codeload.github.com/zeux/meshoptimizer/zip/refs/tags/v1.3
- Download SHA-256: `5dd9e840781cd4b30105a7fc03617418dad3638daf5b1a878511ec5d57631ea8`
- Retrieved: 2026-10-23
- License: MIT, original text in `LICENSE.md` and runtime `THIRD_PARTY_NOTICES.md`.

`src/`, `CMakeLists.txt`, `README.md` and `LICENSE.md` are unchanged upstream files. This file
and `HOLLOW_SHA256.json` are Hollow-specific provenance metadata. The latter records hashes of
all copied upstream files for local integrity checks. No upstream scripts, binary releases,
demo executable, gltfpack, texture-compression dependency or Git hooks are installed or run.
The upstream CMake library target is built statically with demo/gltfpack/install disabled.

Do not update the tag alone. Review the replacement source/license and change the commit,
archive hash and file manifest together, then run the mesh/import/render tests.
