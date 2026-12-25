#pragma once

#include "scene/scene_editor.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

// A renderer that only remembers what it was told.
class FakeMirror final : public rtx::scene::SceneMirror {
public:
    struct Instance {
        rtx::scene::MeshId mesh;
        glm::mat4 placement{1.0F};
    };

    [[nodiscard]] Status addMesh(const rtx::scene::SceneMesh& mesh) override {
        return change("add mesh", [&] {
            CHECK_FALSE(meshes.contains(mesh.id));
            meshes[mesh.id] = mesh.geometry;
        });
    }
    [[nodiscard]] Status removeMesh(rtx::scene::MeshId id) override {
        return change("remove mesh", [&] {
            CHECK(meshes.erase(id) == 1);
            std::erase_if(instances, [&](const auto& i) { return i.second.mesh == id; });
        });
    }
    [[nodiscard]] Status addInstances(std::span<const rtx::scene::SceneInstance> added) override {
        return change("add instances", [&] {
            CHECK_FALSE(added.empty());
            for (const auto& instance : added) {
                CHECK(meshes.contains(instance.mesh));
                CHECK_FALSE(instances.contains(instance.id));
                CHECK(instance.visible);
                instances[instance.id] = {.mesh = instance.mesh, .placement = instance.placement};
            }
        });
    }
    [[nodiscard]] Status setInstances(std::span<const rtx::scene::SceneInstance> all) override {
        return change("set instances", [&] {
            instances.clear();
            for (const auto& instance : all) {
                CHECK(meshes.contains(instance.mesh));
                CHECK(instance.visible);
                instances[instance.id] = {.mesh = instance.mesh, .placement = instance.placement};
            }
        });
    }
    [[nodiscard]] Status removeInstance(rtx::scene::InstanceId id) override {
        return change("remove instance", [&] { CHECK(instances.erase(id) == 1); });
    }
    [[nodiscard]] Status setPlacement(rtx::scene::InstanceId id,
                                      const glm::mat4& placement) override {
        return change("place", [&] { instances.at(id).placement = placement; });
    }

    // What is drawn is what is in the scene.
    [[nodiscard]] bool matches(const rtx::scene::Scene& scene) const {
        if (scene.meshes().size() != meshes.size() ||
            static_cast<std::size_t>(std::ranges::count_if(
                scene.instances(), &rtx::scene::SceneInstance::visible)) != instances.size()) {
            return false;
        }
        for (const auto& mesh : scene.meshes()) {
            const auto found = meshes.find(mesh.id);
            if (found == meshes.end() || found->second.lock() != mesh.geometry) {
                return false;
            }
        }
        for (const auto& instance : scene.instances()) {
            if (!instance.visible) {
                CHECK_FALSE(instances.contains(instance.id));
                continue;
            }
            const auto found = instances.find(instance.id);
            if (found == instances.end() || found->second.mesh != instance.mesh ||
                found->second.placement != instance.placement) {
                return false;
            }
        }
        return true;
    }

    bool failing{false};
    std::string failingCall;  // only this one fails
    // Weak: the renderer copies the geometry and does not keep it.
    std::map<rtx::scene::MeshId, std::weak_ptr<const rtx::scene::Mesh>> meshes;
    std::map<rtx::scene::InstanceId, Instance> instances;
    std::vector<std::string> calls;

private:
    template <class F>
    Status change(const char* name, F apply) {
        if (failing || failingCall == name) {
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
