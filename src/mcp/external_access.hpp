#pragma once

#include "mcp/scene_tools.hpp"
#include "mcp/server.hpp"
#include "operations/scene_operations.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace rtx::mcp {

// The MCP server for Claude Code sessions that the user starts: off until it is switched on, at a
// port and with a key that stay the same, so that a session has to be told about it only once.
class ExternalAccess {
public:
    struct Config {
        std::uint16_t port{47391};
        std::filesystem::path keyFile;  // made when it is missing
    };
    // Every call of a session that ran an operation, after it.
    using Done = std::function<void(const Finished&)>;

    // The references must outlive this object.
    ExternalAccess(operations::SceneOperations& operations, SceneTools& tools, Config config,
                   Done done)
        : operations_(&operations), tools_(&tools), config_(std::move(config)),
          done_(std::move(done)) {}

    // The server: sessions may look at the scene. Switching it off also takes back the permission
    // to change.
    void setEnabled(bool enabled);
    [[nodiscard]] bool enabled() const noexcept { return server_ != nullptr; }
    // Whether they may also change something. Switches the server on when it is needed.
    void setMayChange(bool allowed);
    [[nodiscard]] bool mayChange() const noexcept { return mayChange_ && enabled(); }
    // Why it could not be switched on; empty: no problem.
    [[nodiscard]] const std::string& problem() const noexcept { return problem_; }
    [[nodiscard]] std::string address() const;
    // The command that tells Claude Code about the server, for all folders. Contains the key.
    [[nodiscard]] std::string command() const;
    // Call once per frame.
    void update();

private:
    operations::SceneOperations* operations_;
    SceneTools* tools_;
    Config config_;
    Done done_;
    std::string problem_;
    bool mayChange_{false};
    std::unique_ptr<Server> server_;
};

}  // namespace rtx::mcp
