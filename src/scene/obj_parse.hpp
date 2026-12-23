#pragma once

// Internal header (rapidobj types): opens and parses an OBJ file. One implementation per platform:
// obj_parse_linux.cpp, obj_parse_windows.cpp.

#include <rapidobj/rapidobj.hpp>

#include <filesystem>

namespace rtx::scene {

// Materials are ignored. A file that another program has open for reading can be parsed.
[[nodiscard]] rapidobj::Result parseObjFile(const std::filesystem::path& path);

}  // namespace rtx::scene
