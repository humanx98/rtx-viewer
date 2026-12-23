#include "operations/snapshot_file.hpp"

#include "core/json.hpp"
#include "core/path_text.hpp"
#include "scene/names.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <fstream>
#include <system_error>

namespace rtx::operations {

namespace {

constexpr std::string_view kExtension = ".png";
constexpr int kMostNumbers = 10'000;

[[nodiscard]] std::unexpected<core::Error> refuse(std::string_view why) {
    return core::makeError(core::ErrorCode::InvalidArgument,
                           std::format("Nothing was saved. The name of a snapshot {}.", why));
}

// Names that Windows gives to devices, also with an extension: "nul.txt".
[[nodiscard]] bool isDeviceName(std::string_view name) {
    std::string base{name.substr(0, name.find('.'))};
    base.erase(base.find_last_not_of(' ') + 1);
    std::ranges::transform(base, base.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    constexpr std::array<std::string_view, 6> kNames = {"CON", "PRN",    "AUX",
                                                        "NUL", "CONIN$", "CONOUT$"};
    if (std::ranges::contains(kNames, base)) {
        return true;
    }
    if (!base.starts_with("COM") && !base.starts_with("LPT")) {
        return false;
    }
    const std::string_view number = std::string_view{base}.substr(3);
    // The superscript digits count too.
    return (number.size() == 1 && std::isdigit(static_cast<unsigned char>(number[0])) != 0) ||
           number == "\xC2\xB9" || number == "\xC2\xB2" || number == "\xC2\xB3";
}

}  // namespace

std::expected<std::string, core::Error> snapshotName(std::string_view name) {
    constexpr std::string_view kSpace = " \t\r\n\v\f";
    const std::size_t first = name.find_first_not_of(kSpace);
    if (first == std::string_view::npos) {
        return refuse("is empty");
    }
    name = name.substr(first, name.find_last_not_of(kSpace) - first + 1);
    if (name.size() > kExtension.size() &&
        scene::sameName(name.substr(name.size() - kExtension.size()), kExtension)) {
        name.remove_suffix(kExtension.size());
    }
    if (std::ranges::any_of(name, [](unsigned char c) { return c < 0x20 || c == 0x7F; }) ||
        name.find_first_of("/\\:*?\"<>|") != std::string_view::npos) {
        return refuse("cannot have any of / \\ : * ? \" < > |. It is a name, not a path; every "
                      "snapshot is saved in the folder snapshots");
    }
    // What is not UTF-8 cannot be a file name everywhere.
    if (core::json::quote(name).contains("\xEF\xBF\xBD")) {
        return refuse("has characters that cannot be read");
    }
    if (name.starts_with('.') || name.ends_with('.') || name.ends_with(' ')) {
        return refuse("cannot begin or end with a dot");
    }
    if (isDeviceName(name)) {
        return refuse("is reserved by Windows");
    }
    if (scene::characterCount(name) > kLongestSnapshotName) {
        return refuse(std::format("is too long; the limit is {} characters", kLongestSnapshotName));
    }
    return std::string{name};
}

std::string snapshotName(std::chrono::local_seconds time) {
    return std::format("{:%Y-%m-%d_%H-%M-%S}", time);
}

std::expected<std::filesystem::path, core::Error>
writeSnapshot(const std::filesystem::path& folder, const std::string& name, std::string_view png) {
    const auto failed = [&](std::string_view why) {
        return core::makeError(
            core::ErrorCode::FileWrite,
            std::format("The snapshot cannot be saved in {}: {}", core::utf8(folder), why));
    };
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    if (ec) {
        return failed(ec.message());
    }
    for (int number = 1; number <= kMostNumbers; ++number) {
        std::filesystem::path path =
            folder / core::pathFromUtf8(number == 1
                                            ? name + std::string{kExtension}
                                            : std::format("{}_{}{}", name, number, kExtension));
        if (std::filesystem::exists(std::filesystem::symlink_status(path, ec))) {
            continue;
        }
        // Fails when somebody else has made the file meanwhile.
        std::ofstream file(path, std::ios::binary | std::ios::noreplace);
        if (!file) {
            if (std::filesystem::exists(path, ec)) {
                continue;
            }
            return failed("the file cannot be created");
        }
        file.write(png.data(), static_cast<std::streamsize>(png.size()));
        file.close();
        if (!file) {
            std::filesystem::remove(path, ec);  // made above, incomplete
            return failed("the file cannot be written");
        }
        return path;
    }
    return failed("there are too many files with this name");
}

}  // namespace rtx::operations
