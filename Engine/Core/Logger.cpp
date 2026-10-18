#include "Engine/Core/Logger.h"

#include <ostream>

namespace hollow {

Logger::Logger(std::ostream& output) : output_(output) {}

void Logger::Info(std::string_view message) noexcept {
    Write("INFO", message);
}

void Logger::Warning(std::string_view message) noexcept {
    Write("WARN", message);
}

void Logger::Error(std::string_view message) noexcept {
    Write("ERROR", message);
}

void Logger::Write(std::string_view level, std::string_view message) noexcept {
    try {
        output_ << '[' << level << "] " << message << std::endl;
    } catch (...) {
        // Logging must not interrupt shutdown if the output stream fails.
    }
}

} // namespace hollow
