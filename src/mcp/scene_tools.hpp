#pragma once

#include "core/error.hpp"
#include "core/json.hpp"
#include "mcp/server.hpp"
#include "operations/scene_operations.hpp"

#include <cstddef>
#include <cstdint>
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
inline constexpr std::string_view kListTool = "run_list";

// What a client may do.
enum class Access : std::uint8_t {
    Read,    // questions and pictures
    Change,  // everything
};

// A call that was carried out, or failed at an operation.
struct Finished {
    std::span<const operations::Step> steps;  // empty: a snapshot, or a call that was refused
    bool list{false};
    std::string problem;  // of a list; then nothing of it was done
};

[[nodiscard]] std::span<const ToolInfo> sceneTools() noexcept;
// What a model has to know about the scene and the tools.
[[nodiscard]] std::string_view sceneInstructions() noexcept;

// The operation of a call; the error is for the model. Not for kSnapshotTool and kListTool.
[[nodiscard]] std::expected<operations::Operation, std::string> parseCall(const ToolCall& call);

// The call that an entry of a list stands for: ["move","lucy_1",0,1,0], the values in the order of
// the parameters of the tool. See specs/014-operation-lists/contracts/run-list.md.
[[nodiscard]] std::expected<ToolCall, std::string> parseEntry(const core::json::Value& entry);

// The scene as JSON: meshes, and instances with placement and box, leaving out the first `skip`.
[[nodiscard]] std::string describeScene(const scene::Scene& scene, std::size_t skip = 0);
// The result of an operation as JSON. `scene`: as it is after it.
[[nodiscard]] std::string describeOutcome(const operations::Outcome& outcome,
                                          const scene::Scene& scene);

// Carries out calls on the scene, on the thread that owns it.
class SceneTools {
public:
    using TakeSnapshot = std::function<std::expected<ToolResult, core::Error>()>;
    using Done = std::function<void(const Finished&)>;

    // `operations` must outlive this object.
    SceneTools(operations::SceneOperations& operations, TakeSnapshot takeSnapshot)
        : operations_(&operations), takeSnapshot_(std::move(takeSnapshot)) {}

    // The answer and `done` can come later, from SceneOperations::update() or update().
    void run(std::shared_ptr<Call> call, scene::UndoGroup group, Access access, Done done);
    // Takes the snapshots that wait. Call it after SceneOperations::update().
    void update();

private:
    struct Waiting {
        std::shared_ptr<Call> call;
        Done done;
    };
    void runList(std::shared_ptr<Call> call, scene::UndoGroup group, Access access, Done done);

    operations::SceneOperations* operations_;
    TakeSnapshot takeSnapshot_;
    std::deque<Waiting> snapshots_;
};

}  // namespace rtx::mcp
