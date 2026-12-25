#include "assistant/replies.hpp"

#include "core/path_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <iterator>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rtx::assistant {

namespace {

using operations::InstanceSummary;
using operations::MeshSummary;
using operations::PlacementPart;

[[nodiscard]] Reply text(std::string line) {
    Reply reply;
    reply.blocks.emplace_back(std::move(line));
    return reply;
}

[[nodiscard]] std::string label(const MeshSummary& mesh) {
    return std::format("{} (#{})", mesh.name, mesh.id.value);
}

[[nodiscard]] std::string label(const InstanceSummary& instance) {
    return std::format("{} (#{})", instance.name, instance.id.value);
}

[[nodiscard]] std::string labels(const std::vector<InstanceSummary>& instances) {
    constexpr std::size_t kNamed = 10;
    std::string text;
    for (std::size_t i = 0; i < std::min(instances.size(), kNamed); ++i) {
        text += (i == 0 ? "" : ", ") + label(instances[i]);
    }
    if (instances.size() > kNamed) {
        text += std::format(" and {} more", instances.size() - kNamed);
    }
    return text;
}

// "1 instance", "2 instances", "no instances"
[[nodiscard]] std::string instanceCount(std::size_t count) {
    return count == 0 ? "no instances" : std::format("{} instance{}", count, count == 1 ? "" : "s");
}

// A second line when a new instance cannot be told from others.
[[nodiscard]] std::string placeHint(const std::vector<InstanceSummary>& others) {
    return others.empty() ? ""
                          : std::format("\nIt overlaps {}, at the same place; /move or /position "
                                        "takes it elsewhere.",
                                        labels(others));
}

[[nodiscard]] std::string triple(const glm::vec3& v) {
    return std::format("{} {} {}", formatNumber(v.x), formatNumber(v.y), formatNumber(v.z));
}

[[nodiscard]] Table matrixTable(const glm::mat4& matrix) {
    Table table{.columns = 4, .header = false, .cells = {}};
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            table.cells.push_back(formatNumber(matrix[column][row]));
        }
    }
    return table;
}

void addRow(Table& table, std::string_view name, const glm::vec3& v) {
    table.cells.insert(table.cells.end(), {std::string{name}, formatNumber(v.x), formatNumber(v.y),
                                           formatNumber(v.z)});
}

[[nodiscard]] Table xyzTable() {
    return {.columns = 4, .header = true, .cells = {"", "X", "Y", "Z"}};
}

void addBounds(Table& table, const scene::Aabb& box) {
    addRow(table, "box min", box.min);
    addRow(table, "box max", box.max);
    addRow(table, "size", box.extent());
}

[[nodiscard]] Reply boundsReply(std::string title, const scene::Aabb& box) {
    Reply reply = text(std::move(title));
    Table table = xyzTable();
    addBounds(table, box);
    reply.blocks.emplace_back(std::move(table));
    return reply;
}

[[nodiscard]] Reply describeMesh(const operations::MeshDescription& mesh, View view) {
    const std::string name = "Mesh " + label(mesh.summary);
    if (view == View::Bounds) {
        return boundsReply(name + ": in its own coordinates", mesh.bounds);
    }
    Reply reply =
        boundsReply(std::format("{}: {} triangles, {} vertices, in its own coordinates:", name,
                                mesh.summary.triangles, mesh.vertices),
                    mesh.bounds);
    reply.blocks.emplace_back("Instances: " +
                              (mesh.instances.empty() ? "none" : labels(mesh.instances)));
    reply.blocks.emplace_back("From: " + scene::describe(mesh.source));
    return reply;
}

