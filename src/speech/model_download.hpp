#pragma once

#include "core/child_process.hpp"
#include "speech/speech_model.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::speech {

// Arguments of `curl` for one download into `partFile`, continuing it when it exists.
[[nodiscard]] std::vector<std::string> curlArguments(std::string_view url,
                                                     const std::filesystem::path& partFile);

// What an exit code of `curl` other than 0 means for the user.
[[nodiscard]] std::string describeCurlFailure(int exitCode);

// Downloads one model with the system's `curl`. The model gets its final name only after the size
// was checked; until then it is `<file>.part`, which a later download continues.
class ModelDownload {
public:
    enum class State : std::uint8_t { Idle, Running, Finished, Failed };

    void start(const ModelInfo& model, const std::filesystem::path& directory);
    // Call once per frame while running.
    void poll();
    // Ends a running download and keeps the partial file.
    void cancel();

    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] const std::string& modelName() const noexcept { return model_.name; }
    [[nodiscard]] std::uintmax_t bytesDone() const noexcept { return bytesDone_; }
    [[nodiscard]] std::uintmax_t bytesTotal() const noexcept { return model_.bytes; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

private:
    void fail(std::string message);
    void finish();

    State state_{State::Idle};
    ModelInfo model_;
    std::filesystem::path file_;
    std::filesystem::path partFile_;
    std::uintmax_t bytesDone_{0};
    std::string error_;
    std::optional<core::ChildProcess> process_;
};

}  // namespace rtx::speech
