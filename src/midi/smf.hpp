#pragma once

#include "core/types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace gridphonic::midi {

/// Largest Standard MIDI File the importer accepts. Parsed events are an order of magnitude
/// larger than their bytes, so the limit bounds what one import can allocate.
inline constexpr std::size_t max_smf_bytes = std::size_t{32} * 1024 * 1024;

enum class MidiEventKind : std::uint8_t
{
    NoteOff,
    NoteOn,
    ControlChange,
    ProgramChange,
    ChannelPressure,
    PolyKeyPressure,
    PitchBend,
    Tempo,
    TimeSignature,
    Meta,
    SysEx,
};

struct MidiEvent
{
    core::PpqTick tick{};
    MidiEventKind kind{MidiEventKind::Meta};
    std::uint8_t channel{};
    std::uint8_t data1{};
    std::uint8_t data2{};
    std::int32_t value{};
    std::vector<std::uint8_t> payload;
    /// SysEx only: the file carried this event as an F7 escape, not after an F0 status.
    bool sysex_escape{false};
};

struct MidiTrack
{
    std::string name;
    std::vector<MidiEvent> events;
};

struct MidiFile
{
    std::uint16_t format{};
    core::PpqResolution ppq{960};
    std::vector<MidiTrack> tracks;
};

[[nodiscard]] std::expected<MidiFile, std::string> import_smf(std::span<const std::uint8_t> bytes);
[[nodiscard]] std::vector<std::uint8_t> export_smf_type0(const MidiTrack& track,
                                                         core::PpqResolution ppq);
[[nodiscard]] std::vector<std::uint8_t> encode_variable_length_quantity(std::uint32_t value);

} // namespace gridphonic::midi
