#pragma once

// CPU-side model loading: reads an OBJ file and the material libraries it names through an
// AssetResolver, parses them (ObjParser, MtlParser) and assembles ModelData - everything the GPU
// upload needs - without touching Direct3D, SDL or any Windows API. AssetManager::LoadModel uploads
// the result; the tests inspect it directly.
// Each validated part is optimized losslessly for vertex reuse/fetch before upload by default;
// set ModelLoadOptions::optimizeMeshes=false when original triangle/vertex order is required.
//
// Materials
//   Every OBJ part names a material ("usemtl"). The name is looked up in the libraries the file
//   declares ("mtllib", resolved relative to the folder of the OBJ) in declaration order; the first
//   library that defines it wins. A texture reference ("map_Kd") is resolved relative to the
//   folder of the library that defines it, so "../Textures/a.png" works and nothing can leave the
//   asset root. A part without "usemtl" - and a part whose material cannot be found - uses the
//   default material: Kd 0.8 0.8 0.8 and no texture.
//   Problems with materials never fail the load (the geometry is what makes a model) but none is
//   silent: each one is listed in ModelData::warnings.
//     * a declared library that is missing, unreadable, too large, binary or invalid;
//     * a material that no loaded library defines;
//     * a texture reference that is not a valid path below the asset root;
//     * every property of a library that is ignored (see MtlParser.h).
//   Whether a referenced texture *file* exists is decided when the texture is loaded: the engine
//   then uses the visible fallback texture and logs the failure once.
//
// Errors (the whole load fails)
//   * the extension is not ".obj" (Unsupported: no other model format is implemented);
//   * the OBJ cannot be read, is too large, is binary/UTF-16/malformed, exceeds a limit or yields
//     no triangle - each message says what and, for malformed text, at which line.

#include "Engine/Assets/AssetPath.h"
#include "Engine/Assets/AssetResolver.h"
#include "Engine/Assets/MeshData.h"
#include "Engine/Assets/MtlParser.h"
#include "Engine/Assets/ObjParser.h"
#include "Engine/Core/Result.h"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace hollow {

// A surface as imported: the subset of MTL the engine understands.
struct ModelMaterial {
    std::string name;                               // MTL name; "default" for the implicit material
    std::array<float, 3> diffuse{0.8f, 0.8f, 0.8f}; // Kd: sRGB display values in [0, 1]
    std::string diffuseTexture;                     // map_Kd as an asset path below the root; empty = none
    bool isDefault = false;                         // true for the implicit default material
};

struct ModelPartData {
    std::string name;               // "o"/"g" name of the OBJ; empty when the file gave none
    std::size_t materialIndex = 0;  // index into ModelData::materials
    MeshData mesh;                  // validated: indices in range, finite attributes
    MeshBounds bounds;              // axis-aligned box of the part, in the model's own space
};

struct ModelData {
    std::string source;                  // normalized asset path of the OBJ, for messages
    std::vector<ModelPartData> parts;    // at least one, in order of first appearance in the file
    std::vector<ModelMaterial> materials; // only materials some part uses (plus the default when needed)
    MeshBounds bounds;                   // union of the part bounds
    std::vector<std::string> warnings;   // everything ignored or replaced, see the header comment
    ObjStats stats;

    [[nodiscard]] std::size_t VertexCount() const noexcept;
    [[nodiscard]] std::size_t TriangleCount() const noexcept;
};

struct ModelLoadOptions {
    ObjLimits obj;
    MtlLimits mtl;
    std::size_t maxObjBytes = 256ull * 1024ull * 1024ull;
    std::size_t maxMtlBytes = 16ull * 1024ull * 1024ull;
    bool optimizeMeshes = true; // lossless per-part preparation; may reorder triangles and vertices
    bool importVertexColors = false; // see ObjOptions::importVertexColors
};

[[nodiscard]] Result<ModelData> LoadModelData(const AssetResolver& resolver, const AssetPath& objFile,
    const ModelLoadOptions& options = {});

} // namespace hollow
