#include "io/temporary_file.hpp"

#include <chrono>
#include <system_error>
#include <utility>

namespace gridphonic::io {
namespace {

// Set-id and sticky bits of an existing target are not carried over to the replacement.
[[nodiscard]] constexpr std::filesystem::perms permission_mask()
{
    return std::filesystem::perms::owner_all | std::filesystem::perms::group_all |
           std::filesystem::perms::others_all;
}

[[nodiscard]] std::expected<void, std::string> close_for_commit(std::ofstream& stream,
                                                                const std::filesystem::path& target)
{
    stream.flush();
    const bool written = stream.good();
    stream.close();
    if (!written || stream.fail()) {
        return std::unexpected{"failed to write or close the temporary file for " +
                               target.string()};
    }
    return {};
}

} // namespace

TemporaryFile::TemporaryFile(std::ofstream stream, std::filesystem::path temporary_path,
                             std::filesystem::path target,
                             std::optional<std::filesystem::perms> permissions)
    : stream_(std::move(stream)), temporary_path_(std::move(temporary_path)),
      target_(std::move(target)), permissions_(permissions)
{
}

TemporaryFile::TemporaryFile(TemporaryFile&& other) noexcept
    : stream_(std::move(other.stream_)), temporary_path_(std::move(other.temporary_path_)),
      target_(std::move(other.target_)), permissions_(other.permissions_)
{
    other.temporary_path_.clear();
    other.target_.clear();
    other.permissions_.reset();
}

TemporaryFile::~TemporaryFile()
{
    if (!temporary_path_.empty()) {
        std::error_code ignored;
        std::filesystem::remove(temporary_path_, ignored);
    }
}

std::expected<TemporaryFile, std::string> TemporaryFile::create(const std::filesystem::path& target)
{
    if (target.empty()) {
        return std::unexpected{"cannot save to an empty path"};
    }
    // Follow symlinks so a file reached through a link is saved to the link's destination.
    std::error_code error;
    std::filesystem::path resolved = std::filesystem::weakly_canonical(target, error);
    if (error) {
        resolved = target;
    }
    std::optional<std::filesystem::perms> permissions;
    const auto status = std::filesystem::status(resolved, error);
    if (!error && std::filesystem::is_regular_file(status)) {
        permissions = status.permissions() & permission_mask();
    }

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    for (int attempt = 0; attempt < 16; ++attempt) {
        const std::filesystem::path candidate =
            resolved.string() + ".tmp-" + std::to_string(stamp) + "-" + std::to_string(attempt);
        std::ofstream stream(candidate, std::ios::out | std::ios::binary | std::ios::noreplace);
        if (stream.is_open()) {
            return TemporaryFile{std::move(stream), candidate, resolved, permissions};
        }
    }
    return std::unexpected{"failed to create a temporary file next to " + resolved.string()};
}

std::ostream& TemporaryFile::stream() noexcept
{
    return stream_;
}

std::expected<void, std::string> TemporaryFile::commit()
{
    if (auto closed = close_for_commit(stream_, target_); !closed) {
        return std::unexpected{closed.error()};
    }
    if (permissions_) {
        // Best effort: file systems without permission bits may refuse, and a refused copy
        // must not stop the save.
        std::error_code ignored;
        std::filesystem::permissions(temporary_path_, *permissions_,
                                     std::filesystem::perm_options::replace, ignored);
    }
    std::error_code error;
    std::filesystem::rename(temporary_path_, target_, error);
    if (error) {
        return std::unexpected{"failed to replace " + target_.string() + ": " + error.message()};
    }
    temporary_path_.clear();
    permissions_.reset();
    return {};
}

} // namespace gridphonic::io
