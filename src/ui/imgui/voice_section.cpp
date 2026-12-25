#include "ui/imgui/voice_section.hpp"

#include "ui/imgui/theme.hpp"
#include "ui/imgui/widgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <string_view>
#include <utility>
#include <vector>

namespace rtx::ui {

namespace {

using assistant::Assistant;
using core::FileDownload;
using language::LanguageSetup;
using speech::Language;

constexpr std::array kLanguages = {
    std::pair{Language::Ukrainian, "Ukrainian"},
    std::pair{Language::English, "English"},
    std::pair{Language::Auto, "Detect automatically"},
};
constexpr std::string_view kWhileAnswering = "Not while a message is being answered.";
constexpr std::string_view kWhileListening = "Not while speech is recorded or recognised.";

// "haiku" -> "Haiku"; full names stay.
[[nodiscard]] std::string claudeName(std::string name) {
    if (!name.empty() && !name.contains('-')) {
        name.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(name.front())));
    }
    return name;
}

void drawProgress(const FileDownload& download) {
    if (download.state() == FileDownload::State::Checking) {
        text(std::format("Checking {}\u2026", download.name()), Tone::Secondary, TextSize::Small);
        return;
    }
    text(std::format("Downloading {}", download.name()), Tone::Secondary, TextSize::Small);
    const auto fraction = static_cast<float>(static_cast<double>(download.bytesDone()) /
                                             static_cast<double>(download.bytesTotal()));
    progressBar(fraction, std::format("{} of {}", core::formatSize(download.bytesDone()),
                                      core::formatSize(download.bytesTotal())));
}

[[nodiscard]] std::string modelLabel(const auto& model) {
    std::string label = model.name;
    if (!model.note.empty()) {
        label += std::format(" ({})", model.note);
    }
    if (!model.installed) {
        label += std::format(" - not installed, {}", core::formatSize(model.bytes));
    }
    return label;
}

[[nodiscard]] std::vector<Choice> modelChoices(const auto& models) {
    std::vector<Choice> choices;
    for (const auto& model : models) {
        choices.push_back({.text = modelLabel(model)});
    }
    return choices;
}

[[nodiscard]] std::vector<Choice> deviceChoices(std::span<const core::ComputeDevice> devices) {
    std::vector<Choice> choices;
    for (const core::ComputeDevice& device : devices) {
        choices.push_back({.text = device.name});
    }
    return choices;
}

// Who answers, and where the messages go.
void drawAnswerer(const AssistantParts& parts) {
    assistant::Responder& responder = *parts.responder;
    const bool busy = parts.sentences->busy() || parts.claude->busy();
    constexpr std::array<std::string_view, 2> kNames{"Claude", "Local model"};
    sectionTitle("Who answers");
    const auto chosen =
        segments("answerer", kNames, responder.claude ? 0 : 1, ImGui::GetContentRegionAvail().x,
                 {.enabled = !busy, .hint = busy ? kWhileAnswering : ""});
    if (chosen == 0U) {
        responder.claude = true;
        parts.sentences->release();  // its video memory
    } else if (chosen == 1U) {
        responder.claude = false;
        parts.claude->close();
    }
    text(responder.claude
             ? "Messages, scene data and snapshots are sent to Anthropic. Claude Code runs with "
               "your own login and uses the limits of your plan."
             : "Messages stay on this computer.",
         Tone::Secondary, TextSize::Small);
}

