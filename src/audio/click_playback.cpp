#include "audio/click_playback.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace gridphonic::audio {
namespace {

[[nodiscard]] std::int64_t rounded_positive_frame_count(double value)
{
    if (!std::isfinite(value) || value < 1.0) {
        return 1;
    }
    const double capped =
        std::min(value, static_cast<double>(std::numeric_limits<std::int64_t>::max()));
    return static_cast<std::int64_t>(std::llround(capped));
}

} // namespace

ClickPlaybackEngine::ClickPlaybackEngine() = default;

ClickPlaybackEngine::ClickPlaybackEngine(const ClickPlaybackConfig& config)
{
    configure(config);
}

void ClickPlaybackEngine::configure(const ClickPlaybackConfig& config)
{
    frames_per_buffer_ = config.frames_per_buffer;
    channels_ = std::max<std::uint16_t>(config.channels, 1U);
    amplitude_ = std::clamp(config.amplitude, 0.0F, 1.0F);
    const double bpm = std::max(config.tempo_bpm, 1.0);
    beat_interval_frames_ =
        rounded_positive_frame_count((static_cast<double>(config.sample_rate.value) * 60.0) / bpm);
    click_frames_ =
        rounded_positive_frame_count(static_cast<double>(config.sample_rate.value) / 200.0);
}

void ClickPlaybackEngine::start() noexcept
{
    position_.store(0, std::memory_order_relaxed);
    playing_.store(true, std::memory_order_release);
}

void ClickPlaybackEngine::stop() noexcept
{
    playing_.store(false, std::memory_order_release);
}

void ClickPlaybackEngine::reset() noexcept
{
    position_.store(0, std::memory_order_relaxed);
}

bool ClickPlaybackEngine::is_playing() const noexcept
{
    return playing_.load(std::memory_order_acquire);
}

core::SampleFrame ClickPlaybackEngine::position() const noexcept
{
    return core::SampleFrame{position_.load(std::memory_order_relaxed)};
}

core::FramesPerBuffer ClickPlaybackEngine::frames_per_buffer() const noexcept
{
    return frames_per_buffer_;
}

std::uint16_t ClickPlaybackEngine::channels() const noexcept
{
    return channels_;
}

void ClickPlaybackEngine::render_interleaved(std::span<float> output,
                                             core::FramesPerBuffer frames) noexcept
{
    std::ranges::fill(output, 0.0F);
    if (!playing_.load(std::memory_order_acquire) || channels_ == 0) {
        return;
    }

    const auto requested_frames = static_cast<std::size_t>(frames.value);
    const std::size_t available_frames = output.size() / channels_;
    const std::size_t render_frames = std::min(requested_frames, available_frames);
    const auto advanced_frames = static_cast<std::int64_t>(render_frames);
    const std::int64_t block_start =
        position_.fetch_add(advanced_frames, std::memory_order_relaxed);

    for (std::size_t frame = 0; frame < render_frames; ++frame) {
        const std::int64_t absolute_frame = block_start + static_cast<std::int64_t>(frame);
        const std::int64_t beat_phase = absolute_frame % beat_interval_frames_;
        if (beat_phase >= click_frames_) {
            continue;
        }
        const float envelope =
            1.0F - (static_cast<float>(beat_phase) / static_cast<float>(click_frames_));
        const float sample = amplitude_ * envelope;
        const std::size_t sample_base = frame * channels_;
        for (float& channel_sample : output.subspan(sample_base, channels_)) {
            channel_sample = sample;
        }
    }
}

} // namespace gridphonic::audio
