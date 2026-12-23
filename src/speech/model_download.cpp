#include "speech/model_download.hpp"

#include <format>
#include <system_error>
#include <utility>

namespace rtx::speech {

namespace {

[[nodiscard]] std::uintmax_t sizeOrZero(const std::filesystem::path& file) {
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(file, ec);
    return ec ? 0 : size;
}

}  // namespace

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

void ModelDownload::fail(std::string message) {
    process_.reset();
    error_ = std::format("Download of {} failed: {}", model_.name, message);
    state_ = State::Failed;
}

void ModelDownload::start(const ModelInfo& model, const std::filesystem::path& directory) {
    if (state_ == State::Running) {
        return;
    }
    model_ = model;
    file_ = directory / model.fileName();
    partFile_ = file_;
    partFile_ += ".part";
    error_.clear();
    state_ = State::Running;

    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec) {
        fail(std::format("cannot create {}: {}", directory.string(), ec.message()));
        return;
    }
    bytesDone_ = sizeOrZero(partFile_);
    if (bytesDone_ > model_.bytes) {  // not a part of this model
        std::filesystem::remove(partFile_, ec);
        bytesDone_ = 0;
    }
    if (bytesDone_ == model_.bytes) {
        finish();
        return;
    }
    const auto space = std::filesystem::space(directory, ec);
    if (!ec && space.available < model_.bytes - bytesDone_) {
        fail(
            std::format("not enough disk space, {} needed", formatSize(model_.bytes - bytesDone_)));
        return;
    }
    const auto curl = core::findSystemTool("curl");
    if (!curl) {
        fail(std::format("the tool 'curl' is not installed. Install it, or put {} from {} into {}",
                         model_.fileName(), modelSource(), directory.string()));
        return;
    }
    auto process = core::ChildProcess::start(*curl, curlArguments(modelUrl(model_), partFile_));
    if (!process) {
        fail(process.error().message);
        return;
    }
    process_.emplace(std::move(*process));
}

void ModelDownload::poll() {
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
    finish();
}

void ModelDownload::finish() {
    std::error_code ec;
    if (bytesDone_ != model_.bytes) {
        std::filesystem::remove(partFile_, ec);
        fail(std::format("the file has {} bytes instead of {}", bytesDone_, model_.bytes));
        return;
    }
    std::filesystem::rename(partFile_, file_, ec);
    if (ec) {
        fail(std::format("cannot rename {}: {}", partFile_.string(), ec.message()));
        return;
    }
    state_ = State::Finished;
}

void ModelDownload::cancel() {
    if (state_ == State::Running) {
        process_.reset();
        state_ = State::Idle;
    }
}

}  // namespace rtx::speech
