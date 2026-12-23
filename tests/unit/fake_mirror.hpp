#pragma once

#include "scene/scene_editor.hpp"

#include <catch2/catch_test_macros.hpp>

#include <expected>
#include <map>
#include <memory>
#include <string>
#include <vector>

// A renderer that only remembers what it was told.
class FakeMirror final : public rtx::scene::SceneMirror {
public:
    using Status = std::expected<void, rtx::core::Error>;

    [[nodiscard]] Status addObject(const rtx::scene::SceneObject& object) override {
        return change("add", [&] {
            CHECK_FALSE(objects.contains(object.id));
            objects[object.id] = object.placement;
        });
    }
    [[nodiscard]] Status removeObject(rtx::scene::ObjectId id) override {
        return change("remove", [&] { CHECK(objects.erase(id) == 1); });
    }
    [[nodiscard]] Status setPlacement(rtx::scene::ObjectId id,
                                      const glm::mat4& placement) override {
        return change("place", [&] { objects.at(id) = placement; });
    }

    // What is drawn is what is in the scene.
    [[nodiscard]] bool matches(const rtx::scene::Scene& scene) const {
        if (scene.size() != objects.size()) {
            return false;
        }
        for (const auto& object : scene.objects()) {
            const auto found = objects.find(object.id);
            if (found == objects.end() || found->second != object.placement) {
                return false;
            }
        }
        return true;
    }

    bool failing{false};
    std::map<rtx::scene::ObjectId, glm::mat4> objects;
    std::vector<std::string> calls;

private:
    template <class F>
    Status change(const char* name, F apply) {
        if (failing) {
            return rtx::core::makeError(rtx::core::ErrorCode::Vulkan, "out of memory");
        }
        calls.emplace_back(name);
        apply();
        return {};
    }
};

inline const rtx::scene::MeshSource kSource = rtx::scene::FileSource{.path = "triangle.obj"};

inline std::shared_ptr<const rtx::scene::Mesh> makeTriangle(float width = 4.0F) {
    auto mesh = std::make_shared<rtx::scene::Mesh>();
    mesh->positions = {{0.0F, 0.0F, 0.0F}, {width, 0.0F, 0.0F}, {0.0F, 2.0F, 1.0F}};
    mesh->indices = {0, 1, 2};
    return mesh;
}
