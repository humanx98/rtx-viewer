#include "assistant/replies.hpp"

#include <cstddef>
#include <format>
#include <string_view>
#include <utility>
#include <variant>

namespace rtx::assistant {

namespace {

using operations::ObjectSummary;
using operations::PlacementPart;

[[nodiscard]] Reply text(std::string line) {
    Reply reply;
    reply.blocks.emplace_back(std::move(line));
    return reply;
}

[[nodiscard]] std::string label(const ObjectSummary& object) {
    return std::format("{} (#{})", object.name, object.id.value);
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

[[nodiscard]] Reply describeObject(const operations::ObjectDescription& object, View view) {
    const std::string name = label(object.summary);
    if (view == View::Matrix) {
        Reply reply = text(name + ": matrix");
        reply.blocks.emplace_back(matrixTable(object.matrix));
        return reply;
    }
    if (view == View::SceneBounds || view == View::MeshBounds) {
        const bool inScene = view == View::SceneBounds;
        Reply reply = text(name + (inScene ? ": in the scene" : ": in the mesh's own coordinates"));
        Table table = xyzTable();
        addBounds(table, inScene ? object.sceneBounds : object.meshBounds);
        reply.blocks.emplace_back(std::move(table));
        return reply;
    }
    Reply reply = text(std::format("{}: {} triangles, {} vertices", name, object.summary.triangles,
                                   object.vertices));
    const bool exact = object.summary.transformExact;
    Table table = xyzTable();
    addRow(table, "position", object.summary.transform.position);
    addRow(table, exact ? "rotation" : "rotation ~", object.summary.transform.rotation);
    addRow(table, exact ? "scale" : "scale ~", object.summary.transform.scale);
    addBounds(table, object.sceneBounds);
    reply.blocks.emplace_back(std::move(table));
    if (!exact) {
        reply.blocks.emplace_back("The matrix has skew: rotation and scale are approximate.");
    }
    reply.blocks.emplace_back("Matrix:");
    reply.blocks.emplace_back(matrixTable(object.matrix));
    return reply;
}

[[nodiscard]] Reply describePlaced(const operations::ObjectPlaced& placed) {
    const scene::Transform& transform = placed.object.transform;
    const std::string name = label(placed.object);
    // With skew the values are not what is in the matrix.
    const std::string_view about = placed.object.transformExact ? "" : "about ";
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
        if (!placed.object.transformExact) {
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

[[nodiscard]] Reply describeList(const operations::ObjectList& list) {
    if (list.objects.empty()) {
        return text("The scene is empty. /models lists what can be added.");
    }
    Table table{.columns = 4, .header = true, .cells = {"id", "name", "triangles", "position"}};
    for (const ObjectSummary& object : list.objects) {
        table.cells.insert(table.cells.end(),
                           {std::format("#{}", object.id.value), object.name,
                            std::to_string(object.triangles), triple(object.transform.position)});
    }
    Reply reply;
    reply.blocks.emplace_back(std::move(table));
    return reply;
}

template <class... Fs>
struct Overloaded : Fs... {
    using Fs::operator()...;
};

}  // namespace

std::string formatNumber(float value) {
    return std::format("{:.6g}", value == 0.0F ? 0.0F : value);
}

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
            [](const operations::ObjectList& list) { return describeList(list); },
            [&](const operations::ObjectDescription& object) {
                return describeObject(object, view);
            },
            [](const operations::ModelList& list) { return describeModels(list); },
            [](const operations::ObjectAdded& added) {
                if (added.original) {
                    return text(std::format("Copied {} to {}, at the same place",
                                            label(*added.original), label(added.object)));
                }
                return text(std::format("Added {}, {} triangles", label(added.object),
                                        added.object.triangles));
            },
            [](const operations::ObjectDeleted& deleted) {
                return text(std::format("Deleted {}", label(deleted.object)));
            },
            [](const operations::ObjectRenamed& renamed) {
                return text(
                    std::format("Renamed {} to {}", renamed.oldName, label(renamed.object)));
            },
            [](const operations::ObjectPlaced& placed) { return describePlaced(placed); },
            [](const operations::ChangeUndone& undone) {
                std::string line =
                    std::format("Undone: {} ({} more)", undone.what, undone.stepsLeft);
                if (undone.changedSource) {
                    line +=
                        std::format("\nThe file has changed since it was loaded; the object has "
                                    "the new content: {}",
                                    scene::describe(*undone.changedSource));
                }
                return text(std::move(line));
            },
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
    list += "\n<object> is a name or an id such as #3. Write names with spaces in double quotes. "
            "/help <command> explains a command.";
    return text(std::move(list));
}

Reply failure(std::string problem) {
    Reply reply = text(std::move(problem));
    reply.error = true;
    return reply;
}

}  // namespace rtx::assistant
