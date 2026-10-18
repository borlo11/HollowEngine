#pragma once

#include <iosfwd>
#include <string_view>

namespace hollow {

class Logger {
public:
    explicit Logger(std::ostream& output);

    void Info(std::string_view message) noexcept;
    // Something was ignored or replaced but the operation went on (e.g. an unsupported material
    // property in a model). Written as "[WARN] ...".
    void Warning(std::string_view message) noexcept;
    void Error(std::string_view message) noexcept;

private:
    void Write(std::string_view level, std::string_view message) noexcept;

    std::ostream& output_;
};

} // namespace hollow
