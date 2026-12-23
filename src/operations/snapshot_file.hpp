#pragma once

#include "core/error.hpp"

#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

// Files of saved pictures. Names come from the chat and from Claude, so nothing here can leave the
// folder or replace a file (specs/013-viewer-control/spec.md, FR-023 and FR-024).
namespace rtx::operations {

inline constexpr std::size_t kLongestSnapshotName = 100;  // characters

// The name of the file without ".png", or why it cannot be used. The same on every platform.
[[nodiscard]] std::expected<std::string, core::Error> snapshotName(std::string_view name);
// "2026-12-23_18-05-09"
[[nodiscard]] std::string snapshotName(std::chrono::local_seconds time);

// Writes `folder`/`name`.png, or `name`_2.png and so on when it exists. `name` is a result of
// snapshotName(). Returns the full path.
[[nodiscard]] std::expected<std::filesystem::path, core::Error>
writeSnapshot(const std::filesystem::path& folder, const std::string& name, std::string_view png);

}  // namespace rtx::operations
