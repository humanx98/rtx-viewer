#include "language/language_file.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <system_error>
#include <utility>

namespace rtx::language {

namespace {

constexpr std::string_view kSuffix = ".gguf";

struct KnownModel {
    std::string_view name;
    std::string_view note;
    std::uintmax_t bytes;
    std::string_view repository;  // on huggingface.co
    std::string_view revision;    // the files of one commit never change
    std::string_view sha256;
};

// Compared in specs/011-language-model/model-comparison.md; the recommended one is first.
constexpr std::array kKnownModels = {
    KnownModel{.name = "gemma-4-E4B_q4_0-it",
               .note = "recommended",
               .bytes = 5'154'941'280,
               .repository = "google/gemma-4-E4B-it-qat-q4_0-gguf",
               .revision = "4b4a2c1d584be7264f87aac328a1bc739ce81b6c",
               .sha256 = "676c35070db6dbe52f93e9c864ee0fba4eddea94b9c875d9cb10daff453fbaee"},
    KnownModel{.name = "Qwen3.5-4B-Q4_K_M",
               .note = "smaller, less accurate",
               .bytes = 2'740'937'888,
               .repository = "unsloth/Qwen3.5-4B-GGUF",
               .revision = "e87f176479d0855a907a41277aca2f8ee7a09523",
               .sha256 = "00fe7986ff5f6b463e62455821146049db6f9313603938a70800d1fb69ef11a4"},
};

constexpr std::string_view kServerBuild = "b13368";
constexpr std::string_view kServerRepository = "github.com/ggml-org/llama.cpp";

#ifdef _WIN32
constexpr std::string_view kServerFile = "llama-b13368-bin-win-vulkan-x64.zip";
constexpr std::string_view kServerProgram = "llama-server.exe";
constexpr std::uintmax_t kServerBytes = 30'696'248;
constexpr std::string_view kServerSha256 =
    "77549767d85ad0fa04d8c5823394baad7b24ee032e2f444b065c65d51e125a07";
#else
constexpr std::string_view kServerFile = "llama-b13368-bin-ubuntu-vulkan-x64.tar.gz";
constexpr std::string_view kServerProgram = "llama-server";
constexpr std::uintmax_t kServerBytes = 29'003'767;
constexpr std::string_view kServerSha256 =
    "cf3808175fe69d93f2b5283a9585638603cb61a7b4e6bb7e03fc2f8994ebddd5";
#endif

}  // namespace

std::vector<ModelFile> listModels(const std::filesystem::path& directory) {
    std::vector<ModelFile> models;
    models.reserve(kKnownModels.size());
    for (const KnownModel& known : kKnownModels) {
        ModelFile model{.name = std::string{known.name},
                        .note = std::string{known.note},
                        .bytes = known.bytes,
                        .installed = false,
                        .downloadable = true};
        std::error_code ec;
        const std::uintmax_t size = std::filesystem::file_size(directory / model.fileName(), ec);
        model.installed = !ec && size == model.bytes;
        models.push_back(std::move(model));
    }

    std::vector<ModelFile> others;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator{directory, ec};
         !ec && it != std::filesystem::directory_iterator{}; it.increment(ec)) {
        std::string name = it->path().filename().string();
        std::error_code entryError;
        if (!name.ends_with(kSuffix) || name.size() == kSuffix.size() ||
            !it->is_regular_file(entryError)) {
            continue;
        }
        name.resize(name.size() - kSuffix.size());
        if (!findModel(models, name)) {
            others.push_back({.name = std::move(name),
                              .note = {},
                              .bytes = it->file_size(entryError),
                              .installed = true,
                              .downloadable = false});
        }
    }
    std::ranges::sort(others, {}, &ModelFile::name);
    models.insert(models.end(), others.begin(), others.end());
    return models;
}

std::optional<std::size_t> findModel(std::span<const ModelFile> models, std::string_view name) {
    const auto found = std::ranges::find(models, name, &ModelFile::name);
    if (found == models.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(found - models.begin());
}

std::size_t defaultModel(std::span<const ModelFile> models) {
    const auto found = std::ranges::find(models, true, &ModelFile::installed);
    return found == models.end() ? 0 : static_cast<std::size_t>(found - models.begin());
}

core::RemoteFile remoteFile(const ModelFile& model, const std::filesystem::path& directory) {
    core::RemoteFile file{.name = model.name,
                          .url = {},
                          .source = {},
                          .path = directory / model.fileName(),
                          .bytes = model.bytes,
                          .sha256 = {}};
    // NOLINTNEXTLINE(readability-qualified-auto): a pointer only in some standard libraries
    if (const auto known = std::ranges::find(kKnownModels, model.name, &KnownModel::name);
        known != kKnownModels.end()) {
        file.source = std::format("huggingface.co/{}", known->repository);
        file.url =
            std::format("https://{}/resolve/{}/{}", file.source, known->revision, model.fileName());
        file.sha256 = known->sha256;
    }
    return file;
}

core::RemoteFile serverArchive(const std::filesystem::path& directory) {
    return {.name = std::format("llama.cpp {}", kServerBuild),
            .url = std::format("https://{}/releases/download/{}/{}", kServerRepository,
                               kServerBuild, kServerFile),
            .source = std::string{kServerRepository},
            .path = directory / kServerFile,
            .bytes = kServerBytes,
            .sha256 = std::string{kServerSha256}};
}

std::filesystem::path serverFolder(const std::filesystem::path& directory) {
    return directory / kServerBuild;
}

std::filesystem::path serverProgram(const std::filesystem::path& directory) {
    return serverFolder(directory) / kServerProgram;
}

std::vector<std::string> unpackArguments(const std::filesystem::path& archive,
                                         const std::filesystem::path& target) {
    std::vector<std::string> arguments{"-xf", archive.string(), "-C", target.string()};
#ifndef _WIN32
    arguments.emplace_back("--strip-components=1");  // the archive has a folder at the top
#endif
    return arguments;
}

}  // namespace rtx::language
