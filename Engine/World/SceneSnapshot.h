#pragma once

#include "Engine/Core/Result.h"
#include "Engine/World/Scene.h"

#include <span>
#include <string>
#include <vector>

namespace hollow {

// CPU-only, versioned scene description for persistence and prefab instantiation. Runtime EntityId values
// are intentionally not serialized; parent links use local record indices and each instantiation creates fresh ids.
struct SceneNodeData {
    Transform transform{};
    std::uint32_t parent = 0xFFFFFFFFu;
    bool active = true;
};

class SceneSnapshot final {
public:
    static constexpr std::string_view kFormat = "HOLLOW_SCENE 1";

    [[nodiscard]] static Result<SceneSnapshot> Parse(std::string_view text);
    [[nodiscard]] static Result<SceneSnapshot> FromScene(Scene& scene);
    [[nodiscard]] Result<std::string> Save() const;
    [[nodiscard]] Result<std::vector<EntityId>> Instantiate(Scene& scene, EntityId parent = {}) const;
    [[nodiscard]] std::span<const SceneNodeData> Nodes() const noexcept { return nodes_; }

private:
    std::vector<SceneNodeData> nodes_;
};

} // namespace hollow
