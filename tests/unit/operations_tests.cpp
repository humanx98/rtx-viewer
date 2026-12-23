#include "assistant/command_chat.hpp"
#include "fake_mirror.hpp"
#include "fake_viewer.hpp"
#include "operations/scene_operations.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

using namespace rtx::operations;
using rtx::assistant::CommandChat;
using rtx::assistant::plainText;
using rtx::assistant::Reply;

namespace {

const rtx::scene::MeshSource kOther = rtx::scene::FileSource{.path = "other.obj"};

struct Fixture {
    rtx::scene::Scene scene;
    FakeMirror mirror;
    rtx::scene::SceneEditor editor{scene, mirror};
    FakeViewer viewer;
    std::vector<std::filesystem::path> loads;
    SceneOperations operations{editor, viewer,
                               rtx::scene::ModelCatalog{{.assets = "missing-folder",
                                                         .samples = RTX_TEST_DATA_DIR,
                                                         .sampleNames = {"cube", "lucy"},
                                                         .extensions = {"obj"}}},
                               [this](const rtx::scene::MeshSource& s) {
                                   loads.push_back(std::get<rtx::scene::FileSource>(s).path);
                               }};
    std::vector<Reply> replies;
    CommandChat chat{operations, [this](Reply r) { replies.push_back(std::move(r)); }};

    Fixture() {
        (void)editor.addMesh("lucy", makeTriangle(), kSource);     // #1, lucy_1 #2
        (void)editor.addMesh("my model", makeTriangle(), kOther);  // #3, my model_1 #4
    }

    // The answer to one command.
    std::string ask(std::string_view command) {
        replies.clear();
        chat.run(command);
        operations.update();
        REQUIRE(replies.size() == 1);
        return (replies[0].error ? "[error] " : "") + plainText(replies[0]);
    }
};

template <class T>
T outcome(SceneOperations& operations, Operation operation) {
    std::optional<Result> result;
    operations.submit(std::move(operation), [&](const Result& r) { result = r; });
    operations.update();
    REQUIRE(result.has_value());
    REQUIRE(result->has_value());
    return std::get<T>(**result);
}

}  // namespace

TEST_CASE("Meshes and instances are described completely", "[operations]") {
    Fixture f;
    (void)outcome<InstancePlaced>(f.operations,
                                  ChangeScale{.instance = "lucy_1", .factors = {2, 2, 2}});
    const auto i = outcome<InstanceDescription>(f.operations, DescribeObject{.object = "#2"});
    CHECK(i.summary.name == "lucy_1");
    CHECK(i.mesh.name == "lucy");
    CHECK(i.mesh.triangles == 1);
    CHECK(i.vertices == 3);
    CHECK(i.summary.transform.scale == glm::vec3{2, 2, 2});
    CHECK(glm::length(i.bounds.extent() - glm::vec3{4, 2, 1}) < 1.0e-5F);
    CHECK(glm::length(i.bounds.center()) < 1.0e-5F);
    CHECK(i.matrix == f.scene.find(rtx::scene::InstanceId{2})->placement);

    const auto m = outcome<MeshDescription>(f.operations, DescribeObject{.object = "lucy"});
    CHECK(m.summary.id == rtx::scene::MeshId{1});
    CHECK(m.vertices == 3);
    CHECK(m.source == kSource);
    CHECK(m.bounds.max == glm::vec3{4, 2, 1});
    REQUIRE(m.instances.size() == 1);
    CHECK(m.instances[0].name == "lucy_1");
}

TEST_CASE("Reading does not change the undo history", "[operations]") {
    Fixture f;
    const auto steps = f.editor.undoSteps();
    CHECK(outcome<SceneList>(f.operations, ListScene{}).meshes.size() == 2);
    (void)outcome<MeshDescription>(f.operations, DescribeObject{.object = "lucy"});
    (void)outcome<InstanceDescription>(f.operations, DescribeInstance{.instance = "lucy_1"});
    CHECK(outcome<ModelList>(f.operations, ListModels{}).models.size() == 2);
    CHECK(f.editor.undoSteps() == steps);
}

