#pragma once

#include "core/project.hpp"

#include <expected>
#include <filesystem>
#include <string>

namespace gridphonic::io {

[[nodiscard]] std::string serialize_project(const core::Project& project);
[[nodiscard]] std::expected<core::Project, std::string> parse_project(std::string_view text);
[[nodiscard]] std::expected<void, std::string> save_project(const std::filesystem::path& path,
                                                            const core::Project& project);
[[nodiscard]] std::expected<core::Project, std::string>
load_project(const std::filesystem::path& path);

} // namespace gridphonic::io
