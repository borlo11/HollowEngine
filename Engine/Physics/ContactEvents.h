#pragma once
#include "Engine/Core/Result.h"
#include "Engine/Physics/PhysicsWorld.h"
namespace hollow {
struct ContactEvent { enum class Type { Enter, Stay, Exit }; Type type{}; ContactInfo contact{}; };
class ContactEventStream final {
public:
    void Update(std::span<const ContactInfo> contacts);
    [[nodiscard]] std::span<const ContactEvent> Events() const noexcept { return events_; }
private:
    std::vector<ContactInfo> previous_;
    std::vector<ContactEvent> events_;
};
}
