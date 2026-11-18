#include "app/application.hpp"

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
    std::puts("Usage: rtx-viewer [--backend vulkan-rt|vulkan-rq] [model.obj ...]\n"
              "\n"
              "Options:\n"
              "  --backend <id>   Backend active at startup (default: first supported in list\n"
              "                   order). Also RTX_VIEWER_BACKEND=<id>.\n"
              "  --help           Show this help.\n"
              "\n"
              "Environment: RTX_VIEWER_VALIDATION=1|0, RTX_VIEWER_PREFER_SRGB=1 (debug),\n"
              "RTX_VIEWER_DUMP_FRAME=<file.ppm>, RTX_VIEWER_EXIT_AFTER_DUMP=1");
}

}  // namespace

// Usage: rtx-viewer [--backend <id>] [model.obj ...]
int main(int argc, char** argv) {
    std::vector<std::filesystem::path> paths;
    std::optional<std::string> backend;
    if (const char* env = std::getenv("RTX_VIEWER_BACKEND"); env != nullptr && *env != 0) {
        backend = env;
    }

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        }
        if (arg == "--backend") {
            if (i + 1 >= argc) {
                std::fputs("error: --backend needs a value\n", stderr);
                printUsage();
                return 2;
            }
            backend = argv[++i];
            continue;
        }
        if (arg.starts_with("--backend=")) {
            backend = std::string{arg.substr(std::strlen("--backend="))};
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

    rtx::app::Application app;
    return app.run(paths, backend);
}
