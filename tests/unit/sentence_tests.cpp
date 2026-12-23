#include "assistant/commands.hpp"
#include "assistant/sentence_chat.hpp"
#include "assistant/simple_mode.hpp"
#include "fake_mirror.hpp"
#include "fake_viewer.hpp"

#include <catch2/catch_test_macros.hpp>

#include <deque>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace rtx::assistant;
namespace ops = rtx::operations;
using rtx::language::LanguageModel;
using State = SentenceChat::State;

namespace {

const rtx::scene::MeshSource kOther = rtx::scene::FileSource{.path = "other.obj"};

// Answers when the test says so.
struct FakeModel final : LanguageModel {
    std::vector<rtx::language::Question> questions;
    std::deque<Event> events;
    int cancelled{0};
    int released{0};

    void ask(rtx::language::Question question) override {
        questions.push_back(std::move(question));
    }
    void cancel() override { ++cancelled; }
    void release() override { ++released; }
    std::optional<Event> takeEvent() override {
        if (events.empty()) {
            return std::nullopt;
        }
        Event event = std::move(events.front());
        events.pop_front();
        return event;
    }
};

struct Fixture {
    rtx::scene::Scene scene;
    FakeMirror mirror;
    rtx::scene::SceneEditor editor{scene, mirror};
    FakeViewer viewer;
    int loads{0};
    ops::SceneOperations operations{editor, viewer,
                                    rtx::scene::ModelCatalog{{.assets = "missing-folder",
                                                              .samples = RTX_TEST_DATA_DIR,
                                                              .sampleNames = {"cube", "lucy"},
                                                              .extensions = {"obj"}}},
                                    [this](const rtx::scene::MeshSource&) { ++loads; }};
    std::unique_ptr<FakeModel> owned{std::make_unique<FakeModel>()};
    FakeModel* model{owned.get()};
    std::vector<Reply> replies;
    SentenceChat chat{operations, std::move(owned),
                      [this](Reply r) { replies.push_back(std::move(r)); }};

    Fixture() {
        (void)editor.addMesh("lucy", makeTriangle(), kSource);
        (void)editor.addMesh("two", makeTriangle(), kOther);
        (void)editor.addInstance(scene.findMesh("two")->id, std::nullopt);
    }

    void send(std::string_view sentence = "щось") {
        REQUIRE_FALSE(chat.refusal(sentence));
        chat.run(sentence, {});
        chat.update();
    }
    void answer(std::string_view operationList) {
        model->events.emplace_back(LanguageModel::Answered{
            .text = std::format(R"({{"operations":[{}]}})", operationList)});
        chat.update();
        operations.update();
    }
    // The answer in the chat to one answer of the model.
    std::string ask(std::string_view operationList) {
        replies.clear();
        send();
        answer(operationList);
        REQUIRE(replies.size() == 1);
        CHECK_FALSE(chat.busy());
        return (replies[0].error ? "[error] " : "") + plainText(replies[0]);
    }
};

std::vector<ops::Operation> understood(std::string_view answer) {
    auto result = parseUnderstood(answer);
    INFO(answer << ": " << (result ? "" : result.error()));
    REQUIRE(result);
    return std::get<std::vector<ops::Operation>>(*result);
}

}  // namespace

TEST_CASE("Every operation of the model has a command", "[sentences]") {
    const std::vector<std::pair<std::string, std::string>> pairs{
        {R"({"op":"add","model":"cube","name":""})", "/add mesh cube"},
        {R"({"op":"add","model":"cube","name":"мій куб"})", "/add mesh cube \"мій куб\""},
        {R"({"op":"delete_instance","instance":"a"})", "/delete instance a"},
        {R"({"op":"delete_mesh","mesh":"a"})", "/delete mesh a"},
        {R"({"op":"rename","object":"a","name":"b c"})", "/rename a \"b c\""},
        {R"({"op":"move","instance":"a","x":0,"y":0.75,"z":-0})", "/move a 0 0.75 0"},
        {R"({"op":"set_position","instance":"a","x":1,"y":2,"z":3})", "/position a 1 2 3"},
        {R"({"op":"rotate","instance":"a","x":0,"y":45,"z":0})", "/rotate a 0 45 0"},
        {R"({"op":"set_rotation","instance":"a","x":0,"y":0,"z":0})", "/rotation a 0 0 0"},
        {R"({"op":"scale_by","instance":"a","x":2,"y":2,"z":2})", "/resize a 2"},
        {R"({"op":"set_scale","instance":"a","x":1,"y":2,"z":1})", "/scale a 1 2 1"},
        {R"({"op":"set_matrix","instance":"a","rows":[1,0,0,4,0,1,0,5,0,0,1,6]})",
         "/matrix a 1 0 0 4 0 1 0 5 0 0 1 6"},
        {R"({"op":"undo"})", "/undo"},
        {R"({"op":"list_scene"})", "/list"},
        {R"({"op":"list_models"})", "/models"},
        {R"({"op":"describe","object":"a"})", "/info a"},
    };
    for (const auto& [json, command] : pairs) {
        const auto operations = understood(std::format(R"({{"operations":[{}]}})", json));
        REQUIRE(operations.size() == 1);
        CHECK(formatCommand(operations[0]) == command);
        // The command can be typed and means the same.
        const auto typed = parseCommand(command);
        REQUIRE(typed);
        CHECK(formatCommand(std::get<SceneCommand>(*typed).operation) == command);
    }
}

