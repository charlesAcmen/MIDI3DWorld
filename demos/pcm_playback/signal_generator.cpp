#include "signal_generator.hpp"

#include <cmath>
#include <numbers>
#include <numeric>

namespace midi3d::demo {
namespace {

constexpr std::uint32_t kToneFrequencyHz = 440;
constexpr float kSinePeak = 0.05f;
constexpr float kNoisePeak = 0.02f;
constexpr double kRadiansPerFrame =
    2.0 * std::numbers::pi * kToneFrequencyHz / audio::kSampleRateHz;

// The sampled waveform repeats when an integer number of cycles fits in the frame count.
// Using the cursor modulo this period keeps the sine argument bounded over long runs.
constexpr std::uint32_t kRepeatFrames =
    audio::kSampleRateHz / std::gcd(audio::kSampleRateHz, kToneFrequencyHz);

} // namespace

SignalGenerator::SignalGenerator(ChannelRoute route, Signal signal) noexcept : signal_(signal) {
    const float peak = signal == Signal::noise ? kNoisePeak : kSinePeak;
    leftGain_ = route == ChannelRoute::right ? 0.0f : peak;
    rightGain_ = route == ChannelRoute::left ? 0.0f : peak;
}

float SignalGenerator::unitSample(std::uint64_t frame) noexcept {
    if (signal_ == Signal::sine) {
        const std::uint64_t phaseFrame = frame % kRepeatFrames;
        return static_cast<float>(std::sin(static_cast<double>(phaseFrame) * kRadiansPerFrame));
    }
    if (signal_ == Signal::noise) {
        // Draw once per frame so channel routing and block size never change the sequence.
        constexpr std::minstd_rand::result_type low = std::minstd_rand::min();
        constexpr std::minstd_rand::result_type high = std::minstd_rand::max();
        constexpr float toSignedUnit = 2.0f / static_cast<float>(high - low);
        return static_cast<float>(noise_() - low) * toSignedUnit - 1.0f;
    }
    return 0.0f;
}

void SignalGenerator::render(audio::StereoPcmOutput output) noexcept {
    std::uint64_t frame = cursor_.position();
    audio::PcmSample* samples = output.samples;
    for (std::uint32_t i = 0; i < output.frameCount; ++i, ++frame) {
        const float sample = unitSample(frame);
        samples[0] = sample * leftGain_;
        samples[1] = sample * rightGain_;
        samples += audio::kStereoChannelCount;
    }
    cursor_.advance(output.frameCount);
}

} // namespace midi3d::demo
