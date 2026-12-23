#include "assistant/simple_mode.hpp"

#include "assistant/commands.hpp"
#include "core/json.hpp"
#include "scene/names.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <utility>

namespace rtx::embedded {
extern const std::string_view kSimpleModePrompt;
extern const std::string_view kSimpleModeSchema;
}  // namespace rtx::embedded

namespace rtx::assistant {

namespace {

using core::json::Value;
using operations::Operation;

// In bytes. Together about 1800 tokens at worst, which leaves room for instructions and answer.
constexpr std::size_t kLongestModels = 1200;
constexpr std::size_t kLongestScene = 3000;
// Shorter series are written out: the model copies whole names more reliably.
constexpr std::size_t kShortestSeries = 7;
// More changes than this were never asked for in one sentence.
constexpr std::size_t kMostUndos = 5;

// "cube_12" -> "cube_" and 12
struct Numbered {
    std::string_view base;
    std::uint32_t number{0};
};
[[nodiscard]] std::optional<Numbered> splitNumber(std::string_view name) {
    const std::size_t start = name.find_last_not_of("0123456789") + 1;  // npos + 1 is 0
    const std::string_view digits = name.substr(start);
    const auto number = scene::parseNumber(digits);
    if (start == 0 || !number || digits.starts_with('0')) {
        return std::nullopt;
    }
    return Numbered{.base = name.substr(0, start), .number = *number};
}

// Length of the series of consecutive numbers at the start of `names`.
[[nodiscard]] std::size_t seriesLength(std::span<const std::string> names) {
    const auto first = splitNumber(names.front());
    std::size_t length = 1;
    while (first && length < names.size()) {
        const auto next = splitNumber(names[length]);
        if (!next || next->base != first->base || next->number != first->number + length) {
            break;
        }
        ++length;
    }
    return length;
}

// Comma-separated names, cut off with "and N more" when they do not fit.
void appendNames(SceneText& out, std::span<const std::string> names, std::size_t limit) {
    bool first = true;
    while (!names.empty()) {
        const std::size_t series = seriesLength(names);
        const std::size_t taken = series >= kShortestSeries ? series : 1;
        std::string part = quoted(names.front());
        if (taken > 1) {
            part = std::format("{} to {} ({} instances)", quoted(names.front()),
                               quoted(names[taken - 1]), taken);
        }
        if (out.text.size() + part.size() > limit) {
            out.text += std::format("{}and {} more", first ? "" : ", ", names.size());
            out.complete = false;
            return;
        }
        out.text += (first ? "" : ", ") + part;
        first = false;
        names = names.subspan(taken);
    }
}

class Reader {
public:
    explicit Reader(const Value& operation) : operation_(&operation) {}

