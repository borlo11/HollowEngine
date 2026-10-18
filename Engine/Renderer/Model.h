#pragma once

// An imported static model on the GPU: one or more parts, each a shared mesh with its material.
// Holds handles only (no Direct3D headers), so scene and game code can store and draw models
// without knowing how they were loaded. Immutable after creation; share it through ModelHandle.
//
// A model is positioned as a whole: every part uses the same world matrix, because the parts of
// one OBJ share the model's coordinate space. (Per-part transforms, hierarchies and animation are
// not part of this milestone.)

#include "Engine/Assets/MeshData.h"
#include "Engine/Core/Result.h"
#include "Engine/Renderer/RenderHandles.h"
#include "Engine/Renderer/RenderItem.h"

#include <DirectXMath.h>

#include <span>
#include <string>
#include <vector>

namespace hollow {

struct ModelPart {
    std::string name;       // object/group name from the file, may be empty
    MeshHandle mesh;
    MaterialHandle material;
    MeshBounds bounds;      // in the model's own space (kept from the CPU data; not read back from the GPU)
};

class Model final {
public:
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    Model(Model&&) = delete;
    Model& operator=(Model&&) = delete;
    ~Model() = default;

    // Fails (InvalidArgument) for a model without parts, a part without mesh or material, or
    // non-finite bounds - states that only a programming error can produce.
    [[nodiscard]] static Result<ModelHandle> Create(std::string source, std::vector<ModelPart> parts);

    // Asset path the model was loaded from, or a short description for engine-made models.
    [[nodiscard]] const std::string& Source() const noexcept { return source_; }
    [[nodiscard]] std::span<const ModelPart> Parts() const noexcept { return parts_; }
    // Union of the part bounds, in the model's own space.
    [[nodiscard]] const MeshBounds& Bounds() const noexcept { return bounds_; }

    // Appends one render item per part, all with the given world matrix. Never touches the GPU.
    void AppendRenderItems(const DirectX::XMFLOAT4X4& world, std::vector<RenderItem>& items) const;

private:
    Model(std::string source, std::vector<ModelPart> parts, MeshBounds bounds)
        : source_(std::move(source)), parts_(std::move(parts)), bounds_(bounds) {}

    std::string source_;
    std::vector<ModelPart> parts_;
    MeshBounds bounds_;
};

} // namespace hollow
