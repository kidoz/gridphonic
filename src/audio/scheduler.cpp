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

BlockEvents EventScheduler::events_for_block_into(core::SampleFrame block_start,
                                                  core::FramesPerBuffer frames_per_buffer,
                                                  std::span<BlockEvent> output) const
{
    const std::int64_t block_end = block_start.value + frames_per_buffer.value;
    // The events are sorted by frame, so start at the first one that can touch this block
    // instead of walking over every earlier event on each call.
    const auto first = std::ranges::lower_bound(events_, block_start, {}, &ScheduledEvent::frame);

    BlockEvents result;
    for (auto event = first; event != events_.end() && event->frame.value < block_end; ++event) {
        if (result.written == output.size()) {
            ++result.dropped;
            continue;
        }
        output[result.written++] = BlockEvent{
            .offset = static_cast<std::uint32_t>(event->frame.value - block_start.value),
            .event = *event,
        };
    }
    return result;
}

std::vector<BlockEvent>
EventScheduler::events_for_block(core::SampleFrame block_start,
                                 core::FramesPerBuffer frames_per_buffer) const
{
    // A first pass with empty storage only counts, so the result is allocated once.
    const std::size_t count = events_for_block_into(block_start, frames_per_buffer, {}).dropped;
    std::vector<BlockEvent> result(count);
    result.resize(events_for_block_into(block_start, frames_per_buffer, result).written);
    return result;
}

} // namespace gridphonic::audio