[[nodiscard]] Reply describeInstance(const operations::InstanceDescription& instance, View view) {
    const std::string name = label(instance.summary);
    if (view == View::Matrix) {
        Reply reply = text(name + ": matrix");
        reply.blocks.emplace_back(matrixTable(instance.matrix));
        return reply;
    }
    if (view == View::Bounds) {
        return boundsReply(name + ": in the scene", instance.bounds);
    }
    Reply reply =
        text(std::format("{}: instance of the mesh {}, {} triangles, {} vertices", name,
                         label(instance.mesh), instance.mesh.triangles, instance.vertices));
    const bool exact = instance.summary.transformExact;
    Table table = xyzTable();
    addRow(table, "position", instance.summary.transform.position);
    addRow(table, exact ? "rotation" : "rotation ~", instance.summary.transform.rotation);
    addRow(table, exact ? "scale" : "scale ~", instance.summary.transform.scale);
    addBounds(table, instance.bounds);
    reply.blocks.emplace_back(std::move(table));
    if (!instance.summary.visible) {
        reply.blocks.emplace_back("It is hidden; /show brings it back.");
    }
    if (!exact) {
        reply.blocks.emplace_back("The matrix has skew: rotation and scale are approximate.");
    }
    reply.blocks.emplace_back("Matrix:");
    reply.blocks.emplace_back(matrixTable(instance.matrix));
    return reply;
}

[[nodiscard]] Reply describePlaced(const operations::InstancePlaced& placed) {
    const scene::Transform& transform = placed.instance.transform;
    const std::string name = label(placed.instance);
    // With skew the values are not what is in the matrix.
    const std::string_view about = placed.instance.transformExact ? "" : "about ";
    std::string line;
    switch (placed.part) {
    case PlacementPart::Position:
        line = std::format("{}: position {}", name, triple(transform.position));
        break;
    case PlacementPart::Rotation:
        line = std::format("{}: rotation {}{} degrees", name, about, triple(transform.rotation));
        break;
    case PlacementPart::Scale:
        line = std::format("{}: scale {}{}", name, about, triple(transform.scale));
        break;
    case PlacementPart::Matrix:
        line = std::format("{}: matrix set", name);
        if (!placed.instance.transformExact) {
            line += "; it has skew, so rotation and scale are approximate";
        }
        break;
    }
    if (placed.skewRemoved) {
        line += "\nThe skew of the matrix was removed.";
    }
    return text(std::move(line));
}

[[nodiscard]] Reply describeModels(const operations::ModelList& list) {
    std::string own;
    std::string samples;
    for (const scene::ModelEntry& model : list.models) {
        std::string& names = model.sample ? samples : own;
        names += (names.empty() ? "" : ", ") + model.name;
    }
    std::string lines = std::format("Models: {}", own.empty() ? "none" : own);
    if (!samples.empty()) {
        lines += "\nSamples: " + samples;
    }
    return text(std::format("{}\nFolder: {}", lines, list.folder.string()));
}

[[nodiscard]] Reply describeList(const operations::SceneList& list) {
    if (list.meshes.empty()) {
        return text("The scene is empty. /models lists what can be loaded.");
    }
    Table table{.columns = 4, .header = true, .cells = {"id", "name", "triangles", "position"}};
    for (const auto& [mesh, instances] : list.meshes) {
        table.cells.insert(table.cells.end(),
                           {std::format("#{}", mesh.id.value), mesh.name,
                            std::to_string(mesh.triangles), instanceCount(instances.size())});
        for (const InstanceSummary& instance : instances) {
            // Indented: it belongs to the mesh above.
            table.cells.insert(table.cells.end(),
                               {std::format("#{}", instance.id.value),
                                "    " + instance.name + (instance.visible ? "" : " (hidden)"), "",
                                triple(instance.transform.position)});
        }
    }
    Reply reply;
    reply.blocks.emplace_back(std::move(table));
    return reply;
}

// "on", or with the reason why a level of the frame path is not in effect.
[[nodiscard]] std::string valueText(const operations::SettingInfo& setting) {
    std::string value = setting.value;
    for (const operations::SettingChoice& choice : setting.choices) {
        if (choice.value == setting.value) {
            value = choice.title;
        }
    }
    return setting.reason.empty() ? value : std::format("{} ({})", value, setting.reason);
}

