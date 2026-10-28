#include "Engine/Renderer/RenderQueue.h"

#include <algorithm>
#include <functional>

namespace hollow {

void RenderQueue::Collect(std::span<const RenderItem> items) {
    items_.assign(items.begin(), items.end());
    stats_.collected = items.size();
    batches_.clear();
    std::stable_sort(items_.begin(), items_.end(), [](const RenderItem& a, const RenderItem& b) {
        const auto materialA = a.material.get();
        const auto materialB = b.material.get();
        if (materialA != materialB) return std::less<const Material*>{}(materialA,materialB);
        return std::less<const Mesh*>{}(a.mesh.get(),b.mesh.get());
    });
    stats_.submitted = items_.size();
    for (std::size_t i = 0; i < items_.size();) {
        std::size_t end = i + 1;
        while (end < items_.size() && items_[end].mesh == items_[i].mesh && items_[end].material == items_[i].material) ++end;
        batches_.push_back(RenderBatch{i, end - i, items_[i].mesh, items_[i].material});
        i = end;
    }
    stats_.materialBatches = 0;
    stats_.meshMaterialBatches = batches_.size();
    stats_.instancableItems = 0;
    for (const auto& batch:batches_) if (batch.count>=2) stats_.instancableItems+=batch.count;
    const Material* previous = nullptr;
    bool first = true;
    for (const RenderItem& item : items_) {
        if (first || item.material.get() != previous) {
            ++stats_.materialBatches;
            previous = item.material.get();
            first = false;
        }
    }
}

} // namespace hollow
