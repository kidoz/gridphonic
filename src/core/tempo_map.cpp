#include "core/tempo_map.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gridphonic::core {
namespace {

[[nodiscard]] double seconds_per_tick(TempoBpm bpm, PpqResolution ppq)
{
    return 60.0 / (bpm.value * static_cast<double>(ppq.value));
}

[[nodiscard]] std::int64_t round_sample(double value, RoundingPolicy policy)
{
    switch (policy) {
    case RoundingPolicy::Nearest:
        return static_cast<std::int64_t>(std::llround(value));
    case RoundingPolicy::Floor:
        return static_cast<std::int64_t>(std::floor(value));
    case RoundingPolicy::Ceiling:
        return static_cast<std::int64_t>(std::ceil(value));
    }
    return static_cast<std::int64_t>(std::llround(value));
}

} // namespace

TempoMap::TempoMap(PpqResolution ppq)
    : ppq_(ppq), tempo_changes_{{PpqTick{0}, TempoBpm{120.0}}},
      time_signature_changes_{{PpqTick{0}, TimeSignature{4, 4}}}
{
}

PpqResolution TempoMap::ppq() const
{
    return ppq_;
}

std::expected<void, std::string> TempoMap::add_tempo_change(PpqTick tick, TempoBpm bpm)
{
    if (ppq_.value <= 0) {
        return std::unexpected{"PPQ resolution must be positive"};
    }
    if (tick.value < 0) {
        return std::unexpected{"tempo change tick must be non-negative"};
    }
    if (!std::isfinite(bpm.value) || bpm.value <= 0.0) {
        return std::unexpected{"tempo BPM must be finite and positive"};
    }
    auto existing = std::ranges::find(tempo_changes_, tick, &TempoChange::tick);
    if (existing != tempo_changes_.end()) {
        existing->bpm = bpm;
    } else {
        tempo_changes_.push_back({tick, bpm});
    }
    sort_and_deduplicate();
    return {};
}

std::expected<void, std::string> TempoMap::add_time_signature_change(PpqTick tick,
                                                                     TimeSignature signature)
{
    if (tick.value < 0) {
        return std::unexpected{"time-signature change tick must be non-negative"};
    }
    if (signature.numerator == 0 || signature.denominator == 0) {
        return std::unexpected{"time signature values must be positive"};
    }
    auto existing = std::ranges::find(time_signature_changes_, tick, &TimeSignatureChange::tick);
    if (existing != time_signature_changes_.end()) {
        existing->signature = signature;
    } else {
        time_signature_changes_.push_back({tick, signature});
    }
    sort_and_deduplicate();
    return {};
}

Seconds TempoMap::tick_to_seconds(PpqTick tick) const
{
    if (tick.value <= 0) {
        return Seconds{0.0};
    }

    double seconds = 0.0;
    for (std::size_t index = 0; index < tempo_changes_.size(); ++index) {
        const TempoChange& current = tempo_changes_[index];
        const std::int64_t segment_start = current.tick.value;
        const std::int64_t segment_end = index + 1 < tempo_changes_.size()
                                             ? tempo_changes_[index + 1].tick.value
                                             : std::numeric_limits<std::int64_t>::max();

        if (tick.value <= segment_start) {
            break;
        }

        const std::int64_t bounded_end = std::min(tick.value, segment_end);
        const std::int64_t delta_ticks = bounded_end - segment_start;
        if (delta_ticks > 0) {
            seconds += static_cast<double>(delta_ticks) * seconds_per_tick(current.bpm, ppq_);
        }
        if (tick.value <= segment_end) {
            break;
        }
    }
    return Seconds{seconds};
}

PpqTick TempoMap::seconds_to_tick(Seconds seconds) const
{
    if (seconds.value <= 0.0) {
        return PpqTick{0};
    }

    double consumed_seconds = 0.0;
    for (std::size_t index = 0; index < tempo_changes_.size(); ++index) {
        const TempoChange& current = tempo_changes_[index];
        const std::int64_t segment_start = current.tick.value;
        const std::int64_t segment_end = index + 1 < tempo_changes_.size()
                                             ? tempo_changes_[index + 1].tick.value
                                             : std::numeric_limits<std::int64_t>::max();
        const double segment_seconds =
            static_cast<double>(segment_end - segment_start) * seconds_per_tick(current.bpm, ppq_);

        if (consumed_seconds + segment_seconds >= seconds.value) {
            const double remaining = seconds.value - consumed_seconds;
            const auto ticks = static_cast<std::int64_t>(
                std::llround(remaining / seconds_per_tick(current.bpm, ppq_)));
            return PpqTick{segment_start + ticks};
        }
        consumed_seconds += segment_seconds;
    }
    return PpqTick{0};
}

SampleFrame TempoMap::tick_to_sample_frame(PpqTick tick, SampleRate sample_rate,
                                           RoundingPolicy policy) const
{
    const Seconds seconds = tick_to_seconds(tick);
    return SampleFrame{
        round_sample(seconds.value * static_cast<double>(sample_rate.value), policy)};
}

PpqTick TempoMap::sample_frame_to_tick(SampleFrame frame, SampleRate sample_rate) const
{
    if (sample_rate.value == 0) {
        return PpqTick{0};
    }
    return seconds_to_tick(Seconds{static_cast<double>(frame.value) / sample_rate.value});
}

PpqTick TempoMap::wrap_tick(PpqTick tick, PpqTick loop_start, PpqTick loop_end) const
{
    if (loop_end.value <= loop_start.value || tick.value < loop_end.value) {
        return tick;
    }
    const std::int64_t length = loop_end.value - loop_start.value;
    const std::int64_t offset = (tick.value - loop_start.value) % length;
    return PpqTick{loop_start.value + offset};
}

const std::vector<TempoChange>& TempoMap::tempo_changes() const
{
    return tempo_changes_;
}

const std::vector<TimeSignatureChange>& TempoMap::time_signature_changes() const
{
    return time_signature_changes_;
}

void TempoMap::sort_and_deduplicate()
{
    std::ranges::sort(tempo_changes_, {}, &TempoChange::tick);
    auto tempo_last = std::ranges::unique(tempo_changes_, {}, &TempoChange::tick);
    tempo_changes_.erase(tempo_last.begin(), tempo_last.end());

    std::ranges::sort(time_signature_changes_, {}, &TimeSignatureChange::tick);
    auto signature_last =
        std::ranges::unique(time_signature_changes_, {}, &TimeSignatureChange::tick);
    time_signature_changes_.erase(signature_last.begin(), signature_last.end());
}

} // namespace gridphonic::core
