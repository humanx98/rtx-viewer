#include "core/error.hpp"
#include "scene/bounds.hpp"
#include "scene/obj_mesh_loader.hpp"
#include "test_data.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <fstream>
#include <string>

using Catch::Approx;
using Catch::Matchers::ContainsSubstring;
using rtx::core::ErrorCode;
using rtx::scene::ObjMeshLoader;
using rtx::test::dataFile;

TEST_CASE("ObjMeshLoader accepts the obj extension", "[obj]") {
    const ObjMeshLoader loader;
    REQUIRE(loader.extensions().size() == 1);
    CHECK(loader.extensions()[0] == "obj");
}

TEST_CASE("ObjMeshLoader loads a triangle cube with positions as in the file", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("cube.obj"));
    REQUIRE(mesh.has_value());
    CHECK(mesh->positions.size() == 8);
    CHECK(mesh->triangleCount() == 12);
    CHECK(mesh->positions[0] == glm::vec3{-0.5F, -0.5F, -0.5F});
    CHECK(mesh->positions[6] == glm::vec3{0.5F, 0.5F, 0.5F});
    // First face "f 5 6 7" -> zero-based 4 5 6.
    CHECK(mesh->indices[0] == 4);
    CHECK(mesh->indices[1] == 5);
    CHECK(mesh->indices[2] == 6);
    for (const auto index : mesh->indices) {
        CHECK(index < mesh->positions.size());
    }
}

TEST_CASE("ObjMeshLoader triangulates polygons", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("quad_faces.obj"));
    REQUIRE(mesh.has_value());
    CHECK(mesh->positions.size() == 9);
    CHECK(mesh->triangleCount() == 2 + 3);  // quad -> 2, pentagon -> 3
}

TEST_CASE("ObjMeshLoader merges groups into one mesh", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("groups.obj"));
    REQUIRE(mesh.has_value());
    CHECK(mesh->positions.size() == 6);
    CHECK(mesh->triangleCount() == 2);
    CHECK(mesh->indices == std::vector<std::uint32_t>{0, 1, 2, 3, 4, 5});
}

TEST_CASE("ObjMeshLoader ignores normals, texture coordinates and smoothing groups", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("with_normals.obj"));
    REQUIRE(mesh.has_value());
    CHECK(mesh->positions.size() == 3);
    CHECK(mesh->triangleCount() == 1);
}

TEST_CASE("ObjMeshLoader does not fail on a missing material library", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("missing_mtl.obj"));
    REQUIRE(mesh.has_value());
    CHECK(mesh->triangleCount() == 1);
}

TEST_CASE("ObjMeshLoader resolves negative (relative) indices", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("negative_indices.obj"));
    REQUIRE(mesh.has_value());
    CHECK(mesh->indices == std::vector<std::uint32_t>{0, 1, 2});
}

TEST_CASE("ObjMeshLoader keeps huge far-away coordinates verbatim", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("offset_huge.obj"));
    REQUIRE(mesh.has_value());
    CHECK(mesh->positions[0] == glm::vec3{100000.0F, 200000.0F, 300000.0F});
    const auto bounds = rtx::scene::computeAabb(*mesh);
    CHECK(bounds.largestExtent() == Approx(1000.0F));
}

TEST_CASE("ObjMeshLoader loads a sub-millimetre mesh", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("tiny.obj"));
    REQUIRE(mesh.has_value());
    const auto bounds = rtx::scene::computeAabb(*mesh);
    CHECK(bounds.largestExtent() == Approx(0.0001F));
}

TEST_CASE("ObjMeshLoader loads a flat mesh", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("plane.obj"));
    REQUIRE(mesh.has_value());
    CHECK(mesh->triangleCount() == 2);
}

TEST_CASE("ObjMeshLoader loads a file that is open elsewhere", "[obj]") {
    std::ifstream reader(dataFile("cube.obj"));
    REQUIRE(reader.is_open());
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("cube.obj"));
    REQUIRE(mesh.has_value());
    CHECK(mesh->triangleCount() == 12);
}

TEST_CASE("ObjMeshLoader reports a missing file with its name", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("does_not_exist.obj"));
    REQUIRE_FALSE(mesh.has_value());
    CHECK(mesh.error().code == ErrorCode::FileNotFound);
    CHECK_THAT(mesh.error().message, ContainsSubstring("does_not_exist.obj"));
}

TEST_CASE("ObjMeshLoader rejects unparsable content", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("garbage.obj"));
    REQUIRE_FALSE(mesh.has_value());
    const bool expected = mesh.error().code == ErrorCode::ParseError ||
                          mesh.error().code == ErrorCode::FileRead ||
                          mesh.error().code == ErrorCode::EmptyMesh;
    CHECK(expected);
    CHECK_THAT(mesh.error().message, ContainsSubstring("garbage.obj"));
}

TEST_CASE("ObjMeshLoader rejects a face index outside the vertex list", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("bad_index.obj"));
    REQUIRE_FALSE(mesh.has_value());
    CHECK(mesh.error().code == ErrorCode::IndexOutOfRange);
    CHECK_THAT(mesh.error().message, ContainsSubstring("bad_index.obj"));
}

TEST_CASE("ObjMeshLoader rejects a file without faces", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("empty.obj"));
    REQUIRE_FALSE(mesh.has_value());
    CHECK(mesh.error().code == ErrorCode::EmptyMesh);
    CHECK_THAT(mesh.error().message, ContainsSubstring("contains no renderable geometry"));
    CHECK_THAT(mesh.error().message, ContainsSubstring("empty.obj"));
}

TEST_CASE("ObjMeshLoader rejects a mesh with zero extent", "[obj]") {
    const ObjMeshLoader loader;
    const auto mesh = loader.load(dataFile("point.obj"));
    REQUIRE_FALSE(mesh.has_value());
    CHECK(mesh.error().code == ErrorCode::DegenerateMesh);
    CHECK_THAT(mesh.error().message, ContainsSubstring("contains no renderable geometry"));
}