TEST_CASE("Refusals and broken answers contain no operations", "[sentences]") {
    const auto refusal = [](std::string_view list) {
        const auto result = parseUnderstood(std::format(R"({{"operations":[{}]}})", list));
        REQUIRE(result);
        return std::get<Refusal>(*result);
    };
    CHECK(refusal(R"({"op":"cannot","reason":"unknown_object"})") == Refusal::UnknownObject);
    CHECK(refusal(R"({"op":"undo"},{"op":"cannot","reason":"unsupported"})") ==
          Refusal::Unsupported);
    CHECK(refusal(R"({"op":"cannot","reason":"mood"})") == Refusal::Unclear);
    CHECK(refusal("") == Refusal::Unclear);
    CHECK(refusal(R"({"op":"undo"},{"op":"undo"},{"op":"undo"},{"op":"undo"},{"op":"undo"},)"
                  R"({"op":"undo"})") == Refusal::Unclear);
    for (const std::string_view text :
         {"", "[]", "{}", R"({"operations":1})", R"({"operations":[1]})",
          R"({"operations":[{"op":"explode"}]})", R"({"operations":[{"op":"delete_instance"}]})",
          R"({"operations":[{"op":"delete_instance","instance":""}]})",
          R"({"operations":[{"op":"move","instance":"a","x":0,"y":1e99,"z":0}]})",
          R"({"operations":[{"op":"set_matrix","instance":"a","rows":[1,2]}]})"}) {
        INFO(text);
        CHECK_FALSE(parseUnderstood(text));
    }
}

TEST_CASE("The model is told all names", "[sentences]") {
    Fixture f;
    const SceneText text = describeNames(f.scene, f.operations.catalog().list());
    CHECK(text.complete);
    CHECK(text.text == "Models: cube, lucy\nScene:\n- mesh lucy: lucy_1\n- mesh two: two_1, two_2");
    CHECK(describeNames(rtx::scene::Scene{}, {}).text == "Models: none\nScene: empty");

    f.send("Підніми куб");
    REQUIRE(f.model->questions.size() == 1);
    const auto& turns = f.model->questions[0].turns;
    REQUIRE(turns.size() == 2);
    CHECK(turns[0].text.contains("operations"));
    CHECK_FALSE(turns[0].text.contains('\r'));
    CHECK(turns[1].text == text.text + "\nMessage: Підніми куб");
    CHECK(f.model->questions[0].schema.contains("delete_instance"));
}

TEST_CASE("Long lists of names are shortened", "[sentences]") {
    Fixture f;
    const auto two = f.scene.findMesh("two")->id;
    for (int i = 0; i < 200; ++i) {
        (void)f.editor.addInstance(two, std::nullopt);
    }
    const SceneText series = describeNames(f.scene, {});
    CHECK(series.complete);
    CHECK(series.text.contains("two_1 to two_202 (202 instances)"));
    for (int i = 0; i < 300; ++i) {
        (void)f.editor.addInstance(two, std::format("річ {}x", i * 7));
    }
    const SceneText cut = describeNames(f.scene, {});
    CHECK_FALSE(cut.complete);
    CHECK(cut.text.size() < 4000);
    CHECK(cut.text.contains("more"));
}

TEST_CASE("A sentence runs its operations and shows them as commands", "[sentences]") {
    Fixture f;
    const std::string text = f.ask(R"({"op":"move","instance":"lucy","x":0,"y":0.5,"z":0},)"
                                   R"({"op":"scale_by","instance":"two_1","x":2,"y":2,"z":2})");
    CHECK(text.starts_with("/move lucy_1 0 0.5 0\n"));  // the only instance of the mesh
    CHECK(text.contains("\n/resize two_1 2\n"));
    // One undo for the whole sentence.
    const std::string undone = f.ask(R"({"op":"undo"})");
    CHECK(undone.contains("2 changes"));
    CHECK(f.scene.findInstance("lucy_1")->transform.position == glm::vec3{0.0F});
    CHECK(f.scene.findInstance("two_1")->transform.scale == glm::vec3{1.0F});
}

