#pragma once

#include "core/child_process.hpp"
#include "core/error.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <future>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::core {

// A file on a server whose content never changes.
struct RemoteFile {
    std::string name;            // for the user
    std::string url;             // HTTPS
    std::string source;          // host and path, for the user
    std::filesystem::path path;  // where it is stored
    std::uintmax_t bytes{0};     // exact size
    std::string sha256;          // 64 lowercase digits; empty: only the size is checked
};

// "574 MB"
[[nodiscard]] std::string formatSize(std::uintmax_t bytes);

// Arguments of `curl` for one download into `partFile`, continuing it when it exists.
[[nodiscard]] std::vector<std::string> curlArguments(std::string_view url,
                                                     const std::filesystem::path& partFile);

// What an exit code of `curl` other than 0 means for the user.
[[nodiscard]] std::string describeCurlFailure(int exitCode);

// Downloads one file with the system's `curl`. The file gets its final name only after it was
// checked; until then it is `<file>.part`, which a later download continues.
class FileDownload {
public:
    enum class State : std::uint8_t { Idle, Running, Checking, Finished, Failed };

    void start(const RemoteFile& file);
    // Call once per frame while busy.
    void poll();
    // Ends a running download and keeps the partial file.
    void cancel();

    [[nodiscard]] State state() const noexcept { return state_; }
    // Running or checking.
    [[nodiscard]] bool busy() const noexcept {
        return state_ == State::Running || state_ == State::Checking;
    }
    [[nodiscard]] const std::string& name() const noexcept { return file_.name; }
    [[nodiscard]] std::uintmax_t bytesDone() const noexcept { return bytesDone_; }
    [[nodiscard]] std::uintmax_t bytesTotal() const noexcept { return file_.bytes; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

private:
    void fail(std::string message);
    void check();
    void discard(std::string why);
    void store();

    State state_{State::Idle};
    RemoteFile file_;
    std::filesystem::path partFile_;
    std::uintmax_t bytesDone_{0};
    std::string error_;
    std::optional<ChildProcess> process_;
    std::stop_source stopCheck_;
    std::future<std::expected<std::string, Error>> checksum_;  // its destructor waits
};

}  // namespace rtx::core