// "on, off", with the reason after what is not possible.
[[nodiscard]] std::string choicesText(const operations::SettingInfo& setting) {
    std::string text;
    for (const operations::SettingChoice& choice : setting.choices) {
        text += (text.empty() ? "" : ", ") + choice.value;
        if (!choice.reason.empty()) {
            text += std::format(" (not possible: {})", choice.reason);
        }
    }
    return text;
}

[[nodiscard]] Reply describeSettings(const operations::SettingsDescription& description) {
    // Lines and not a table: the names of GPUs and the reasons are long.
    std::string lines;
    for (const operations::SettingInfo& setting : description.settings) {
        lines += std::format("{}: {}\n    /set {}: {}\n", operations::settingTitle(setting.setting),
                             valueText(setting), operations::settingName(setting.setting),
                             choicesText(setting));
    }
    lines += description.stats.valid
                 ? std::format("FPS: {:.0f}, GPU trace time: {:.2f} ms", description.stats.fps,
                               description.stats.avgGpuMs)
                 : std::string{"FPS and GPU trace time: not measured now"};
    return text(std::move(lines));
}

[[nodiscard]] std::string cameraText(const operations::CameraDescription& camera) {
    // Rounded: these numbers are computed and not what somebody has typed.
    const auto rounded = [](float v) { return std::round(v * 1000.0F) / 1000.0F; };
    const auto point = [&](const glm::vec3& v) {
        return triple({rounded(v.x), rounded(v.y), rounded(v.z)});
    };
    return std::format("Camera at {}, looking at {}, distance {}, {} degrees around, {} degrees up",
                       point(camera.position), point(camera.target), rounded(camera.distance),
                       formatNumber(std::round(camera.yaw * 10.0F) / 10.0F),
                       formatNumber(std::round(camera.pitch * 10.0F) / 10.0F));
}

[[nodiscard]] Reply describeMoved(const operations::CameraMoved& moved) {
    std::string line = cameraText(moved.camera);
    if (!moved.changed) {
        line += "\nIt was there already.";
    }
    if (moved.pitchLimited) {
        line += "\nStraight up and down is not possible; 89 degrees is the limit.";
    }
    if (moved.targetMoved) {
        line += "\nIt looked at this point, so it looks in the same direction as before.";
    }
    if (moved.hidden) {
        line += std::format("\n{0} is hidden; /show {1} brings it back.", *moved.hidden,
                            quoted(*moved.hidden));
    }
    return text(std::move(line));
}

[[nodiscard]] Reply describeSetting(const operations::SettingChanged& changed) {
    const std::string_view title = operations::settingTitle(changed.setting.setting);
    if (!changed.changed) {
        return text(std::format("{} is {} already.", title, valueText(changed.setting)));
    }
    std::string line = std::format("{}: {}", title, valueText(changed.setting));
    for (const operations::SettingInfo& other : changed.consequences) {
        line += std::format("\nBecause of it, {}: {}", operations::settingTitle(other.setting),
                            valueText(other));
    }
    return text(std::move(line));
}

[[nodiscard]] Reply describeUndone(const operations::ChangeUndone& undone) {
    std::string line = undone.changes == 1
                           ? std::format("Undone: {} ({} more)", undone.what, undone.stepsLeft)
                           : std::format("Undone: the {} changes of one message: {} ({} more)",
                                         undone.changes, undone.what, undone.stepsLeft);
    if (undone.changedSource) {
        line += std::format("\nThe file has changed since it was loaded; the mesh has the new "
                            "content: {}",
                            scene::describe(*undone.changedSource));
    }
    for (const std::string& problem : undone.problems) {
        line += "\n" + problem + " It stays as it is.";
    }
    return text(std::move(line));
}

template <class... Fs>
struct Overloaded : Fs... {
    using Fs::operator()...;
};

}  // namespace

