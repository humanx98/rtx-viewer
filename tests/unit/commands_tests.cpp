#include "assistant/commands.hpp"
#include "assistant/replies.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <variant>

using namespace rtx::assistant;
namespace ops = rtx::operations;

namespace {

template <class T>
T parsed(std::string_view text) {
    const auto command = parseCommand(text);
    INFO(text << ": " << (command ? "" : command.error()));
    REQUIRE(command.has_value());
    return std::get<T>(std::get<SceneCommand>(*command).operation);
}

std::string problem(std::string_view text) {
    const auto command = parseCommand(text);
    INFO(text);
    REQUIRE_FALSE(command.has_value());
    return command.error();
}

}  // namespace

TEST_CASE("Only a slash at the start makes a command", "[commands]") {
    CHECK(isCommand("/list"));
    CHECK_FALSE(isCommand("list"));
    CHECK_FALSE(isCommand("either/or"));
    CHECK_FALSE(isCommand(""));
}

TEST_CASE("Arguments are split at white space, except in double quotes", "[commands]") {
    const auto rename = parsed<ops::RenameObject>("/rename  \"my model\"\n \"a  b\" ");
    CHECK(rename.object == "my model");
    CHECK(rename.name == "a  b");
    CHECK(problem("/info \"my model").contains("closing double quote"));
    CHECK(problem("/info my model").contains("double quotes"));
    CHECK(problem("/scale my model 2").contains("double quotes"));
}

TEST_CASE("Placement commands set or change", "[commands]") {
    const auto position = parsed<ops::ChangePosition>("/POSITION #2 1 -2.5 +3e-1");
    CHECK(position.instance == "#2");
    CHECK(position.value == glm::vec3{1.0F, -2.5F, 0.3F});
    CHECK(position.mode == ops::ChangeMode::Set);
    CHECK(parsed<ops::ChangePosition>("/move a 1 2 3").mode == ops::ChangeMode::Change);
    CHECK(parsed<ops::ChangeRotation>("/rotation a 1 2 3").mode == ops::ChangeMode::Set);
    CHECK(parsed<ops::ChangeRotation>("/rotate a 1 2 3").mode == ops::ChangeMode::Change);
    CHECK(parsed<ops::ChangeScale>("/scale a 2").factors == glm::vec3{2.0F});
    CHECK(parsed<ops::ChangeScale>("/scale a 1 2 3").mode == ops::ChangeMode::Set);
    CHECK(parsed<ops::ChangeScale>("/resize a 1 2 3").mode == ops::ChangeMode::Change);
}

TEST_CASE("Wrong numbers are explained", "[commands]") {
    CHECK(problem("/scale a 1,5").contains("use a point"));
    CHECK(problem("/scale a big").contains("'big' is not a number"));
    CHECK(problem("/scale a 2x").contains("'2x' is not a number"));
    CHECK(problem("/scale a nan").contains("not a number"));
    CHECK(problem("/scale a inf").contains("not a number"));
    CHECK(problem("/scale a 1e99").contains("out of range"));
    CHECK(problem("/scale a 1 2").contains("One or three numbers"));
    CHECK(problem("/scale a").contains("One or three numbers"));
    CHECK(problem("/move a 1 2").contains("Three numbers"));
    CHECK(problem("/move").contains("The instance is missing"));
    CHECK(problem("/move a 1 2").contains("Usage: /move <instance> <x> <y> <z>"));
    CHECK(problem("/matrix a 1 2 3").contains("16 numbers"));
}

TEST_CASE("Optional arguments", "[commands]") {
    CHECK_FALSE(parsed<ops::AddMesh>("/add mesh dragon").name.has_value());
    CHECK(parsed<ops::AddMesh>("/add Mesh dragon Smaug").name == "Smaug");
    CHECK_FALSE(parsed<ops::AddInstance>("/add instance dragon").name.has_value());
    CHECK(parsed<ops::AddInstance>("/add instance dragon b").name == "b");
    CHECK(problem("/list all").contains("no arguments"));
    CHECK(problem("/rename a").contains("Something is missing"));
    CHECK_FALSE(problem("/bounds a mesh").empty());
}

