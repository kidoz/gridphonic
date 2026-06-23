#pragma once

#include "core/types.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace gridphonic::midi {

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
