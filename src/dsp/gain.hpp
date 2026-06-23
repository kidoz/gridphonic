#pragma once

#include <cstdint>
#include <random>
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

class TpdfDither
{
  public:
    explicit TpdfDither(std::uint32_t seed);
    [[nodiscard]] float next(float lsb);

  private:
    std::mt19937 rng_;
    std::uniform_real_distribution<float> distribution_;
};

} // namespace gridphonic::dsp
