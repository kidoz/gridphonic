#pragma once

#include "core/types.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace gridphonic::io {

enum class WavFormat : std::uint8_t
{
    Float32,
    Pcm24,
};

struct WavWriteOptions
{
    core::SampleRate sample_rate{48000};
    std::uint16_t channels{2};
    WavFormat format{WavFormat::Float32};
    std::uint32_t dither_seed{0};
};

[[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string>
encode_wav(std::span<const float> interleaved, const WavWriteOptions& options);
[[nodiscard]] std::expected<void, std::string> write_wav_file(const std::filesystem::path& path,
                                                              std::span<const float> interleaved,
                                                              const WavWriteOptions& options);

} // namespace gridphonic::io
