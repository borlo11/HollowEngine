#include "Engine/Physics/CharacterController.h"
#include <cmath>
namespace hollow {
Result<void> CharacterController::Move(EntityId id, const DirectX::XMFLOAT3& displacement) {
    if (!std::isfinite(displacement.x) || !std::isfinite(displacement.y) || !std::isfinite(displacement.z))
        return MakeError(ErrorCode::InvalidArgument, "Controller displacement must be finite.");
    auto body = world_.GetBody(id);
    if (!body) return body.GetError();
    if (body.Value().type != BodyType::Kinematic) return MakeError(ErrorCode::InvalidArgument, "Controller requires a kinematic body.");
    const float dt = static_cast<float>(world_.Settings().fixedStepSeconds);
    return world_.SetVelocity(id, {displacement.x / dt, displacement.y / dt, displacement.z / dt});
}
}
