#pragma once

#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace gridphonic::audio {
struct PlaybackSnapshot;
}

namespace gridphonic::app {

struct LogField
{
    std::string key;
    std::string value;
};

class IApplicationLogger
{
  public:
    virtual ~IApplicationLogger() = default;

    virtual void info(std::string_view category, std::string_view message,
                      std::span<const LogField> fields) = 0;
    virtual void warn(std::string_view category, std::string_view message,
                      std::span<const LogField> fields) = 0;
    virtual void error(std::string_view category, std::string_view message,
                       std::span<const LogField> fields) = 0;
};

class NullApplicationLogger final : public IApplicationLogger
{
  public:
    void info(std::string_view category, std::string_view message,
              std::span<const LogField> fields) override;
    void warn(std::string_view category, std::string_view message,
              std::span<const LogField> fields) override;
    void error(std::string_view category, std::string_view message,
               std::span<const LogField> fields) override;
};

class IPlaybackService
{
  public:
    virtual ~IPlaybackService() = default;

    [[nodiscard]] virtual std::expected<void, std::string>
    start(const audio::PlaybackSnapshot& snapshot) = 0;
    virtual void stop() noexcept = 0;
    [[nodiscard]] virtual bool is_playing() const noexcept = 0;
    [[nodiscard]] virtual std::string_view backend_name() const noexcept = 0;
};

class NullPlaybackService final : public IPlaybackService
{
  public:
    [[nodiscard]] std::expected<void, std::string>
    start(const audio::PlaybackSnapshot& snapshot) override;
    void stop() noexcept override;
    [[nodiscard]] bool is_playing() const noexcept override;
    [[nodiscard]] std::string_view backend_name() const noexcept override;
};

} // namespace gridphonic::app
