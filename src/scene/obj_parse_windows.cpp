// Windows implementation of obj_parse.hpp.

#include "scene/obj_parse.hpp"

#include <fstream>

namespace rtx::scene {

// rapidobj::ParseFile opens the file without sharing on Windows: it fails when any other program
// has the file open, a second viewer included, and locks others out while it reads. A standard
// stream shares the file; it costs about 0.1 s more per million triangles.
rapidobj::Result parseObjFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        rapidobj::Result result;
        result.error.code = std::make_error_code(std::errc::io_error);
        return result;
    }
    return rapidobj::ParseStream(file, rapidobj::MaterialLibrary::Ignore());
}

}  // namespace rtx::scene
