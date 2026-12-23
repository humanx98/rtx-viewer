#pragma once

#include "core/error.hpp"
#include "mcp/server.hpp"
#include "operations/scene_operations.hpp"

#include <cstddef>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

// The tools of the MCP server: the scene operations and a picture
// (specs/012-claude-assistant/contracts/mcp-tools.md).
namespace rtx::mcp {

inline constexpr std::string_view kSnapshotTool = "take_snapshot";

[[nodiscard]] std::span<const ToolInfo> sceneTools() noexcept;
// What a model has to know about the scene and the tools.
[[nodiscard]] std::string_view sceneInstructions() noexcept;

// The operation of a call; the error is for the model. Not for kSnapshotTool.
[[nodiscard]] std::expected<operations::Operation, std::string> parseCall(const ToolCall& call);

// The scene as JSON: meshes, and instances with placement and box, leaving out the first `skip`.
[[nodiscard]] std::string describeScene(const scene::Scene& scene, std::size_t skip = 0);
// The result of an operation as JSON. `scene`: as it is after it.
[[nodiscard]] std::string describeOutcome(const operations::Outcome& outcome,
                                          const scene::Scene& scene);

// Carries out calls on the scene, on the thread that owns it.
class SceneTools {
public:
    using TakeSnapshot = std::function<std::expected<ToolResult, core::Error>()>;
    // What was done; null: a snapshot, or a call that was not understood.
    using Done = std::function<void(const operations::Step*)>;

    // `operations` must outlive this object.
    SceneTools(operations::SceneOperations& operations, TakeSnapshot takeSnapshot)
        : operations_(&operations), takeSnapshot_(std::move(takeSnapshot)) {}

    // The answer and `done` can come later, from SceneOperations::update() or update().
    void run(std::shared_ptr<Call> call, scene::UndoGroup group, Done done);
    // Takes the snapshots that wait. Call it after SceneOperations::update().
    void update();

private:
    struct Waiting {
        std::shared_ptr<Call> call;
        Done done;
    };
    operations::SceneOperations* operations_;
    TakeSnapshot takeSnapshot_;
    std::deque<Waiting> snapshots_;
};

}  // namespace rtx::mcp
