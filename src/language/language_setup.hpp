#pragma once

#include "core/child_process.hpp"
#include "core/compute_device.hpp"
#include "core/file_download.hpp"
#include "language/language_file.hpp"
#include "language/language_model.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace rtx::language {

struct SetupConfig {
    std::filesystem::path modelDirectory;
    std::filesystem::path serverDirectory;     // holds one folder for each build of llama.cpp
    std::vector<core::ComputeDevice> devices;  // the default one first; not empty
    std::size_t device{0};
    std::string model;  // name of the model to start with; empty or unknown: the default
};

// Which language model runs where, and the download of what is missing. Runs on the UI thread and
// never waits.
class LanguageSetup {
public:
    enum class State : std::uint8_t { Idle, Downloading, Unpacking, Failed };

    explicit LanguageSetup(SetupConfig config);

    // Call once per frame.
    void update();

    [[nodiscard]] std::span<const ModelFile> models() const noexcept { return models_; }
    [[nodiscard]] std::size_t model() const noexcept { return model_; }
    void selectModel(std::size_t index);
    // Looks at the folders again.
    void refresh();
    [[nodiscard]] std::span<const core::ComputeDevice> devices() const noexcept {
        return config_.devices;
    }
    [[nodiscard]] std::size_t device() const noexcept { return config_.device; }
    void selectDevice(std::size_t index);

    // Program and model are there.
    [[nodiscard]] bool ready() const noexcept {
        return serverInstalled_ && models_[model_].installed;
    }
    [[nodiscard]] Engine engine() const;

    // --- Download ---
    // What is still needed for the selected model; empty when nothing can be downloaded.
    [[nodiscard]] std::vector<core::RemoteFile> missing() const;
    // Gets everything in missing().
    void install();
    void cancel();
    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] bool busy() const noexcept {
        return state_ == State::Downloading || state_ == State::Unpacking;
    }
    [[nodiscard]] const core::FileDownload& download() const noexcept { return download_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

private:
    void startNext();
    void unpack();
    void unpacked(int exitCode);
    void fail(std::string message);
    [[nodiscard]] std::filesystem::path unpackFolder() const;

    SetupConfig config_;
    std::vector<ModelFile> models_;
    std::size_t model_{0};
    bool serverInstalled_{false};
    std::chrono::steady_clock::time_point lastScan_;

    State state_{State::Idle};
    std::string error_;
    std::vector<core::RemoteFile> wanted_;  // the one being downloaded is the first
    core::FileDownload download_;
    std::optional<core::ChildProcess> unpacking_;
};

}  // namespace rtx::language
