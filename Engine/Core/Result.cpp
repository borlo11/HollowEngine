#include "Engine/Core/Result.h"

namespace hollow {

std::string_view ToString(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::InvalidArgument: return "InvalidArgument";
    case ErrorCode::NotFound: return "NotFound";
    case ErrorCode::IoError: return "IoError";
    case ErrorCode::Unsupported: return "Unsupported";
    case ErrorCode::CorruptData: return "CorruptData";
    case ErrorCode::OutOfRange: return "OutOfRange";
    case ErrorCode::ResourceLimit: return "ResourceLimit";
    case ErrorCode::DeviceError: return "DeviceError";
    case ErrorCode::Internal: return "Internal";
    }
    return "Unknown";
}

std::string Error::Describe() const {
    std::string text = "[";
    text += ToString(code);
    text += "] ";
    text += message;
    return text;
}

} // namespace hollow
