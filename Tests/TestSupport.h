#pragma once

// Tiny dependency-free test harness shared by the Hollow test executables.
//
//   HOLLOW_TEST(SomethingWorks) { Require(1 + 1 == 2, "arithmetic"); }
//   int main(int argc, char** argv) { return hollow::test::RunAll("HollowFooTests", argc, argv); }
//
// Every case runs in isolation inside try/catch, so one failure never hides the others. The
// process exit code is 0 only when all selected cases passed. An optional first argument selects
// the cases whose name contains it (useful when iterating on a single failure).

#include "Engine/Core/Result.h"

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <source_location>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace hollow::test {

class TestFailure : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

namespace detail {

inline std::string Where(const std::source_location& location) {
    std::string file = location.file_name();
    const std::size_t slash = file.find_last_of("/\\");
    if (slash != std::string::npos) {
        file.erase(0, slash + 1);
    }
    return file + ":" + std::to_string(location.line());
}

template <typename T>
std::string Show(const T& value) {
    if constexpr (std::is_enum_v<T>) {
        return std::to_string(static_cast<long long>(value));
    } else if constexpr (std::is_same_v<T, bool>) {
        return value ? "true" : "false";
    } else if constexpr (requires(std::ostringstream& stream) { stream << value; }) {
        std::ostringstream stream;
        stream.precision(9);
        stream << value;
        return stream.str();
    } else if constexpr (requires { std::begin(value); std::end(value); }) {
        // std::array, std::vector, ...: "{a, b, c}" so a failed comparison shows the contents.
        std::string text = "{";
        bool first = true;
        for (const auto& element : value) {
            text += first ? "" : ", ";
            text += Show(element);
            first = false;
        }
        return text + "}";
    } else {
        return "<value>";
    }
}

} // namespace detail

inline void Require(bool condition, std::string_view message,
        std::source_location location = std::source_location::current()) {
    if (!condition) {
        throw TestFailure(detail::Where(location) + ": " + std::string(message));
    }
}

template <typename Actual, typename Expected>
void RequireEqual(const Actual& actual, const Expected& expected, std::string_view message,
        std::source_location location = std::source_location::current()) {
    if (!(actual == expected)) {
        throw TestFailure(detail::Where(location) + ": " + std::string(message) + " (expected "
            + detail::Show(expected) + ", got " + detail::Show(actual) + ")");
    }
}

inline void RequireNear(double actual, double expected, double tolerance, std::string_view message,
        std::source_location location = std::source_location::current()) {
    if (!(std::abs(actual - expected) <= tolerance)) { // also fails for NaN
        throw TestFailure(detail::Where(location) + ": " + std::string(message) + " (expected "
            + detail::Show(expected) + " +/- " + detail::Show(tolerance) + ", got "
            + detail::Show(actual) + ")");
    }
}

template <typename Exception = std::exception, typename Operation>
void RequireThrows(Operation&& operation, std::string_view message,
        std::source_location location = std::source_location::current()) {
    try {
        operation();
    } catch (const Exception&) {
        return;
    } catch (const std::exception& other) {
        throw TestFailure(detail::Where(location) + ": " + std::string(message)
            + " (threw an unexpected exception type: " + other.what() + ")");
    }
    throw TestFailure(detail::Where(location) + ": " + std::string(message)
        + " (no exception was thrown)");
}

// Requires a failed Result with the given code whose message contains `needle`.
template <typename T>
void RequireError(const Result<T>& result, ErrorCode code, std::string_view needle,
        std::source_location location = std::source_location::current()) {
    if (result.HasValue()) {
        throw TestFailure(detail::Where(location) + ": expected an error containing '"
            + std::string(needle) + "' but the operation succeeded");
    }
    const Error& error = result.GetError();
    if (error.code != code) {
        throw TestFailure(detail::Where(location) + ": wrong error code, expected "
            + std::string(ToString(code)) + ", got " + error.Describe());
    }
    if (error.message.find(needle) == std::string::npos) {
        throw TestFailure(detail::Where(location) + ": error message does not mention '"
            + std::string(needle) + "': " + error.Describe());
    }
}

// Requires success and returns the value (a failure is reported with the Result's own error).
template <typename T>
T& RequireValue(Result<T>& result, std::source_location location = std::source_location::current()) {
    if (!result.HasValue()) {
        throw TestFailure(detail::Where(location) + ": unexpected error: "
            + result.GetError().Describe());
    }
    return result.Value();
}

// Same for a temporary: `auto texture = RequireValue(manager.LoadTexture("a.png"));`.
template <typename T>
T RequireValue(Result<T>&& result, std::source_location location = std::source_location::current()) {
    if (!result.HasValue()) {
        throw TestFailure(detail::Where(location) + ": unexpected error: "
            + result.GetError().Describe());
    }
    return std::move(result).Value();
}

inline void RequireOk(const Result<void>& result,
        std::source_location location = std::source_location::current()) {
    if (!result.HasValue()) {
        throw TestFailure(detail::Where(location) + ": unexpected error: "
            + result.GetError().Describe());
    }
}

struct TestCase {
    const char* name;
    void (*function)();
};

inline std::filesystem::path& ExecutablePathStorage() {
    static std::filesystem::path path;
    return path;
}

// Directory of the running test executable (taken from argv[0], which CTest sets to the full
// path). CMake copies the repository's Assets/ folder next to every test executable.
inline std::filesystem::path TestBinaryDirectory() {
    return std::filesystem::absolute(ExecutablePathStorage()).parent_path();
}
inline std::filesystem::path TestAssetsDirectory() { return TestBinaryDirectory() / "Assets"; }
// Test-only files (deliberately malformed models, ...) that CMake copies next to the executable from
// Tests/Fixtures; they are kept out of Assets/ so that they never ship with the game.
inline std::filesystem::path TestFixturesDirectory() { return TestBinaryDirectory() / "Fixtures"; }

inline std::vector<TestCase>& Registry() {
    static std::vector<TestCase> cases;
    return cases;
}

struct Registrar {
    Registrar(const char* name, void (*function)()) { Registry().push_back({name, function}); }
};

inline int RunAll(const char* suite, int argc, char** argv) {
    if (argc > 0 && argv[0] != nullptr) {
        ExecutablePathStorage() = argv[0];
    }
    const std::string filter = argc > 1 ? argv[1] : "";
    std::size_t run = 0;
    std::size_t failed = 0;
    for (const TestCase& test : Registry()) {
        if (!filter.empty() && std::string_view(test.name).find(filter) == std::string_view::npos) {
            continue;
        }
        ++run;
        try {
            test.function();
            std::cout << "  ok    " << test.name << '\n';
        } catch (const std::exception& error) {
            ++failed;
            std::cout << "  FAIL  " << test.name << ": " << error.what() << '\n';
        } catch (...) {
            ++failed;
            std::cout << "  FAIL  " << test.name << ": unknown exception\n";
        }
        std::cout.flush();
    }
    if (run == 0) {
        std::cerr << "FAIL: " << suite << ": no test matched the filter '" << filter << "'\n";
        return EXIT_FAILURE;
    }
    if (failed != 0) {
        std::cout << "FAIL: " << suite << ": " << failed << " of " << run << " test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "PASS: " << suite << " (" << run << " tests)\n";
    return EXIT_SUCCESS;
}

} // namespace hollow::test

#define HOLLOW_TEST(name)                                                              \
    static void name();                                                                \
    static const ::hollow::test::Registrar hollow_registrar_##name(#name, &name);      \
    static void name()
