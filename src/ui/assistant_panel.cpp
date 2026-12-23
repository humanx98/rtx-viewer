#include "ui/assistant_panel.hpp"

#include <imgui.h>

#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace rtx::ui {

namespace {

using assistant::Assistant;
using speech::Language;
using speech::ModelDownload;
using speech::VoiceRecorder;

constexpr ImU32 kErrorColor = IM_COL32(255, 153, 102, 255);
constexpr ImU32 kRecordingColor = IM_COL32(191, 38, 38, 255);

constexpr std::array kLanguages = {
    std::pair{Language::Ukrainian, "Ukrainian"},
    std::pair{Language::English, "English"},
    std::pair{Language::Auto, "Detect automatically"},
};

[[nodiscard]] const char* languageName(Language wanted) {
    for (const auto& [language, name] : kLanguages) {
        if (language == wanted) {
            return name;
        }
    }
    return "";
}

void textDisabledWrapped(std::string_view text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::PushTextWrapPos(0.0F);
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

void textErrorWrapped(const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, kErrorColor);
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

// Adds waiting transcripts while the field is being edited: only the callback may change the text
// then.
int insertPending(ImGuiInputTextCallbackData* data) {
    auto& draft = *static_cast<assistant::Draft*>(data->UserData);
    for (assistant::PendingTranscript& transcript : draft.pending) {
        const std::string_view current{data->Buf, static_cast<std::size_t>(data->BufTextLen)};
        const std::string text = assistant::continuation(current, transcript.text);
        const bool cursorAtEnd = data->CursorPos == data->BufTextLen;
        const int cursor = data->CursorPos;
        data->InsertChars(data->BufTextLen, text.c_str());
        if (!cursorAtEnd) {
            data->CursorPos = cursor;  // the user is editing earlier text
        }
        draft.phrases.push_back(std::move(transcript.phrase));
    }
    draft.pending.clear();
    return 0;
}

void drawStatus(const Assistant& assistant) {
    const VoiceRecorder::Status status = assistant.recorderStatus();
    if (assistant.recording()) {
        if (status.state == VoiceRecorder::State::Recording) {
            ImGui::Text("Recording %.1f s", status.seconds);
            ImGui::SameLine();
            ImGui::ProgressBar(std::min(status.level, 1.0F), ImVec2(-1.0F, 0.0F), "");
            textDisabledWrapped(status.microphone);
        } else {
            ImGui::TextUnformatted("Starting microphone…");
        }
    }
    if (assistant.loadingModel()) {
        ImGui::TextUnformatted("Loading the speech model…");
    } else if (assistant.recognising() > 0) {
        ImGui::Text("Recognising speech… (%zu)", assistant.recognising());
    }
    const assistant::Notice& notice = assistant.notice();
    if (notice.error) {
        textErrorWrapped(notice.text);
    } else if (!notice.text.empty()) {
        textDisabledWrapped(notice.text);
    }
}

void drawDownload(Assistant& assistant) {
    const ModelDownload& download = assistant.download();
    if (download.state() == ModelDownload::State::Running) {
        const auto fraction = static_cast<float>(static_cast<double>(download.bytesDone()) /
                                                 static_cast<double>(download.bytesTotal()));
        ImGui::Text("Downloading %s", download.modelName().c_str());
        const std::string label = std::format("{} of {}", speech::formatSize(download.bytesDone()),
                                              speech::formatSize(download.bytesTotal()));
        ImGui::ProgressBar(fraction, ImVec2(-1.0F, 0.0F), label.c_str());
        if (ImGui::Button("Cancel")) {
            assistant.cancelDownload();
        }
        return;
    }
    if (download.state() == ModelDownload::State::Failed) {
        textErrorWrapped(download.error());
    }
    const speech::ModelInfo& model = assistant.models()[assistant.model()];
    if (model.installed || !model.downloadable) {
        return;
    }
    ImGui::TextWrapped("Voice input needs the speech model %s. It is downloaded once from %s.",
                       model.name.c_str(), std::string{speech::modelSource()}.c_str());
    const std::string label = std::format("Download ({})", speech::formatSize(model.bytes));
    if (ImGui::Button(label.c_str())) {
        assistant.startDownload();
    }
}

std::string modelLabel(const speech::ModelInfo& model) {
    std::string label = model.name;
    if (!model.note.empty()) {
        label += std::format(" ({})", model.note);
    }
    if (!model.installed) {
        label += std::format(" - not installed, {}", speech::formatSize(model.bytes));
    }
    return label;
}

void drawSettings(Assistant& assistant) {
    if (!ImGui::CollapsingHeader("Voice settings")) {
        return;
    }
    ImGui::BeginDisabled(assistant.busy());
    if (ImGui::BeginCombo("Model", assistant.models()[assistant.model()].name.c_str())) {
        if (ImGui::IsWindowAppearing()) {
            assistant.refreshModels();
        }
        for (std::size_t i = 0; i < assistant.models().size(); ++i) {
            if (ImGui::Selectable(modelLabel(assistant.models()[i]).c_str(),
                                  i == assistant.model())) {
                assistant.selectModel(i);
            }
        }
        ImGui::EndCombo();
    }
    const auto devices = assistant.devices();
    if (ImGui::BeginCombo("Device", devices[assistant.device()].name.c_str())) {
        for (std::size_t i = 0; i < devices.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));  // names may repeat
            if (ImGui::Selectable(devices[i].name.c_str(), i == assistant.device())) {
                assistant.selectDevice(i);
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (ImGui::BeginCombo("Language", languageName(assistant.language()))) {
        for (const auto& [language, name] : kLanguages) {
            if (ImGui::Selectable(name, language == assistant.language())) {
                assistant.selectLanguage(language);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    ImGui::Text("Vocabulary: %zu terms", assistant.termCount());
    textDisabledWrapped(assistant.vocabularyFile().string());
    if (!assistant.vocabularyProblem().empty()) {
        textErrorWrapped(assistant.vocabularyProblem());
    }
}

}  // namespace

void AssistantPanel::drawInput(Assistant& assistant) {
    assistant::Draft& draft = assistant.draft();
    if (focusInput_) {
        ImGui::SetKeyboardFocusHere();
        focusInput_ = false;
    }
    const ImVec2 size{-1.0F, (ImGui::GetTextLineHeight() * 4.0F) +
                                 (ImGui::GetStyle().FramePadding.y * 2.0F)};
    const bool enter = ImGui::InputTextMultiline(
        "##draft", &draft.text, size,
        ImGuiInputTextFlags_WordWrap | ImGuiInputTextFlags_EnterReturnsTrue |
            ImGuiInputTextFlags_CtrlEnterForNewLine | ImGuiInputTextFlags_CallbackAlways,
        &insertPending, &draft);
    if (!ImGui::IsItemActive()) {
        assistant::applyPending(draft);
    }
    if (enter) {
        assistant.send();
        focusInput_ = true;
    }
}

bool AssistantPanel::drawButtons(Assistant& assistant) {
    const float width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5F;
    ImGui::BeginDisabled(!assistant.canRecord());
    // Without keyboard navigation: no key may start a recording (spec FR-006).
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    const bool highlighted = assistant.recording();
    if (highlighted) {
        ImGui::PushStyleColor(ImGuiCol_Button, kRecordingColor);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kRecordingColor);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, kRecordingColor);
    }
    ImGui::Button(highlighted ? "Release to finish###talk" : "Hold to talk###talk",
                  ImVec2(width, 0.0F));
    const bool held = ImGui::IsItemActive();
    if (highlighted) {
        ImGui::PopStyleColor(3);
    }
    ImGui::PopItemFlag();
    ImGui::EndDisabled();
    if (!held && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", assistant.canRecord()
                                    ? "Hold the button while you speak. The text appears in the "
                                      "input field;\nyou can edit it before sending."
                                    : "Voice input needs a speech model");
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(assistant.draft().text.empty());
    if (ImGui::Button("Send", ImVec2(width, 0.0F))) {
        assistant.send();
        focusInput_ = true;
    }
    ImGui::EndDisabled();
    return held;
}

void AssistantPanel::draw(Assistant& assistant) {
    bool held = false;
    if (ImGui::Begin(kAssistantTitle, nullptr, ImGuiWindowFlags_NoCollapse)) {
        const float available = ImGui::GetContentRegionAvail().y;
        const float minimum = ImGui::GetTextLineHeightWithSpacing() * 3.0F;
        ImGui::BeginChild("##history", ImVec2(0.0F, std::max(minimum, available - footerHeight_)),
                          ImGuiChildFlags_Borders);
        const auto history = assistant.history();
        if (history.empty()) {
            textDisabledWrapped("Messages appear here. There are no replies yet.");
        }
        for (const assistant::Message& message : history) {
            ImGui::PushTextWrapPos(0.0F);
            ImGui::TextUnformatted(message.text.c_str());
            ImGui::PopTextWrapPos();
            for (const assistant::Phrase& phrase : message.phrases) {
                textDisabledWrapped(assistant::describe(phrase));
            }
            ImGui::Separator();
        }
        if (history.size() != shownMessages_) {
            shownMessages_ = history.size();
            ImGui::SetScrollHereY(1.0F);
        }
        ImGui::EndChild();

        const float footerStart = ImGui::GetCursorPosY();
        // Lines that come and go are above the input field, so that the buttons stay in place.
        drawStatus(assistant);
        drawDownload(assistant);
        drawInput(assistant);
        held = drawButtons(assistant);
        drawSettings(assistant);
        footerHeight_ = ImGui::GetCursorPosY() - footerStart + ImGui::GetStyle().ItemSpacing.y;
    }
    ImGui::End();

    if (wasHeld_ && !held) {
        focusInput_ = true;  // Enter then sends the recognised text
    }
    wasHeld_ = held;
    assistant.update(held);
}

}  // namespace rtx::ui
