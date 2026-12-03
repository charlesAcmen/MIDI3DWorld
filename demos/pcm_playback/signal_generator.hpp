#pragma once

#include "core/pcm.hpp"

#include <random>

namespace midi3d::demo {

enum class ChannelRoute { stereo, left, right };
enum class Signal { sine, noise, silence };

class SignalGenerator {
public:
    explicit SignalGenerator(ChannelRoute route = ChannelRoute::stereo, Signal signal = Signal::sine) noexcept;

    // A single render thread owns this generator while it is active.
    void render(audio::StereoPcmOutput output) noexcept;
    [[nodiscard]] std::uint64_t framePosition() const noexcept { return cursor_.position(); }

private:
    [[nodiscard]] float unitSample(std::uint64_t frame) noexcept;

    audio::FrameCursor cursor_;
    std::minstd_rand noise_{1};
    Signal signal_;
    float leftGain_;
    float rightGain_;
};

} // namespace midi3d::demo
