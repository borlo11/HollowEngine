#pragma once

// Blender-authored models whose look needs more than the OBJ/MTL subset the engine imports
// (Kd, map_Kd). Geometry still goes through the engine's validated OBJ path (LoadModelData:
// Z negated into the engine's left-handed space, triangles re-wound, UVs flipped), with the
// optional "v x y z r g b" vertex colors imported (baked occlusion and weathering); only the
// materials are replaced. Each MTL material *name* selects a game material - albedo and normal
// maps, highlight, cutout foliage or blended glass - through the caller's table, so the Blender
// file keeps one stable name per surface and the engine owns the shading decision.
//
// Nothing here falls back silently: a model that cannot be read is an error for the caller to
// report, and every MTL material the table does not know is listed in the report (the part is
// still drawn with its imported diffuse color, so a missing table entry is visible on screen).

#include "Engine/Assets/AssetManager.h"
#include "Engine/Assets/ModelLoader.h"
#include "Engine/Core/Result.h"
#include "Engine/Renderer/D3D11Renderer.h"
#include "Engine/Renderer/Model.h"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace hollow::game {

struct AuthoredModelReport {
    std::string source;
    std::size_t parts = 0;
    std::size_t triangles = 0;
    std::size_t vertices = 0;
    MeshBounds bounds;                           // engine space, union of every part
    std::vector<std::string> materials;          // MTL names in import order
    std::vector<std::string> unmatchedMaterials; // names the caller's table did not provide
    std::vector<std::string> importWarnings;     // LoadModelData warnings, verbatim
};

// Returns a null handle for an MTL material the table does not handle.
using AuthoredMaterialTable = std::function<MaterialHandle(const ModelMaterial&)>;

// One model part per imported part, in file order, with the table's material. Fails with the
// loader's error (NotFound, CorruptData, ...) or InvalidArgument without an asset root.
[[nodiscard]] Result<ModelHandle> LoadAuthoredModel(AssetManager& assets, D3D11Renderer& renderer,
    std::string_view path, const AuthoredMaterialTable& table, AuthoredModelReport& report);

// Parts of an authored model whose MTL material name starts with `prefix`, merged into one
// mesh (the parts share the model's space). Empty when no part matches. Used by the forest
// pilot, whose OBJ files carry one bark and one foliage material per level of detail.
struct AuthoredPartGroup {
    MeshData mesh;
    std::string material; // name of the first matching MTL material
};
[[nodiscard]] Result<std::vector<AuthoredPartGroup>> LoadAuthoredPartGroups(AssetManager& assets,
    std::string_view path, const std::vector<std::string>& materialPrefixes, AuthoredModelReport& report);

} // namespace hollow::game