std::string plainText(const Reply& reply) {
    std::string result;
    for (const auto& block : reply.blocks) {
        if (!result.empty()) {
            result += '\n';
        }
        if (const auto* line = std::get_if<std::string>(&block); line != nullptr) {
            result += *line;
            continue;
        }
        const auto& table = std::get<Table>(block);
        for (std::size_t i = 0; i < table.cells.size(); ++i) {
            if (i > 0) {
                result += i % table.columns == 0 ? "\n" : " | ";
            }
            result += table.cells[i];
        }
    }
    return result;
}

Reply describe(const operations::Outcome& outcome, View view) {
    return std::visit(
        Overloaded{
            [](const operations::SceneList& list) { return describeList(list); },
            [&](const operations::MeshDescription& mesh) { return describeMesh(mesh, view); },
            [&](const operations::InstanceDescription& instance) {
                return describeInstance(instance, view);
            },
            [](const operations::ModelList& list) { return describeModels(list); },
            [](const operations::MeshAdded& added) {
                return text(std::format("Loaded the mesh {}, {} triangles. Its first instance is "
                                        "{}.{}",
                                        label(added.mesh), added.mesh.triangles,
                                        label(added.instance), placeHint(added.samePlace)));
            },
            [](const operations::MeshAlreadyLoaded& loaded) {
                return failure(std::format("This model is already loaded, as the mesh {}. /add "
                                           "instance #{} adds another instance of it.",
                                           label(loaded.mesh), loaded.mesh.id.value));
            },
            [](const operations::InstanceAdded& added) {
                return text(std::format("Added the instance {}.{}", label(added.instance),
                                        placeHint(added.samePlace)));
            },
            [](const operations::InstanceDeleted& deleted) {
                return text(std::format("Deleted the instance {}. The mesh {} stays loaded, with "
                                        "{}.",
                                        label(deleted.instance), label(deleted.mesh),
                                        instanceCount(deleted.instancesLeft)));
            },
            [](const operations::MeshDeleted& deleted) {
                return text(std::format("Deleted the mesh {} with {}.", label(deleted.mesh),
                                        instanceCount(deleted.instances)));
            },
            [](const operations::ObjectRenamed& renamed) {
                const auto id = std::visit([](auto kind) { return kind.value; }, renamed.id);
                return text(
                    std::format("Renamed {} to {} (#{})", renamed.oldName, renamed.name, id));
            },
            [](const operations::InstancePlaced& placed) { return describePlaced(placed); },
            [](const operations::SettingsDescription& settings) {
                return describeSettings(settings);
            },
            [](const operations::CameraDescription& camera) { return text(cameraText(camera)); },
            [](const operations::SceneCleared& cleared) {
                return text(cleared.meshes == 0
                                ? std::string{"The scene is empty already."}
                                : std::format("Cleared the scene: {} mesh{} with {}. /undo brings "
                                              "everything back.",
                                              cleared.meshes, cleared.meshes == 1 ? "" : "es",
                                              instanceCount(cleared.instances)));
            },
            [](const operations::VisibilitySet& set) {
                const std::string_view state = set.instance.visible ? "visible" : "hidden";
                return text(std::format("{} is {} {}.", label(set.instance), state,
                                        set.changed ? "now" : "already"));
            },
            [](const operations::SettingChanged& changed) { return describeSetting(changed); },
            [](const operations::CameraMoved& moved) { return describeMoved(moved); },
            [](const operations::SnapshotSaved& saved) {
                return text(std::format("Saved {}x{} pixels: {}", saved.width, saved.height,
                                        core::utf8(saved.path)));
            },
            [](const operations::ChangeUndone& undone) { return describeUndone(undone); },
        },
        outcome);
}

Reply describe(const HelpCommand& help) {
    if (help.command != nullptr) {
        const CommandInfo& command = *help.command;
        std::string line =
            std::format("/{}{}{}\n{}.", command.name, command.arguments.empty() ? "" : " ",
                        command.arguments, command.summary);
        if (!command.details.empty()) {
            line += std::format(" {}", command.details);
        }
        return text(std::move(line));
    }
    // One block of text and not a table: it has to fit into a narrow panel.
    std::string list;
    for (const CommandInfo& command : commands()) {
        list += std::format("/{}{}{}\n    {}\n", command.name, command.arguments.empty() ? "" : " ",
                            command.arguments, command.summary);
    }
    list +=
        "\nA mesh is a loaded model, an instance one appearance of it in the scene; <object> is "
        "either. All are given by name or by id, such as #3. Write names with spaces in double "
        "quotes. /help <command> explains a command.";
    return text(std::move(list));
}

