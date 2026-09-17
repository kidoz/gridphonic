#include "io/wav_writer.hpp"

#include "dsp/gain.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>

namespace gridphonic::io {
namespace {

void append_ascii(std::vector<std::uint8_t>& out, std::string_view text)
{
    out.insert(out.end(), text.begin(), text.end());
}

void append_u16_le(std::vector<std::uint8_t>& out, std::uint16_t value)
{
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((static_cast<std::uint32_t>(value) >> 8U) & 0xFFU));
}

void append_u32_le(std::vector<std::uint8_t>& out, std::uint32_t value)
{
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((static_cast<std::uint32_t>(value) >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

void append_float32_le(std::vector<std::uint8_t>& out, float value)
{
    static_assert(sizeof(float) == sizeof(std::uint32_t));
    std::uint32_t bits{};
    std::memcpy(&bits, &value, sizeof(float));
    append_u32_le(out, bits);
}

void append_pcm24(std::vector<std::uint8_t>& out, float value)
{
    const float clipped = std::clamp(value, -1.0F, 1.0F);
    const auto integer = static_cast<std::int32_t>(std::lrint(clipped * 8388607.0F));
    const auto bits = static_cast<std::uint32_t>(integer);
    out.push_back(static_cast<std::uint8_t>(bits & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((bits >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((bits >> 16U) & 0xFFU));
}

} // namespace

std::expected<std::vector<std::uint8_t>, std::string> encode_wav(std::span<const float> interleaved,
                                                                 const WavWriteOptions& options)
{
    if (options.channels == 0 || options.sample_rate.value == 0) {
        return std::unexpected{"WAV sample rate and channels must be positive"};
    }
    if (interleaved.size() % options.channels != 0) {
        return std::unexpected{"interleaved sample count must be divisible by channel count"};
    }

    const std::uint16_t bits_per_sample = options.format == WavFormat::Float32 ? 32 : 24;
    const std::uint16_t bytes_per_sample = bits_per_sample / 8;
    const std::uint64_t block_align_wide =
        static_cast<std::uint64_t>(options.channels) * bytes_per_sample;
    if (block_align_wide > std::numeric_limits<std::uint16_t>::max()) {
        return std::unexpected{"WAV channel count is too large"};
    }
    const std::uint64_t byte_rate_wide =
        static_cast<std::uint64_t>(options.sample_rate.value) * block_align_wide;
    if (byte_rate_wide > std::numeric_limits<std::uint32_t>::max()) {
        return std::unexpected{"WAV byte rate is too large"};
    }
    const std::uint64_t data_bytes_wide =
        static_cast<std::uint64_t>(interleaved.size()) * bytes_per_sample;
    if (data_bytes_wide > std::numeric_limits<std::uint32_t>::max() - 36ULL) {
        return std::unexpected{"WAV data is too large for RIFF"};
    }

    const std::uint16_t block_align = static_cast<std::uint16_t>(block_align_wide);
    const std::uint32_t byte_rate = static_cast<std::uint32_t>(byte_rate_wide);
    const std::uint32_t data_bytes = static_cast<std::uint32_t>(data_bytes_wide);
    const std::uint16_t format_tag = options.format == WavFormat::Float32 ? 3 : 1;

    std::vector<std::uint8_t> out;
    append_ascii(out, "RIFF");
    append_u32_le(out, 36U + data_bytes);
    append_ascii(out, "WAVEfmt ");
    append_u32_le(out, 16);
    append_u16_le(out, format_tag);
    append_u16_le(out, options.channels);
    append_u32_le(out, options.sample_rate.value);
    append_u32_le(out, byte_rate);
    append_u16_le(out, block_align);
    append_u16_le(out, bits_per_sample);
    append_ascii(out, "data");
    append_u32_le(out, data_bytes);

    dsp::TpdfDither dither(options.dither_seed);
    for (float sample : interleaved) {
        if (options.format == WavFormat::Float32) {
            append_float32_le(out, sample);
        } else {
            append_pcm24(out, sample + dither.next(1.0F / 8388607.0F));
        }
    }
    return out;
}

std::expected<void, std::string> write_wav_file(const std::filesystem::path& path,
                                                std::span<const float> interleaved,
                                                const WavWriteOptions& options)
{
    auto bytes = encode_wav(interleaved, options);
    if (!bytes) {
        return std::unexpected{bytes.error()};
    }

    const std::filesystem::path temporary = path.string() + ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary);
        if (!output) {
            return std::unexpected{"failed to open temporary WAV file"};
        }
        output.write(reinterpret_cast<const char*>(bytes->data()),
                     static_cast<std::streamsize>(bytes->size()));
        if (!output) {
            return std::unexpected{"failed to write WAV file"};
        }
    }
    std::filesystem::rename(temporary, path);
    return {};
}

} // namespace gridphonic::io
