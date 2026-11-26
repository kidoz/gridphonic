#pragma once

#include "core/types.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace gridphonic::audio {

enum class ScheduledEventKind : std::uint8_t
{
    NoteOff,
    Controller,
    Program,
    NoteOn,
};

struct ScheduledEvent
{
    core::SampleFrame frame{};
    ScheduledEventKind kind{ScheduledEventKind::NoteOn};
    std::uint16_t track{};
    std::uint8_t data1{};
    std::uint8_t data2{};
};

struct BlockEvent
{
    std::uint32_t offset{};
    ScheduledEvent event;
};

/// Outcome of collecting the events of one block into caller-owned storage.
struct BlockEvents
{
    std::size_t written{}; ///< Events copied into the output storage.
    std::size_t dropped{}; ///< Events of this block that did not fit into the storage.
};

class EventScheduler
{
  public:
    /// Replaces the scheduled events. Not safe to call while another thread reads them.
    void set_events(std::vector<ScheduledEvent> events);
    /// Collects the events inside [block_start, block_start + frames_per_buffer) in schedule
    /// order. Allocates nothing and takes time logarithmic in the event count plus the number
    /// of events copied.
    [[nodiscard]] BlockEvents events_for_block_into(core::SampleFrame block_start,
                                                    core::FramesPerBuffer frames_per_buffer,
                                                    std::span<BlockEvent> output) const;
    [[nodiscard]] std::vector<BlockEvent>
    events_for_block(core::SampleFrame block_start, core::FramesPerBuffer frames_per_buffer) const;

  private:
    std::vector<ScheduledEvent> events_;
};

template <typename T, std::size_t Capacity> class BoundedSpscQueue
{
  public:
    [[nodiscard]] bool push(const T& value)
    {
        const std::size_t write = write_.load(std::memory_order_relaxed);
        const std::size_t next = (write + 1) % Capacity;
        if (next == read_.load(std::memory_order_acquire)) {
            dropped_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        storage_[write] = value;
        write_.store(next, std::memory_order_release);
        return true;
    }

    [[nodiscard]] std::optional<T> pop()
    {
        const std::size_t read = read_.load(std::memory_order_relaxed);
        if (read == write_.load(std::memory_order_acquire)) {
            return std::nullopt;
        }
        T value = storage_[read];
        read_.store((read + 1) % Capacity, std::memory_order_release);
        return value;
    }

    [[nodiscard]] std::uint64_t dropped() const
    {
        return dropped_.load(std::memory_order_relaxed);
    }

  private:
    static_assert(Capacity > 1);

    std::array<T, Capacity> storage_{};
    std::atomic<std::size_t> read_{};
    std::atomic<std::size_t> write_{};
    std::atomic<std::uint64_t> dropped_{};
};

} // namespace gridphonic::audio
