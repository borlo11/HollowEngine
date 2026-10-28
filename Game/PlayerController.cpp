#include "Game/PlayerController.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace hollow::game {

PlayerController::PlayerController(Scene& scene, PhysicsWorld& physics, DirectX::XMFLOAT3 position)
    : physics_(physics), movement_(physics) {
    EntityDesc description;
    description.name = "Ash Valley player";
    description.transform.position = position;
    entity_ = scene.Create(description).Value();

    DynamicBodyDesc body;
    body.type = BodyType::Kinematic;
    const auto attached = physics_.AddDynamicBody(entity_, Aabb{{}, kHalfExtents}, body);
    if (!attached) {
        static_cast<void>(scene.Destroy(entity_));
        throw std::logic_error("Could not create player body: " + attached.GetError().Describe());
    }
}

Result<BodyState> PlayerController::Body() const {
    return physics_.GetBody(entity_);
}

Result<void> PlayerController::Teleport(const DirectX::XMFLOAT3& position) {
    if (auto moved = physics_.Teleport(entity_, position); !moved) {
        return moved;
    }
    if (auto stopped = physics_.SetVelocity(entity_, {}); !stopped) {
        return stopped;
    }
    verticalVelocity_ = 0.0f;
    jumpPending_ = false;
    // Teleport deliberately preserves PhysicsWorld's latest contact snapshot. Do not let that
    // snapshot grant a jump at an airborne destination before the next step recomputes contacts.
    refreshGrounding_ = true;
    return {};
}

Result<void> PlayerController::BeforeStep(double stepSeconds, float velocityX, float velocityZ) {
    const auto current = Body();
    if (!current) {
        return current.GetError();
    }
    const bool grounded = current.Value().grounded && !refreshGrounding_;
    if (grounded && verticalVelocity_ < 0.0f) {
        verticalVelocity_ = 0.0f;
    }
    // A kinematic body's requested velocity survives a sweep block. A ceiling must cancel the
    // controller's upward speed too, otherwise the player stays pinned there until gravity wins.
    if (!refreshGrounding_ && verticalVelocity_ > 0.0f) {
        for (const ContactInfo& contact : physics_.Contacts()) {
            if ((contact.a == entity_ && contact.normal.y > 0.0f)
                    || (contact.b == entity_ && contact.normal.y < 0.0f)) {
                verticalVelocity_ = 0.0f;
                break;
            }
        }
    }
    refreshGrounding_ = false;
    if (jumpPending_ && grounded) {
        verticalVelocity_ = kJumpSpeed;
    }
    jumpPending_ = false;

    const float step = static_cast<float>(stepSeconds);
    // Kinematic bodies do not receive the solver's gravity. Integrate it here exactly once per
    // fixed step; a terminal speed keeps even an unbounded fall inside the engine's velocity range.
    verticalVelocity_ = std::clamp(verticalVelocity_ + physics_.Settings().gravity.y * step,
        -50.0f, 50.0f);
    return movement_.Move(entity_, {velocityX * step, verticalVelocity_ * step, velocityZ * step});
}

Result<AdvanceReport> PlayerController::Update(double frameSeconds, float forward, float right,
        float yaw, bool jumpPressed) {
    if (!std::isfinite(forward) || !std::isfinite(right) || !std::isfinite(yaw)) {
        return MakeError(ErrorCode::InvalidArgument, "Player movement axes and yaw must be finite.");
    }
    if (!std::isfinite(frameSeconds) || frameSeconds < 0.0) {
        return MakeError(ErrorCode::InvalidArgument, "Player frame time must be finite and not negative.");
    }
    if (frameSeconds > FixedStepAccumulator::kMaxElapsedSeconds) {
        return MakeError(ErrorCode::OutOfRange, "Player frame time is implausibly large.");
    }
    if (const auto current = Body(); !current) {
        return current.GetError();
    }

    const double length = std::hypot(static_cast<double>(forward), static_cast<double>(right));
    const double scale = length > 1.0 ? 1.0 / length : 1.0;
    const float localForward = static_cast<float>(static_cast<double>(forward) * scale);
    const float localRight = static_cast<float>(static_cast<double>(right) * scale);
    const float sine = std::sin(yaw);
    const float cosine = std::cos(yaw);
    const float velocityX = (sine * localForward + cosine * localRight) * kWalkSpeed;
    const float velocityZ = (cosine * localForward - sine * localRight) * kWalkSpeed;

    const bool previousJump = jumpPending_;
    jumpPending_ = jumpPending_ || jumpPressed;
    std::optional<Error> stepError;
    auto advanced = physics_.Advance(frameSeconds, [&](double stepSeconds) {
        if (!stepError) {
            if (auto moved = BeforeStep(stepSeconds, velocityX, velocityZ); !moved) {
                stepError = moved.GetError();
            }
        }
    });
    if (!advanced) {
        jumpPending_ = previousJump;
        return advanced.GetError();
    }
    if (stepError) {
        return *stepError;
    }
    return advanced;
}

} // namespace hollow::game