void drawClaude(assistant::Responder& responder, assistant::ClaudeChat& claude) {
    const bool enabled = !claude.busy();
    const std::string_view why = enabled ? "" : kWhileAnswering;
    std::vector<Choice> models;
    models.reserve(responder.claudeModels.size());
    for (const std::string& model : responder.claudeModels) {
        models.push_back({.text = claudeName(model)});
    }
    if (const auto chosen = choiceList("Claude model", models, responder.claudeModel,
                                       {.enabled = enabled, .hint = why});
        chosen) {
        responder.claudeModel = *chosen;
    }
    const std::array buttons{
        RowButton{.label = "New conversation",
                  .options = {.enabled = enabled,
                              .hint = enabled ? "Claude forgets the earlier messages." : why}},
        RowButton{.label = "Check login",
                  .options = {.enabled = enabled,
                              .hint = enabled ? "With the next message, after you changed the "
                                                "login of Claude Code."
                                              : why}},
    };
    const auto clicked = buttonRow(buttons);
    if (clicked == 0U) {
        claude.newConversation();
    } else if (clicked == 1U) {
        claude.forgetLogin();
    }
    if (!claude.plan().empty()) {
        text(std::format("Plan: {}. Last answer: {}", claude.plan(), claude.answeredBy()),
             Tone::Secondary, TextSize::Small);
    }
}

void drawSpeech(Assistant& assistant) {
    const bool enabled = !assistant.busy();
    const Options options{.enabled = enabled, .hint = enabled ? "" : kWhileListening};
    // Files that were put into the folder appear by themselves while none is installed, and
    // otherwise when the choice is about to change.
    const auto model =
        choiceList("Speech model", modelChoices(assistant.models()), assistant.model(), options);
    if (model) {
        assistant.selectModel(*model);
    } else if (ImGui::IsItemClicked()) {
        assistant.refreshModels();
    }
    drawSpeechDownload(assistant);
    if (const auto device = choiceList("Speech device", deviceChoices(assistant.devices()),
                                       assistant.device(), options);
        device) {
        assistant.selectDevice(*device);
    }
    std::vector<Choice> languages;
    std::size_t present = 0;
    for (const auto& [language, name] : kLanguages) {
        if (language == assistant.language()) {
            present = languages.size();
        }
        languages.push_back({.text = name});
    }
    if (const auto language = choiceList("Speech language", languages, present, options);
        language) {
        assistant.selectLanguage(kLanguages.at(*language).first);
    }
    if (toggle("Send speech at once", assistant.sendsSpeechAtOnce(),
               {.hint = "The recognised text is sent when you release the microphone button. What "
                        "is in the input field stays there."})) {
        assistant.sendSpeechAtOnce(!assistant.sendsSpeechAtOnce());
    }
    text(std::format("Vocabulary: {} terms", assistant.termCount()), Tone::Secondary,
         TextSize::Small);
    hint(assistant.vocabularyFile().string());
    if (!assistant.vocabularyProblem().empty()) {
        text(assistant.vocabularyProblem(), Tone::Error, TextSize::Small);
    }
}

void drawOtherSessions(mcp::ExternalAccess& external) {
    sectionTitle("Other Claude Code sessions");
    if (toggle("May look at this scene", external.enabled(),
               {.hint =
                    "Questions about scene, camera and settings, and pictures. Offers the scene "
                    "as an MCP server, on this computer only."})) {
        external.setEnabled(!external.enabled());
    }
    if (toggle("May change this scene", external.mayChange(),
               {.hint = "Includes looking at it. Off at every start."})) {
        external.setMayChange(!external.mayChange());
    }
    if (!external.problem().empty()) {
        text(external.problem(), Tone::Error, TextSize::Small);
    }
    const bool enabled = external.enabled();
    if (button("Copy the command", ImGui::GetContentRegionAvail().x,
               {.enabled = enabled,
                .hint = enabled ? "Run it once in a terminal. It contains the key: do not share it."
                                : "Allow other sessions to look at this scene first."})) {
        ImGui::SetClipboardText(external.command().c_str());
    }
    if (enabled) {
        text(external.address(), Tone::Secondary, TextSize::Small);
    }
}

