#include "audio/offline_renderer.hpp"

#include "audio/click_playback.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <new>
#include <span>
#include <utility>
#include <vector>

namespace gridphonic::audio {
namespace {

constexpr std::uint32_t render_block_frames = 4096;

// The click matches what playback uses, so both paths produce the same samples.
constexpr float render_click_amplitude = 1.0F;
constexpr double render_click_length_ms = 5.0;

} // namespace

std::expected<RenderResult, std::string>
OfflineRenderer::render_click_track(std::span<const ScheduledEvent> events,
                                    core::SampleFrame duration,
                                    const RenderSettings& settings) const
{
    if (duration.value < 0 || settings.channels == 0 || settings.sample_rate.value == 0) {
        return std::unexpected{"render duration, channel count and sample rate must be positive"};
    }
    const auto sample_count = static_cast<std::uint64_t>(duration.value) * settings.channels;
    if (sample_count >
        static_cast<std::uint64_t>(std::numeric_limits<std::ptrdiff_t>::max() / sizeof(float))) {
        return std::unexpected{"render is too large"};
    }

    PlaybackSnapshot snapshot;
    snapshot.settings = PlaybackSnapshotSettings{
        .sample_rate = settings.sample_rate,
        .frames_per_buffer = core::FramesPerBuffer{render_block_frames},
        .channels = settings.channels,
        .click_amplitude = render_click_amplitude,
        .click_length_ms = render_click_length_ms,
    };
    snapshot.duration = duration;
    snapshot.events.reserve(events.size());
    std::ranges::copy_if(events, std::back_inserter(snapshot.events),
                         [duration](const ScheduledEvent& event) {
                             return event.frame.value >= 0 && event.frame.value < duration.value;
                         });

    ClickPlaybackEngine engine{ClickPlaybackConfig{
        .sample_rate = settings.sample_rate,
        .frames_per_buffer = core::FramesPerBuffer{render_block_frames},
        .channels = settings.channels,
        .amplitude = render_click_amplitude,
        .click_length_ms = render_click_length_ms,
    }};
    engine.load_snapshot(snapshot);
    engine.start();

    RenderResult result;
    try {
        result.interleaved.assign(static_cast<std::size_t>(sample_count), 0.0F);
    } catch (const std::bad_alloc&) {
        return std::unexpected{"render is too large for the available memory"};
    }
    std::int64_t rendered = 0;
    while (rendered < duration.value) {
        const auto frames = static_cast<std::uint32_t>(
            std::min<std::int64_t>(duration.value - rendered, render_block_frames));
        const auto offset = static_cast<std::size_t>(rendered) * settings.channels;
        engine.render_interleaved(std::span<float>{result.interleaved}.subspan(
                                      offset, static_cast<std::size_t>(frames) * settings.channels),
                                  core::FramesPerBuffer{frames});
        rendered += frames;
    }
    engine.stop();
    result.measurement = dsp::measure_peak_rms(result.interleaved);
    return result;
}

} // namespace gridphonic::audio
