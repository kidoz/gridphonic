#pragma once

#include "app/services.hpp"

#include <memory>

namespace gridphonic::platform {

[[nodiscard]] std::shared_ptr<app::IPlaybackService> make_metronome_player();

} // namespace gridphonic::platform
