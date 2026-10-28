#pragma once
#include "Engine/Core/Result.h"
#include "Engine/Physics/PhysicsWorld.h"
namespace hollow {
class CharacterController final {
public:
    explicit CharacterController(PhysicsWorld& world) noexcept : world_(world) {}
    [[nodiscard]] Result<void> Move(EntityId id, const DirectX::XMFLOAT3& displacement);
private:
    PhysicsWorld& world_;
};
}
