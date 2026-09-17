#pragma once

#include "core/pattern.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace gridphonic::tracker {

using core::EffectKind;
using core::NoteAction;
using core::Pattern;
using core::PatternCell;

struct TrackerEvent
{
    core::PpqTick tick{};
    std::uint16_t channel{};
    PatternCell cell;
};

class PatternOrder
{
  public:
    void append(std::uint32_t pattern_index);
    [[nodiscard]] const std::vector<std::uint32_t>& entries() const;

  private:
    std::vector<std::uint32_t> entries_;
};

[[nodiscard]] std::vector<TrackerEvent>
sequence_pattern(const Pattern& pattern, core::PpqResolution ppq, std::uint16_t rows_per_beat);

} // namespace gridphonic::tracker
