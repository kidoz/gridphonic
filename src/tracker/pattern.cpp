#include "tracker/pattern.hpp"

#include <algorithm>
#include <stdexcept>

namespace gridphonic::tracker {

Pattern::Pattern(std::uint16_t channels, std::uint16_t rows)
    : channels_(channels), rows_(rows), cells_(static_cast<std::size_t>(channels) * rows)
{
    if (channels == 0 || rows == 0) {
        throw std::invalid_argument{"pattern dimensions must be positive"};
    }
}

std::uint16_t Pattern::channels() const
{
    return channels_;
}

std::uint16_t Pattern::rows() const
{
    return rows_;
}

PatternCell& Pattern::cell(std::uint16_t row, std::uint16_t channel)
{
    return cells_.at(index(row, channel));
}

const PatternCell& Pattern::cell(std::uint16_t row, std::uint16_t channel) const
{
    return cells_.at(index(row, channel));
}

void Pattern::insert_row(std::uint16_t row)
{
    const auto insert_at = static_cast<std::ptrdiff_t>(index(std::min(row, rows_), 0));
    cells_.insert(cells_.begin() + insert_at, channels_, PatternCell{});
    ++rows_;
}

void Pattern::delete_row(std::uint16_t row)
{
    if (rows_ <= 1) {
        return;
    }
    const auto erase_at = cells_.begin() + static_cast<std::ptrdiff_t>(index(row, 0));
    cells_.erase(erase_at, erase_at + channels_);
    --rows_;
}

std::size_t Pattern::index(std::uint16_t row, std::uint16_t channel) const
{
    return static_cast<std::size_t>(row) * channels_ + channel;
}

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
    const std::int64_t ticks_per_row = ppq.value / rows_per_beat;
    std::vector<TrackerEvent> events;
    for (std::uint16_t row = 0; row < pattern.rows(); ++row) {
        for (std::uint16_t channel = 0; channel < pattern.channels(); ++channel) {
            const PatternCell& cell = pattern.cell(row, channel);
            if (cell.note || cell.instrument || cell.volume || cell.pan ||
                cell.effect != EffectKind::None) {
                events.push_back(TrackerEvent{
                    .tick = core::PpqTick{row * ticks_per_row}, .channel = channel, .cell = cell});
            }
        }
    }
    return events;
}

} // namespace gridphonic::tracker
