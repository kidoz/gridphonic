#include "audio/playback_snapshot.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace gridphonic::audio {
namespace {

// Snapshot sizes are bounded so that one build cannot allocate without limit or hand the
// playback engine a configuration whose work per block is unbounded.
constexpr std::uint32_t max_sample_rate = 768000; // four times the highest supported rate
constexpr std::uint32_t max_metronome_beats = 65536;
constexpr double max_click_length_ms = 1000.0;

[[nodiscard]] std::expected<void, std::string>
validate_options(const PlaybackSnapshotBuildOptions& options)
{
    if (options.settings.sample_rate.value == 0 ||
        options.settings.sample_rate.value > max_sample_rate) {
        return std::unexpected{"sample rate must be in 1..768000"};
    }
    if (options.settings.frames_per_buffer.value == 0) {
        return std::unexpected{"frames per buffer must be positive"};
    }
    if (options.settings.channels == 0) {
        return std::unexpected{"channel count must be positive"};
    }
    if (!std::isfinite(options.settings.click_amplitude) ||
        options.settings.click_amplitude < 0.0F || options.settings.click_amplitude > 1.0F) {
        return std::unexpected{"click amplitude must be finite and in [0, 1]"};
    }
    if (!std::isfinite(options.settings.click_length_ms) ||
        options.settings.click_length_ms <= 0.0 ||
        options.settings.click_length_ms > max_click_length_ms) {
        return std::unexpected{"click length must be finite and at most 1000 ms"};
    }
    if (options.metronome_beats == 0 || options.metronome_beats > max_metronome_beats) {
        return std::unexpected{"metronome beat count must be in 1..65536"};
    }
    return {};
}

void sort_events(std::vector<ScheduledEvent>& events)
{
    std::ranges::stable_sort(events, [](const ScheduledEvent& lhs, const ScheduledEvent& rhs) {
        if (lhs.frame != rhs.frame) {
            return lhs.frame < rhs.frame;
        }
        return static_cast<int>(lhs.kind) < static_cast<int>(rhs.kind);
    });
}

[[nodiscard]] core::SampleFrame beat_to_frame(const core::Project& project, std::uint32_t beat,
                                              core::SampleRate sample_rate)
{
    const auto tick_value = static_cast<std::int64_t>(beat) *
                            static_cast<std::int64_t>(project.tempo_map().ppq().value);
    return project.tempo_map().tick_to_sample_frame(core::PpqTick{tick_value}, sample_rate,
                                                    core::RoundingPolicy::Nearest);
}

} // namespace

std::expected<PlaybackSnapshot, std::string>
build_project_metronome_snapshot(const core::Project& project,
                                 const PlaybackSnapshotBuildOptions& options)
{
    if (auto valid = validate_options(options); !valid) {
        return std::unexpected{valid.error()};
    }
    if (project.tempo_map().ppq().value <= 0) {
        return std::unexpected{"project PPQ resolution must be positive"};
    }

    PlaybackSnapshot snapshot{
        .settings = options.settings,
        .events = {},
        .duration = core::SampleFrame{},
    };
    snapshot.events.reserve(options.metronome_beats);
    for (std::uint32_t beat = 0; beat < options.metronome_beats; ++beat) {
        snapshot.events.push_back(ScheduledEvent{
            .frame = beat_to_frame(project, beat, options.settings.sample_rate),
            .kind = ScheduledEventKind::NoteOn,
            .track = 0,
            .data1 = 60,
            .data2 = 127,
        });
    }
    snapshot.duration =
        beat_to_frame(project, options.metronome_beats, options.settings.sample_rate);
    sort_events(snapshot.events);
    return snapshot;
}

std::expected<PlaybackSnapshot, std::string>
build_tracker_snapshot(const core::Project& project, std::span<const tracker::TrackerEvent> events,
                       const PlaybackSnapshotBuildOptions& options)
{
    if (auto valid = validate_options(options); !valid) {
        return std::unexpected{valid.error()};
    }

    PlaybackSnapshot snapshot{
        .settings = options.settings,
        .events = {},
        .duration = core::SampleFrame{},
    };
    snapshot.events.reserve(events.size());
    std::int64_t highest_frame = 0;
    for (const tracker::TrackerEvent& tracker_event : events) {
        if (!tracker_event.cell.note) {
            continue;
        }

        const core::SampleFrame frame = project.tempo_map().tick_to_sample_frame(
            tracker_event.tick, options.settings.sample_rate, core::RoundingPolicy::Nearest);
        const auto velocity = tracker_event.cell.volume.value_or(127);
        snapshot.events.push_back(ScheduledEvent{
            .frame = frame,
            .kind = ScheduledEventKind::NoteOn,
            .track = tracker_event.channel,
            .data1 = *tracker_event.cell.note,
            .data2 = velocity,
        });
        highest_frame = std::max(highest_frame, frame.value);
    }

    sort_events(snapshot.events);
    const auto tail_frames = static_cast<std::int64_t>(
        std::llround(static_cast<double>(options.settings.sample_rate.value)));
    snapshot.duration = core::SampleFrame{highest_frame + std::max<std::int64_t>(tail_frames, 1)};
    return snapshot;
}

} // namespace gridphonic::audio
