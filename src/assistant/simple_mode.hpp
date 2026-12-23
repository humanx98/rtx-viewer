#pragma once

#include "language/language_model.hpp"
#include "operations/operation.hpp"
#include "scene/model_catalog.hpp"
#include "scene/scene.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Simple mode: what the language model is told about one message, and how its answer becomes
// operations (specs/011-language-model/contracts/simple-mode.md). Pure text and data.
namespace rtx::assistant {

// Longest message in characters.
inline constexpr std::size_t kLongestSentence = 1000;

struct SceneText {
    std::string text;
    bool complete{true};  // false: not all names fitted
};
// The names of the scene and of the models. Series such as cube_1 to cube_500 are shortened.
[[nodiscard]] SceneText describeNames(const scene::Scene& scene,
                                      std::span<const scene::ModelEntry> models);

// Instructions and message as the model gets them. The engine is left to the caller.
[[nodiscard]] language::Question makeQuestion(std::string_view names, std::string_view message);

// The model says that the message, or a part of it, cannot be done.
enum class Refusal : std::uint8_t { UnknownObject, Unsupported, Unclear };

using Understood = std::variant<std::vector<operations::Operation>, Refusal>;
// The error is a technical one: the answer does not follow the schema.
[[nodiscard]] std::expected<Understood, std::string> parseUnderstood(std::string_view answer);

// Whether the message has words that can mean "delete everything". The model sometimes answers so
// to "delete it" or "all right"; without such words its answer is not carried out.
[[nodiscard]] bool canMeanClear(std::string_view message);

}  // namespace rtx::assistant
