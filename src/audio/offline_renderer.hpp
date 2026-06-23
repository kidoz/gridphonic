#pragma once

#include "audio/scheduler.hpp"
#include "dsp/gain.hpp"

#include <cstdint>
#include <span>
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

class OfflineRenderer
{
  public:
    [[nodiscard]] RenderResult render_click_track(std::span<const ScheduledEvent> events,
                                                  core::SampleFrame duration,
                                                  const RenderSettings& settings) const;
};

} // namespace gridphonic::audio
