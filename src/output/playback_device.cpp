#include "output/playback_device.hpp"

#include <miniaudio.h>

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>

namespace midi3d::output {
namespace {

// Demo policy: 50 ms linear fade at 48 kHz (2,400 frames) softens start/stop clicks.
constexpr std::uint32_t kFadeFrames = audio::kSampleRateHz / 20;
// Demo policy: 200 ms of zero PCM (9,600 frames) before stopping the backend.
constexpr std::uint32_t kSilentTailFrames = audio::kSampleRateHz / 5;
// Tell miniaudio that each PCM sample is a 32-bit float, matching our renderer's output.
constexpr ma_format kDeviceSampleFormat = [] {
    static_assert(audio::kSampleFormat == audio::PcmSampleFormat::float32);
    return ma_format_f32;
}();
constexpr std::chrono::seconds kStopTimeout{2};
constexpr std::chrono::milliseconds kStopPollInterval{5};
static_assert(std::atomic<bool>::is_always_lock_free);
static_assert(audio::kBytesPerSample == sizeof(float));

void checkResult(ma_result result, const char* operation) {
    if (result != MA_SUCCESS) {
        // Translate miniaudio's numeric status into a readable error at the control-thread boundary.
        throw std::runtime_error(std::string(operation) + " failed: " + ma_result_description(result) +
                                 " (" + std::to_string(result) + ")");
    }
}

} // namespace

struct PlaybackDevice::State {
    // The callback advances through these phases as it fills successive output buffers.
    enum class FadeStage { in, steady, out, silent };

    explicit State(audio::PcmRenderer source) noexcept : renderer(source) {}

    ~State() {
        if (initialized) {
            // Release the backend device after its callback has been stopped.
            ma_device_uninit(&device);
        }
    }

    // miniaudio calls this on its audio thread with a writable buffer for frameCount stereo frames.
    // pUserData points back to this State; the input pointer is unused for playback.
    static void audioCallback(ma_device* device, void* output, const void*, ma_uint32 frameCount) noexcept {
        if (frameCount == 0) {
            return;
        }

        State& state = *static_cast<State*>(device->pUserData);
        if ((state.stage == FadeStage::in || state.stage == FadeStage::steady) &&
            state.stopRequested.load(std::memory_order_relaxed)) {
            // -1 starts from the fader's current gain, avoiding a jump if fade-in is unfinished.
            ma_fader_set_fade(&state.fader, -1.0f, 0.0f, kFadeFrames);
            state.stage = FadeStage::out;
        }

        if (state.stage == FadeStage::silent) {
            // Fill every requested output frame with zeros; the backend still consumes this buffer.
            ma_silence_pcm_frames(output, frameCount, kDeviceSampleFormat, audio::kStereoChannelCount);
            // Render a quiet tail before the control thread stops the backend.
            if (state.silentFrames < kSilentTailFrames) {
                state.silentFrames += frameCount;
                if (state.silentFrames >= kSilentTailFrames) {
                    state.tailRendered.store(true, std::memory_order_relaxed);
                }
            }
            return;
        }
        //actual rendering of the audio is done here, the renderer is called to fill the output buffer with audio data
        state.renderer.render(state.renderer.userData, {static_cast<float*>(output), frameCount});
        if (state.stage == FadeStage::steady) {
            return;
        }

        // Scale the renderer's interleaved float samples in place using miniaudio's fade envelope.
        if (ma_fader_process_pcm_frames(&state.fader, output, output, frameCount) != MA_SUCCESS) {
            // Never pass partially processed audio to the backend on a fader error.
            ma_silence_pcm_frames(output, frameCount, kDeviceSampleFormat, audio::kStereoChannelCount);
            state.stage = FadeStage::silent;
            state.fadeFailed.store(true, std::memory_order_relaxed);
            return;
        }

        // The fader tracks gain across callbacks; use its current value to change phases.
        const float nextGain = ma_fader_get_current_volume(&state.fader);
        if (state.stage == FadeStage::in && nextGain >= 1.0f) {
            state.stage = FadeStage::steady;
        } else if (state.stage == FadeStage::out && nextGain <= 0.0f) {
            state.stage = FadeStage::silent;
        }
    }

