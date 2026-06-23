#include "dsp/gain.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gridphonic::dsp {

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

TpdfDither::TpdfDither(std::uint32_t seed) : rng_(seed), distribution_(0.0F, 1.0F) {}

float TpdfDither::next(float lsb)
{
    return (distribution_(rng_) - distribution_(rng_)) * lsb;
}

} // namespace gridphonic::dsp
