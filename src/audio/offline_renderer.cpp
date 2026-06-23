#include "audio/offline_renderer.hpp"

#include <algorithm>

namespace gridphonic::audio {

RenderResult OfflineRenderer::render_click_track(std::span<const ScheduledEvent> events,
                                                 core::SampleFrame duration,
                                                 const RenderSettings& settings) const
{
    std::vector<float> samples(static_cast<std::size_t>(duration.value) * settings.channels, 0.0F);
    for (const ScheduledEvent& event : events) {
        if (event.kind != ScheduledEventKind::NoteOn || event.frame.value < 0 ||
            event.frame >= duration) {
            continue;
        }
        const auto frame = static_cast<std::size_t>(event.frame.value);
        const float amplitude = static_cast<float>(std::clamp(event.data2 / 127.0, 0.0, 1.0));
        for (std::uint16_t channel = 0; channel < settings.channels; ++channel) {
            samples[(frame * settings.channels) + channel] = amplitude;
        }
    }
    return RenderResult{.interleaved = samples, .measurement = dsp::measure_peak_rms(samples)};
}

} // namespace gridphonic::audio
