#pragma once

namespace midi3d::demo {

// Application layer: assembles a PCM producer and a playback consumer, then
// owns their runtime lifecycle. The PCM contract and output device stay reusable.
class DemoApplication {
public:
    int run(int argc, char* argv[]);
};

} // namespace midi3d::demo
