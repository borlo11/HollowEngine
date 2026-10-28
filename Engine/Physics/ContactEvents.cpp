#include "Engine/Physics/ContactEvents.h"
#include <algorithm>
namespace hollow {
namespace { bool Same(const ContactInfo& a, const ContactInfo& b) { return a.a == b.a && a.b == b.b && a.bIsStatic == b.bIsStatic; } }
void ContactEventStream::Update(std::span<const ContactInfo> contacts) {
    events_.clear();
    for (const auto& current : contacts) {
        const auto old = std::find_if(previous_.begin(), previous_.end(), [&](const auto& c) { return Same(c, current); });
        events_.push_back({old == previous_.end() ? ContactEvent::Type::Enter : ContactEvent::Type::Stay, current});
    }
    for (const auto& old : previous_) {
        if (std::none_of(contacts.begin(), contacts.end(), [&](const auto& c) { return Same(c, old); }))
            events_.push_back({ContactEvent::Type::Exit, old});
    }
    previous_.assign(contacts.begin(), contacts.end());
}
}
