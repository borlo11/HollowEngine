#include "Engine/World/SceneSnapshot.h"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <sstream>

namespace hollow {
namespace {
constexpr std::uint32_t kNoParent = 0xFFFFFFFFu;

bool ReadFloat(std::istringstream& in, float& value) { in >> value; return in.good() || in.eof(); }
}

Result<SceneSnapshot> SceneSnapshot::Parse(std::string_view text) {
    std::istringstream in{std::string(text)};
    std::string header;
    std::getline(in, header);
    if (header != kFormat) return MakeError(ErrorCode::CorruptData, "Unsupported scene snapshot header.");
    std::size_t count = 0;
    if (!(in >> count) || count > Scene::kMaxEntities) return MakeError(ErrorCode::OutOfRange, "Invalid scene node count.");
    SceneSnapshot result;
    result.nodes_.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        SceneNodeData node;
        unsigned active = 0;
        if (!(in >> node.parent >> active
                >> node.transform.position.x >> node.transform.position.y >> node.transform.position.z
                >> node.transform.rotation.x >> node.transform.rotation.y >> node.transform.rotation.z >> node.transform.rotation.w
                >> node.transform.scale.x >> node.transform.scale.y >> node.transform.scale.z)
                || (active > 1)) {
            return MakeError(ErrorCode::CorruptData, "Malformed scene node.");
        }
        if (node.parent != kNoParent && node.parent >= i) return MakeError(ErrorCode::CorruptData, "Invalid scene parent reference.");
        auto normalized = NormalizeTransform(node.transform);
        if (!normalized) return normalized.GetError();
        node.transform = normalized.Value();
        node.active = active != 0;
        result.nodes_.push_back(node);
    }
    return result;
}

Result<SceneSnapshot> SceneSnapshot::FromScene(Scene& scene) {
    SceneSnapshot result;
    std::vector<EntityId> ids;
    scene.ForEachAll([&](EntityId id) { ids.push_back(id); });
    result.nodes_.reserve(ids.size());
    for (const EntityId id : ids) {
        auto transform = scene.GetTransform(id);
        auto parent = scene.Parent(id);
        if (!transform || !parent) return MakeError(ErrorCode::Internal, "Scene changed while snapshotting.");
        SceneNodeData node;
        node.transform = transform.Value();
        node.active = scene.IsActive(id).ValueOr(false);
        node.parent = kNoParent;
        if (!parent.Value().IsNull()) {
            const auto it = std::find(ids.begin(), ids.end(), parent.Value());
            if (it == ids.end()) return MakeError(ErrorCode::Internal, "Scene parent is not present in snapshot.");
            node.parent = static_cast<std::uint32_t>(std::distance(ids.begin(), it));
        }
        result.nodes_.push_back(node);
    }
    return result;
}

Result<std::string> SceneSnapshot::Save() const {
    if (nodes_.size() > Scene::kMaxEntities) return MakeError(ErrorCode::OutOfRange, "Too many scene nodes.");
    std::ostringstream out;
    out.precision(9);
    out << kFormat << '\n' << nodes_.size() << '\n';
    for (const SceneNodeData& node : nodes_) {
        out << node.parent << ' ' << (node.active ? 1 : 0) << ' '
            << node.transform.position.x << ' ' << node.transform.position.y << ' ' << node.transform.position.z << ' '
            << node.transform.rotation.x << ' ' << node.transform.rotation.y << ' ' << node.transform.rotation.z << ' ' << node.transform.rotation.w << ' '
            << node.transform.scale.x << ' ' << node.transform.scale.y << ' ' << node.transform.scale.z << '\n';
    }
    return out.str();
}

Result<std::vector<EntityId>> SceneSnapshot::Instantiate(Scene& scene, EntityId parent) const {
    if (!parent.IsNull() && !scene.IsAlive(parent)) return MakeError(ErrorCode::NotFound, "Prefab parent is stale.");
    std::vector<EntityId> ids;
    ids.reserve(nodes_.size());
    for (const SceneNodeData& node : nodes_) {
        EntityDesc desc;
        desc.transform = node.transform;
        desc.active = node.active;
        if (node.parent != kNoParent) {
            if (node.parent >= ids.size()) return MakeError(ErrorCode::CorruptData, "Invalid prefab parent.");
            desc.parent = ids[node.parent];
        } else {
            desc.parent = parent;
        }
        auto created = scene.Create(desc);
        if (!created) return created.GetError();
        ids.push_back(created.Value());
    }
    return ids;
}

} // namespace hollow
