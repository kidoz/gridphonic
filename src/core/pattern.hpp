#pragma once
#include "core/types.hpp"

#include <cstdint>
#include <optional>
#include <vector>
namespace gridphonic::core {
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

enum class NoteAction : std::uint8_t
{
    None,
    Off,
    Cut
};

struct PatternCell
{
    std::optional<std::uint8_t> note;
    std::optional<std::uint16_t> instrument;
    std::optional<std::uint8_t> volume;
    std::optional<std::int8_t> pan;
    EffectKind effect{EffectKind::None};
    std::uint8_t effect_value{};
    NoteAction note_action{NoteAction::None};
    bool operator==(const PatternCell&) const = default;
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

} // namespace gridphonic::core
