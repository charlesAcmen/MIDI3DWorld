#pragma once

#include <cstdint>
#include <limits>

namespace midi3d::audio {

inline constexpr std::uint32_t kSampleRateHz = 48'000;
inline constexpr std::uint32_t kStereoChannelCount = 2;
enum class PcmSampleFormat { float32 };
inline constexpr PcmSampleFormat kSampleFormat = PcmSampleFormat::float32;
using PcmSample = float;
inline constexpr std::uint32_t kBytesPerSample = sizeof(PcmSample);
inline constexpr std::uint32_t kBytesPerFrame = kStereoChannelCount * kBytesPerSample;
// IEC 559:IEEE 754 floating point standard
static_assert(sizeof(PcmSample) == 4 && std::numeric_limits<PcmSample>::is_iec559);
static_assert(kBytesPerFrame == 8);

struct StereoPcmOutput {
    // The caller owns frameCount * kStereoChannelCount writable samples in L, R order.
    // A zero-frame request may use nullptr.
    PcmSample* samples;
    std::uint32_t frameCount;
};

// Fill every requested frame synchronously without blocking or retaining the buffer.
// The output device borrows userData until playback has stopped.
struct PcmRenderer {
    void (*render)(void* userData, StereoPcmOutput output) noexcept;
    void* userData;
};

// Adapt any synchronous PCM producer to the stable device-facing contract.
// The producer is borrowed and must outlive the PlaybackDevice using this renderer.
template <typename Producer>
[[nodiscard]] PcmRenderer makePcmRenderer(Producer& producer) noexcept {
    return {
        [](void* userData, StereoPcmOutput output) noexcept {
            static_cast<Producer*>(userData)->render(output);
        },
        &producer,
    };
}

class FrameCursor {
public:
    [[nodiscard]] std::uint64_t position() const noexcept { return position_; }
    //ma_uint32 frameCount in miniaudio
    void advance(std::uint32_t frameCount) noexcept { position_ += frameCount; }

private:
    std::uint64_t position_ = 0;
};

} // namespace midi3d::audio