TEST_CASE("Adding loads a model once and the new instance can be meant", "[sentences]") {
    Fixture f;
    f.send();
    f.answer(R"({"op":"add","model":"cube","name":""},{"op":"add","model":"cube","name":""},)"
             R"({"op":"move","instance":"cube","x":1,"y":0,"z":0})");
    CHECK(f.chat.state() == State::Running);
    CHECK(f.loads == 1);
    f.operations.modelLoaded(makeTriangle());
    f.operations.update();
    REQUIRE(f.replies.size() == 1);
    const std::string text = plainText(f.replies[0]);
    CHECK(text.starts_with("/add mesh cube\n"));
    CHECK(text.contains("\n/add instance cube\n"));
    CHECK(text.contains("\n/move cube_2 1 0 0\n"));
    CHECK(f.loads == 1);
}

TEST_CASE("A mesh with several instances is not guessed", "[sentences]") {
    Fixture f;
    const std::string text = f.ask(R"({"op":"delete_instance","instance":"two"})");
    CHECK(text.starts_with("[error] "));
    CHECK(text.contains("two_1"));
    CHECK(f.scene.findInstance("two_1") != nullptr);
    CHECK(f.scene.findInstance("two_2") != nullptr);
    // One that the same sentence has added is meant, wherever it was added.
    CHECK(
        f.ask(R"({"op":"add","model":"two","name":""},{"op":"add","model":"lucy","name":"Люсі 2"},)"
              R"({"op":"scale_by","instance":"two","x":2,"y":2,"z":2})")
            .contains("/resize two_3 2"));
    CHECK(describeNames(f.scene, {}).text.contains("lucy_1, \"Люсі 2\""));
}

TEST_CASE("The first failure ends a sentence", "[sentences]") {
    Fixture f;
    const std::string text = f.ask(R"({"op":"move","instance":"lucy_1","x":0,"y":1,"z":0},)"
                                   R"({"op":"delete_instance","instance":"two"},)"
                                   R"({"op":"delete_instance","instance":"two_1"})");
    CHECK(text.starts_with("[error] /move lucy_1 0 1 0\n"));
    CHECK(text.contains("Not tried: /delete instance two_1"));
    CHECK(text.contains("/undo"));
    CHECK(f.scene.findInstance("two_1") != nullptr);
    CHECK(f.scene.findInstance("lucy_1")->transform.position.y == 1.0F);
    CHECK(
        f.ask(R"({"op":"delete_instance","instance":"dragon"})").contains("Nothing was changed."));
}

TEST_CASE("Refusals and failures of the model change nothing", "[sentences]") {
    Fixture f;
    const auto steps = f.editor.undoSteps();
    CHECK(f.ask(R"({"op":"cannot","reason":"unsupported"})").starts_with("[error] Not done"));
    CHECK(f.ask(R"({"op":"explode"})").contains("Nothing was changed"));
    f.replies.clear();
    f.send();
    f.model->events.emplace_back(
        LanguageModel::Failed{{.code = rtx::core::ErrorCode::Language, .message = "It crashed"}});
    f.chat.update();
    REQUIRE(f.replies.size() == 1);
    CHECK(plainText(f.replies[0]) == "It crashed. Nothing was changed.");
    CHECK_FALSE(f.chat.busy());
    CHECK(f.editor.undoSteps() == steps);
}

TEST_CASE("One sentence at a time, which can be stopped", "[sentences]") {
    Fixture f;
    CHECK(f.chat.refusal(std::string(kLongestSentence + 1, 'x')));
    std::string longest;
    for (std::size_t i = 0; i < kLongestSentence; ++i) {
        longest += "і";
    }
    CHECK_FALSE(f.chat.refusal(longest));
    f.send();
    CHECK(f.chat.refusal("друге"));
    CHECK(f.chat.state() == State::Thinking);
    f.model->events.emplace_back(LanguageModel::LoadStarted{});
    f.chat.update();
    CHECK(f.chat.state() == State::Loading);
    f.chat.release();
    CHECK(f.model->released == 0);
    f.chat.stop();
    CHECK(f.model->cancelled == 1);
    REQUIRE(f.replies.size() == 1);
    CHECK_FALSE(f.chat.busy());
    // The model goes on loading; the next sentence can use it.
    f.model->events.emplace_back(
        LanguageModel::Loaded{.device = "GPU", .seconds = 1.0, .fallbackReason = {}});
    f.chat.update();
    CHECK(f.chat.state() == State::Idle);
    CHECK(f.chat.loadedOn() == "GPU");
    f.chat.release();
    CHECK(f.model->released == 1);
}

