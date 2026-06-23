#pragma once

#include <compare>
#include <cstdint>

namespace gridphonic::core {

struct PpqTick
{
    std::int64_t value{};

    [[nodiscard]] constexpr auto operator<=>(const PpqTick&) const = default;
};

struct BeatPosition
{
    double value{};
};

struct Seconds
{
    double value{};
};

struct SampleFrame
{
    std::int64_t value{};

    [[nodiscard]] constexpr auto operator<=>(const SampleFrame&) const = default;
};

struct SampleRate
{
    std::uint32_t value{};
};

struct FramesPerBuffer
{
    std::uint32_t value{};
};

struct TempoBpm
{
    double value{};
};

struct PpqResolution
{
    std::int32_t value{};
};

struct TimeSignature
{
    std::uint8_t numerator{4};
    std::uint8_t denominator{4};
};

} // namespace gridphonic::core
