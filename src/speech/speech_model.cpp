#include "speech/speech_model.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <system_error>

namespace rtx::speech {

namespace {

constexpr std::string_view kSource = "huggingface.co/ggerganov/whisper.cpp";
// The files of one commit never change, so the sizes below stay exact.
constexpr std::string_view kRevision = "5359861c739e955e79d9a303bcbc70fb988958b1";
constexpr std::string_view kPrefix = "ggml-";
constexpr std::string_view kSuffix = ".bin";

struct KnownModel {
    std::string_view name;
    std::string_view note;
    std::uintmax_t bytes;
};

constexpr std::array kKnownModels = {
    KnownModel{.name = "large-v3-turbo-q5_0", .note = "recommended", .bytes = 574'041'195},
    KnownModel{.name = "large-v3-turbo-q8_0", .note = "less compressed", .bytes = 874'188'075},
    KnownModel{.name = "large-v3-q5_0", .note = "slower decoder", .bytes = 1'081'140'203},
    KnownModel{.name = "medium-q5_0", .note = "older, medium", .bytes = 539'212'467},
    KnownModel{.name = "small-q5_1", .note = "small, less accurate", .bytes = 190'085'487},
};

}  // namespace

std::vector<ModelInfo> listModels(const std::filesystem::path& directory) {
    std::vector<ModelInfo> models;
    models.reserve(kKnownModels.size());
    for (const KnownModel& known : kKnownModels) {
        ModelInfo model{.name = std::string{known.name},
                        .note = std::string{known.note},
                        .bytes = known.bytes,
                        .installed = false,
                        .downloadable = true};
        std::error_code ec;
        const std::uintmax_t size = std::filesystem::file_size(directory / model.fileName(), ec);
        model.installed = !ec && size == model.bytes;
        models.push_back(std::move(model));
    }

    std::vector<ModelInfo> others;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator{directory, ec};
         !ec && it != std::filesystem::directory_iterator{}; it.increment(ec)) {
        const std::string file = it->path().filename().string();
        std::error_code entryError;
        if (!file.starts_with(kPrefix) || !file.ends_with(kSuffix) ||
            file.size() <= kPrefix.size() + kSuffix.size() || !it->is_regular_file(entryError)) {
            continue;
        }
        std::string name =
            file.substr(kPrefix.size(), file.size() - kPrefix.size() - kSuffix.size());
        if (!findModel(models, name)) {
            others.push_back({.name = std::move(name),
                              .note = {},
                              .bytes = it->file_size(entryError),
                              .installed = true,
                              .downloadable = false});
        }
    }
    std::ranges::sort(others, {}, &ModelInfo::name);
    models.insert(models.end(), others.begin(), others.end());
    return models;
}

std::optional<std::size_t> findModel(std::span<const ModelInfo> models, std::string_view name) {
    const auto found = std::ranges::find(models, name, &ModelInfo::name);
    if (found == models.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(found - models.begin());
}

std::size_t defaultModel(std::span<const ModelInfo> models) {
    const auto found = std::ranges::find(models, true, &ModelInfo::installed);
    return found == models.end() ? 0 : static_cast<std::size_t>(found - models.begin());
}

std::string_view modelSource() noexcept {
    return kSource;
}

core::RemoteFile remoteFile(const ModelInfo& model, const std::filesystem::path& directory) {
    return {.name = model.name,
            .url = std::format("https://{}/resolve/{}/{}", kSource, kRevision, model.fileName()),
            .source = std::string{kSource},
            .path = directory / model.fileName(),
            .bytes = model.bytes,
            .sha256 = {}};
}

}  // namespace rtx::speech
