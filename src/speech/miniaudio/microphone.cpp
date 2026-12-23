#include "speech/miniaudio/microphone.hpp"

#include <miniaudio.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <format>
#include <mutex>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace rtx::speech {

namespace {

constexpr auto kMaxSamples = static_cast<std::size_t>(kMaxClipSeconds * kSampleRate);

[[nodiscard]] core::Error microphoneError(std::string_view action, ma_result result) {
    std::string text =
        std::format("Cannot {} the microphone: {}", action, ma_result_description(result));
    if (result == MA_ACCESS_DENIED) {
        text += ". Allow microphone access for desktop apps in the system settings";
    }
    return {.code = core::ErrorCode::Audio, .message = std::move(text)};
}

class Microphone final : public VoiceRecorder {
public:
    Microphone() : thread_([this](const std::stop_token& stop) { run(stop); }) {}
    Microphone(const Microphone&) = delete;
    Microphone& operator=(const Microphone&) = delete;
    Microphone(Microphone&&) = delete;
    Microphone& operator=(Microphone&&) = delete;
    ~Microphone() override = default;  // the thread is the last member: it ends first

    void start() override { command(true); }
    void stop() override { command(false); }

    [[nodiscard]] Status status() const override {
        const std::scoped_lock lock(mutex_);
        Status status;
        status.microphone = name_;
        if (active_) {
            // A start that still waits means that the previous recording is being closed.
            const bool waiting = !commands_.empty() && commands_.back();
            const std::size_t count = waiting ? 0 : count_.load(std::memory_order_acquire);
            status.state = count > 0 ? State::Recording : State::Starting;
            status.seconds = static_cast<double>(count) / kSampleRate;
            status.level = level_.load(std::memory_order_relaxed);
        }
        return status;
    }

    [[nodiscard]] std::optional<std::expected<AudioClip, core::Error>> takeResult() override {
        const std::scoped_lock lock(mutex_);
        if (results_.empty()) {
            return std::nullopt;
        }
        auto result = std::move(results_.front());
        results_.pop_front();
        return result;
    }

private:
    void command(bool record) {
        {
            const std::scoped_lock lock(mutex_);
            // A stop that ends nothing would otherwise end the next recording.
            if (!record && (commands_.empty() ? !active_ : !commands_.back())) {
                return;
            }
            commands_.push_back(record);
            if (record) {
                active_ = true;
            }
        }
        wake_.notify_all();
    }

    // Audio thread: no locks and no allocation; the buffer has its full size from the start.
    static void onData(ma_device* device, void* /*output*/, const void* input, ma_uint32 frames) {
        auto& self = *static_cast<Microphone*>(device->pUserData);
        const std::span<const float> samples{static_cast<const float*>(input), frames};
        const std::size_t count = self.count_.load(std::memory_order_relaxed);
        const std::size_t taken = std::min(samples.size(), kMaxSamples - count);
        std::ranges::copy(samples.first(taken),
                          self.buffer_.begin() + static_cast<std::ptrdiff_t>(count));
        self.level_.store(
            std::max(peakLevel(samples), self.level_.load(std::memory_order_relaxed) * 0.8F),
            std::memory_order_relaxed);
        self.count_.store(count + taken, std::memory_order_release);
    }

    // Also called when the device disappears.
    static void onNotification(const ma_device_notification* notification) {
        if (notification->type == ma_device_notification_type_stopped) {
            auto& self = *static_cast<Microphone*>(notification->pDevice->pUserData);
            self.deviceStopped_.store(true);
            self.wake_.notify_all();
        }
    }

    void run(const std::stop_token& stop) {
        std::unique_lock lock(mutex_);
        while (wake_.wait(lock, stop, [this] { return !commands_.empty(); })) {
            const bool record = commands_.front();
            commands_.pop_front();
            if (!record) {
                continue;
            }
            count_.store(0, std::memory_order_release);
            lock.unlock();
            auto result = recordClip(stop);
            lock.lock();
            // The recording may have ended by itself; its stop command then has no effect.
            if (!commands_.empty() && !commands_.front()) {
                commands_.pop_front();
            }
            active_ = !commands_.empty();
            count_.store(0, std::memory_order_release);
            results_.push_back(std::move(result));
        }
    }

    [[nodiscard]] std::expected<AudioClip, core::Error> recordClip(const std::stop_token& stop) {
        buffer_.resize(kMaxSamples);
        level_.store(0.0F);
        deviceStopped_.store(false);

        ma_device_config config = ma_device_config_init(ma_device_type_capture);
        config.capture.format = ma_format_f32;
        config.capture.channels = 1;
        config.sampleRate = kSampleRate;
        config.dataCallback = &Microphone::onData;
        config.notificationCallback = &Microphone::onNotification;
        config.pUserData = this;
        ma_device device;  // ma_device_init sets every field
        if (const ma_result r = ma_device_init(nullptr, &config, &device); r != MA_SUCCESS) {
            return std::unexpected(microphoneError("open", r));
        }
        std::array<char, MA_MAX_DEVICE_NAME_LENGTH + 1> name{};
        ma_device_get_name(&device, ma_device_type_capture, name.data(), name.size(), nullptr);
        {
            const std::scoped_lock lock(mutex_);
            name_ = name.data();
        }
        if (const ma_result r = ma_device_start(&device); r != MA_SUCCESS) {
            ma_device_uninit(&device);
            return std::unexpected(microphoneError("start", r));
        }
        {
            std::unique_lock lock(mutex_);
            // The timeout covers a device notification between the check and the wait.
            while (!stop.stop_requested() && commands_.empty() && !deviceStopped_.load()) {
                wake_.wait_for(lock, std::chrono::milliseconds{50});
            }
        }
        ma_device_uninit(&device);  // waits for the audio thread
        const std::size_t count = count_.load(std::memory_order_acquire);
        return AudioClip{
            .samples = {buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(count)}};
    }

    mutable std::mutex mutex_;
    std::condition_variable_any wake_;
    std::deque<bool> commands_;  // true: start, false: stop
    std::deque<std::expected<AudioClip, core::Error>> results_;
    std::string name_;
    bool active_{false};

    std::vector<float> buffer_;
    std::atomic<std::size_t> count_{0};
    std::atomic<float> level_{0.0F};
    std::atomic<bool> deviceStopped_{false};

    std::jthread thread_;
};

}  // namespace

std::unique_ptr<VoiceRecorder> createMicrophone() {
    return std::make_unique<Microphone>();
}

std::expected<AudioClip, core::Error> loadAudioFile(const std::filesystem::path& path) {
    const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 1, kSampleRate);
    ma_decoder decoder{};
    if (const ma_result r = ma_decoder_init_file(path.string().c_str(), &config, &decoder);
        r != MA_SUCCESS) {
        return core::makeError(
            core::ErrorCode::Audio,
            std::format("Cannot read {}: {}", path.string(), ma_result_description(r)));
    }
    AudioClip clip;
    std::vector<float> block(kSampleRate);
    ma_uint64 read = 0;
    while (ma_decoder_read_pcm_frames(&decoder, block.data(), block.size(), &read) == MA_SUCCESS &&
           read > 0) {
        clip.samples.insert(clip.samples.end(), block.begin(),
                            block.begin() + static_cast<std::ptrdiff_t>(read));
    }
    ma_decoder_uninit(&decoder);
    return clip;
}

}  // namespace rtx::speech
