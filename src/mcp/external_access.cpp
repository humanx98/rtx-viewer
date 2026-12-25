#include "mcp/external_access.hpp"

#include "core/log.hpp"
#include "core/random_key.hpp"

#include <expected>
#include <format>
#include <fstream>
#include <system_error>
#include <utility>

namespace rtx::mcp {

namespace {

// Reads the key or makes one. The error is for the user.
[[nodiscard]] std::expected<std::string, std::string> keyFrom(const std::filesystem::path& file) {
    constexpr std::size_t kShortest = 32;
    std::string key;
    if (std::ifstream in(file); in >> key && key.size() >= kShortest &&
                                key.find_first_not_of("0123456789abcdef") == std::string::npos) {
        return key;
    }
    key = core::randomKey();
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::trunc);
    // Before the key is in it. On Windows the folder of the user protects it.
    std::filesystem::permissions(
        file, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, ec);
    out << key << '\n';
    out.close();
    if (!out) {
        return std::unexpected(std::format("Cannot write {}", file.string()));
    }
    return key;
}

}  // namespace

void ExternalAccess::setMayChange(bool allowed) {
    if (allowed) {
        setEnabled(true);
    }
    mayChange_ = allowed && enabled();
}

void ExternalAccess::setEnabled(bool enabled) {
    problem_.clear();
    mayChange_ = mayChange_ && enabled;
    if (enabled == this->enabled()) {
        return;
    }
    if (!enabled) {
        server_.reset();
        core::logInfo("MCP server for other sessions: off");
        return;
    }
    auto key = keyFrom(config_.keyFile);
    if (!key) {
        problem_ = std::move(key.error());
        return;
    }
    auto server = Server::start(config_.port, std::move(*key),
                                {.instructions = sceneInstructions(), .tools = sceneTools()});
    if (!server) {
        problem_ = std::format("{}. Perhaps another viewer uses this port; RTX_VIEWER_MCP_PORT "
                               "chooses another one",
                               server.error().message);
        return;
    }
    server_ = std::move(*server);
    core::logInfo("MCP server for other sessions: {}", address());
}

std::string ExternalAccess::address() const {
    return std::format("http://127.0.0.1:{}/mcp", server_ ? server_->port() : config_.port);
}

std::string ExternalAccess::command() const {
    return std::format("claude mcp add --transport http --scope user rtx-viewer {} "
                       "--header \"Authorization: Bearer {}\"",
                       address(), server_ ? server_->key() : "");
}

void ExternalAccess::update() {
    while (server_ != nullptr) {
        auto call = server_->takeCall();
        if (call == nullptr) {
            return;
        }
        tools_->run(std::move(call), operations_->newGroup(),
                    mayChange_ ? Access::Change : Access::Read, [this](const Finished& finished) {
                        if (!finished.steps.empty()) {
                            done_(finished);
                        }
                    });
    }
}

}  // namespace rtx::mcp
