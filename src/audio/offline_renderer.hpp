#pragma once

#include "audio/scheduler.hpp"
#include "dsp/gain.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace gridphonic::audio {

struct RenderSettings
{
    core::SampleRate sample_rate{48000};
    std::uint16_t channels{2};
    std::uint32_t seed{0};
};

struct RenderResult
{
    std::vector<float> interleaved;
    dsp::PeakRms measurement;
};

/// Renders the click of each note-on event with the synthesis that `ClickPlaybackEngine` uses
/// for playback, so an offline render and live playback of the same events agree sample for
/// sample.
class OfflineRenderer
{
  public:
    [[nodiscard]] std::expected<RenderResult, std::string>
    render_click_track(std::span<const ScheduledEvent> events, core::SampleFrame duration,
                       const RenderSettings& settings) const;
};

} // namespace gridphonic::audio
