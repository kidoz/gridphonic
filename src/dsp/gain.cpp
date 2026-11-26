#include "dsp/gain.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gridphonic::dsp {
namespace {

// SplitMix64: an integer-only generator, so it does not depend on the standard library.
[[nodiscard]] std::uint64_t next_bits(std::uint64_t& state)
{
    state += 0x9E3779B97F4A7C15ULL;
    std::uint64_t bits = state;
    bits = (bits ^ (bits >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    bits = (bits ^ (bits >> 27U)) * 0x94D049BB133111EBULL;
    return bits ^ (bits >> 31U);
}

// The top 24 bits as a float in [0, 1); every value of that form is exactly representable.
[[nodiscard]] float unit_interval(std::uint64_t bits)
{
    return static_cast<float>(bits >> 40U) * (1.0F / 16777216.0F);
}

} // namespace

double db_to_gain(double db)
{
    return std::pow(10.0, db / 20.0);
}

StereoSample equal_power_pan(float mono, double pan)
{
    const double clamped = std::clamp(pan, -1.0, 1.0);
    const double angle = (clamped + 1.0) * std::numbers::pi / 4.0;
    return StereoSample{
        .left = static_cast<float>(mono * std::cos(angle)),
        .right = static_cast<float>(mono * std::sin(angle)),
    };
}

void apply_gain(std::span<float> samples, float gain)
{
    for (float& sample : samples) {
        sample *= gain;
    }
}

PeakRms measure_peak_rms(std::span<const float> samples)
{
    if (samples.empty()) {
        return {};
    }

    double sum_squares = 0.0;
    float peak = 0.0F;
    for (float sample : samples) {
        peak = std::max(peak, std::abs(sample));
        sum_squares += static_cast<double>(sample) * sample;
    }
    return PeakRms{.peak = peak,
                   .rms = std::sqrt(sum_squares / static_cast<double>(samples.size()))};
}

TpdfDither::TpdfDither(std::uint32_t seed)
    : state_((static_cast<std::uint64_t>(seed) << 32U) ^ 0xD1B54A32D192ED03ULL)
{
}

float TpdfDither::next(float lsb)
{
    // The difference of two independent uniform values has a triangular density.
    const float first = unit_interval(next_bits(state_));
    const float second = unit_interval(next_bits(state_));
    return (first - second) * lsb;
}

} // namespace gridphonic::dsp