TEST_CASE("Operations wait for a model that is loading", "[operations]") {
    Fixture f;
    f.chat.run("/add mesh cube");
    f.chat.run("/scale cube_1 2");
    f.operations.update();
    f.operations.update();
    REQUIRE(f.loads.size() == 1);
    CHECK(f.loads[0].filename() == "cube.obj");
    CHECK(f.operations.loading());
    CHECK(f.replies.empty());

    f.operations.modelLoaded(makeTriangle());
    REQUIRE(f.replies.size() == 1);
    CHECK(plainText(f.replies[0]) ==
          "Loaded the mesh cube (#5), 1 triangles. Its first instance is cube_1 (#6).\n"
          "It overlaps lucy_1 (#2), my model_1 (#4), at the same place; /move or /position takes "
          "it elsewhere.");
    f.operations.update();
    REQUIRE(f.replies.size() == 2);
    CHECK(plainText(f.replies[1]) == "cube_1 (#6): scale 2 2 2");
    CHECK(f.operations.idle());
    CHECK(f.ask("/undo").starts_with("Undone: scale of cube_1 (#6)"));
    CHECK(f.ask("/undo").starts_with("Undone: add mesh cube (#5)"));
}

TEST_CASE("A loaded model is not read again", "[operations]") {
    Fixture f;
    f.chat.run("/add mesh cube");
    f.chat.run("/add mesh cube");  // waits for the first
    f.operations.update();
    f.operations.modelLoaded(makeTriangle());
    f.operations.update();
    REQUIRE(f.replies.size() == 2);
    CHECK(f.replies[1].error);
    CHECK(plainText(f.replies[1]) == "This model is already loaded, as the mesh cube (#5). /add "
                                     "instance #5 adds another instance of it.");
    CHECK(f.loads.size() == 1);
    CHECK(f.scene.instances().size() == 3);

    // Also when no instance is left; after deleting the mesh it is read again.
    (void)f.ask("/delete instance cube_1");
    CHECK(f.ask("/add mesh cube").contains("already loaded"));
    CHECK(f.ask("/add instance #5") == "Added the instance cube_1 (#7).\nIt overlaps lucy_1 (#2), "
                                       "my model_1 (#4), at the same place; /move or /position "
                                       "takes it elsewhere.");
    (void)f.ask("/delete mesh cube");
    f.chat.run("/add mesh cube");
    f.operations.update();
    CHECK(f.loads.size() == 2);
}

TEST_CASE("A model that cannot be loaded is reported and the queue goes on", "[operations]") {
    Fixture f;
    f.chat.run("/add mesh cube");
    f.chat.run("/list");
    f.operations.update();
    f.operations.modelLoaded(
        rtx::core::makeError(rtx::core::ErrorCode::ParseError, "cube.obj: broken"));
    f.operations.update();
    REQUIRE(f.replies.size() == 2);
    CHECK(f.replies[0].error);
    CHECK(plainText(f.replies[0]) == "cube.obj: broken");
    CHECK_FALSE(f.replies[1].error);
}

