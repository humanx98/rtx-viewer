// Linux implementation of obj_parse.hpp.

#include "scene/obj_parse.hpp"

namespace rtx::scene {

rapidobj::Result parseObjFile(const std::filesystem::path& path) {
    return rapidobj::ParseFile(path, rapidobj::MaterialLibrary::Ignore());
}

}  // namespace rtx::scene
