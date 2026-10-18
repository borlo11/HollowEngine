#include "Engine/Renderer/Model.h"

#include <cmath>
#include <utility>

namespace hollow {
namespace {

[[nodiscard]] bool IsFinite(const MeshBounds& bounds) noexcept {
    return std::isfinite(bounds.min.x) && std::isfinite(bounds.min.y) && std::isfinite(bounds.min.z)
        && std::isfinite(bounds.max.x) && std::isfinite(bounds.max.y) && std::isfinite(bounds.max.z);
}

} // namespace

Result<ModelHandle> Model::Create(std::string source, std::vector<ModelPart> parts) {
    if (parts.empty()) {
        return MakeError(ErrorCode::InvalidArgument, "A model needs at least one part ('" + source + "').");
    }
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (!parts[i].mesh || !parts[i].material) {
            return MakeError(ErrorCode::InvalidArgument, "Part " + std::to_string(i) + " of model '" + source
                + "' has no " + (parts[i].mesh ? "material" : "mesh") + ".");
        }
        if (!IsFinite(parts[i].bounds)) {
            return MakeError(ErrorCode::InvalidArgument, "Part " + std::to_string(i) + " of model '" + source
                + "' has non-finite bounds.");
        }
    }
    MeshBounds bounds = parts.front().bounds;
    for (std::size_t i = 1; i < parts.size(); ++i) {
        bounds = Union(bounds, parts[i].bounds);
    }
    return ModelHandle(new Model(std::move(source), std::move(parts), bounds));
}

void Model::AppendRenderItems(const DirectX::XMFLOAT4X4& world, std::vector<RenderItem>& items) const {
    items.reserve(items.size() + parts_.size());
    for (const ModelPart& part : parts_) {
        RenderItem item;
        item.mesh = part.mesh;
        item.world = world;
        item.material = part.material;
        items.push_back(std::move(item));
    }
}

} // namespace hollow