TEST_CASE("Adding and deleting need the word mesh or instance", "[commands]") {
    CHECK(parsed<ops::DeleteMesh>("/delete mesh lucy").mesh == "lucy");
    CHECK(parsed<ops::DeleteInstance>("/delete instance #2").instance == "#2");
    const std::string add = problem("/add \"my model\"");
    CHECK(add.contains("Nothing was added"));
    CHECK(add.contains("/add mesh \"my model\" "));
    CHECK(add.contains("/add instance \"my model\" "));
    const std::string remove = problem("/delete lucy");
    CHECK(remove.contains("Nothing was deleted"));
    CHECK(remove.contains("/delete instance lucy "));
    CHECK(remove.contains("/delete mesh lucy "));
    CHECK(problem("/add mesh").contains("The model is missing"));
    CHECK(problem("/add instance").contains("The mesh is missing"));
    CHECK(problem("/delete mesh").contains("The mesh is missing"));
    CHECK(problem("/delete instance").contains("The instance is missing"));
    CHECK(problem("/duplicate lucy").contains("'/duplicate'"));
}

TEST_CASE("Unknown commands name the known ones", "[commands]") {
    const std::string text = problem("/lst");
    CHECK(text.contains("'/lst'"));
    for (const CommandInfo& command : commands()) {
        CHECK(text.contains(std::string{"/"} + std::string{command.name}));
    }
    CHECK_FALSE(problem("/").empty());
    CHECK_FALSE(problem("/ list").empty());
}

TEST_CASE("Help lists every command and explains one", "[commands]") {
    const auto help = parseCommand("/help");
    REQUIRE(help.has_value());
    const std::string all = plainText(describe(std::get<HelpCommand>(*help)));
    for (const CommandInfo& command : commands()) {
        INFO(command.name);
        CHECK(all.contains(command.summary));
        const auto one = parseCommand(std::string{"/help /"} + std::string{command.name});
        REQUIRE(one.has_value());
        CHECK(plainText(describe(std::get<HelpCommand>(*one))).contains(command.summary));
    }
    CHECK(problem("/help nothing").contains("/help lists"));
}

TEST_CASE("Every listed command can be parsed", "[commands]") {
    for (const CommandInfo& command : commands()) {
        INFO(command.name);
        const std::string name = "/" + std::string{command.name};
        CHECK((parseCommand(name).has_value() || parseCommand(name + " a").has_value() ||
               parseCommand(name + " a b").has_value() ||
               parseCommand(name + " mesh a").has_value() ||
               parseCommand(name + " vsync off").has_value() ||
               parseCommand(name + " a 1 2 3").has_value()));
    }
}

TEST_CASE("Commands for camera, settings and pictures are written as they are read", "[commands]") {
    for (const char* text : {"/clear",
                             "/hide a",
                             "/show \"my object\"",
                             "/snapshot",
                             "/snapshot \"кіт 1\"",
                             "/settings",
                             "/set vsync off",
                             "/set viewport-gpu \"RX 6800\"",
                             "/pause",
                             "/resume",
                             "/camera",
                             "/camera reset",
                             "/camera position 1 2.5 -3",
                             "/camera look 0 0 0",
                             "/camera orbit 45",
                             "/camera orbit -10 20",
                             "/camera closer 1.5",
                             "/camera farther 2",
                             "/camera front",
                             "/camera back",
                             "/camera left",
                             "/camera right",
                             "/camera top",
                             "/camera bottom",
                             "/camera frame lucy"}) {
        INFO(text);
        const auto command = parseCommand(text);
        REQUIRE(command);
        CHECK(formatCommand(std::get<SceneCommand>(*command).operation) == text);
    }
}

TEST_CASE("Numbers are short and never negative zero", "[commands]") {
    CHECK(formatNumber(-0.0F) == "0");
    CHECK(formatNumber(1.0F) == "1");
    CHECK(formatNumber(0.1F) == "0.1");
    CHECK(formatNumber(-1234.5678F) == "-1234.57");
}
