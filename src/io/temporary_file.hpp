#pragma once

#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

namespace gridphonic::io {

/// Exclusive, uniquely named temporary file used to replace a user file atomically.
///
/// The file is created next to the target it will replace and removes itself when destroyed,
/// so a failed write leaves nothing behind. `commit()` closes the file and renames it over the
/// target. A symlinked target is followed, so the link's destination is what gets replaced.
class [[nodiscard]] TemporaryFile
{
  public:
    /// Creates `<target>.tmp-<stamp>-<attempt>` without replacing any existing file.
    [[nodiscard]] static std::expected<TemporaryFile, std::string>
    create(const std::filesystem::path& target);

    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;
    TemporaryFile(TemporaryFile&& other) noexcept;
    TemporaryFile& operator=(TemporaryFile&&) = delete;
    ~TemporaryFile();

    /// Stream that receives the replacement content.
    [[nodiscard]] std::ostream& stream() noexcept;

    /// Closes the file and renames it over the target. The permission bits of an existing
    /// target are copied first so that replacing it does not widen access to it.
    [[nodiscard]] std::expected<void, std::string> commit();

  private:
    TemporaryFile(std::ofstream stream, std::filesystem::path temporary_path,
                  std::filesystem::path target, std::optional<std::filesystem::perms> permissions);

    std::ofstream stream_;
    std::filesystem::path temporary_path_;
    std::filesystem::path target_;
    std::optional<std::filesystem::perms> permissions_;
};

} // namespace gridphonic::io
