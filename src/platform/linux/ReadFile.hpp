#pragma once

#include "ReadResult.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace perflens::platform::linuxos {

inline constexpr std::size_t kDefaultReadLimit = 256 * 1024;

[[nodiscard]] std::expected<std::string, ReadError> read_file(const char* path,
                                                              std::size_t limit = kDefaultReadLimit);

[[nodiscard]] std::expected<std::string, ReadError> read_file(const std::string& path,
                                                              std::size_t limit = kDefaultReadLimit);

[[nodiscard]] std::vector<std::string> list_directory(const char* path);

[[nodiscard]] bool path_exists(const char* path) noexcept;

[[nodiscard]] std::expected<std::string, ReadError> read_symlink(const char* path);

} // namespace perflens::platform::linuxos
