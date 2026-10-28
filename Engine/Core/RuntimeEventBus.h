#pragma once
#include <algorithm>
#include <functional>
#include <utility>
#include <cstdint>
#include <vector>
namespace hollow {
class RuntimeEventBus final {
public:
    using Token = std::uint64_t;
    template <typename Event, typename Callback>
    Token Subscribe(Callback&& callback) {
        auto& entries = Entries<Event>();
        const Token token = ++nextToken_;
        entries.push_back({token, std::function<void(const Event&)>(std::forward<Callback>(callback))});
        return token;
    }
    template <typename Event> void Unsubscribe(Token token) {
        auto& entries = Entries<Event>();
        entries.erase(std::remove_if(entries.begin(), entries.end(), [token](const auto& entry) { return entry.token == token; }), entries.end());
    }
    template <typename Event> void Publish(const Event& event) {
        auto entries = Entries<Event>();
        for (const auto& entry : entries) if (entry.callback) entry.callback(event);
    }
private:
    template <typename Event> struct Entry { Token token; std::function<void(const Event&)> callback; };
    template <typename Event> std::vector<Entry<Event>>& Entries() { static std::vector<Entry<Event>> entries; return entries; }
    Token nextToken_ = 0;
};
}
