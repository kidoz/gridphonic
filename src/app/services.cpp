#include "app/services.hpp"

namespace gridphonic::app {

void NullApplicationLogger::info(std::string_view category, std::string_view message,
                                 std::span<const LogField> fields)
{
    static_cast<void>(category);
    static_cast<void>(message);
    static_cast<void>(fields);
}

void NullApplicationLogger::warn(std::string_view category, std::string_view message,
                                 std::span<const LogField> fields)
{
    static_cast<void>(category);
    static_cast<void>(message);
    static_cast<void>(fields);
}

void NullApplicationLogger::error(std::string_view category, std::string_view message,
                                  std::span<const LogField> fields)
{
    static_cast<void>(category);
    static_cast<void>(message);
    static_cast<void>(fields);
}

std::expected<void, std::string> NullPlaybackService::start(const audio::PlaybackSnapshot& snapshot)
{
    static_cast<void>(snapshot);
    return std::unexpected{"no real-time audio backend is configured"};
}

void NullPlaybackService::stop() noexcept {}

bool NullPlaybackService::is_playing() const noexcept
{
    return false;
}

std::string_view NullPlaybackService::backend_name() const noexcept
{
    return "offline";
}

} // namespace gridphonic::app
