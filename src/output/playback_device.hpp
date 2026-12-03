#pragma once

#include "core/pcm.hpp"

#include <memory>
#include <string_view>

namespace midi3d::output {

enum class DeviceBackend { system, null };

class PlaybackDevice {
public:
    // The control thread owns the device. The source must outlive it.
    explicit PlaybackDevice(audio::PcmRenderer renderer, DeviceBackend backend = DeviceBackend::system);
    ~PlaybackDevice();

    PlaybackDevice(const PlaybackDevice&) = delete;
    PlaybackDevice& operator=(const PlaybackDevice&) = delete;

    void start();
    void stop();
    [[nodiscard]] bool isPlaying() const noexcept;
    [[nodiscard]] std::string_view deviceName() const noexcept;
    [[nodiscard]] std::string_view backendName() const noexcept;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace midi3d::output
