#include "scene/model_catalog.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using namespace rtx::scene;

namespace {

// An own temporary folder, removed at the end.
class Folder {
public:
    Folder()
        : path_(std::filesystem::temp_directory_path() /
                ("rtx-assets-" + std::to_string(std::random_device{}()))) {
        std::filesystem::create_directories(path_);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    Folder(Folder&&) = delete;
    Folder& operator=(Folder&&) = delete;
    ~Folder() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    void file(const std::string& name) const { std::ofstream{path_ / name} << "x"; }
    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

ModelCatalog catalog(const std::filesystem::path& assets) {
    return ModelCatalog{{.assets = assets,
                         .samples = RTX_TEST_DATA_DIR,
                         .sampleNames = {"cornellpot", "cube", "lucy"},
                         .extensions = {"obj"}}};
}

std::vector<std::string> names(const ModelCatalog& models) {
    std::vector<std::string> result;
    for (const ModelEntry& model : models.list()) {
        result.push_back(model.name);
    }
    return result;
}

}  // namespace

TEST_CASE("Without own models only the good samples are offered", "[catalog]") {
    const std::vector<std::string> samples{"cornellpot", "cube", "lucy"};
    const Folder empty;
    CHECK(names(catalog(empty.path())) == samples);
    CHECK(names(catalog(empty.path() / "missing")) == samples);
    CHECK_FALSE(catalog(empty.path()).find("bad_index").has_value());
    CHECK_FALSE(catalog(empty.path()).find("../data/garbage").has_value());
}

TEST_CASE("Own models are found by name, whatever the case", "[catalog]") {
    const Folder assets;
    assets.file("Dragon.OBJ");
    assets.file("my model.obj");
    assets.file("v1.5.obj");
    assets.file("readme.txt");
    assets.file("dragon.mtl");
    std::filesystem::create_directory(assets.path() / "folder.obj");
    const ModelCatalog models = catalog(assets.path());
    CHECK(names(models) ==
          std::vector<std::string>{"cornellpot", "cube", "Dragon", "lucy", "my model", "v1.5"});
    CHECK(models.find("dragon")->path == assets.path() / "Dragon.OBJ");
    CHECK(models.find("dragon.obj")->name == "Dragon");
    CHECK(models.find("MY MODEL")->name == "my model");
    CHECK(models.find("v1.5")->name == "v1.5");
    CHECK_FALSE(models.find("v1").has_value());

    assets.file("later.obj");
    CHECK(models.find("later").has_value());
}

TEST_CASE("An own model takes precedence over a sample", "[catalog]") {
    const Folder assets;
    assets.file("Cube.obj");
    const auto cube = catalog(assets.path()).find("cube");
    REQUIRE(cube.has_value());
    CHECK_FALSE(cube->sample);
    CHECK(names(catalog(assets.path())).size() == 3);
}

TEST_CASE("An unknown model names the available ones", "[catalog]") {
    const Folder assets;
    const auto unknown = catalog(assets.path()).find("horse");
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error().message ==
          "There is no model 'horse'. Available: cornellpot, cube, lucy.");
}
