#include "app/application.hpp"

#include <filesystem>
#include <vector>

// Usage: rtx-viewer [model.obj ...]
int main(int argc, char** argv) {
    std::vector<std::filesystem::path> paths;
    for (int i = 1; i < argc; ++i) {
        paths.emplace_back(argv[i]);
    }
    rtx::app::Application app;
    return app.run(paths);
}
