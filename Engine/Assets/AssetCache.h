#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace hollow {

// Cache of shared, immutable assets keyed by their normalized AssetPath key (plus any load
// options the caller appends). Entries are weak: the cache never keeps an asset alive, so GPU
// resources are released as soon as the last material/entity drops its handle. Main thread only.
template <typename T>
class AssetCache final {
public:
    // Returns the live asset, or null when it was never loaded or has already been released.
    [[nodiscard]] std::shared_ptr<const T> Find(const std::string& key) {
        const auto it = entries_.find(key);
        if (it == entries_.end()) {
            return nullptr;
        }
        std::shared_ptr<const T> asset = it->second.lock();
        if (!asset) {
            entries_.erase(it);
        }
        return asset;
    }

    void Store(std::string key, const std::shared_ptr<const T>& asset) {
        entries_[std::move(key)] = asset;
    }

    // Drops entries whose asset has been released; returns how many were removed.
    std::size_t Prune() {
        std::size_t removed = 0;
        for (auto it = entries_.begin(); it != entries_.end();) {
            if (it->second.expired()) {
                it = entries_.erase(it);
                ++removed;
            } else {
                ++it;
            }
        }
        return removed;
    }

    // Number of entries, including released ones not yet pruned.
    [[nodiscard]] std::size_t EntryCount() const noexcept { return entries_.size(); }

    [[nodiscard]] std::size_t LiveCount() const noexcept {
        std::size_t live = 0;
        for (const auto& entry : entries_) {
            if (!entry.second.expired()) {
                ++live;
            }
        }
        return live;
    }

    // Invalidates entries whose key starts with the supplied normalized asset key. Existing shared
    // handles remain valid; subsequent loads receive freshly decoded GPU resources.
    std::size_t InvalidatePrefix(std::string_view prefix) {
        std::size_t removed = 0;
        for (auto it = entries_.begin(); it != entries_.end();) {
            if (it->first.rfind(prefix, 0) == 0) {
                it = entries_.erase(it);
                ++removed;
            } else {
                ++it;
            }
        }
        return removed;
    }

private:
    std::unordered_map<std::string, std::weak_ptr<const T>> entries_;
};

} // namespace hollow
