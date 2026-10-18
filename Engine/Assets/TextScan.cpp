#include "Engine/Assets/TextScan.h"

#include <charconv>
#include <cmath>
#include <system_error>

namespace hollow::textscan {

std::string_view TrimBlanks(std::string_view text) noexcept {
    while (!text.empty() && IsBlank(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && IsBlank(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

std::size_t FindNul(std::string_view text) noexcept {
    return text.find('\0');
}

LineReader::LineReader(std::string_view text) noexcept : text_(text) {
    // UTF-8 byte order mark.
    if (text_.size() >= 3 && static_cast<unsigned char>(text_[0]) == 0xEF
            && static_cast<unsigned char>(text_[1]) == 0xBB
            && static_cast<unsigned char>(text_[2]) == 0xBF) {
        position_ = 3;
    }
}

std::string_view LineReader::ReadPhysicalLine() {
    const std::size_t start = position_;
    std::size_t end = start;
    while (end < text_.size() && text_[end] != '\n' && text_[end] != '\r') {
        ++end;
    }
    // Consume the terminator: "\r\n" counts once, a lone "\r" or "\n" too.
    position_ = end;
    if (position_ < text_.size()) {
        if (text_[position_] == '\r' && position_ + 1 < text_.size() && text_[position_ + 1] == '\n') {
            position_ += 2;
        } else {
            position_ += 1;
        }
    }
    ++physicalLines_;
    std::string_view line = text_.substr(start, end - start);
    const std::size_t comment = line.find('#');
    if (comment != std::string_view::npos) {
        line = line.substr(0, comment);
    }
    return line;
}

bool LineReader::Next(std::string_view& line, std::size_t& lineNumber) {
    if (position_ >= text_.size()) {
        return false;
    }
    lineNumber = physicalLines_ + 1;
    std::string_view piece = ReadPhysicalLine();

    // Trailing blanks after a backslash are tolerated. A comment has already been cut off, so a
    // comment can never continue onto the next line.
    const auto withoutTrailingBlanks = [](std::string_view view) {
        while (!view.empty() && IsBlank(view.back())) {
            view.remove_suffix(1);
        }
        return view;
    };
    std::string_view trimmed = withoutTrailingBlanks(piece);
    if (trimmed.empty() || trimmed.back() != '\\') {
        line = piece; // the common case: no continuation, nothing is copied
        return true;
    }

    joined_.clear();
    for (;;) {
        trimmed = withoutTrailingBlanks(piece);
        if (trimmed.empty() || trimmed.back() != '\\') {
            joined_.append(piece);
            break;
        }
        joined_.append(trimmed.substr(0, trimmed.size() - 1));
        if (position_ >= text_.size()) {
            break; // a backslash at the very end of the text joins nothing
        }
        joined_.push_back(' ');
        piece = ReadPhysicalLine();
    }
    line = joined_;
    return true;
}

bool Tokenize(std::string_view line, std::vector<std::string_view>& tokens, std::size_t maxTokens) {
    tokens.clear();
    std::size_t index = 0;
    while (index < line.size()) {
        while (index < line.size() && IsBlank(line[index])) {
            ++index;
        }
        if (index >= line.size()) {
            break;
        }
        if (tokens.size() >= maxTokens) {
            return false;
        }
        const std::size_t start = index;
        while (index < line.size() && !IsBlank(line[index])) {
            ++index;
        }
        tokens.push_back(line.substr(start, index - start));
    }
    return true;
}

std::string_view RestOfLine(std::string_view line, const std::vector<std::string_view>& tokens) noexcept {
    if (tokens.empty()) {
        return {};
    }
    const char* const afterKeyword = tokens.front().data() + tokens.front().size();
    const char* const end = line.data() + line.size();
    return TrimBlanks(std::string_view(afterKeyword, static_cast<std::size_t>(end - afterKeyword)));
}

bool ParseFloat(std::string_view token, float& value) noexcept {
    if (token.empty()) {
        return false;
    }
    if (token.front() == '+') {
        token.remove_prefix(1);
        // std::from_chars rejects a leading '+'; accept exactly one and never "+-1" or "++1".
        if (token.empty() || token.front() == '+' || token.front() == '-') {
            return false;
        }
    }
    float parsed = 0.0f;
    const auto result = std::from_chars(token.data(), token.data() + token.size(), parsed);
    if (result.ec != std::errc() || result.ptr != token.data() + token.size() || !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

bool ParseInteger(std::string_view token, long long& value) noexcept {
    if (token.empty()) {
        return false;
    }
    long long parsed = 0;
    const auto result = std::from_chars(token.data(), token.data() + token.size(), parsed);
    if (result.ec != std::errc() || result.ptr != token.data() + token.size()) {
        return false;
    }
    value = parsed;
    return true;
}

} // namespace hollow::textscan
