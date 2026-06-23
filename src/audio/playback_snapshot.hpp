#pragma once

#include "audio/scheduler.hpp"
#include "core/project.hpp"
#include "core/types.hpp"
#include "tracker/pattern.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace gridphonic::audio {

struct PlaybackSnapshotSettings
{
    core::SampleRate sample_rate{48000};
    core::FramesPerBuffer frames_per_buffer{256};
    std::uint16_t channels{2};
    float click_amplitude{0.20F};
    double click_length_ms{5.0};
};

struct PlaybackSnapshot
{
    PlaybackSnapshotSettings settings;
    std::vector<ScheduledEvent> events;
    core::SampleFrame duration{};
};

struct PlaybackSnapshotBuildOptions
{
    PlaybackSnapshotSettings settings;
    std::uint32_t metronome_beats{16};
};

[[nodiscard]] std::expected<PlaybackSnapshot, std::string>
build_project_metronome_snapshot(const core::Project& project,
                                 const PlaybackSnapshotBuildOptions& options = {});

[[nodiscard]] std::expected<PlaybackSnapshot, std::string>
build_tracker_snapshot(const core::Project& project, std::span<const tracker::TrackerEvent> events,
                       const PlaybackSnapshotBuildOptions& options = {});

} // namespace gridphonic::audio
