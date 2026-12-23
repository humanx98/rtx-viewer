#include "core/file_download.hpp"

#include "core/sha256.hpp"

#include <chrono>
#include <format>
#include <system_error>
#include <utility>

namespace rtx::core {

namespace {

[[nodiscard]] std::uintmax_t sizeOrZero(const std::filesystem::path& file) {
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(file, ec);
    return ec ? 0 : size;
}

}  // namespace

std::string formatSize(std::uintmax_t bytes) {
    return std::format("{} MB", (bytes + 500'000) / 1'000'000);
}

std::vector<std::string> curlArguments(std::string_view url,
                                       const std::filesystem::path& partFile) {
    return {
        "-q",  // must be first: ignore the user's configuration file
        "--fail",
        "--location",
        "--proto",
        "=https",
        "--proto-redir",
        "=https",
        "--silent",
        "--connect-timeout",
        "20",
        "--speed-limit",
        "1000",
        "--speed-time",
        "60",
        "--continue-at",
        "-",
        "--output",
        partFile.string(),
        std::string{url},
    };
}

std::string describeCurlFailure(int exitCode) {
    switch (exitCode) {
    case 5:
    case 6:
        return "the server was not found; check the network connection";
    case 7:
        return "no connection to the server";
    case 22:
        return "the server refused the request";
    case 23:
        return "the file could not be written; check the free disk space";
    case 28:
        return "the connection timed out";
    case 35:
    case 60:
        return "no secure connection to the server";
    case 18:
    case 52:
    case 55:
    case 56:
    case 92:
        return "the connection was interrupted";
    default:
        return std::format("curl ended with code {}", exitCode);
    }
}

void FileDownload::fail(std::string message) {
    process_.reset();
    error_ = std::format("Download of {} failed: {}", file_.name, message);
    state_ = State::Failed;
}

void FileDownload::start(const RemoteFile& file) {
    if (busy()) {
        return;
    }
    file_ = file;
    partFile_ = file_.path;
    partFile_ += ".part";
    error_.clear();
    state_ = State::Running;

    const std::filesystem::path directory = file_.path.parent_path();
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec) {
        fail(std::format("cannot create {}: {}", directory.string(), ec.message()));
        return;
    }
    bytesDone_ = sizeOrZero(partFile_);
    if (bytesDone_ > file_.bytes) {  // not a part of this file
        std::filesystem::remove(partFile_, ec);
        bytesDone_ = 0;
    }
    if (bytesDone_ == file_.bytes) {
        check();
        return;
    }
    const auto space = std::filesystem::space(directory, ec);
    if (!ec && space.available < file_.bytes - bytesDone_) {
        fail(std::format("not enough disk space, {} needed", formatSize(file_.bytes - bytesDone_)));
        return;
    }
    const auto curl = findSystemTool("curl");
    if (!curl) {
        fail(std::format("the tool 'curl' is not installed. Install it, or put {} from {} into {}",
                         file_.path.filename().string(), file_.source, directory.string()));
        return;
    }
    auto process = ChildProcess::start(*curl, curlArguments(file_.url, partFile_));
    if (!process) {
        fail(process.error().message);
        return;
    }
    process_.emplace(std::move(*process));
}

void FileDownload::poll() {
    if (state_ == State::Checking &&
        checksum_.wait_for(std::chrono::seconds{0}) == std::future_status::ready) {
        const auto sum = checksum_.get();
        if (!sum) {
            fail(sum.error().message);
        } else if (*sum != file_.sha256) {
            discard("the content is not what was expected (SHA-256)");
        } else {
            store();
        }
        return;
    }
    if (state_ != State::Running || !process_) {
        return;
    }
    const std::optional<int> exitCode = process_->exitCode();
    bytesDone_ = sizeOrZero(partFile_);
    if (!exitCode) {
        return;
    }
    process_.reset();
    if (*exitCode != 0) {
        fail(describeCurlFailure(*exitCode));
        return;
    }
    check();
}

void FileDownload::check() {
    if (bytesDone_ != file_.bytes) {
        discard(std::format("the file has {} bytes instead of {}", bytesDone_, file_.bytes));
        return;
    }
    if (file_.sha256.empty()) {
        store();
        return;
    }
    // Reading some gigabytes takes seconds.
    state_ = State::Checking;
    stopCheck_ = std::stop_source{};
    checksum_ = std::async(std::launch::async, [file = partFile_, stop = stopCheck_.get_token()] {
        return sha256OfFile(file, stop);
    });
}

// A wrong file cannot be continued.
void FileDownload::discard(std::string why) {
    std::error_code ec;
    std::filesystem::remove(partFile_, ec);
    fail(std::move(why));
}

void FileDownload::store() {
    std::error_code ec;
    std::filesystem::rename(partFile_, file_.path, ec);
    if (ec) {
        fail(std::format("cannot rename {}: {}", partFile_.string(), ec.message()));
        return;
    }
    state_ = State::Finished;
}

void FileDownload::cancel() {
    if (busy()) {
        process_.reset();
        stopCheck_.request_stop();
        checksum_ = {};
        state_ = State::Idle;
    }
}

}  // namespace rtx::core
