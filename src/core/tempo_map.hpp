#pragma once

#include "core/types.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace gridphonic::core {

enum class RoundingPolicy : std::uint8_t
{
    Nearest,
    Floor,
    Ceiling,
};

struct TempoChange
{
    PpqTick tick{};
    TempoBpm bpm{120.0};
};

struct TimeSignatureChange
{
    PpqTick tick{};
    TimeSignature signature{};
};

/// Tick/second/sample-frame conversion over a segmented tempo map.
class TempoMap
{
  public:
    /// @throw std::invalid_argument when `ppq` is not positive.
    explicit TempoMap(PpqResolution ppq = PpqResolution{960});

    [[nodiscard]] PpqResolution ppq() const;
    [[nodiscard]] std::expected<void, std::string> add_tempo_change(PpqTick tick, TempoBpm bpm);
    [[nodiscard]] std::expected<void, std::string>
    add_time_signature_change(PpqTick tick, TimeSignature signature);

    [[nodiscard]] Seconds tick_to_seconds(PpqTick tick) const;
    [[nodiscard]] PpqTick seconds_to_tick(Seconds seconds) const;
    [[nodiscard]] SampleFrame
    tick_to_sample_frame(PpqTick tick, SampleRate sample_rate,
                         RoundingPolicy policy = RoundingPolicy::Nearest) const;
    [[nodiscard]] PpqTick sample_frame_to_tick(SampleFrame frame, SampleRate sample_rate) const;
    [[nodiscard]] PpqTick wrap_tick(PpqTick tick, PpqTick loop_start, PpqTick loop_end) const;
    [[nodiscard]] const std::vector<TempoChange>& tempo_changes() const;
    [[nodiscard]] const std::vector<TimeSignatureChange>& time_signature_changes() const;

  private:
    PpqResolution ppq_;
    std::vector<TempoChange> tempo_changes_;
    std::vector<TimeSignatureChange> time_signature_changes_;

    void sort_and_deduplicate();
};

} // namespace gridphonic::core
