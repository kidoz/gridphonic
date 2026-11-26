#include "midi/smf.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>

namespace gridphonic::midi {
namespace {

class Reader
{
  public:
    explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    [[nodiscard]] bool can_read(std::size_t count) const
    {
        return offset_ <= bytes_.size() && count <= bytes_.size() - offset_;
    }

    [[nodiscard]] std::expected<std::uint8_t, std::string> u8()
    {
        if (!can_read(1)) {
            return std::unexpected{"unexpected end of MIDI data"};
        }
        return bytes_[offset_++];
    }

    [[nodiscard]] std::expected<std::uint16_t, std::string> be16()
    {
        auto high = u8();
        auto low = u8();
        if (!high || !low) {
            return std::unexpected{"unexpected end of MIDI data"};
        }
        return static_cast<std::uint16_t>((static_cast<std::uint32_t>(*high) << 8U) | *low);
    }

    [[nodiscard]] std::expected<std::uint32_t, std::string> be32()
    {
        std::uint32_t value = 0;
        for (int index = 0; index < 4; ++index) {
            auto byte = u8();
            if (!byte) {
                return std::unexpected{"unexpected end of MIDI data"};
            }
            value = (value << 8U) | *byte;
        }
        return value;
    }

    [[nodiscard]] std::expected<std::uint32_t, std::string> vlq()
    {
        std::uint32_t value = 0;
        for (int index = 0; index < 4; ++index) {
            auto byte = u8();
            if (!byte) {
                return std::unexpected{"truncated variable-length quantity"};
            }
            value = (value << 7U) | (*byte & 0x7FU);
            if ((*byte & 0x80U) == 0U) {
                return value;
            }
        }
        return std::unexpected{"variable-length quantity is too long"};
    }