TEST_CASE("A sentence waits for earlier operations", "[sentences]") {
    Fixture f;
    f.operations.submit(ops::AddMesh{.model = "cube", .name = {}}, [](const ops::Result&) {});
    f.operations.update();
    f.send();
    CHECK(f.chat.state() == State::Waiting);
    CHECK(f.model->questions.empty());
    f.operations.modelLoaded(makeTriangle());
    f.chat.update();
    REQUIRE(f.model->questions.size() == 1);
    CHECK(f.model->questions[0].turns[1].text.contains("mesh cube: cube_1"));
}

TEST_CASE("Sentences reach camera, settings and visibility", "[sentences]") {
    Fixture f;
    const auto operations = [](const std::string& list) {
        return std::get<std::vector<ops::Operation>>(
            parseUnderstood(R"({"operations":[)" + list + "]}").value());
    };
    const std::vector<std::pair<const char*, const char*>> expected{
        {R"({"op":"delete_everything"})", "/clear"},
        {R"({"op":"hide","instance":"lucy"})", "/hide lucy"},
        {R"({"op":"show","instance":"lucy"})", "/show lucy"},
        {R"({"op":"camera_view","side":"top"})", "/camera top"},
        {R"({"op":"camera_frame","object":"lucy"})", "/camera frame lucy"},
        {R"({"op":"camera_closer","factor":2})", "/camera closer 2"},
        {R"({"op":"camera_farther","factor":2})", "/camera farther 2"},
        {R"({"op":"camera_orbit","right":-20,"up":0})", "/camera orbit -20"},
        {R"({"op":"camera_position","x":1,"y":2,"z":3})", "/camera position 1 2 3"},
        {R"({"op":"camera_look_at","x":1,"y":2,"z":3})", "/camera look 1 2 3"},
        {R"({"op":"camera_reset"})", "/camera reset"},
        {R"({"op":"show_camera"})", "/camera"},
        {R"({"op":"pause"})", "/pause"},
        {R"({"op":"resume"})", "/resume"},
        {R"({"op":"set","setting":"frames-in-flight","value":"2"})", "/set frames-in-flight 2"},
        {R"({"op":"show_settings"})", "/settings"},
        {R"({"op":"save_snapshot","name":""})", "/snapshot"},
        {R"({"op":"save_snapshot","name":"вежа"})", "/snapshot вежа"}};
    for (const auto& [answer, command] : expected) {
        INFO(answer);
        const auto list = operations(answer);
        REQUIRE(list.size() == 1);
        CHECK(formatCommand(list[0]) == command);
    }
    CHECK_FALSE(parseUnderstood(R"({"operations":[{"op":"camera_view","side":"corner"}]})"));
    CHECK_FALSE(parseUnderstood(R"({"operations":[{"op":"set","setting":"x","value":"on"}]})"));
    CHECK_FALSE(parseUnderstood(R"({"operations":[{"op":"hide"}]})"));

    // The model repeats the word for the model; that is no name.
    CHECK(formatCommand(operations(R"({"op":"add","model":"cube","name":"Cube"})")[0]) ==
          "/add mesh cube");

    CHECK_FALSE(describeNames(f.scene, {}).text.contains("Hidden"));
    REQUIRE(f.editor.setVisible(f.scene.instances()[0].id, false));
    CHECK(describeNames(f.scene, {}).text.ends_with("\nHidden: lucy_1"));
}

TEST_CASE("The scene is only cleared for words that can mean it", "[sentences]") {
    for (const char* text :
         {"Очисти сцену", "Прибери все зі сцени", "Видали усі об'єкти", "Зітри сцену",
          "хочу порожню сцену", "о чисти сце ну", "Clear the scene", "Delete everything"}) {
        INFO(text);
        CHECK(canMeanClear(text));
    }
    for (const char* text : {"Видали це", "Дякую, все добре", "Відміни це", "Видали куб",
                             "Поверни все як було", "Скасуй"}) {
        INFO(text);
        CHECK_FALSE(canMeanClear(text));
    }
    Fixture f;
    const auto meshes = f.scene.meshes().size();
    f.send("Видали це");
    f.answer(R"({"op":"delete_everything"})");
    f.operations.update();
    REQUIRE(f.replies.size() == 1);
    CHECK(f.replies[0].error);
    CHECK(f.scene.meshes().size() == meshes);
    f.send("Видали все");
    f.answer(R"({"op":"delete_everything"})");
    f.operations.update();
    CHECK(f.scene.empty());
}
