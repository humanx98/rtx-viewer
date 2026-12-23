#include "core/native_handle.hpp"
#include "core/process.hpp"
#include "scene/obj_mesh_loader.hpp"
#include "test_data.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>

using rtx::core::closeNativeHandle;
using rtx::core::NativeHandle;
using rtx::core::releaseImportedHandle;

TEST_CASE("an empty native handle can be closed and released", "[platform]") {
    NativeHandle handle;
    CHECK_FALSE(handle.valid());
    closeNativeHandle(handle);
    releaseImportedHandle(handle);
    CHECK_FALSE(handle.valid());
}

TEST_CASE("process information is available", "[platform]") {
    CHECK(std::filesystem::is_directory(rtx::core::executableDirectory()));
    CHECK(rtx::core::residentMemoryMb() > 0);
}

TEST_CASE("narrow paths are UTF-8", "[platform]") {
    // "модель" (Ukrainian) in UTF-8 bytes, as argv and the file dialog deliver it.
    const char* const name = "\xD0\xBC\xD0\xBE\xD0\xB4\xD0\xB5\xD0\xBB\xD1\x8C";
    const std::filesystem::path narrow{name};
    CHECK(narrow == std::filesystem::path{u8"\u043C\u043E\u0434\u0435\u043B\u044C"});
    CHECK(narrow.string() == name);
}

TEST_CASE("a model in a directory with a non-ASCII name loads", "[platform][obj]") {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() /
        std::filesystem::path{u8"rtx-viewer-\u0442\u0435\u0441\u0442"};
    std::filesystem::create_directories(dir);
    const std::filesystem::path file = dir / std::filesystem::path{u8"\u043A\u0443\u0431.obj"};
    std::filesystem::copy_file(rtx::test::dataFile("cube.obj"), file,
                               std::filesystem::copy_options::overwrite_existing);

    const rtx::scene::ObjMeshLoader loader;
    const auto mesh = loader.load(file);
    std::filesystem::remove_all(dir);
    REQUIRE(mesh.has_value());
    CHECK(mesh->triangleCount() == 12);
}