TEST_CASE("Undoing the delete of an instance loads nothing", "[operations][undo]") {
    Fixture f;
    CHECK(f.ask("/delete instance lucy_1") ==
          "Deleted the instance lucy_1 (#2). The mesh lucy (#1) stays loaded, with no instances.");
    CHECK(f.ask("/undo") == "Undone: delete instance lucy_1 (#2) (2 more)");
    CHECK(f.loads.empty());
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Undoing the delete of a mesh loads it and everything else waits", "[operations][undo]") {
    Fixture f;
    (void)f.ask("/add instance lucy");
    (void)f.ask("/move lucy_1 1 0 0");
    CHECK(f.ask("/delete mesh lucy") == "Deleted the mesh lucy (#1) with 2 instances.");
    f.replies.clear();
    for (const char* command : {"/undo", "/undo", "/scale lucy_2 2", "/undo"}) {
        f.chat.run(command);
    }
    f.operations.update();
    f.operations.update();
    REQUIRE(f.loads.size() == 1);
    CHECK(f.loads[0] == "triangle.obj");
    CHECK(f.replies.empty());
    CHECK(f.scene.instances().size() == 1);

    f.operations.modelLoaded(makeTriangle());
    f.operations.update();
    REQUIRE(f.replies.size() == 4);
    CHECK(plainText(f.replies[0]) == "Undone: delete mesh lucy (#1) with 2 instances (4 more)");
    CHECK(plainText(f.replies[1]) == "Undone: position of lucy_1 (#2) (3 more)");
    CHECK(plainText(f.replies[2]) == "lucy_2 (#5): scale 2 2 2");
    CHECK(plainText(f.replies[3]) == "Undone: scale of lucy_2 (#5) (3 more)");
    CHECK(f.operations.idle());
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Undo can be repeated when the model could not be read", "[operations][undo]") {
    Fixture f;
    (void)f.ask("/delete mesh #3");
    (void)f.ask("/delete mesh lucy");
    const auto steps = f.editor.undoSteps();
    f.replies.clear();
    f.chat.run("/undo");
    f.chat.run("/list");
    f.operations.update();
    f.operations.modelLoaded(
        rtx::core::makeError(rtx::core::ErrorCode::FileNotFound, "file not found"));
    f.operations.update();
    REQUIRE(f.replies.size() == 2);
    CHECK(f.replies[0].error);
    CHECK(plainText(f.replies[0]).contains("File: triangle.obj"));
    CHECK(plainText(f.replies[1]).starts_with("The scene is empty."));
    CHECK(f.editor.undoSteps() == steps);

    f.replies.clear();
    f.chat.run("/undo");
    f.operations.update();
    f.operations.modelLoaded(makeTriangle(5.0F));
    REQUIRE(f.replies.size() == 1);
    CHECK(plainText(f.replies[0])
              .starts_with("Undone: delete mesh lucy (#1) with 1 instance (3 more)\nThe file has"));
    CHECK(plainText(f.replies[0]).ends_with("triangle.obj"));
}

TEST_CASE("A model is not read when it cannot be added", "[operations]") {
    Fixture f;
    CHECK(f.ask("/add mesh horse") == "[error] There is no model 'horse'. Available: cube, lucy.");
    CHECK(f.ask("/add mesh cube LUCY") ==
          "[error] The name 'LUCY' is taken by the mesh lucy (#1).");
    CHECK(f.ask("/add instance cube").ends_with("The model 'cube' exists but is not loaded."));
    CHECK(f.ask("/add instance horse") ==
          "[error] There is no mesh 'horse'. Meshes: lucy (#1), my model (#3).");
    CHECK(f.loads.empty());
}

