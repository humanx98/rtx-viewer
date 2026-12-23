#include "assistant/command_chat.hpp"
#include "fake_mirror.hpp"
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

struct Fixture {
    rtx::scene::Scene scene;
    FakeMirror mirror;
    rtx::scene::SceneEditor editor{scene, mirror};
    std::vector<std::filesystem::path> loads;
    SceneOperations operations{editor,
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
        (void)editor.add("lucy", makeTriangle(), kSource);
        (void)editor.add("my model", makeTriangle(), kSource);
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

TEST_CASE("The description of an object is complete", "[operations]") {
    Fixture f;
    (void)outcome<ObjectPlaced>(f.operations, ChangeScale{.object = "lucy", .factors = {2, 2, 2}});
    const auto d = outcome<ObjectDescription>(f.operations, DescribeObject{.object = "#1"});
    CHECK(d.summary.name == "lucy");
    CHECK(d.summary.triangles == 1);
    CHECK(d.vertices == 3);
    CHECK(d.summary.transform.scale == glm::vec3{2, 2, 2});
    CHECK(d.meshBounds.max == glm::vec3{4, 2, 1});
    CHECK(glm::length(d.sceneBounds.extent() - glm::vec3{4, 2, 1}) < 1.0e-5F);
    CHECK(glm::length(d.sceneBounds.center()) < 1.0e-5F);
    CHECK(d.matrix == f.scene.find(rtx::scene::ObjectId{1})->placement);
}

TEST_CASE("Reading does not change the undo history", "[operations]") {
    Fixture f;
    const auto steps = f.editor.undoSteps();
    (void)outcome<ObjectList>(f.operations, ListObjects{});
    (void)outcome<ObjectDescription>(f.operations, DescribeObject{.object = "lucy"});
    CHECK(outcome<ModelList>(f.operations, ListModels{}).models.size() == 2);
    CHECK(f.editor.undoSteps() == steps);
}

TEST_CASE("Operations wait for a model that is loading", "[operations]") {
    Fixture f;
    f.chat.run("/add cube");
    f.chat.run("/scale cube 2");
    f.operations.update();
    f.operations.update();
    REQUIRE(f.loads.size() == 1);
    CHECK(f.loads[0].filename() == "cube.obj");
    CHECK(f.operations.loading());
    CHECK(f.replies.empty());

    f.operations.modelLoaded(makeTriangle());
    REQUIRE(f.replies.size() == 1);
    CHECK(plainText(f.replies[0]) == "Added cube (#3), 1 triangles");
    f.operations.update();
    REQUIRE(f.replies.size() == 2);
    CHECK(plainText(f.replies[1]) == "cube (#3): scale 2 2 2");
    CHECK(f.operations.idle());
    CHECK(f.ask("/undo").starts_with("Undone: scale of cube (#3)"));
    CHECK(f.ask("/undo").starts_with("Undone: add cube (#3)"));
}

TEST_CASE("A model that cannot be loaded is reported and the queue goes on", "[operations]") {
    Fixture f;
    f.chat.run("/add cube");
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

TEST_CASE("Undoing a delete loads the model and everything else waits", "[operations][undo]") {
    Fixture f;
    (void)f.ask("/delete #2");  // the other object still has the mesh
    CHECK(f.ask("/undo") == "Undone: delete my model (#2) (2 more)");
    CHECK(f.loads.empty());

    (void)f.ask("/delete #2");
    (void)f.ask("/move lucy 1 0 0");
    (void)f.ask("/delete lucy");
    f.replies.clear();
    for (const char* command : {"/undo", "/undo", "/scale lucy 2", "/undo"}) {
        f.chat.run(command);
    }
    f.operations.update();
    f.operations.update();
    REQUIRE(f.loads.size() == 1);
    CHECK(f.loads[0] == "triangle.obj");
    CHECK(f.replies.empty());
    CHECK(f.scene.empty());

    f.operations.modelLoaded(makeTriangle());
    f.operations.update();
    REQUIRE(f.replies.size() == 4);
    CHECK(plainText(f.replies[0]) == "Undone: delete lucy (#1) (4 more)");
    CHECK(plainText(f.replies[1]) == "Undone: position of lucy (#1) (3 more)");
    CHECK(plainText(f.replies[2]) == "lucy (#1): scale 2 2 2");
    CHECK(plainText(f.replies[3]) == "Undone: scale of lucy (#1) (3 more)");
    CHECK(f.operations.idle());
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("Undo can be repeated when the model could not be read", "[operations][undo]") {
    Fixture f;
    (void)f.ask("/delete #2");
    (void)f.ask("/delete lucy");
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
    CHECK(plainText(f.replies[0]).starts_with("Undone: delete lucy (#1) (3 more)\nThe file has"));
    CHECK(plainText(f.replies[0]).ends_with("triangle.obj"));
}

TEST_CASE("A model is not read when it cannot be added", "[operations]") {
    Fixture f;
    CHECK(f.ask("/add horse") == "[error] There is no model 'horse'. Available: cube, lucy.");
    CHECK(f.ask("/add cube LUCY") == "[error] The name 'LUCY' is taken by lucy (#1).");
    CHECK(f.loads.empty());
}

TEST_CASE("Commands change the scene and answer", "[operations][commands]") {
    Fixture f;
    CHECK(f.ask("/position lucy 1 0.5 -2") == "lucy (#1): position 1 0.5 -2");
    CHECK(f.ask("/move LUCY 1 0 0") == "lucy (#1): position 2 0.5 -2");
    CHECK(f.ask("/rotation #1 0 90 0") == "lucy (#1): rotation 0 90 0 degrees");
    CHECK(f.ask("/rotate 1 0 90 0") == "lucy (#1): rotation 0 180 0 degrees");
    CHECK(f.ask("/Scale lucy 2") == "lucy (#1): scale 2 2 2");
    CHECK(f.ask("/resize lucy 1 2 0.5") == "lucy (#1): scale 2 4 1");
    CHECK(f.ask("/duplicate \"my model\"") ==
          "Copied my model (#2) to my model-2 (#3), at the same place");
    CHECK(f.ask("/rename #3 copy") == "Renamed my model-2 to copy (#3)");
    CHECK(f.ask("/delete copy") == "Deleted copy (#3)");
    CHECK(f.ask("/list") == "id | name | triangles | position\n"
                            "#1 | lucy | 1 | 2 0.5 -2\n"
                            "#2 | my model | 1 | 0 0 0");
    CHECK(f.ask("/undo") == "Undone: delete copy (#3) (10 more)");
    CHECK(f.mirror.matches(f.scene));
}

TEST_CASE("The matrix is written and read row by row", "[operations][commands]") {
    Fixture f;
    CHECK(f.ask("/matrix lucy 1 0 0 5  0 1 0 6  0 0 1 7") == "lucy (#1): matrix set");
    CHECK(f.scene.find("lucy")->placement[3] == glm::vec4{5, 6, 7, 1});
    CHECK(f.ask("/matrix lucy") == "lucy (#1): matrix\n1 | 0 | 0 | 5\n0 | 1 | 0 | 6\n"
                                   "0 | 0 | 1 | 7\n0 | 0 | 0 | 1");
    CHECK(f.ask("/bounds lucy") == "lucy (#1): in the scene\n | X | Y | Z\nbox min | 5 | 6 | 7\n"
                                   "box max | 9 | 8 | 8\nsize | 4 | 2 | 1");
    CHECK(f.ask("/bounds lucy mesh").contains("box max | 4 | 2 | 1"));
    CHECK(f.ask("/matrix lucy 1 0.5 0 0 0 1 0 0 0 0 1 0 0 0 0 1").contains("skew"));
    const std::string info = f.ask("/info lucy");
    CHECK(info.contains("rotation ~"));
    CHECK(info.contains("The matrix has skew"));
    CHECK(info.contains("1 | 0.5 | 0 | 0"));
    CHECK(f.ask("/scale lucy 1").contains("The skew of the matrix was removed."));
    CHECK(f.ask("/matrix lucy 1 0 0 0 0 1 0 0 0 0 1 0 0 0 1 1").contains("last row"));
}

TEST_CASE("Errors of an operation are answered in the chat", "[operations][commands]") {
    Fixture f;
    CHECK(f.ask("/info horse") ==
          "[error] There is no object 'horse'. Objects: lucy (#1), my model (#2).");
    CHECK(f.ask("/scale lucy 0").starts_with("[error] The scale must be between"));
    (void)f.ask("/undo");
    (void)f.ask("/undo");
    CHECK(f.ask("/undo") == "[error] There is nothing to undo.");
    CHECK(f.ask("/list").starts_with("The scene is empty."));
    CHECK(f.ask("/info lucy") == "[error] There is no object 'lucy'. The scene is empty.");
}
