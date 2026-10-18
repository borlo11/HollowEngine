#pragma once

// Small text-scanning helpers shared by the OBJ and MTL parsers (and usable by any other line
// oriented asset format). Everything here is locale independent and allocation-light: tokens are
// views into the line they came from, numbers are parsed with std::from_chars.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace hollow::textscan {

[[nodiscard]] constexpr bool IsBlank(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\v' || c == '\f';
}

[[nodiscard]] std::string_view TrimBlanks(std::string_view text) noexcept;

// Returns the position of the first NUL byte, or std::string_view::npos when there is none. Text
// assets must not contain NUL bytes: a NUL almost always means a binary or UTF-16 file.
[[nodiscard]] std::size_t FindNul(std::string_view text) noexcept;

// Splits a text into logical lines:
//   * "\n", "\r\n" and a lone "\r" end a line (so files from any platform work);
//   * a UTF-8 byte order mark at the very start of the text is skipped;
//   * '#' starts a comment that runs to the end of the physical line;
//   * a backslash as the last character of a line (trailing blanks are ignored) joins the next
//     line to it, so "v 1 2 \" newline "3" is the statement "v 1 2 3". A comment never continues.
// Lines are numbered from 1 by their first physical line. Blank lines and comment-only lines are
// returned as empty views (callers skip them), so the line numbering stays exact.
class LineReader final {
public:
    explicit LineReader(std::string_view text) noexcept;

    // Returns false at the end of the text. `line` (comment removed, not trimmed) stays valid
    // until the next call.
    [[nodiscard]] bool Next(std::string_view& line, std::size_t& lineNumber);

    // Physical lines consumed so far; after the last Next() it is the number of lines of the text
    // (a final newline does not start another line).
    [[nodiscard]] std::size_t PhysicalLines() const noexcept { return physicalLines_; }

private:
    // Reads one physical line without its terminator and with the comment removed.
    [[nodiscard]] std::string_view ReadPhysicalLine();

    std::string_view text_;
    std::size_t position_ = 0;
    std::size_t physicalLines_ = 0;
    std::string joined_;
};

// Splits `line` at blanks; the tokens are views into `line`. `tokens` is cleared first and keeps
// its capacity, so a parser can reuse one vector for the whole file. At most `maxTokens` tokens
// are stored, which bounds the memory a hostile one-line file can take; the function returns false
// when the line had more (the stored ones are still the first `maxTokens`).
bool Tokenize(std::string_view line, std::vector<std::string_view>& tokens,
    std::size_t maxTokens = std::string_view::npos);

// The text after the first token (the keyword) with surrounding blanks removed, for statements
// whose argument is a free-form name ("usemtl Stone wall"). `tokens` must come from Tokenize of
// the same `line` and hold at least the keyword.
[[nodiscard]] std::string_view RestOfLine(std::string_view line,
    const std::vector<std::string_view>& tokens) noexcept;

// Strict decimal float: optional sign ('+' or '-', not both), digits with an optional fraction and
// exponent ("1", "-.5", "2.", "3e-2"). The whole token must be consumed, the value must be finite
// and representable ("nan", "inf", "1e999" and "0x10" are rejected). Locale independent.
[[nodiscard]] bool ParseFloat(std::string_view token, float& value) noexcept;

// Strict decimal integer with an optional '-' (a '+' is rejected); the whole token must be a
// number that fits in a long long.
[[nodiscard]] bool ParseInteger(std::string_view token, long long& value) noexcept;

} // namespace hollow::textscan
