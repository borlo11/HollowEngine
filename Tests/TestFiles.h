#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace hollow::test {

// Unique scratch directory under the system temp folder, deleted (recursively) on destruction.
class TempDirectory {
public:
    TempDirectory() {
        std::random_device device;
        const std::uint64_t salt = (static_cast<std::uint64_t>(device()) << 32) ^ device();
        path_ = std::filesystem::temp_directory_path()
            / ("hollow-test-" + std::to_string(salt) + "-"
               + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(path_);
    }
    ~TempDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    TempDirectory(const TempDirectory&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;

    [[nodiscard]] const std::filesystem::path& Path() const noexcept { return path_; }

    std::filesystem::path Write(const std::filesystem::path& relative, std::span<const std::uint8_t> bytes) const {
        return Write(relative, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    }

    // Writes (creating parent folders) and returns the file's full path.
    std::filesystem::path Write(const std::filesystem::path& relative, std::string_view bytes) const {
        const std::filesystem::path full = path_ / relative;
        std::filesystem::create_directories(full.parent_path());
        std::ofstream stream(full, std::ios::binary | std::ios::trunc);
        if (!stream) {
            throw std::runtime_error("Cannot create test file " + full.string());
        }
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        stream.close();
        if (!stream) {
            throw std::runtime_error("Cannot write test file " + full.string());
        }
        return full;
    }

private:
    std::filesystem::path path_;
};

// The smallest valid GIF (1x1, one frame). WIC can decode it, but the engine accepts only
// PNG, JPEG and BMP, so it is the stock "valid image in an unsupported container".
inline const std::vector<std::uint8_t> kTinyGif = {
    0x47, 0x49, 0x46, 0x38, 0x39, 0x61, 0x01, 0x00, 0x01, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0xFF, 0x21, 0xF9, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x2C, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x01, 0x00, 0x00, 0x02, 0x02, 0x44, 0x01, 0x00, 0x3B};

inline std::vector<std::uint8_t> ReadAllBytes(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("Cannot open " + file.string());
    }
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(stream)),
                                     std::istreambuf_iterator<char>());
}

} // namespace hollow::test
