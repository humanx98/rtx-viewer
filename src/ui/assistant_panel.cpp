#include "ui/assistant_panel.hpp"

#include <imgui.h>

#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace rtx::ui {

namespace {

using assistant::Assistant;
using assistant::ClaudeChat;
using assistant::Responder;
using assistant::SentenceChat;
using core::FileDownload;
using language::LanguageSetup;
using speech::Language;
using speech::VoiceRecorder;

constexpr ImU32 kErrorColor = IM_COL32(255, 153, 102, 255);
constexpr ImU32 kReplyColor = IM_COL32(153, 204, 255, 255);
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

// Numbers line up at the right, the other cells at the left.
[[nodiscard]] bool isNumber(std::string_view text) {
    return !text.empty() && text.find_first_not_of("+-.0123456789e") == std::string_view::npos;
}

void drawTable(const assistant::Table& table) {
    constexpr ImGuiTableFlags kFlags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX |
                                       ImGuiTableFlags_NoSavedSettings |
                                       ImGuiTableFlags_NoHostExtendY;
    // A table that scrolls sideways needs its height: rows and, when it is wide, the scrollbar.
    const auto rows = static_cast<float>(table.rows());
    const float height =
        (rows * (ImGui::GetTextLineHeight() + (ImGui::GetStyle().CellPadding.y * 2.0F))) +
        ImGui::GetStyle().ScrollbarSize;
    if (!ImGui::BeginTable("##table", static_cast<int>(table.columns), kFlags,
                           ImVec2(0.0F, height))) {
        return;
    }
    for (std::size_t i = 0; i < table.cells.size(); ++i) {
        ImGui::TableNextColumn();
        const std::string& cell = table.cells[i];
        if (isNumber(cell)) {
            const float space = ImGui::GetContentRegionAvail().x;
            const float width = ImGui::CalcTextSize(cell.c_str()).x;
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0F, space - width));
        }
        if (table.header && i < table.columns) {
            ImGui::TextDisabled("%s", cell.c_str());
        } else {
            ImGui::TextUnformatted(cell.c_str());
        }
    }
    ImGui::EndTable();
}

void drawMessage(const assistant::Message& message) {
    ImGui::PushTextWrapPos(0.0F);
    ImGui::TextUnformatted(message.text.c_str());
    ImGui::PopTextWrapPos();
    for (const assistant::Phrase& phrase : message.phrases) {
        textDisabledWrapped(assistant::describe(phrase));
    }
}

