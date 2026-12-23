#include "language/language_setup.hpp"

#include "core/log.hpp"

#include <format>
#include <system_error>
#include <utility>

namespace rtx::language {

namespace {

// How often the folders are checked for files that were put there by hand.
constexpr std::chrono::seconds kScanInterval{2};

}  // namespace

LanguageSetup::LanguageSetup(SetupConfig config)
    : config_(std::move(config)), models_(listModels(config_.modelDirectory)),
      model_(defaultModel(models_)) {
    if (const auto index = findModel(models_, config_.model); index) {
        model_ = *index;
    } else if (!config_.model.empty()) {
        core::logWarn("There is no language model '{}'", config_.model);
    }
    refresh();
}

void LanguageSetup::refresh() {
    const std::string selected = models_[model_].name;
    models_ = listModels(config_.modelDirectory);
    model_ = findModel(models_, selected).value_or(defaultModel(models_));
    std::error_code ec;
    serverInstalled_ = std::filesystem::is_regular_file(serverProgram(config_.serverDirectory), ec);
    lastScan_ = std::chrono::steady_clock::now();
}

void LanguageSetup::selectModel(std::size_t index) {
    if (index < models_.size()) {
        model_ = index;
    }
}

void LanguageSetup::selectDevice(std::size_t index) {
    if (index < config_.devices.size()) {
        config_.device = index;
    }
}

Engine LanguageSetup::engine() const {
    return {.server = serverProgram(config_.serverDirectory),
            .modelFile = config_.modelDirectory / models_[model_].fileName(),
            .device = config_.devices[config_.device]};
}

std::vector<core::RemoteFile> LanguageSetup::missing() const {
    std::vector<core::RemoteFile> files;
    const ModelFile& model = models_[model_];
    if (!model.installed && !model.downloadable) {
        return files;
    }
    if (!serverInstalled_) {
        files.push_back(serverArchive(config_.serverDirectory));
    }
    if (!model.installed) {
        files.push_back(remoteFile(model, config_.modelDirectory));
    }
    return files;
}

void LanguageSetup::install() {
    if (busy()) {
        return;
    }
    wanted_ = missing();
    startNext();
}

void LanguageSetup::startNext() {
    if (wanted_.empty()) {
        state_ = State::Idle;
        return;
    }
    // An archive that is complete was checked when it was downloaded.
    std::error_code ec;
    if (std::filesystem::file_size(wanted_.front().path, ec) == wanted_.front().bytes && !ec) {
        unpack();
        return;
    }
    state_ = State::Downloading;
    download_.start(wanted_.front());
}

void LanguageSetup::cancel() {
    download_.cancel();
    unpacking_.reset();
    wanted_.clear();
    state_ = State::Idle;
}

void LanguageSetup::fail(std::string message) {
    core::logError("{}", message);
    error_ = std::move(message);
    wanted_.clear();
    state_ = State::Failed;
}

void LanguageSetup::update() {
    if (state_ == State::Downloading) {
        download_.poll();
        if (download_.state() == core::FileDownload::State::Failed) {
            fail(download_.error());
        } else if (download_.state() == core::FileDownload::State::Finished) {
            if (wanted_.front().path.parent_path() == config_.serverDirectory) {
                unpack();
            } else {
                wanted_.erase(wanted_.begin());
                refresh();
                startNext();
            }
        }
    } else if (state_ == State::Unpacking && unpacking_) {
        if (const auto exitCode = unpacking_->exitCode(); exitCode) {
            unpacking_.reset();
            unpacked(*exitCode);
        }
    } else if (!ready() && std::chrono::steady_clock::now() - lastScan_ > kScanInterval) {
        refresh();
    }
}

std::filesystem::path LanguageSetup::unpackFolder() const {
    auto folder = serverFolder(config_.serverDirectory);
    folder += ".part";
    return folder;
}

void LanguageSetup::unpack() {
    // Into another folder first, so that a half unpacked program is never used.
    const auto folder = unpackFolder();
    const auto tar = core::findSystemTool("tar");
    if (!tar) {
        fail("The program 'tar' is needed to unpack llama.cpp and was not found");
        return;
    }
    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
    std::filesystem::create_directories(folder, ec);
    if (ec) {
        fail(std::format("Cannot create the folder {}: {}", folder.string(), ec.message()));
        return;
    }
    auto process = core::ChildProcess::start(*tar, unpackArguments(wanted_.front().path, folder));
    if (!process) {
        fail(process.error().message);
        return;
    }
    unpacking_ = std::move(*process);
    state_ = State::Unpacking;
}

void LanguageSetup::unpacked(int exitCode) {
    const std::filesystem::path archive = wanted_.front().path;
    const auto folder = serverFolder(config_.serverDirectory);
    std::error_code ec;
    if (exitCode == 0) {
        std::filesystem::remove_all(folder, ec);  // without the program, or it would not be missing
        std::filesystem::rename(unpackFolder(), folder, ec);
    }
    std::error_code ignored;
    std::filesystem::remove(archive, ignored);
    refresh();
    if (exitCode != 0 || ec || !serverInstalled_) {
        fail(std::format("Cannot unpack {}: {}", archive.filename().string(),
                         ec ? ec.message() : std::format("tar ended with code {}", exitCode)));
        return;
    }
    wanted_.erase(wanted_.begin());
    startNext();
}

}  // namespace rtx::language