void drawLocalModel(LanguageSetup& setup, assistant::SentenceChat& sentences) {
    const bool enabled = !sentences.busy() && !setup.busy();
    const std::string_view why =
        setup.busy() ? std::string_view{"Not while something is downloaded."} : kWhileAnswering;
    const Options options{.enabled = enabled, .hint = enabled ? std::string_view{} : why};
    const auto model =
        choiceList("Local model", modelChoices(setup.models()), setup.model(), options);
    if (model) {
        setup.selectModel(*model);
        sentences.release();
    } else if (ImGui::IsItemClicked()) {
        setup.refresh();
    }
    if (const auto device = choiceList("Local model device", deviceChoices(setup.devices()),
                                       setup.device(), options);
        device) {
        setup.selectDevice(*device);
        sentences.release();
    }
    if (sentences.loadedOn().empty()) {
        text("Not in memory; the next message to it loads it.", Tone::Secondary, TextSize::Small);
        return;
    }
    text(std::format("In memory: {}", sentences.loadedOn()), Tone::Secondary, TextSize::Small);
    if (button("Free the memory", ImGui::GetContentRegionAvail().x, options)) {
        sentences.release();
    }
}

}  // namespace

std::string answererName(const AssistantParts& parts) {
    if (parts.responder->claude) {
        return "Claude " + claudeName(parts.responder->model());
    }
    return parts.setup->models()[parts.setup->model()].name;
}

void drawSpeechDownload(Assistant& assistant) {
    ImGui::PushID("speech-download");
    const FileDownload& download = assistant.download();
    const speech::ModelInfo& model = assistant.models()[assistant.model()];
    if (download.busy()) {
        drawProgress(download);
        if (button("Cancel", ImGui::GetContentRegionAvail().x)) {
            assistant.cancelDownload();
        }
    } else {
        if (download.state() == FileDownload::State::Failed) {
            text(download.error(), Tone::Error, TextSize::Small);
        }
        if (!model.installed && model.downloadable) {
            text(std::format("Voice input needs the speech model {}. It is downloaded once from "
                             "{}.",
                             model.name, speech::modelSource()),
                 Tone::Secondary, TextSize::Small);
            if (button(std::format("Download ({})##speech", core::formatSize(model.bytes)),
                       ImGui::GetContentRegionAvail().x)) {
                assistant.startDownload();
            }
        }
    }
    ImGui::PopID();
}

void drawModelDownload(LanguageSetup& setup) {
    ImGui::PushID("model-download");
    if (setup.busy()) {
        if (setup.state() == LanguageSetup::State::Unpacking) {
            text("Unpacking llama.cpp\u2026", Tone::Secondary, TextSize::Small);
        } else {
            drawProgress(setup.download());
        }
        if (button("Cancel", ImGui::GetContentRegionAvail().x)) {
            setup.cancel();
        }
    } else {
        if (setup.state() == LanguageSetup::State::Failed) {
            text(setup.error(), Tone::Error, TextSize::Small);
        }
        if (const auto missing = setup.missing(); !missing.empty()) {
            std::string what = "Sentences without / need a language model on this computer. "
                               "Downloaded once:";
            std::uintmax_t bytes = 0;
            for (const core::RemoteFile& file : missing) {
                what += std::format("\n{} from {}", file.name, file.source);
                bytes += file.bytes;
            }
            text(what, Tone::Secondary, TextSize::Small);
            if (button(std::format("Download ({})##model", core::formatSize(bytes)),
                       ImGui::GetContentRegionAvail().x)) {
                setup.install();
            }
        }
    }
    ImGui::PopID();
}

void drawVoiceSection(const AssistantParts& parts) {
    drawAnswerer(parts);
    drawClaude(*parts.responder, *parts.claude);
    drawSpeech(*parts.assistant);
    groupGap();
    drawOtherSessions(*parts.external);
    groupGap();
    drawLocalModel(*parts.setup, *parts.sentences);
    if (!parts.responder->claude) {
        drawModelDownload(*parts.setup);
    }
}

}  // namespace rtx::ui
