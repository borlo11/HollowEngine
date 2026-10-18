#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace hollow {

// Categories of recoverable failure. Programming errors (null handles, invalid enum values,
// API misuse) are reported with exceptions instead; Result is for data and I/O problems that
// a game can reasonably recover from (missing file, corrupt image, unsupported format).
enum class ErrorCode {
    InvalidArgument,
    NotFound,
    IoError,
    Unsupported,
    CorruptData,
    OutOfRange,
    ResourceLimit,
    DeviceError,
    Internal,
};

[[nodiscard]] std::string_view ToString(ErrorCode code) noexcept;

struct Error {
    ErrorCode code = ErrorCode::Internal;
    std::string message;

    // "[NotFound] message" - the form written to logs.
    [[nodiscard]] std::string Describe() const;
};

[[nodiscard]] inline Error MakeError(ErrorCode code, std::string message) {
    return Error{code, std::move(message)};
}

// Value-or-error return type (std::expected is C++23). Value() on an error is a programming
// mistake and throws std::logic_error; callers are expected to test HasValue() first.
template <typename T>
class [[nodiscard]] Result {
public:
    Result(T value) : storage_(std::in_place_index<0>, std::move(value)) {}
    Result(Error error) : storage_(std::in_place_index<1>, std::move(error)) {}

    [[nodiscard]] bool HasValue() const noexcept { return storage_.index() == 0; }
    explicit operator bool() const noexcept { return HasValue(); }

    [[nodiscard]] T& Value() & { Check(); return std::get<0>(storage_); }
    [[nodiscard]] const T& Value() const& { Check(); return std::get<0>(storage_); }
    [[nodiscard]] T&& Value() && { Check(); return std::get<0>(std::move(storage_)); }

    [[nodiscard]] const Error& GetError() const {
        if (HasValue()) {
            throw std::logic_error("Result::GetError called on a successful result.");
        }
        return std::get<1>(storage_);
    }

    [[nodiscard]] T ValueOr(T fallback) const& {
        return HasValue() ? std::get<0>(storage_) : std::move(fallback);
    }

private:
    void Check() const {
        if (!HasValue()) {
            throw std::logic_error("Result::Value called on a failed result: "
                + std::get<1>(storage_).Describe());
        }
    }

    std::variant<T, Error> storage_;
};

template <>
class [[nodiscard]] Result<void> {
public:
    Result() = default;
    Result(Error error) : error_(std::move(error)) {}

    [[nodiscard]] bool HasValue() const noexcept { return !error_.has_value(); }
    explicit operator bool() const noexcept { return HasValue(); }
    [[nodiscard]] const Error& GetError() const {
        if (!error_) {
            throw std::logic_error("Result::GetError called on a successful result.");
        }
        return *error_;
    }

private:
    std::optional<Error> error_;
};

} // namespace hollow
