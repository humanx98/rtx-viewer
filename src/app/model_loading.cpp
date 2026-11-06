#include "app/model_loading.hpp"

#include "core/log.hpp"

#include <nfd.h>

#include <array>
#include <chrono>
#include <utility>

namespace rtx::app {

std::expected<void, core::Error> initDialogs() {
    if (NFD_Init() != NFD_OKAY) {
        const char* err = NFD_GetError();
        return core::makeError(core::ErrorCode::Dialog,
                               std::string{"NFD_Init failed: "} + (err != nullptr ? err : ""));
    }
    return {};
}

void shutdownDialogs() { NFD_Quit(); }

std::expected<std::optional<std::filesystem::path>, core::Error> openObjDialog() {
    // nativefiledialog-extended appends an "All files" entry on GTK automatically.
    const std::array<nfdu8filteritem_t, 1> filters = {nfdu8filteritem_t{"OBJ files", "obj"}};
    nfdopendialogu8args_t args{};
    args.filterList = filters.data();
    args.filterCount = static_cast<nfdfiltersize_t>(filters.size());
    args.title = "Open OBJ model";

    nfdu8char_t* outPath = nullptr;
    const nfdresult_t result = NFD_OpenDialogU8_With(&outPath, &args);
    switch (result) {
    case NFD_OKAY: {
        std::filesystem::path path{outPath};
        NFD_FreePathU8(outPath);
        return std::optional{std::move(path)};
    }
    case NFD_CANCEL:
        return std::optional<std::filesystem::path>{};
    case NFD_ERROR:
    default: {
        const char* err = NFD_GetError();
        NFD_ClearError();
        return core::makeError(core::ErrorCode::Dialog,
                               std::string{"File dialog failed: "} +
                                   (err != nullptr ? err : "unknown error"));
    }
    }
}

ModelLoad::ModelLoad(std::filesystem::path path, const scene::MeshLoader& loader)
    : path_(std::move(path)), fileName_(path_.filename().string()) {
    std::promise<std::expected<std::shared_ptr<const scene::Mesh>, core::Error>> promise;
    future_ = promise.get_future();
    thread_ = std::jthread(
        [promise = std::move(promise), &loader, p = path_]() mutable {
            auto mesh = loader.load(p);
            if (mesh) {
                promise.set_value(std::make_shared<const scene::Mesh>(std::move(*mesh)));
            } else {
                promise.set_value(std::unexpected(std::move(mesh.error())));
            }
        });
}

ModelLoad::~ModelLoad() = default;

bool ModelLoad::ready() const {
    return future_.valid() &&
           future_.wait_for(std::chrono::seconds{0}) == std::future_status::ready;
}

std::expected<std::shared_ptr<const scene::Mesh>, core::Error> ModelLoad::take() {
    return future_.get();
}

}  // namespace rtx::app
