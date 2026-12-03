#include "signal_generator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using midi3d::demo::ChannelRoute;
using midi3d::demo::Signal;
using midi3d::demo::SignalGenerator;

constexpr std::uint32_t kFrames = midi3d::audio::kSampleRateHz;
constexpr float kExpectedPeak = 0.05f;
constexpr float kSampleTolerance = 1e-7f;
constexpr float kUnwritten = 2.0f;
constexpr std::uint32_t kStereoSamples = kFrames * midi3d::audio::kStereoChannelCount;

static_assert(midi3d::audio::kSampleRateHz == 48'000);
static_assert(midi3d::audio::kStereoChannelCount == 2);
static_assert(midi3d::audio::kSampleFormat == midi3d::audio::PcmSampleFormat::float32);
static_assert(midi3d::audio::kBytesPerSample == 4);
static_assert(midi3d::audio::kBytesPerFrame == 8);

std::vector<float> renderInBlocks(ChannelRoute route, std::span<const std::uint32_t> blockSizes,
                                  Signal signal = Signal::sine) {
    SignalGenerator generator(route, signal);
    std::vector<midi3d::audio::PcmSample> guardedSamples(kStereoSamples + 2, kUnwritten);
    midi3d::audio::PcmSample* samples = guardedSamples.data() + 1;
    generator.render({nullptr, 0});
    if (generator.framePosition() != 0) {
        throw std::runtime_error("An empty request moved the initial cursor");
    }

    std::uint32_t renderedFrames = 0;
    std::size_t blockIndex = 0;
    while (renderedFrames < kFrames) {
        const std::uint32_t frameCount = std::min(blockSizes[blockIndex], kFrames - renderedFrames);
        generator.render({samples + renderedFrames * midi3d::audio::kStereoChannelCount, frameCount});
        renderedFrames += frameCount;
        if (generator.framePosition() != renderedFrames) {
            throw std::runtime_error("Incorrect cursor after frame " + std::to_string(renderedFrames));
        }
        if (guardedSamples.front() != kUnwritten || samples[renderedFrames * midi3d::audio::kStereoChannelCount] != kUnwritten) {
            throw std::runtime_error("Render wrote outside the requested output range");
        }
        blockIndex = (blockIndex + 1) % blockSizes.size();
    }

    generator.render({nullptr, 0});
    if (generator.framePosition() != kFrames) {
        throw std::runtime_error("An empty request moved the final cursor");
    }
    return {samples, samples + kStereoSamples};
}

void checkWaveform(std::span<const float> stereo) {
    for (std::uint32_t frame = 0; frame < kFrames; ++frame) {
        const double timeSeconds = static_cast<double>(frame) / midi3d::audio::kSampleRateHz;
        const double expected = kExpectedPeak * std::sin(2.0 * std::numbers::pi * 440.0 * timeSeconds);
        const float left = stereo[frame * midi3d::audio::kStereoChannelCount];
        const float right = stereo[frame * midi3d::audio::kStereoChannelCount + 1];
        if (!std::isfinite(left) || !std::isfinite(right) || std::abs(left) > kExpectedPeak ||
            std::abs(left - expected) > kSampleTolerance || left != right) {
            throw std::runtime_error("Invalid 440 Hz stereo waveform at frame " + std::to_string(frame));
        }
    }
}

void checkPartition(std::span<const float> expected, std::span<const std::uint32_t> blockSizes,
                    std::string_view label) {
    const std::vector<float> actual = renderInBlocks(ChannelRoute::stereo, blockSizes);
    for (std::size_t i = 0; i < expected.size(); ++i) {
        if (!std::isfinite(actual[i]) || std::abs(actual[i] - expected[i]) > kSampleTolerance) {
            throw std::runtime_error(std::string(label) + " requests diverged at sample " + std::to_string(i));
        }
    }
}

void checkChannelRouting(std::span<const float> stereo, std::span<const std::uint32_t> blockSizes) {
    const std::vector<float> left = renderInBlocks(ChannelRoute::left, blockSizes);
    const std::vector<float> right = renderInBlocks(ChannelRoute::right, blockSizes);
    for (std::uint32_t frame = 0; frame < kFrames; ++frame) {
        const std::uint32_t i = frame * midi3d::audio::kStereoChannelCount;
        if (left[i] != stereo[i] || left[i + 1] != 0.0f || right[i] != 0.0f || right[i + 1] != stereo[i + 1]) {
            throw std::runtime_error("Incorrect left/right routing at frame " + std::to_string(frame));
        }
    }
}

void checkNoiseAndSilence(std::span<const std::uint32_t> blockSizes) {
    const std::vector<float> noise = renderInBlocks(ChannelRoute::stereo, blockSizes, Signal::noise);
    const std::vector<float> singleBlock = renderInBlocks(ChannelRoute::stereo, std::array{kFrames}, Signal::noise);
    if (noise != singleBlock) {
        throw std::runtime_error("Noise sequence changed with block boundaries");
    }

    for (std::uint32_t frame = 0; frame < kFrames; ++frame) {
        const std::uint32_t i = frame * midi3d::audio::kStereoChannelCount;
        if (!std::isfinite(noise[i]) || std::abs(noise[i]) > 0.02f || noise[i] != noise[i + 1]) {
            throw std::runtime_error("Invalid noise PCM at frame " + std::to_string(frame));
        }
    }
    const std::pair<std::vector<float>::const_iterator, std::vector<float>::const_iterator> extrema =
        std::minmax_element(noise.cbegin(), noise.cend());
    if (*extrema.first >= -0.01f || *extrema.second <= 0.01f) {
        throw std::runtime_error("Noise signal was constant or unusually quiet");
    }

    const std::vector<float> silence = renderInBlocks(ChannelRoute::stereo, blockSizes, Signal::silence);
    if (!std::all_of(silence.begin(), silence.end(), [](float sample) { return sample == 0.0f; })) {
        throw std::runtime_error("Silence mode produced a nonzero sample");
    }
}

void checkWideCursor() {
    midi3d::audio::FrameCursor cursor;
    constexpr std::uint32_t maxRequest = std::numeric_limits<std::uint32_t>::max();
    cursor.advance(maxRequest);
    cursor.advance(128);
    if (cursor.position() != static_cast<std::uint64_t>(maxRequest) + 128) {
        throw std::runtime_error("Frame cursor must count beyond 32 bits");
    }
}

} // namespace

int main() {
    try {
        const std::vector<float> stereo = renderInBlocks(ChannelRoute::stereo, std::array{kFrames});
        checkWaveform(stereo);
        std::cout << "PASS: finite, bounded 440 Hz stereo waveform at 48 kHz\n";

        checkPartition(stereo, std::array{128u}, "128-frame");
        checkPartition(stereo, std::array{256u}, "256-frame");
        checkPartition(stereo, std::array{512u}, "512-frame");
        checkPartition(stereo, std::array{1024u}, "1024-frame");
        constexpr std::array irregular{1u, 0u, 127u, 777u, 13u, 2049u, 2u, 511u};
        checkPartition(stereo, irregular, "Irregular");
        checkWideCursor();
        std::cout << "PASS: block continuity, output bounds and 64-bit frame cursor\n";

        checkChannelRouting(stereo, irregular);
        std::cout << "PASS: interleaved left-only and right-only routing\n";

        checkNoiseAndSilence(irregular);
        std::cout << "PASS: bounded, reproducible noise and silent device-check PCM\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
