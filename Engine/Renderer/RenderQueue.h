#pragma once

#include "Engine/Renderer/RenderItem.h"

#include <cstddef>
#include <span>
#include <vector>

namespace hollow {

struct RenderBatch {
    std::size_t first = 0;
    std::size_t count = 0;
    MeshHandle mesh;
    MaterialHandle material;
};

struct RenderSubmissionStats {
    std::size_t collected = 0;
    std::size_t submitted = 0;
    std::size_t materialBatches = 0;
    std::size_t meshMaterialBatches = 0;
    // Items in repeated mesh/material groups; renderer additionally checks indexed eligibility.
    std::size_t instancableItems = 0;
};

// CPU render submission stage. It owns its frame-local copy, preserves stable ordering inside a
// material/mesh group, and keeps the renderer independent from Scene ownership.
class RenderQueue final {
public:
    void Clear() noexcept { items_.clear(); batches_.clear(); stats_ = {}; }
    void Collect(std::span<const RenderItem> items);
    [[nodiscard]] std::span<const RenderItem> Items() const noexcept { return items_; }
    [[nodiscard]] std::span<const RenderBatch> Batches() const noexcept { return batches_; }
    [[nodiscard]] const RenderSubmissionStats& Stats() const noexcept { return stats_; }

private:
    std::vector<RenderItem> items_;
    std::vector<RenderBatch> batches_;
    RenderSubmissionStats stats_;
};

} // namespace hollow