// Answers are indented below the command.
void drawReply(const assistant::Reply& reply) {
    ImGui::Indent();
    for (std::size_t i = 0; i < reply.blocks.size(); ++i) {
        if (const auto* text = std::get_if<std::string>(&reply.blocks[i]); text != nullptr) {
            if (reply.error) {
                textErrorWrapped(*text);
            } else {
                ImGui::PushStyleColor(ImGuiCol_Text, kReplyColor);
                ImGui::TextWrapped("%s", text->c_str());
                ImGui::PopStyleColor();
            }
        } else {
            ImGui::PushID(static_cast<int>(i));
            ImGui::PushStyleColor(ImGuiCol_Text, kReplyColor);
            drawTable(std::get<assistant::Table>(reply.blocks[i]));
            ImGui::PopStyleColor();
            ImGui::PopID();
        }
    }
    ImGui::Unindent();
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

void drawProgress(const FileDownload& download) {
    if (download.state() == FileDownload::State::Checking) {
        ImGui::Text("Checking %s…", download.name().c_str());
        return;
    }
    const auto fraction = static_cast<float>(static_cast<double>(download.bytesDone()) /
                                             static_cast<double>(download.bytesTotal()));
    ImGui::Text("Downloading %s", download.name().c_str());
    const std::string label = std::format("{} of {}", core::formatSize(download.bytesDone()),
                                          core::formatSize(download.bytesTotal()));
    ImGui::ProgressBar(fraction, ImVec2(-1.0F, 0.0F), label.c_str());
}

void drawSentenceStatus(SentenceChat& sentences) {
    const char* what = nullptr;
    switch (sentences.state()) {
    case SentenceChat::State::Idle:
        break;
    case SentenceChat::State::Waiting:
        what = "Waiting for earlier commands…";
        break;
    case SentenceChat::State::Loading:
        what = "Loading the language model…";
        break;
    case SentenceChat::State::Thinking:
        what = "Thinking…";
        break;
    case SentenceChat::State::Running:
        ImGui::TextUnformatted("Changing the scene…");
        return;
    }
    if (what != nullptr) {
        ImGui::Text("%s %.0f s", what, sentences.seconds());
        ImGui::SameLine();
        if (ImGui::SmallButton("Stop")) {
            sentences.stop();
        }
    }
    if (!sentences.fallbackReason().empty()) {
        textErrorWrapped(std::format("The language model runs on the CPU, which is much slower: {}",
                                     sentences.fallbackReason()));
    }
}

void drawClaudeStatus(ClaudeChat& claude) {
    const char* what = nullptr;
    switch (claude.state()) {
    case ClaudeChat::State::Idle:
        return;
    case ClaudeChat::State::Waiting:
        what = "Waiting for earlier commands…";
        break;
    case ClaudeChat::State::Starting:
        what = "Starting Claude…";
        break;
    case ClaudeChat::State::Thinking:
        what =
            claude.retrying() ? "Claude cannot be reached, trying again…" : "Claude is thinking…";
        break;
    case ClaudeChat::State::Working:
        what = "Claude is working in the scene…";
        break;
    }
    ImGui::Text("%s %.0f s", what, claude.seconds());
    ImGui::SameLine();
    if (ImGui::SmallButton("Stop")) {
        claude.stop();
    }
}

// Who answers, and where the messages go.
void drawResponder(const AssistantParts& parts) {
    Responder& responder = *parts.responder;
    ImGui::BeginDisabled(parts.sentences->busy() || parts.claude->busy());
    if (ImGui::RadioButton("Local model", !responder.claude) && responder.claude) {
        responder.claude = false;
        parts.claude->close();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Claude", responder.claude) && !responder.claude) {
        responder.claude = true;
        parts.sentences->release();  // its video memory
    }
    ImGui::EndDisabled();
    if (!responder.claude) {
        textDisabledWrapped("Messages stay on this computer.");
        return;
    }
    textDisabledWrapped(
        "Messages, scene data and snapshots are sent to Anthropic. Claude Code runs "
        "with your own login and uses the limits of your plan.");
    if (!parts.claude->plan().empty()) {
        textDisabledWrapped(std::format("Plan: {}. Last answer: {}", parts.claude->plan(),
                                        parts.claude->answeredBy()));
    }
}

void drawInstallation(LanguageSetup& setup) {
    if (setup.busy()) {
        ImGui::PushID("installation");
        if (setup.state() == LanguageSetup::State::Unpacking) {
            ImGui::TextUnformatted("Unpacking llama.cpp…");
        } else {
            drawProgress(setup.download());
        }
        if (ImGui::Button("Cancel")) {
            setup.cancel();
        }
        ImGui::PopID();
        return;
    }
    if (setup.state() == LanguageSetup::State::Failed) {
        textErrorWrapped(setup.error());
    }
    const auto missing = setup.missing();
    if (missing.empty()) {
        return;
    }
    std::string text =
        "Sentences without / need a language model on this computer. Downloaded once:";
    std::uintmax_t bytes = 0;
    for (const core::RemoteFile& file : missing) {
        text += std::format("\n{} from {}", file.name, file.source);
        bytes += file.bytes;
    }
    ImGui::TextWrapped("%s", text.c_str());
    const std::string label = std::format("Download ({})###install", core::formatSize(bytes));
    if (ImGui::Button(label.c_str())) {
        setup.install();
    }
}

void drawDownload(Assistant& assistant) {
    const FileDownload& download = assistant.download();
    if (download.busy()) {
        drawProgress(download);
        if (ImGui::Button("Cancel")) {
            assistant.cancelDownload();
        }
        return;
    }
    if (download.state() == FileDownload::State::Failed) {
        textErrorWrapped(download.error());
    }
    const speech::ModelInfo& model = assistant.models()[assistant.model()];
    if (model.installed || !model.downloadable) {
        return;
    }
    ImGui::TextWrapped("Voice input needs the speech model %s. It is downloaded once from %s.",
                       model.name.c_str(), std::string{speech::modelSource()}.c_str());
    const std::string label = std::format("Download ({})", core::formatSize(model.bytes));
    if (ImGui::Button(label.c_str())) {
        assistant.startDownload();
    }
}

std::string modelLabel(const auto& model) {
    std::string label = model.name;
    if (!model.note.empty()) {
        label += std::format(" ({})", model.note);
    }
    if (!model.installed) {
        label += std::format(" - not installed, {}", core::formatSize(model.bytes));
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

void drawLanguageSettings(LanguageSetup& setup, SentenceChat& sentences) {
    if (!ImGui::CollapsingHeader("Language model settings")) {
        return;
    }
    ImGui::PushID("language");
    ImGui::BeginDisabled(sentences.busy() || setup.busy());
    if (ImGui::BeginCombo("Model", setup.models()[setup.model()].name.c_str())) {
        if (ImGui::IsWindowAppearing()) {
            setup.refresh();
        }
        for (std::size_t i = 0; i < setup.models().size(); ++i) {
            if (ImGui::Selectable(modelLabel(setup.models()[i]).c_str(), i == setup.model())) {
                setup.selectModel(i);
                sentences.release();
            }
        }
        ImGui::EndCombo();
    }
    const auto devices = setup.devices();
    if (ImGui::BeginCombo("Device", devices[setup.device()].name.c_str())) {
        for (std::size_t i = 0; i < devices.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));  // names may repeat
            if (ImGui::Selectable(devices[i].name.c_str(), i == setup.device())) {
                setup.selectDevice(i);
                sentences.release();
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (sentences.loadedOn().empty()) {
        textDisabledWrapped("Not in memory; the next sentence loads it.");
    } else {
        textDisabledWrapped(std::format("In memory: {}", sentences.loadedOn()));
        if (ImGui::Button("Free the memory")) {
            sentences.release();
        }
    }
    ImGui::EndDisabled();
    ImGui::PopID();
}

void drawClaudeSettings(Responder& responder, ClaudeChat& claude) {
    if (!ImGui::CollapsingHeader("Claude settings")) {
        return;
    }
    ImGui::PushID("claude");
    ImGui::BeginDisabled(claude.busy());
    if (ImGui::BeginCombo("Model", responder.model().c_str())) {
        for (std::size_t i = 0; i < responder.claudeModels.size(); ++i) {
            if (ImGui::Selectable(responder.claudeModels[i].c_str(), i == responder.claudeModel)) {
                responder.claudeModel = i;
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::Button("New conversation")) {
        claude.newConversation();
    }
    ImGui::SetItemTooltip("Claude forgets the earlier messages");
    ImGui::SameLine();
    if (ImGui::Button("Check the login again")) {
        claude.forgetLogin();
    }
    ImGui::SetItemTooltip("With the next message, after you changed the login of Claude Code");
    ImGui::EndDisabled();
    ImGui::PopID();
}

void drawExternalAccess(mcp::ExternalAccess& external) {
    if (!ImGui::CollapsingHeader("Other Claude Code sessions")) {
        return;
    }
    bool enabled = external.enabled();
    if (ImGui::Checkbox("May look at this scene", &enabled)) {
        external.setEnabled(enabled);
    }
    ImGui::SetItemTooltip("Questions about scene, camera and settings, and pictures");
    bool mayChange = external.mayChange();
    if (ImGui::Checkbox("May change this scene", &mayChange)) {
        external.setMayChange(mayChange);
    }
    if (!external.problem().empty()) {
        textErrorWrapped(external.problem());
    }
    if (!external.enabled()) {
        textDisabledWrapped("Offers the scene as an MCP server, on this computer only.");
        return;
    }
    textDisabledWrapped(external.address());
    if (ImGui::Button("Copy the command")) {
        ImGui::SetClipboardText(external.command().c_str());
    }
    ImGui::SetItemTooltip("Run it once in a terminal. It contains the key: do not share it.");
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
        const char* text = "Voice input needs a speech model";
        if (assistant.canRecord()) {
            text = assistant.sendsSpeechAtOnce()
                       ? "Hold the button while you speak. The text is sent when you release it."
                       : "Hold the button while you speak. The text appears in the input field;\n"
                         "you can edit it before sending.";
        }
        ImGui::SetTooltip("%s", text);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(assistant.draft().text.empty());
    if (ImGui::Button("Send", ImVec2(width, 0.0F))) {
        assistant.send();
        focusInput_ = true;
    }
    ImGui::EndDisabled();
    bool atOnce = assistant.sendsSpeechAtOnce();
    if (ImGui::Checkbox("Send speech at once", &atOnce)) {
        assistant.sendSpeechAtOnce(atOnce);
    }
    ImGui::SetItemTooltip("The recognised text is sent when you release the microphone button.\n"
                          "What is in the input field stays there.");
    return held;
}

void AssistantPanel::draw(const AssistantParts& parts) {
    Assistant& assistant = *parts.assistant;
    bool held = false;
    if (ImGui::Begin(kAssistantTitle, nullptr, ImGuiWindowFlags_NoCollapse)) {
        const float available = ImGui::GetContentRegionAvail().y;
        const float minimum = ImGui::GetTextLineHeightWithSpacing() * 3.0F;
        ImGui::BeginChild("##history", ImVec2(0.0F, std::max(minimum, available - footerHeight_)),
                          ImGuiChildFlags_Borders);
        const auto history = assistant.history();
        if (history.empty()) {
            textDisabledWrapped("Say or write what should happen to the scene, for example "
                                "\u201cДодай чайник і підніми його на 0,5\u201d. The local model "
                                "understands every message on its own; Claude remembers the "
                                "conversation. /help shows the commands that work without both.");
        }
        for (std::size_t i = 0; i < history.size(); ++i) {
            if (const auto* message = std::get_if<assistant::Message>(&history[i]);
                message != nullptr) {
                if (i > 0) {
                    ImGui::Separator();
                }
                drawMessage(*message);
            } else {
                ImGui::PushID(static_cast<int>(i));
                drawReply(std::get<assistant::Reply>(history[i]));
                ImGui::PopID();
            }
        }
        const std::string& writing = parts.claude->text();
        if (!writing.empty()) {
            ImGui::Indent();
            textDisabledWrapped(writing);
            ImGui::Unindent();
        }
        if (history.size() != shownMessages_ || writing.size() != shownText_) {
            shownMessages_ = history.size();
            shownText_ = writing.size();
            ImGui::SetScrollHereY(1.0F);
        }
        ImGui::EndChild();

        const float footerStart = ImGui::GetCursorPosY();
        // Lines that come and go are above the input field, so that the buttons stay in place.
        drawStatus(assistant);
        drawSentenceStatus(*parts.sentences);
        drawClaudeStatus(*parts.claude);
        drawDownload(assistant);
        if (!parts.responder->claude) {
            drawInstallation(*parts.setup);
        }
        drawInput(assistant);
        held = drawButtons(assistant);
        drawResponder(parts);
        drawSettings(assistant);
        drawLanguageSettings(*parts.setup, *parts.sentences);
        drawClaudeSettings(*parts.responder, *parts.claude);
        drawExternalAccess(*parts.external);
        footerHeight_ = ImGui::GetCursorPosY() - footerStart + ImGui::GetStyle().ItemSpacing.y;
    }
    ImGui::End();

    if (wasHeld_ && !held) {
        focusInput_ = true;  // Enter then sends the recognised text
    }
    // The mouse button also counts as released when another window comes to the front.
    focusLost_ = ImGui::GetIO().AppFocusLost || (focusLost_ && wasHeld_);
    wasHeld_ = held;
    assistant.update(held, focusLost_);
}

}  // namespace rtx::ui
