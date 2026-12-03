#include "demo_application.hpp"

#include "output/playback_device.hpp"
#include "signal_generator.hpp"

#include <atomic>
#include <charconv>
#include <chrono>
#include <csignal>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

namespace midi3d::demo {
namespace {

using midi3d::output::DeviceBackend;

constexpr std::string_view kUsage =
    "Usage: pcm_playback [--signal sine|noise|silence] [--channel stereo|left|right] [--seconds N] [--null]\n"
    "Defaults: sine, stereo, 3 seconds, system default output. --null uses a silent test backend.\n";

static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> interrupted{false};

void handleInterrupt(int) noexcept {
    interrupted.store(true, std::memory_order_relaxed);
}

struct Options {
    Signal signal = Signal::sine;
    ChannelRoute route = ChannelRoute::stereo;
    std::uint32_t seconds = 3;
    DeviceBackend backend = DeviceBackend::system;
};

Signal parseSignal(std::string_view value) {
    if (value == "sine") return Signal::sine;
    if (value == "noise") return Signal::noise;
    if (value == "silence") return Signal::silence;
    throw std::invalid_argument("--signal expects sine, noise or silence");
}

ChannelRoute parseRoute(std::string_view value) {
    if (value == "left") return ChannelRoute::left;
    if (value == "right") return ChannelRoute::right;
    if (value == "stereo") return ChannelRoute::stereo;
    throw std::invalid_argument("--channel expects stereo, left or right");
}

Options parseOptions(int argc, char* argv[]) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view flag = argv[i];
        if (flag == "--null") {
            options.backend = DeviceBackend::null;
            continue;
        }
        if (flag != "--signal" && flag != "--channel" && flag != "--seconds") {
            throw std::invalid_argument("Unknown option: " + std::string(flag));
        }
        if (++i == argc) throw std::invalid_argument("Missing value for " + std::string(flag));

        const std::string_view value = argv[i];
        if (flag == "--signal") {
            options.signal = parseSignal(value);
        } else if (flag == "--channel") {
            options.route = parseRoute(value);
        } else {
            const char* end = value.data() + value.size();
            const std::from_chars_result parseResult = std::from_chars(value.data(), end, options.seconds);
            if (parseResult.ec != std::errc{} || parseResult.ptr != end || options.seconds == 0) {
                throw std::invalid_argument("--seconds expects a positive integer");
            }
        }
    }
    return options;
}

} // namespace

int DemoApplication::run(int argc, char* argv[]) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << kUsage;
        return 0;
    }

    try {
        const Options options = parseOptions(argc, argv);

        // Application layer assembles the replaceable producer and stable consumer.
        SignalGenerator source(options.route, options.signal);
        midi3d::output::PlaybackDevice device(midi3d::audio::makePcmRenderer(source), options.backend);

        if (std::signal(SIGINT, handleInterrupt) == SIG_ERR) {
            throw std::runtime_error("Could not install Ctrl+C handler");
        }

        std::cout << "Output: " << device.deviceName() << " [" << device.backendName() << "]\n"
                  << "Application PCM: " << midi3d::audio::kSampleRateHz << " Hz, Float32, interleaved L/R\n"
                  << std::flush;
        device.start();

        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(options.seconds);
        while (std::chrono::steady_clock::now() < deadline && !interrupted.load(std::memory_order_relaxed) &&
               device.isPlaying()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        device.stop();
        std::cout << "Playback stopped after fade-out.\n";
        return 0;
    } catch (const std::invalid_argument& error) {
        std::cerr << "Error: " << error.what() << '\n' << kUsage;
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}

} // namespace midi3d::demo
