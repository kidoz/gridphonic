#include "audio/click_playback.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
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
    click_frames_ = rounded_positive_frame_count(
        (static_cast<double>(config.sample_rate.value) * config.click_length_ms) / 1000.0);
}

void ClickPlaybackEngine::load_snapshot(const PlaybackSnapshot& snapshot)
{
    configure(ClickPlaybackConfig{
        .sample_rate = snapshot.settings.sample_rate,
        .frames_per_buffer = snapshot.settings.frames_per_buffer,
        .channels = snapshot.settings.channels,
        .amplitude = snapshot.settings.click_amplitude,
        .click_length_ms = snapshot.settings.click_length_ms,
    });
    events_ = snapshot.events;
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
    const std::int64_t block_end = block_start + advanced_frames;
    const std::int64_t earliest_event = block_start - click_frames_ + 1;

    for (const ScheduledEvent& event : events_) {
        if (event.kind != ScheduledEventKind::NoteOn) {
            continue;
        }
        if (event.frame.value < earliest_event) {
            continue;
        }
        if (event.frame.value >= block_end) {
            break;
        }

        const std::int64_t first_frame = std::max(block_start, event.frame.value);
        const std::int64_t last_frame = std::min(block_end, event.frame.value + click_frames_);
        const float velocity = static_cast<float>(event.data2) / 127.0F;
        for (std::int64_t absolute_frame = first_frame; absolute_frame < last_frame;
             ++absolute_frame) {
            const std::int64_t click_phase = absolute_frame - event.frame.value;
            const float envelope =
                1.0F - (static_cast<float>(click_phase) / static_cast<float>(click_frames_));
            const float sample = amplitude_ * velocity * envelope;
            const auto frame = static_cast<std::size_t>(absolute_frame - block_start);
            const std::size_t sample_base = frame * channels_;
            for (float& channel_sample : output.subspan(sample_base, channels_)) {
                channel_sample += sample;
            }
        }
    }
}

} // namespace gridphonic::audio
