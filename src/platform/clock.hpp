#pragma once

#include <chrono>

namespace gridphonic::platform {

class MonotonicClock
{
  public:
    using TimePoint = std::chrono::steady_clock::time_point;

    [[nodiscard]] TimePoint now() const
    {
        return std::chrono::steady_clock::now();
    }
};

} // namespace gridphonic::platform