    audio::PcmRenderer renderer; // Application callback and context that produce interleaved stereo PCM.
    ma_device device{}; // miniaudio backend device; owns the callback's output stream after initialization.
    ma_fader fader{}; // Persistent gain envelope processed across audio callbacks.
    std::atomic<bool> stopRequested{false}; // Control thread asks the audio callback to begin fade-out.
    std::atomic<bool> tailRendered{false}; // Audio callback tells the control thread its silent tail is complete.
    std::atomic<bool> fadeFailed{false}; // Audio callback reports fader failure without throwing on its thread.
    FadeStage stage = FadeStage::in; // Current callback phase; only the audio callback advances it while running.
    std::uint64_t silentFrames = 0; // Silent frames emitted after fade-out, counted by the audio callback.
    bool initialized = false; // Guards device cleanup if construction fails before ma_device_init succeeds.
    char name[MA_MAX_DEVICE_NAME_LENGTH + 1]{}; // Owned, NUL-terminated copy of the device name.
};

PlaybackDevice::PlaybackDevice(audio::PcmRenderer renderer, DeviceBackend backend)
    : state_(std::make_unique<State>(renderer)) {
    if (renderer.render == nullptr) {
        throw std::invalid_argument("A PCM renderer is required");
    }

    // Start with miniaudio's playback defaults, then specify the PCM contract and callback below.
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    // These values describe the float32, stereo frames our renderer writes into each callback buffer.
    config.sampleRate = audio::kSampleRateHz;
    config.playback.format = kDeviceSampleFormat;
    config.playback.channels = audio::kStereoChannelCount;
    // Let the backend choose callback sizes; our renderer accepts any frame count.
    config.noFixedSizedCallback = MA_TRUE;
    // Skip miniaudio's zero-fill because the renderer (or silent branch) writes every output frame.
    config.noPreSilencedOutputBuffer = MA_TRUE;
    // miniaudio calls this function with State available through device->pUserData.
    config.dataCallback = State::audioCallback;
    config.pUserData = state_.get();

    // init_ex restricts backend selection to null for headless runs; init probes system backends.
    constexpr ma_backend nullBackend = ma_backend_null;
    const ma_result result = backend == DeviceBackend::null
        ? ma_device_init_ex(&nullBackend, 1, nullptr, &config, &state_->device)
        : ma_device_init(nullptr, &config, &state_->device);
    checkResult(result, "Initializing playback device");
    state_->initialized = true;
    // A successful initialization may still select null, which cannot produce audible system output.
    if (backend == DeviceBackend::system && state_->device.pContext->backend == ma_backend_null) {
        throw std::runtime_error("No system playback backend is available. Use --null for a headless test.");
    }
    // Copy miniaudio's selected playback-device name into storage owned by this State.
    if (ma_device_get_name(&state_->device, ma_device_type_playback, state_->name,
                           sizeof(state_->name), nullptr) != MA_SUCCESS) {
        state_->name[0] = '\0';
    }

    // Configure the fader for the same sample layout and rate as the device, then initialize its state.
    const ma_fader_config fadeConfig = ma_fader_config_init(kDeviceSampleFormat, audio::kStereoChannelCount, audio::kSampleRateHz);
    checkResult(ma_fader_init(&fadeConfig, &state_->fader), "Initializing playback fade");
}

PlaybackDevice::~PlaybackDevice() = default;

void PlaybackDevice::start() {
    // Query miniaudio's device state so repeated start calls do not restart an active stream.
    if (ma_device_is_started(&state_->device)) {
        return;
    }

    state_->stopRequested.store(false, std::memory_order_relaxed);
    state_->tailRendered.store(false, std::memory_order_relaxed);
    state_->fadeFailed.store(false, std::memory_order_relaxed);
    state_->stage = State::FadeStage::in;
    state_->silentFrames = 0;
    // Schedule a 0-to-1 gain ramp before miniaudio starts requesting output buffers.
    ma_fader_set_fade(&state_->fader, 0.0f, 1.0f, kFadeFrames);
    // Starting the device makes miniaudio invoke audioCallback to fill backend buffers.
    checkResult(ma_device_start(&state_->device), "Starting playback device");
}

void PlaybackDevice::stop() {
    state_->stopRequested.store(true, std::memory_order_relaxed);
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + kStopTimeout;
    while (!state_->tailRendered.load(std::memory_order_relaxed) && isPlaying() &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(kStopPollInterval);
    }

    // Stop backend callbacks after the silent tail, or when the timeout/error ends the wait.
    checkResult(ma_device_stop(&state_->device), "Stopping playback device");
    if (state_->fadeFailed.load(std::memory_order_relaxed)) {
        throw std::runtime_error("Playback fade failed");
    }
    if (!state_->tailRendered.load(std::memory_order_relaxed)) {
        throw std::runtime_error("Playback ended before the fade-out and silent tail were rendered");
    }
}

bool PlaybackDevice::isPlaying() const noexcept {
    // Combine miniaudio's running state with failures reported by our audio callback.
    return ma_device_is_started(&state_->device) && !state_->fadeFailed.load(std::memory_order_relaxed);
}

std::string_view PlaybackDevice::deviceName() const noexcept {
    return state_->name[0] != '\0' ? state_->name : "Default playback device";
}

std::string_view PlaybackDevice::backendName() const noexcept {
    // miniaudio maps the selected backend enum to its static, human-readable name.
    return ma_get_backend_name(state_->device.pContext->backend);
}

} // namespace midi3d::output
