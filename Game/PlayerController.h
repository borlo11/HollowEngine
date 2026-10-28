#pragma once

#include "Engine/Physics/CharacterController.h"

namespace hollow::game {

// First-person locomotion over the engine's fixed-step, swept-box physics. The scene and physics
// world must outlive this controller; the scene owns the invisible player entity it creates.
class PlayerController final {
public:
    PlayerController(Scene& scene, PhysicsWorld& physics,
        DirectX::XMFLOAT3 position = {0.0f, 0.9f, -8.0f});

    PlayerController(const PlayerController&) = delete;
    PlayerController& operator=(const PlayerController&) = delete;
    PlayerController(PlayerController&&) = delete;
    PlayerController& operator=(PlayerController&&) = delete;

    // forward/right are local movement axes; diagonal input is normalized. jumpPressed is a
    // press edge supplied by the caller, consumed once at the next simulated step, if grounded.
    // This advances the whole physics world and must be called only once per rendered frame.
    [[nodiscard]] Result<AdvanceReport> Update(double frameSeconds, float forward, float right,
        float yaw, bool jumpPressed);
    [[nodiscard]] Result<BodyState> Body() const;
    [[nodiscard]] EntityId Entity() const noexcept { return entity_; }
    [[nodiscard]] Result<void> Teleport(const DirectX::XMFLOAT3& position);

    static constexpr float kWalkSpeed = 3.5f;
    static constexpr float kJumpSpeed = 4.5f;
    static constexpr DirectX::XMFLOAT3 kHalfExtents{0.3f, 0.9f, 0.3f};

private:
    [[nodiscard]] Result<void> BeforeStep(double stepSeconds, float velocityX, float velocityZ);

    PhysicsWorld& physics_;
    CharacterController movement_;
    EntityId entity_;
    float verticalVelocity_ = 0.0f;
    bool jumpPending_ = false;
    bool refreshGrounding_ = false;
};

} // namespace hollow::game
