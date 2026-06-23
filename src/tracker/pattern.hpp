#pragma once

#include "core/types.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace gridphonic::tracker {

enum class EffectKind : std::uint8_t
{
    None,
    Arpeggio,
    PortamentoUp,
    PortamentoDown,
    TonePortamento,
    Vibrato,
    Tremolo,
    VolumeSlide,
    PanningSlide,
    PatternBreak,
    PositionJump,
    Retrigger,
    NoteDelay,
    NoteCut,
};

struct PatternCell
{
    std::optional<std::uint8_t> note;
    std::optional<std::uint16_t> instrument;
    std::optional<std::uint8_t> volume;
    std::optional<std::int8_t> pan;
    EffectKind effect{EffectKind::None};
    std::uint8_t effect_value{};
};

struct TrackerEvent
{
    core::PpqTick tick{};
    std::uint16_t channel{};
    PatternCell cell;
};

class Pattern
{
  public:
    Pattern(std::uint16_t channels, std::uint16_t rows);

    [[nodiscard]] std::uint16_t channels() const;
    [[nodiscard]] std::uint16_t rows() const;
    [[nodiscard]] PatternCell& cell(std::uint16_t row, std::uint16_t channel);
    [[nodiscard]] const PatternCell& cell(std::uint16_t row, std::uint16_t channel) const;
    void insert_row(std::uint16_t row);
    void delete_row(std::uint16_t row);

  private:
    std::uint16_t channels_{};
    std::uint16_t rows_{};
    std::vector<PatternCell> cells_;

    [[nodiscard]] std::size_t index(std::uint16_t row, std::uint16_t channel) const;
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
