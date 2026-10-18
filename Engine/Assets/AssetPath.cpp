#include "Engine/Assets/AssetPath.h"

#include <cstddef>
#include <vector>

namespace hollow {
namespace {

constexpr std::size_t kMaxPathLength = 1024;

[[nodiscard]] char ToLowerAscii(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] Error Reject(std::string_view text, std::string_view reason) {
    std::string message = "Invalid asset path '";
    // Control characters would make log lines unreadable; show them escaped.
    for (const char c : text.substr(0, 128)) {
        if (static_cast<unsigned char>(c) < 0x20) {
            message += '?';
        } else {
            message += c;
        }
    }
    message += "': ";
    message += reason;
    message += '.';
    return MakeError(ErrorCode::InvalidArgument, std::move(message));
}

} // namespace

Result<AssetPath> AssetPath::Parse(std::string_view text) {
    if (text.empty()) {
        return Reject(text, "the path is empty");
    }
    if (text.size() > kMaxPathLength) {
        return Reject(text, "the path is longer than 1024 bytes");
    }
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x20 || byte == 0x7F) {
            return Reject(text, "it contains a control character");
        }
        if (c == ':') {
            return Reject(text, "drive letters and stream names (':') are not allowed");
        }
        if (c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*') {
            return Reject(text, "it contains a character that is invalid in Windows file names");
        }
    }
    if (text.front() == '/' || text.front() == '\\') {
        return Reject(text, "absolute and UNC paths are not allowed; use a path relative to the asset root");
    }

    std::vector<std::string_view> segments;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        std::size_t end = begin;
        while (end < text.size() && text[end] != '/' && text[end] != '\\') {
            ++end;
        }
        const std::string_view segment = text.substr(begin, end - begin);
        if (segment.empty() || segment == ".") {
            // Redundant separator or current-directory segment.
        } else if (segment == "..") {
            if (segments.empty()) {
                return Reject(text, "the path escapes the asset root");
            }
            segments.pop_back();
        } else {
            if (segment.back() == '.' || segment.back() == ' ') {
                return Reject(text, "a path segment ends with '.' or a space");
            }
            segments.push_back(segment);
        }
        begin = end + 1;
    }
    if (segments.empty()) {
        return Reject(text, "the path does not name a file");
    }

    std::string display;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        if (i != 0) {
            display += '/';
        }
        display += segments[i];
    }
    std::string key = display;
    for (char& c : key) {
        c = ToLowerAscii(c);
    }
    return AssetPath(std::move(display), std::move(key));
}

std::string AssetPath::Extension() const {
    const std::size_t slash = key_.find_last_of('/');
    const std::size_t nameStart = slash == std::string::npos ? 0 : slash + 1;
    const std::size_t dot = key_.find_last_of('.');
    if (dot == std::string::npos || dot < nameStart || dot == nameStart) {
        return {};
    }
    return key_.substr(dot);
}

std::string AssetPath::Directory() const {
    const std::size_t slash = display_.find_last_of('/');
    return slash == std::string::npos ? std::string() : display_.substr(0, slash);
}

Result<AssetPath> AssetPath::Sibling(std::string_view reference) const {
    const std::string directory = Directory();
    if (directory.empty()) {
        return Parse(reference);
    }
    // A reference that is itself rooted or drive-qualified must not be re-rooted by concatenation.
    if (!reference.empty() && (reference.front() == '/' || reference.front() == '\\')) {
        return Reject(reference, "absolute and UNC paths are not allowed; use a path relative to the asset root");
    }
    std::string combined = directory;
    combined += '/';
    combined += reference;
    return Parse(combined);
}

std::filesystem::path PathFromUtf8(std::string_view utf8) {
    const std::u8string text(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size());
    return std::filesystem::path(text);
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

} // namespace hollow