TEST_CASE("Commands change the scene and answer", "[operations][commands]") {
    Fixture f;
    CHECK(f.ask("/position lucy_1 1 0.5 -2") == "lucy_1 (#2): position 1 0.5 -2");
    CHECK(f.ask("/move LUCY_1 1 0 0") == "lucy_1 (#2): position 2 0.5 -2");
    CHECK(f.ask("/rotation #2 0 90 0") == "lucy_1 (#2): rotation 0 90 0 degrees");
    CHECK(f.ask("/rotate 2 0 90 0") == "lucy_1 (#2): rotation 0 180 0 degrees");
    CHECK(f.ask("/Scale lucy_1 2") == "lucy_1 (#2): scale 2 2 2");
    CHECK(f.ask("/resize lucy_1 1 2 0.5") == "lucy_1 (#2): scale 2 4 1");
    (void)f.ask("/move \"my model_1\" 0 1 0");
    CHECK(f.ask("/add instance lucy") == "Added the instance lucy_2 (#5).");
    CHECK(f.ask("/rename #5 copy") == "Renamed lucy_2 to copy (#5)");
    CHECK(f.ask("/rename lucy angel") == "Renamed lucy to angel (#1)");
    CHECK(f.ask("/list") == "id | name | triangles | position\n"
                            "#1 | angel | 1 | 2 instances\n"
                            "#2 |     lucy_1 |  | 2 0.5 -2\n"
                            "#5 |     copy |  | 0 0 0\n"
                            "#3 | my model | 1 | 1 instance\n"
                            "#4 |     my model_1 |  | 0 1 0");
    CHECK(f.ask("/info angel") == "Mesh angel (#1): 1 triangles, 3 vertices, in its own "
                                  "coordinates:\n | X | Y | Z\nbox min | 0 | 0 | 0\n"
                                  "box max | 4 | 2 | 1\nsize | 4 | 2 | 1\n"
                                  "Instances: lucy_1 (#2), copy (#5)\nFrom: triangle.obj");
    CHECK(f.ask("/delete instance copy") == "Deleted the instance copy (#5). The mesh angel (#1) "
                                            "stays loaded, with 1 instance.");
    CHECK(f.ask("/undo") == "Undone: delete instance copy (#5) (12 more)");
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("The wrong kind of object changes nothing", "[operations][commands]") {
    Fixture f;
    const auto steps = f.editor.undoSteps();
    for (const char* command : {"/move lucy 1 0 0", "/matrix lucy", "/delete instance lucy"}) {
        CHECK(f.ask(command) == "[error] lucy (#1) is a mesh and not an instance. Its instances: "
                                "lucy_1 (#2).");
    }
    for (const char* command : {"/delete mesh lucy_1", "/add instance lucy_1"}) {
        CHECK(f.ask(command) ==
              "[error] lucy_1 (#2) is not a mesh but an instance of the mesh lucy (#1).");
    }
    CHECK(f.ask("/delete lucy").starts_with("[error] Nothing was deleted."));
    CHECK(f.ask("/add lucy").starts_with("[error] Nothing was added."));
    CHECK(f.editor.undoSteps() == steps);
    CHECK(f.scene.instances().size() == 2);
}

TEST_CASE("The matrix is written and read row by row", "[operations][commands]") {
    Fixture f;
    CHECK(f.ask("/matrix lucy_1 1 0 0 5  0 1 0 6  0 0 1 7") == "lucy_1 (#2): matrix set");
    CHECK(f.scene.findInstance("lucy_1")->placement[3] == glm::vec4{5, 6, 7, 1});
    CHECK(f.ask("/matrix lucy_1") == "lucy_1 (#2): matrix\n1 | 0 | 0 | 5\n0 | 1 | 0 | 6\n"
                                     "0 | 0 | 1 | 7\n0 | 0 | 0 | 1");
    CHECK(f.ask("/bounds lucy_1") ==
          "lucy_1 (#2): in the scene\n | X | Y | Z\nbox min | 5 | 6 | 7\n"
          "box max | 9 | 8 | 8\nsize | 4 | 2 | 1");
    CHECK(f.ask("/bounds lucy").contains("box max | 4 | 2 | 1"));
    CHECK(f.ask("/matrix lucy_1 1 0.5 0 0 0 1 0 0 0 0 1 0 0 0 0 1").contains("skew"));
    const std::string info = f.ask("/info lucy_1");
    CHECK(info.contains("rotation ~"));
    CHECK(info.contains("The matrix has skew"));
    CHECK(info.contains("1 | 0.5 | 0 | 0"));
    CHECK(f.ask("/scale lucy_1 1").contains("The skew of the matrix was removed."));
    CHECK(f.ask("/matrix lucy_1 1 0 0 0 0 1 0 0 0 0 1 0 0 0 1 1").contains("last row"));
}

TEST_CASE("Errors of an operation are answered in the chat", "[operations][commands]") {
    Fixture f;
    CHECK(f.ask("/info horse") ==
          "[error] There is no mesh or instance 'horse'. Meshes: lucy (#1), my model (#3). "
          "Instances: lucy_1 (#2), my model_1 (#4).");
    CHECK(f.ask("/scale lucy_1 0").starts_with("[error] The scale must be between"));
    (void)f.ask("/undo");
    (void)f.ask("/undo");
    CHECK(f.ask("/undo") == "[error] There is nothing to undo.");
    CHECK(f.ask("/list").starts_with("The scene is empty."));
    CHECK(f.ask("/info lucy_1") ==
          "[error] There is no mesh or instance 'lucy_1'. The scene is empty.");
}
