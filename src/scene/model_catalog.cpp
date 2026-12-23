#include "scene/model_catalog.hpp"

#include "scene/names.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <system_error>
#include <utility>

namespace rtx::scene {

ModelCatalog::ModelCatalog(ModelFolders folders) : folders_(std::move(folders)) {}

bool ModelCatalog::isModelFile(const std::filesystem::path& path) const {
    const std::string extension = path.extension().string();
    return extension.size() > 1 &&
           std::ranges::any_of(folders_.extensions, [&](const std::string& known) {
               return sameName(std::string_view{extension}.substr(1), known);
           });
}

std::vector<ModelEntry> ModelCatalog::list() const {
    std::vector<ModelEntry> models;
    std::error_code ec;
    // A folder that is missing or cannot be read has no models.
    for (std::filesystem::directory_iterator it{folders_.assets, ec}, end; !ec && it != end;
         it.increment(ec)) {
        std::error_code fileError;
        if (it->is_regular_file(fileError) && isModelFile(it->path())) {
            models.push_back(
                {.name = it->path().stem().string(), .path = it->path(), .sample = false});
        }
    }
    const auto own = static_cast<std::ptrdiff_t>(models.size());
    for (const std::string& name : folders_.sampleNames) {
        const auto isSame = [&](const ModelEntry& model) { return sameName(model.name, name); };
        if (std::any_of(models.begin(), models.begin() + own, isSame)) {
            continue;
        }
        for (const std::string& extension : folders_.extensions) {
            std::filesystem::path path = folders_.samples / std::format("{}.{}", name, extension);
            if (std::filesystem::is_regular_file(path, ec)) {
                models.push_back({.name = name, .path = std::move(path), .sample = true});
                break;
            }
        }
    }
    std::ranges::sort(models, nameLess, &ModelEntry::name);
    return models;
}

std::expected<ModelEntry, core::Error> ModelCatalog::find(std::string_view name) const {
    const std::vector<ModelEntry> models = list();
    const auto search = [&](std::string_view wanted) {
        const auto exact = std::ranges::find(models, wanted, &ModelEntry::name);
        return exact != models.end() ? exact
                                     : std::ranges::find_if(models, [&](const ModelEntry& model) {
                                           return sameName(model.name, wanted);
                                       });
    };
    auto found = search(name);
    if (found == models.end() && isModelFile(std::filesystem::path{name})) {
        found = search(name.substr(0, name.rfind('.')));
    }
    if (found != models.end()) {
        return *found;
    }
    std::string known;
    for (const ModelEntry& model : models) {
        known += (known.empty() ? "" : ", ") + model.name;
    }
    return core::makeError(core::ErrorCode::NotFound,
                           std::format("There is no model '{}'. Available: {}.", name,
                                       known.empty() ? "none" : known));
}

}  // namespace rtx::scene
