#include "audio/scheduler.hpp"

#include <algorithm>

namespace gridphonic::audio {

void EventScheduler::set_events(std::vector<ScheduledEvent> events)
{
    std::ranges::stable_sort(events, [](const ScheduledEvent& lhs, const ScheduledEvent& rhs) {
        if (lhs.frame != rhs.frame) {
            return lhs.frame < rhs.frame;
        }
        return static_cast<int>(lhs.kind) < static_cast<int>(rhs.kind);
    });
    events_ = std::move(events);
}

std::size_t EventScheduler::events_for_block_into(core::SampleFrame block_start,
                                                  core::FramesPerBuffer frames_per_buffer,
                                                  std::span<BlockEvent> output) const
{
    const std::int64_t block_end = block_start.value + frames_per_buffer.value;
    std::size_t written = 0;
    for (const ScheduledEvent& event : events_) {
        if (event.frame.value < block_start.value) {
            continue;
        }
        if (event.frame.value >= block_end) {
            break;
        }
        if (written == output.size()) {
            break;
        }
        output[written] = BlockEvent{
            .offset = static_cast<std::uint32_t>(event.frame.value - block_start.value),
            .event = event,
        };
        ++written;
    }
    return written;
}

std::vector<BlockEvent>
EventScheduler::events_for_block(core::SampleFrame block_start,
                                 core::FramesPerBuffer frames_per_buffer) const
{
    std::vector<BlockEvent> result;
    result.resize(events_.size());
    const std::size_t written = events_for_block_into(block_start, frames_per_buffer, result);
    result.resize(written);
    return result;
}

} // namespace gridphonic::audio