    // Both report a missing or wrong value through ok().
    [[nodiscard]] std::string text(std::string_view name) {
        const Value* value = operation_->find(name);
        if (value == nullptr || value->string() == nullptr) {
            ok_ = false;
            return {};
        }
        return *value->string();
    }
    [[nodiscard]] float number(const Value* value) {
        if (value == nullptr || value->number() == nullptr ||
            !std::isfinite(static_cast<float>(*value->number()))) {
            ok_ = false;
            return 0.0F;
        }
        return static_cast<float>(*value->number());
    }
    [[nodiscard]] glm::vec3 xyz() {
        return {number(operation_->find("x")), number(operation_->find("y")),
                number(operation_->find("z"))};
    }
    [[nodiscard]] std::string required(std::string_view name) {
        std::string value = text(name);
        ok_ = ok_ && !value.empty();
        return value;
    }
    [[nodiscard]] glm::mat4 matrix() {
        const Value* rows = operation_->find("rows");
        glm::mat4 matrix{1.0F};
        if (rows == nullptr || rows->array() == nullptr || rows->array()->size() != 12) {
            ok_ = false;
            return matrix;
        }
        for (std::size_t i = 0; i < rows->array()->size(); ++i) {
            // Written row by row, glm stores columns.
            matrix[static_cast<int>(i % 4)][static_cast<int>(i / 4)] = number(&(*rows->array())[i]);
        }
        return matrix;
    }
    [[nodiscard]] bool ok() const noexcept { return ok_; }

private:
    const Value* operation_;
    bool ok_{true};
};

[[nodiscard]] std::optional<Refusal> parseReason(std::string_view reason) {
    if (reason == "unknown_object") {
        return Refusal::UnknownObject;
    }
    if (reason == "unsupported") {
        return Refusal::Unsupported;
    }
    if (reason == "unclear") {
        return Refusal::Unclear;
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<Operation> parseOperation(std::string_view kind, Reader& read) {
    using operations::ChangeMode;
    if (kind == "add") {
        std::string model = read.required("model");
        std::string name = read.text("name");
        return operations::AddObject{.model = std::move(model),
                                     .name = name.empty() ? std::nullopt
                                                          : std::optional{std::move(name)}};
    }
    if (kind == "delete_instance") {
        return operations::DeleteInstance{.instance = read.required("instance")};
    }
    if (kind == "delete_mesh") {
        return operations::DeleteMesh{.mesh = read.required("mesh")};
    }
    if (kind == "rename") {
        std::string object = read.required("object");
        return operations::RenameObject{.object = std::move(object), .name = read.required("name")};
    }
    if (kind == "move" || kind == "set_position") {
        std::string instance = read.required("instance");
        return operations::ChangePosition{.instance = std::move(instance),
                                          .value = read.xyz(),
                                          .mode = kind == "move" ? ChangeMode::Change
                                                                 : ChangeMode::Set};
    }
    if (kind == "rotate" || kind == "set_rotation") {
        std::string instance = read.required("instance");
        return operations::ChangeRotation{.instance = std::move(instance),
                                          .degrees = read.xyz(),
                                          .mode = kind == "rotate" ? ChangeMode::Change
                                                                   : ChangeMode::Set};
    }
    if (kind == "scale_by" || kind == "set_scale") {
        std::string instance = read.required("instance");
        return operations::ChangeScale{.instance = std::move(instance),
                                       .factors = read.xyz(),
                                       .mode = kind == "scale_by" ? ChangeMode::Change
                                                                  : ChangeMode::Set};
    }
    if (kind == "set_matrix") {
        std::string instance = read.required("instance");
        return operations::SetMatrix{.instance = std::move(instance), .matrix = read.matrix()};
    }
    if (kind == "undo") {
        return operations::Undo{};
    }
    if (kind == "list_scene") {
        return operations::ListScene{};
    }
    if (kind == "list_models") {
        return operations::ListModels{};
    }
    if (kind == "describe") {
        return operations::DescribeObject{.object = read.required("object")};
    }
    return std::nullopt;
}

}  // namespace

SceneText describeNames(const scene::Scene& scene, std::span<const scene::ModelEntry> models) {
    std::vector<std::string> names;
    names.reserve(models.size());
    for (const scene::ModelEntry& model : models) {
        names.push_back(model.name);
    }
    SceneText result{.text = "Models: ", .complete = true};
    appendNames(result, names, kLongestModels);
    if (scene.empty()) {
        result.text += models.empty() ? "none\nScene: empty" : "\nScene: empty";
        return result;
    }
    result.text += models.empty() ? "none\nScene:" : "\nScene:";
    const std::size_t limit = result.text.size() + kLongestScene;
    std::size_t left = scene.meshes().size();
    for (const scene::SceneMesh& mesh : scene.meshes()) {
        if (result.text.size() + mesh.name.size() > limit) {
            result.text += std::format("\nand {} more meshes", left);
            result.complete = false;
            break;
        }
        --left;
        result.text += std::format("\n- mesh {}: ", quoted(mesh.name));
        names.clear();
        for (const scene::SceneInstance& instance : scene.instancesOf(mesh.id)) {
            names.push_back(instance.name);
        }
        if (names.empty()) {
            result.text += "no instances";
        }
        appendNames(result, names, limit);
    }
    return result;
}

language::Question makeQuestion(std::string_view names, std::string_view message) {
    using language::Turn;
    language::Question question;
    // The model gets the same text wherever the file was checked out.
    std::string instructions{embedded::kSimpleModePrompt};
    std::erase(instructions, '\r');
    question.turns = {
        {.role = Turn::Role::System, .text = std::move(instructions)},
        {.role = Turn::Role::User, .text = std::format("{}\nMessage: {}", names, message)}};
    question.schema = embedded::kSimpleModeSchema;
    return question;
}

std::expected<Understood, std::string> parseUnderstood(std::string_view answer) {
    const auto document = core::json::parse(answer);
    const Value* list = document ? document->find("operations") : nullptr;
    if (list == nullptr || list->array() == nullptr) {
        return std::unexpected("it is not a list of operations");
    }
    std::vector<Operation> operations;
    for (const Value& item : *list->array()) {
        Reader read(item);
        const std::string kind = read.required("op");
        if (kind == "cannot") {
            // Also when other operations are possible: half of a wish is not what was meant.
            return parseReason(read.text("reason")).value_or(Refusal::Unclear);
        }
        auto operation = parseOperation(kind, read);
        if (!operation || !read.ok()) {
            return std::unexpected(std::format("the operation '{}' is wrong", kind));
        }
        operations.push_back(std::move(*operation));
    }
    const auto undos = std::ranges::count_if(
        operations, [](const Operation& o) { return std::holds_alternative<operations::Undo>(o); });
    if (operations.empty() || static_cast<std::size_t>(undos) > kMostUndos) {
        return Refusal::Unclear;
    }
    return operations;
}

}  // namespace rtx::assistant
