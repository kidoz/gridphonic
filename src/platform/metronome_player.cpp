#include "platform/metronome_player.hpp"

#include "audio/click_playback.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#if defined(__APPLE__)
#include <AudioToolbox/AudioQueue.h>
#endif

namespace gridphonic::platform {
namespace {

#if defined(__APPLE__)

class CoreAudioMetronomePlayer final : public app::IPlaybackService
{
  public:
    ~CoreAudioMetronomePlayer() override
    {
        stop();
        if (queue_ != nullptr) {
            AudioQueueDispose(queue_, true);
        }
    }

    [[nodiscard]] std::expected<void, std::string>
    start(const audio::PlaybackSnapshot& snapshot) override
    {
        if (engine_.is_playing()) {
            return {};
        }
        if (auto supported = validate_snapshot(snapshot); !supported) {
            return supported;
        }
        if (auto prepared = prepare(); !prepared) {
            return prepared;
        }
        engine_.load_snapshot(snapshot);
        engine_.start();
        for (AudioQueueBufferRef buffer : buffers_) {
            render(buffer);
            if (const OSStatus status = AudioQueueEnqueueBuffer(queue_, buffer, 0, nullptr);
                status != noErr) {
                engine_.stop();
                return std::unexpected{"failed to enqueue CoreAudio buffer: " +
                                       std::to_string(status)};
            }
        }
        if (const OSStatus status = AudioQueueStart(queue_, nullptr); status != noErr) {
            engine_.stop();
            return std::unexpected{"failed to start CoreAudio queue: " + std::to_string(status)};
        }
        return {};
    }

    void stop() noexcept override
    {
        engine_.stop();
        engine_.reset();
        if (queue_ != nullptr) {
            static_cast<void>(AudioQueueStop(queue_, true));
        }
    }

    [[nodiscard]] bool is_playing() const noexcept override
    {
        return engine_.is_playing();
    }

    [[nodiscard]] std::string_view backend_name() const noexcept override
    {
        return "CoreAudio";
    }

  private:
    static constexpr std::uint32_t buffer_count = 3;
    static constexpr std::uint32_t frames_per_buffer = 256;
    static constexpr std::uint16_t channels = 2;
    static constexpr std::uint32_t sample_rate = 48000;
    static constexpr std::uint32_t bytes_per_sample = sizeof(float);
    static constexpr std::uint32_t bytes_per_frame = bytes_per_sample * channels;
    static constexpr std::uint32_t bytes_per_buffer = bytes_per_frame * frames_per_buffer;

    [[nodiscard]] static std::expected<void, std::string>
    validate_snapshot(const audio::PlaybackSnapshot& snapshot)
    {
        if (snapshot.settings.sample_rate.value != sample_rate ||
            snapshot.settings.frames_per_buffer.value != frames_per_buffer ||
            snapshot.settings.channels != channels) {
            return std::unexpected{
                "CoreAudio metronome proof supports only 48 kHz, stereo, 256-frame snapshots"};
        }
        return {};
    }

    [[nodiscard]] std::expected<void, std::string> prepare()
    {
        if (queue_ != nullptr) {
            return {};
        }

        AudioStreamBasicDescription format{};
        format.mSampleRate = sample_rate;
        format.mFormatID = kAudioFormatLinearPCM;
        format.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
        format.mBytesPerPacket = bytes_per_frame;
        format.mFramesPerPacket = 1;
        format.mBytesPerFrame = bytes_per_frame;
        format.mChannelsPerFrame = channels;
        format.mBitsPerChannel = bytes_per_sample * 8U;

        if (const OSStatus status = AudioQueueNewOutput(&format, &audio_queue_callback, this,
                                                        nullptr, nullptr, 0, &queue_);
            status != noErr) {
            queue_ = nullptr;
            return std::unexpected{"failed to create CoreAudio output queue: " +
                                   std::to_string(status)};
        }

        for (AudioQueueBufferRef& buffer : buffers_) {
            if (const OSStatus status = AudioQueueAllocateBuffer(queue_, bytes_per_buffer, &buffer);
                status != noErr) {
                AudioQueueDispose(queue_, true);
                queue_ = nullptr;
                return std::unexpected{"failed to allocate CoreAudio buffer: " +
                                       std::to_string(status)};
            }
        }
        return {};
    }

    static void audio_queue_callback(void* user_data, AudioQueueRef queue,
                                     AudioQueueBufferRef buffer)
    {
        auto* player = static_cast<CoreAudioMetronomePlayer*>(user_data);
        if (player == nullptr || !player->engine_.is_playing()) {
            return;
        }
        player->render(buffer);
        static_cast<void>(AudioQueueEnqueueBuffer(queue, buffer, 0, nullptr));
    }

    void render(AudioQueueBufferRef buffer) noexcept
    {
        auto* samples = static_cast<float*>(buffer->mAudioData);
        engine_.render_interleaved(
            std::span<float>{samples, static_cast<std::size_t>(frames_per_buffer * channels)},
            core::FramesPerBuffer{frames_per_buffer});
        buffer->mAudioDataByteSize = bytes_per_buffer;
    }

    audio::ClickPlaybackEngine engine_;
    AudioQueueRef queue_{nullptr};
    std::array<AudioQueueBufferRef, buffer_count> buffers_{};
};

#endif

} // namespace

std::shared_ptr<app::IPlaybackService> make_metronome_player()
{
#if defined(__APPLE__)
    return std::make_shared<CoreAudioMetronomePlayer>();
#else
    return std::make_shared<app::NullPlaybackService>();
#endif
}

} // namespace gridphonic::platform
