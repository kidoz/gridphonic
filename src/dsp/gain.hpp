#pragma once

#include <cstdint>
#include <span>

namespace gridphonic::dsp {

struct StereoSample
{
    float left{};
    float right{};
};

struct PeakRms
{
    float peak{};
    double rms{};
};

[[nodiscard]] double db_to_gain(double db);
[[nodiscard]] StereoSample equal_power_pan(float mono, double pan);
void apply_gain(std::span<float> samples, float gain);
[[nodiscard]] PeakRms measure_peak_rms(std::span<const float> samples);

/// Triangular-probability-density dither noise in (-lsb, lsb).
///
/// The sequence depends only on the seed and on integer and exactly represented float
/// arithmetic, so the same seed yields the same samples with every standard library.
class TpdfDither
{
  public:
    explicit TpdfDither(std::uint32_t seed);
    [[nodiscard]] float next(float lsb);

  private:
    std::uint64_t state_;
};

} // namespace gridphonic::dsp