    [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> bytes(std::size_t count)
    {
        if (!can_read(count)) {
            return std::unexpected{"unexpected end of MIDI data"};
        }
        std::vector<std::uint8_t> result(bytes_.begin() + static_cast<std::ptrdiff_t>(offset_),
                                         bytes_.begin() +
                                             static_cast<std::ptrdiff_t>(offset_ + count));
        offset_ += count;
        return result;
    }

    void skip(std::size_t count)
    {
        offset_ = std::min(offset_ + count, bytes_.size());
    }

    [[nodiscard]] std::size_t offset() const
    {
        return offset_;
    }

  private:
    std::span<const std::uint8_t> bytes_;
    std::size_t offset_{};
};

[[nodiscard]] bool equal_tag(std::span<const std::uint8_t> bytes, std::array<char, 4> tag)
{
    return bytes.size() == tag.size() && std::ranges::equal(bytes, tag, {}, [](std::uint8_t byte) {
               return static_cast<char>(byte);
           });
}

void append_be16(std::vector<std::uint8_t>& out, std::uint16_t value)
{
    out.push_back(static_cast<std::uint8_t>((static_cast<std::uint32_t>(value) >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
}

void append_be32(std::vector<std::uint8_t>& out, std::uint32_t value)
{
    out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((static_cast<std::uint32_t>(value) >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
}

void append_delta(std::vector<std::uint8_t>& out, std::uint32_t delta)
{
    auto encoded = encode_variable_length_quantity(delta);
    out.insert(out.end(), encoded.begin(), encoded.end());
}

void append_meta(std::vector<std::uint8_t>& out, std::uint8_t type,
                 std::span<const std::uint8_t> payload)
{
    out.push_back(0xFFU);
    out.push_back(type);
    append_delta(out, static_cast<std::uint32_t>(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
}

[[nodiscard]] std::vector<std::uint8_t> tempo_payload(std::int32_t microseconds_per_quarter)
{
    const auto value = static_cast<std::uint32_t>(microseconds_per_quarter);
    return {
        static_cast<std::uint8_t>((value >> 16U) & 0xFFU),
        static_cast<std::uint8_t>((value >> 8U) & 0xFFU),
        static_cast<std::uint8_t>(value & 0xFFU),
    };
}

[[nodiscard]] std::uint8_t denominator_exponent(std::uint8_t denominator)
{
    std::uint8_t exponent = 0;
    while (denominator > 1U) {
        denominator = static_cast<std::uint8_t>(denominator >> 1U);
        ++exponent;
    }
    return exponent;
}

[[nodiscard]] constexpr bool is_data_byte(std::uint8_t byte)
{
    return (byte & 0x80U) == 0U;
}

[[nodiscard]] bool append_event(std::vector<std::uint8_t>& track_data, const MidiEvent& event)
{
    // A data byte with its high bit set would read as the next event's status byte in the
    // exported file, so an event carrying one is left out rather than written corrupt.
    const bool has_data2 =
        event.kind == MidiEventKind::NoteOff || event.kind == MidiEventKind::NoteOn ||
        event.kind == MidiEventKind::PolyKeyPressure ||
        event.kind == MidiEventKind::ControlChange || event.kind == MidiEventKind::PitchBend;
    const bool has_data1 = has_data2 || event.kind == MidiEventKind::ProgramChange ||
                           event.kind == MidiEventKind::ChannelPressure;
    if ((has_data1 && !is_data_byte(event.data1)) || (has_data2 && !is_data_byte(event.data2))) {
        return false;
    }

    switch (event.kind) {
    case MidiEventKind::NoteOff:
        track_data.push_back(static_cast<std::uint8_t>(0x80U | (event.channel & 0x0FU)));
        track_data.push_back(event.data1);
        track_data.push_back(event.data2);
        return true;
    case MidiEventKind::NoteOn:
        track_data.push_back(static_cast<std::uint8_t>(0x90U | (event.channel & 0x0FU)));
        track_data.push_back(event.data1);
        track_data.push_back(event.data2);
        return true;
    case MidiEventKind::PolyKeyPressure:
        track_data.push_back(static_cast<std::uint8_t>(0xA0U | (event.channel & 0x0FU)));
        track_data.push_back(event.data1);
        track_data.push_back(event.data2);
        return true;
    case MidiEventKind::ControlChange:
        track_data.push_back(static_cast<std::uint8_t>(0xB0U | (event.channel & 0x0FU)));
        track_data.push_back(event.data1);
        track_data.push_back(event.data2);
        return true;
    case MidiEventKind::ProgramChange:
        track_data.push_back(static_cast<std::uint8_t>(0xC0U | (event.channel & 0x0FU)));
        track_data.push_back(event.data1);
        return true;
    case MidiEventKind::ChannelPressure:
        track_data.push_back(static_cast<std::uint8_t>(0xD0U | (event.channel & 0x0FU)));
        track_data.push_back(event.data1);
        return true;
    case MidiEventKind::PitchBend:
        track_data.push_back(static_cast<std::uint8_t>(0xE0U | (event.channel & 0x0FU)));
        track_data.push_back(
            static_cast<std::uint8_t>(static_cast<std::uint32_t>(event.value) & 0x7FU));
        track_data.push_back(
            static_cast<std::uint8_t>((static_cast<std::uint32_t>(event.value) >> 7U) & 0x7FU));
        return true;
    case MidiEventKind::Tempo: {
        if (event.value <= 0 || event.value > 0xFFFFFF) {
            return false;
        }
        const auto payload = tempo_payload(event.value);
        append_meta(track_data, 0x51U, payload);
        return true;
    }
    case MidiEventKind::TimeSignature: {
        if (event.data1 == 0) {
            return false;
        }
        const std::array payload{
            event.data1,
            denominator_exponent(event.data2 == 0 ? 4 : event.data2),
            std::uint8_t{24},
            std::uint8_t{8},
        };
        append_meta(track_data, 0x58U, payload);
        return true;
    }
    case MidiEventKind::Meta:
        append_meta(track_data, event.data1, event.payload);
        return true;
    case MidiEventKind::SysEx:
        track_data.push_back(event.sysex_escape ? 0xF7U : 0xF0U);
        append_delta(track_data, static_cast<std::uint32_t>(event.payload.size()));
        track_data.insert(track_data.end(), event.payload.begin(), event.payload.end());
        return true;
    }
    return false;
}

[[nodiscard]] std::expected<MidiTrack, std::string> parse_track(std::span<const std::uint8_t> bytes)
{
    Reader reader(bytes);
    MidiTrack track;
    std::uint8_t running_status = 0;
    std::int64_t absolute_tick = 0;

    while (reader.offset() < bytes.size()) {
        auto delta = reader.vlq();
        if (!delta) {
            return std::unexpected{delta.error()};
        }
        absolute_tick += *delta;

        auto status_or_data = reader.u8();
        if (!status_or_data) {
            return std::unexpected{status_or_data.error()};
        }
        std::uint8_t status = *status_or_data;
        std::optional<std::uint8_t> first_data;
        if ((status & 0x80U) == 0U) {
            if (running_status == 0) {
                return std::unexpected{"running status used before status byte"};
            }
            first_data = status;
            status = running_status;
        } else if (status < 0xF0U) {
            running_status = status;
        }

        if (status == 0xFFU) {
            auto meta_type = reader.u8();
            auto length = reader.vlq();
            if (!meta_type || !length) {
                return std::unexpected{"truncated MIDI meta event"};
            }
            auto payload = reader.bytes(*length);
            if (!payload) {
                return std::unexpected{payload.error()};
            }
            if (*meta_type == 0x2FU) {
                break;
            }
            MidiEvent event{.tick = core::PpqTick{absolute_tick},
                            .kind = MidiEventKind::Meta,
                            .data1 = *meta_type,
                            .payload = std::move(*payload)};
            if (*meta_type == 0x51U && event.payload.size() == 3) {
                const auto microseconds = static_cast<std::int32_t>(
                    (static_cast<std::uint32_t>(event.payload[0]) << 16U) |
                    (static_cast<std::uint32_t>(event.payload[1]) << 8U) | event.payload[2]);
                if (microseconds == 0) {
                    return std::unexpected{"MIDI tempo is zero microseconds per quarter note"};
                }
                event.kind = MidiEventKind::Tempo;
                event.value = microseconds;
            } else if (*meta_type == 0x58U && event.payload.size() >= 2) {
                if (event.payload[1] > 7U) {
                    return std::unexpected{"MIDI time-signature denominator exponent is too large"};
                }
                if (event.payload[0] == 0) {
                    return std::unexpected{"MIDI time-signature numerator is zero"};
                }
                event.kind = MidiEventKind::TimeSignature;
                event.data1 = event.payload[0];
                event.data2 = static_cast<std::uint8_t>(1U << event.payload[1]);
            } else if (*meta_type == 0x03U) {
                track.name.assign(event.payload.begin(), event.payload.end());
            }
            track.events.push_back(std::move(event));
            running_status = 0;
            continue;
        }

        if (status == 0xF0U || status == 0xF7U) {
            auto length = reader.vlq();
            if (!length) {
                return std::unexpected{"truncated SysEx length"};
            }
            auto payload = reader.bytes(*length);
            if (!payload) {
                return std::unexpected{payload.error()};
            }
            track.events.push_back({.tick = core::PpqTick{absolute_tick},
                                    .kind = MidiEventKind::SysEx,
                                    .payload = std::move(*payload),
                                    .sysex_escape = status == 0xF7U});
            running_status = 0;
            continue;
        }

        const std::uint8_t command = status & 0xF0U;
        const std::uint8_t channel = status & 0x0FU;
        auto data1 = first_data ? *first_data : reader.u8();
        if (!data1) {
            return std::unexpected{"truncated MIDI channel event"};
        }
        if (!is_data_byte(*data1)) {
            return std::unexpected{"MIDI data byte has its high bit set"};
        }
        std::uint8_t data2_value = 0;
        if (command != 0xC0U && command != 0xD0U) {
            auto data2 = reader.u8();
            if (!data2) {
                return std::unexpected{"truncated MIDI channel event"};
            }
            if (!is_data_byte(*data2)) {
                return std::unexpected{"MIDI data byte has its high bit set"};
            }
            data2_value = *data2;
        }

        MidiEvent event{.tick = core::PpqTick{absolute_tick},
                        .channel = channel,
                        .data1 = *data1,
                        .data2 = data2_value};
        switch (command) {
        case 0x80U:
            event.kind = MidiEventKind::NoteOff;
            break;
        case 0x90U:
            event.kind = data2_value == 0 ? MidiEventKind::NoteOff : MidiEventKind::NoteOn;
            break;
        case 0xA0U:
            event.kind = MidiEventKind::PolyKeyPressure;
            break;
        case 0xB0U:
            event.kind = MidiEventKind::ControlChange;
            break;
        case 0xC0U:
            event.kind = MidiEventKind::ProgramChange;
            break;
        case 0xD0U:
            event.kind = MidiEventKind::ChannelPressure;
            break;
        case 0xE0U:
            event.kind = MidiEventKind::PitchBend;
            event.value =
                static_cast<std::int32_t>((static_cast<std::uint32_t>(data2_value) << 7U) | *data1);
            break;
        default:
            return std::unexpected{"unsupported MIDI channel status"};
        }
        track.events.push_back(event);
    }
    return track;
}

} // namespace

std::vector<std::uint8_t> encode_variable_length_quantity(std::uint32_t value)
{
    std::array<std::uint8_t, 4> buffer{};
    int index = 3;
    buffer[static_cast<std::size_t>(index)] = static_cast<std::uint8_t>(value & 0x7FU);
    value >>= 7U;
    while (value > 0 && index > 0) {
        --index;
        buffer[static_cast<std::size_t>(index)] =
            static_cast<std::uint8_t>((value & 0x7FU) | 0x80U);
        value >>= 7U;
    }
    return {buffer.begin() + index, buffer.end()};
}

std::expected<MidiFile, std::string> import_smf(std::span<const std::uint8_t> bytes)
{
    if (bytes.size() > max_smf_bytes) {
        return std::unexpected{"MIDI data exceeds the 32 MiB import limit"};
    }
    Reader reader(bytes);
    auto header_tag = reader.bytes(4);
    if (!header_tag || !equal_tag(*header_tag, {'M', 'T', 'h', 'd'})) {
        return std::unexpected{"missing MIDI header"};
    }
    auto header_length = reader.be32();
    auto format = reader.be16();
    auto track_count = reader.be16();
    auto division = reader.be16();
    if (!header_length || !format || !track_count || !division) {
        return std::unexpected{"truncated MIDI header"};
    }
    if (*header_length < 6) {
        return std::unexpected{"invalid MIDI header length"};
    }
    reader.skip(*header_length - 6);
    if ((*division & 0x8000U) != 0U) {
        return std::unexpected{"SMPTE MIDI division is not supported"};
    }
    if (*division == 0) {
        return std::unexpected{"MIDI division must be positive"};
    }
    if (*format > 1) {
        return std::unexpected{"only SMF type 0 and type 1 are supported"};
    }
    if (*track_count == 0) {
        return std::unexpected{"MIDI file declares no tracks"};
    }
    if (*format == 0 && *track_count != 1) {
        return std::unexpected{"SMF type 0 must contain exactly one track"};
    }

    MidiFile file{.format = *format,
                  .ppq = core::PpqResolution{static_cast<std::int32_t>(*division)}};
    for (std::uint16_t track_index = 0; track_index < *track_count; ++track_index) {
        auto tag = reader.bytes(4);
        auto length = reader.be32();
        if (!tag || !length || !equal_tag(*tag, {'M', 'T', 'r', 'k'})) {
            return std::unexpected{"missing MIDI track chunk"};
        }
        auto track_bytes = reader.bytes(*length);
        if (!track_bytes) {
            return std::unexpected{track_bytes.error()};
        }
        auto track = parse_track(*track_bytes);
        if (!track) {
            return std::unexpected{track.error()};
        }
        file.tracks.push_back(std::move(*track));
    }
    return file;
}

std::vector<std::uint8_t> export_smf_type0(const MidiTrack& track, core::PpqResolution ppq)
{
    std::vector<MidiEvent> events = track.events;
    std::ranges::stable_sort(events, [](const MidiEvent& lhs, const MidiEvent& rhs) {
        if (lhs.tick != rhs.tick) {
            return lhs.tick < rhs.tick;
        }
        return static_cast<int>(lhs.kind) < static_cast<int>(rhs.kind);
    });

    std::vector<std::uint8_t> track_data;
    std::int64_t previous_tick = 0;
    for (const MidiEvent& event : events) {
        const auto delta =
            static_cast<std::uint32_t>(std::max<std::int64_t>(0, event.tick.value - previous_tick));
        std::vector<std::uint8_t> encoded_event;
        if (append_event(encoded_event, event)) {
            append_delta(track_data, delta);
            track_data.insert(track_data.end(), encoded_event.begin(), encoded_event.end());
            previous_tick = event.tick.value;
        }
    }
    append_delta(track_data, 0);
    track_data.insert(track_data.end(), {0xFFU, 0x2FU, 0x00U});

    std::vector<std::uint8_t> out{'M', 'T', 'h', 'd'};
    append_be32(out, 6);
    append_be16(out, 0);
    append_be16(out, 1);
    append_be16(out, static_cast<std::uint16_t>(ppq.value));
    out.insert(out.end(), {'M', 'T', 'r', 'k'});
    append_be32(out, static_cast<std::uint32_t>(track_data.size()));
    out.insert(out.end(), track_data.begin(), track_data.end());
    return out;
}

} // namespace gridphonic::midi
