#include "tracker/pattern.hpp"

#include <algorithm>
#include <stdexcept>

namespace gridphonic::tracker {

void PatternOrder::append(std::uint32_t pattern_index)
{
    entries_.push_back(pattern_index);
}

const std::vector<std::uint32_t>& PatternOrder::entries() const
{
    return entries_;
}

std::vector<TrackerEvent> sequence_pattern(const Pattern& pattern, core::PpqResolution ppq,
                                           std::uint16_t rows_per_beat)
{
    if (ppq.value <= 0 || rows_per_beat == 0 || rows_per_beat > 64) {
        throw std::invalid_argument{"invalid tracker timing"};
    }
    std::vector<TrackerEvent> events;
    for (std::uint16_t row = 0; row < pattern.rows(); ++row) {
        for (std::uint16_t channel = 0; channel < pattern.channels(); ++channel) {
            const PatternCell& cell = pattern.cell(row, channel);
            if (cell.note || cell.instrument || cell.volume || cell.pan ||
                cell.effect != EffectKind::None || cell.note_action != NoteAction::None) {
                events.push_back(
                    TrackerEvent{.tick = core::PpqTick{(static_cast<std::int64_t>(row) * ppq.value +
                                                        rows_per_beat / 2) /
                                                       rows_per_beat},
                                 .channel = channel,
                                 .cell = cell});
            }
        }
    }
    return events;
}

} // namespace gridphonic::tracker