Reply describe(const operations::Step& step) {
    Reply reply{.blocks = {formatCommand(step.operation)}, .error = false};
    // A loaded model is no failure here: AddObject never asks for it again.
    Reply result =
        step.result ? describe(*step.result, View::All) : failure(step.result.error().message);
    reply.error = result.error;
    std::ranges::move(result.blocks, std::back_inserter(reply.blocks));
    return reply;
}

Reply describe(const std::vector<operations::Step>& steps,
               std::span<const operations::Operation> skipped) {
    Reply reply;
    std::size_t changes = 0;
    for (const operations::Step& step : steps) {
        Reply result = describe(step);
        reply.error = reply.error || result.error;
        std::ranges::move(result.blocks, std::back_inserter(reply.blocks));
        changes += step.result && operations::isChange(*step.result) ? 1 : 0;
    }
    if (steps.back().result) {
        return reply;
    }
    std::string rest;
    for (const operations::Operation& operation : skipped) {
        rest += (rest.empty() ? "Not tried: " : ", ") + formatCommand(operation);
    }
    if (!rest.empty()) {
        reply.blocks.emplace_back(std::move(rest));
    }
    reply.blocks.emplace_back(changes == 0 ? "Nothing was changed."
                                           : "The changes before it stay; /undo takes them back.");
    return reply;
}

Reply describe(const mcp::Finished& finished) {
    constexpr std::size_t kShown = 8;
    const std::span<const operations::Step> steps = finished.steps;
    if (!finished.list) {
        return describe(steps.front());
    }
    if (!finished.problem.empty()) {
        return {.blocks = {std::format("List stopped at entry {}: {}", steps.size(),
                                       formatCommand(steps.back().operation)),
                           finished.problem, "Nothing of the list was done."},
                .error = true};
    }
    std::vector<const operations::Step*> changes;
    for (const operations::Step& step : steps) {
        if (operations::isChange(*step.result)) {
            changes.push_back(&step);
        }
    }
    const auto questions = static_cast<std::size_t>(std::ranges::count_if(
        steps, [](const operations::Step& step) { return operations::onlyReads(step.operation); }));
    std::string line =
        std::format("List: {} change{}, {} question{}", changes.size(),
                    changes.size() == 1 ? "" : "s", questions, questions == 1 ? "" : "s");
    for (std::size_t i = 0; i < std::min(changes.size(), kShown); ++i) {
        line += "\n" + formatCommand(changes[i]->operation);
    }
    if (changes.size() > kShown) {
        line += std::format("\nand {} more", changes.size() - kShown);
    }
    return text(std::move(line));
}

Reply describe(Refusal refusal, bool allNamesKnown) {
    std::string line;
    switch (refusal) {
    case Refusal::UnknownObject:
        line = "Not done: the message names something that is neither in the scene nor among the "
               "models. /list and /models show the names.";
        break;
    case Refusal::Unsupported:
        line = "Not done: this is not possible. Sentences can change objects, the camera and the "
               "settings, save a snapshot, undo, and ask what is there; /help lists everything.";
        break;
    case Refusal::Unclear:
        line =
            "Not done: it is not clear what is meant. Every message is understood on its own, so "
            "name the object and what to do with it.";
        break;
    }
    if (!allNamesKnown) {
        line += " The scene has too many names to tell the language model all of them.";
    }
    return failure(std::move(line));
}

Reply failure(std::string problem) {
    Reply reply = text(std::move(problem));
    reply.error = true;
    return reply;
}

}  // namespace rtx::assistant
