#include "app/application.hpp"
#include "render/frame_path.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

void printUsage() {
    std::puts(
        "Usage: rtx-viewer [--backend vulkan-rt|vulkan-rq] [--gpu <text>]\n"
        "                  [--viewport-gpu <text>] [model.obj ...]\n"
        "\n"
        "Options:\n"
        "  --backend <id>        Backend active at startup (default: first supported in\n"
        "                        list order). Also RTX_VIEWER_BACKEND=<id>.\n"
        "  --gpu <text>          Renderer device: case-insensitive substring of the device\n"
        "                        name, must match exactly one device. Also RTX_VIEWER_GPU.\n"
        "  --viewport-gpu <text> Viewport (presentation) device, same matching. Also\n"
        "                        RTX_VIEWER_VIEWPORT_GPU.\n"
        "  --frame-path <m>      auto (default) | cpu | gpu: the GPU frame path (shared frame\n"
        "                        buffer) is used when available / never / required.\n"
        "                        Also RTX_VIEWER_FRAME_PATH.\n"
        "  --frame-sync <m>      auto | cpu | semaphore: ordering of the shared frame by a\n"
        "                        shared semaphore (auto when available, never, required).\n"
        "                        Also RTX_VIEWER_FRAME_SYNC.\n"
        "  --frames-in-flight <n> 1 (default) | 2: pipeline two frames on the GPU path\n"
        "                        (needs the shared semaphore). Also RTX_VIEWER_FRAMES_IN_FLIGHT.\n"
        "  --help                Show this help.\n"
        "\n"
        "Environment: RTX_VIEWER_VALIDATION=1|0, RTX_VIEWER_PREFER_SRGB=1 (debug),\n"
        "RTX_VIEWER_DUMP_FRAME=<file.ppm>, RTX_VIEWER_EXIT_AFTER_DUMP=1");
}

struct ValueOption {
    std::string_view name;  // "--backend"
    std::optional<std::string>* value;
};

// Parses `--name value` / `--name=value`. Returns 1 when consumed, 0 when `arg` is not this
// option, -1 on a missing value.
int parseValueOption(const ValueOption& option, int argc, char** argv, int& i) {
    const std::string_view arg{argv[i]};
    if (arg == option.name) {
        if (i + 1 >= argc) {
            std::fputs("error: ", stderr);
            std::fputs(argv[i], stderr);
            std::fputs(" needs a value\n", stderr);
            return -1;
        }
        *option.value = argv[++i];
        return 1;
    }
    if (arg.starts_with(option.name) && arg.size() > option.name.size() &&
        arg[option.name.size()] == '=') {
        *option.value = std::string{arg.substr(option.name.size() + 1)};
        return 1;
    }
    return 0;
}

std::optional<std::string> envOption(const char* name) {
    if (const char* env = std::getenv(name); env != nullptr && *env != 0) {
        return std::string{env};
    }
    return std::nullopt;
}

}  // namespace

// Usage: rtx-viewer [--backend <id>] [--gpu <text>] [--viewport-gpu <text>] [model.obj ...]
// An exception that reaches main ends the program, as intended.
// NOLINTNEXTLINE(bugprone-exception-escape)
int main(int argc, char** argv) {
    std::vector<std::filesystem::path> paths;
    rtx::app::StartupOptions options{
        .backend = envOption("RTX_VIEWER_BACKEND"),
        .gpu = envOption("RTX_VIEWER_GPU"),
        .viewportGpu = envOption("RTX_VIEWER_VIEWPORT_GPU"),
        .framePath = {},
    };
    std::optional<std::string> framePath = envOption("RTX_VIEWER_FRAME_PATH");
    std::optional<std::string> frameSync = envOption("RTX_VIEWER_FRAME_SYNC");
    std::optional<std::string> framesInFlight = envOption("RTX_VIEWER_FRAMES_IN_FLIGHT");
    const std::array valueOptions = {
        ValueOption{.name = "--backend", .value = &options.backend},
        ValueOption{.name = "--gpu", .value = &options.gpu},
        ValueOption{.name = "--viewport-gpu", .value = &options.viewportGpu},
        ValueOption{.name = "--frame-path", .value = &framePath},
        ValueOption{.name = "--frame-sync", .value = &frameSync},
        ValueOption{.name = "--frames-in-flight", .value = &framesInFlight},
    };

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        }
        bool consumed = false;
        for (const ValueOption& option : valueOptions) {
            const int r = parseValueOption(option, argc, argv, i);
            if (r < 0) {
                printUsage();
                return 2;
            }
            if (r > 0) {
                consumed = true;
                break;
            }
        }
        if (consumed) {
            continue;
        }
        if (arg.starts_with("--")) {
            std::fputs("error: unknown option ", stderr);
            std::fputs(argv[i], stderr);
            std::fputs("\n", stderr);
            printUsage();
            return 2;
        }
        paths.emplace_back(arg);
    }

    auto parsedFramePath = rtx::render::parseFramePathOptions(
        framePath.value_or(""), frameSync.value_or(""), framesInFlight.value_or(""));
    if (!parsedFramePath) {
        std::fputs("error: ", stderr);
        std::fputs(parsedFramePath.error().c_str(), stderr);
        std::fputs("\n", stderr);
        printUsage();
        return 2;
    }
    options.framePath = *parsedFramePath;

    rtx::app::Application app;
    return app.run(paths, options);
}
