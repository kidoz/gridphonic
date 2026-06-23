#pragma once

#include "core/types.hpp"

#include <atomic>
#include <cstdint>
#include <span>

namespace gridphonic::audio {

struct ClickPlaybackConfig
{
    core::SampleRate sample_rate{48000};
    core::FramesPerBuffer frames_per_buffer{256};
    std::uint16_t channels{2};
    double tempo_bpm{120.0};
    float amplitude{0.20F};
};

class ClickPlaybackEngine
{
  public:
    ClickPlaybackEngine();
    explicit ClickPlaybackEngine(const ClickPlaybackConfig& config);

    void configure(const ClickPlaybackConfig& config);
    void start() noexcept;
    void stop() noexcept;
    void reset() noexcept;

    [[nodiscard]] bool is_playing() const noexcept;
    [[nodiscard]] core::SampleFrame position() const noexcept;
    [[nodiscard]] core::FramesPerBuffer frames_per_buffer() const noexcept;
    [[nodiscard]] std::uint16_t channels() const noexcept;

    void render_interleaved(std::span<float> output, core::FramesPerBuffer frames) noexcept;

  private:
    std::atomic<bool> playing_{false};
    std::atomic<std::int64_t> position_{0};
    core::FramesPerBuffer frames_per_buffer_{256};
    std::int64_t beat_interval_frames_{24000};
    std::int64_t click_frames_{240};
    std::uint16_t channels_{2};
    float amplitude_{0.20F};
};

} // namespace gridphonic::audio
