#include "ui/imgui/chat_panel.hpp"

#include "assistant/reply.hpp"
#include "ui/appearance.hpp"
#include "ui/chat_view.hpp"
#include "ui/imgui/theme.hpp"
#include "ui/imgui/voice_section.hpp"
#include "ui/imgui/widgets.hpp"

#include <imgui.h>

#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace rtx::ui {

namespace {

using assistant::Assistant;
using assistant::ClaudeChat;
using assistant::SentenceChat;
using speech::VoiceRecorder;

constexpr float kLeastLines = 2.0F;
constexpr float kMostLines = 6.0F;
constexpr float kInputPadding = 8.0F;
constexpr std::string_view kSentToAnthropic =
    "Messages, scene data and snapshots are sent to Anthropic.";
constexpr std::string_view kStaysHere = "Messages stay on this computer.";

[[nodiscard]] ImU32 packed(Color color) {
    return IM_COL32(color.r, color.g, color.b, 255);
}

// Numbers line up at the right, the other cells at the left.
[[nodiscard]] bool isNumber(std::string_view text) {
    return !text.empty() && text.find_first_not_of("+-.0123456789e") == std::string_view::npos;
}

void drawTable(const assistant::Table& table) {
    constexpr ImGuiTableFlags kFlags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX |
                                       ImGuiTableFlags_NoSavedSettings |
                                       ImGuiTableFlags_NoHostExtendY;
    ImGui::PushFont(nullptr, length::kSmallFont);
    // A table that scrolls sideways needs its height: rows and, when it is wide, the scrollbar.
    const auto rows = static_cast<float>(table.rows());
    const float height =
        (rows * (ImGui::GetTextLineHeight() + (ImGui::GetStyle().CellPadding.y * 2.0F))) +
        ImGui::GetStyle().ScrollbarSize;
    if (ImGui::BeginTable("##table", static_cast<int>(table.columns), kFlags,
                          ImVec2{0.0F, height})) {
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
    ImGui::PopFont();
}

void drawBlocks(const assistant::Reply& reply) {
    const Tone usual = reply.detail ? Tone::Secondary : Tone::Normal;
    const Tone tone = reply.error ? Tone::Error : usual;
    for (std::size_t i = 0; i < reply.blocks.size(); ++i) {
        if (const auto* block = std::get_if<std::string>(&reply.blocks[i]); block != nullptr) {
            text(*block, tone, reply.detail ? TextSize::Small : TextSize::Normal);
        } else {
            ImGui::PushID(static_cast<int>(i));
            drawTable(std::get<assistant::Table>(reply.blocks[i]));
            ImGui::PopID();
        }
    }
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

// What is going on, with the time and a button to stop it. Returns whether that was clicked.
[[nodiscard]] bool drawWork(std::string_view what, double seconds) {
    const float width = buttonWidth("Stop", true);
    lineLabel(std::format("{} {:.0f} s", what, seconds), Tone::Secondary,
              ImGui::GetContentRegionAvail().x - width - px(length::kGap), TextSize::Small);
    ImGui::SameLine(0.0F, px(length::kGap));
    return button("Stop", width, {.small = true});
}

void drawSpeechStatus(const Assistant& assistant) {
    if (assistant.recording()) {
        const VoiceRecorder::Status status = assistant.recorderStatus();
        text(status.state == VoiceRecorder::State::Recording
                 ? std::format("Recording: {}", status.microphone)
                 : "Starting the microphone\u2026",
             Tone::Secondary, TextSize::Small);
    }
    if (assistant.loadingModel()) {
        text("Loading the speech model\u2026", Tone::Secondary, TextSize::Small);
    } else if (assistant.recognising() > 0) {
        text(std::format("Recognising speech\u2026 ({})", assistant.recognising()), Tone::Secondary,
             TextSize::Small);
    }
    const assistant::Notice& notice = assistant.notice();
    if (!notice.text.empty()) {
        text(notice.text, notice.error ? Tone::Error : Tone::Secondary, TextSize::Small);
    }
}

void drawSentenceStatus(SentenceChat& sentences) {
    std::string_view what;
    switch (sentences.state()) {
    case SentenceChat::State::Idle:
        break;
    case SentenceChat::State::Waiting:
        what = "Waiting for commands\u2026";
        break;
    case SentenceChat::State::Loading:
        what = "Loading the model\u2026";
        break;
    case SentenceChat::State::Thinking:
        what = "The model is working\u2026";
        break;
    case SentenceChat::State::Running:
        text("Changing the scene\u2026", Tone::Secondary, TextSize::Small);
        break;
    }
    if (!what.empty() && drawWork(what, sentences.seconds())) {
        sentences.stop();
    }
    if (!sentences.fallbackReason().empty()) {
        text(std::format("The language model runs on the CPU, which is much slower: {}",
                         sentences.fallbackReason()),
             Tone::Error, TextSize::Small);
    }
}

void drawClaudeStatus(ClaudeChat& claude) {
    std::string_view what = "Claude is working\u2026";
    switch (claude.state()) {
    case ClaudeChat::State::Idle:
        return;
    case ClaudeChat::State::Waiting:
        what = "Waiting for commands\u2026";
        break;
    case ClaudeChat::State::Starting:
        what = "Starting Claude\u2026";
        break;
    case ClaudeChat::State::Thinking:
    case ClaudeChat::State::Working:
        if (claude.retrying()) {
            what = "No connection, retrying\u2026";
        }
        break;
    }
    if (drawWork(what, claude.seconds())) {
        claude.stop();
    }
}

// What comes and goes between the conversation and the input field.
void drawStatus(const AssistantParts& parts) {
    drawSpeechStatus(*parts.assistant);
    drawSentenceStatus(*parts.sentences);
    drawClaudeStatus(*parts.claude);
    drawSpeechDownload(*parts.assistant);
    if (!parts.responder->claude) {
        drawModelDownload(*parts.setup);
    }
}

void drawEmptyChat(const AssistantParts& parts) {
    text("Say or write what should happen to the scene, for example \u201cДодай чайник і підніми "
         "його на 0,5\u201d.",
         Tone::Secondary);
    text("/help shows the commands that work without Claude and without a model.", Tone::Secondary);
    text(parts.responder->claude ? kSentToAnthropic : kStaysHere, Tone::Secondary, TextSize::Small);
}

[[nodiscard]] std::string_view microphoneHint(const Assistant& assistant) {
    if (!assistant.canRecord()) {
        return "Voice input needs a speech model.";
    }
    return assistant.sendsSpeechAtOnce()
               ? "Hold the button while you speak. The text is sent when you release it."
               : "Hold the button while you speak. The text appears in the input field; you can "
                 "edit it before sending.";
}

}  // namespace

void ChatPanel::drawCopyButton(std::size_t index, const std::string& text) {
    const double now = ImGui::GetTime();
    const bool done = copied_ == index && now < copiedUntil_;
    if (iconButton("##copy", done ? Icon::Check : Icon::Copy, 22.0F,
                   {.hint = done ? "Copied" : "Copy", .look = Look::Quiet})) {
        constexpr double kShown = 1.5;
        ImGui::SetClipboardText(text.c_str());
        copied_ = index;
        copiedUntil_ = now + kShown;
    }
}

void ChatPanel::drawMessage(const assistant::Message& message, std::size_t index) {
    const float available = ImGui::GetContentRegionAvail().x;
    const float copy = px(22.0F);
    const ImVec2 padding{px(10.0F), px(7.0F)};
    const float most = available - copy - px(4.0F) - (2.0F * padding.x);
    const ImVec2 size =
        ImGui::CalcTextSize(message.text.c_str(), nullptr, false, std::max(1.0F, most));
    const float width = std::ceil(size.x) + (2.0F * padding.x);
    const float height = size.y + (2.0F * padding.y);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 bubble{origin.x + available - width, origin.y};

    if (ImGui::IsWindowHovered() &&
        ImGui::IsMouseHoveringRect(origin, {origin.x + available, origin.y + height})) {
        ImGui::SetCursorScreenPos({bubble.x - copy - px(4.0F), origin.y + px(4.0F)});
        drawCopyButton(index, message.text);
    }
    ImDrawList& list = *ImGui::GetWindowDrawList();
    list.AddRectFilled(bubble, {bubble.x + width, bubble.y + height}, packed(graphite::kControl),
                       px(length::kPanelRadius));
    list.AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                 {bubble.x + padding.x, bubble.y + padding.y}, packed(graphite::kText),
                 message.text.c_str(), nullptr, std::max(1.0F, most));
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({available, height});

    if (!message.phrases.empty()) {
        double seconds = 0.0;
        std::string details;
        for (const assistant::Phrase& phrase : message.phrases) {
            seconds += phrase.audioSeconds;
            details += (details.empty() ? "" : "\n") + assistant::describe(phrase);
        }
        const std::string line = std::format("Spoken, {:.1f} s", seconds);
        const float space = available - textWidth(line, TextSize::Small);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0F, std::floor(space)));
        text(line, Tone::Secondary, TextSize::Small);
        hint(details);
    }
}

void ChatPanel::drawReplyLine(const assistant::Reply& reply, std::size_t index,
                              const UiState& state, const std::vector<std::size_t>& details,
                              UiActions& actions) {
    const float gap = px(4.0F);
    const bool changed = reply.changes && reply.changes->count > 0;
    if (changed) {
        lineIcon(Icon::Check);
        ImGui::SameLine(0.0F, gap);
        lineLabel(describe(*reply.changes), Tone::Secondary, 0.0F, TextSize::Small);
        ImGui::SameLine(0.0F, gap);
    } else if (!details.empty()) {
        lineLabel("Details", Tone::Secondary, 0.0F, TextSize::Small);
        ImGui::SameLine(0.0F, gap);
    }
    if (!details.empty()) {
        const bool open = openDetails_.contains(index);
        if (iconButton("##details", open ? Icon::ChevronDown : Icon::ChevronRight, 22.0F,
                       {.hint = open ? "Hide what was done" : "Show what was done",
                        .look = Look::Quiet})) {
            if (open) {
                openDetails_.erase(index);
            } else {
                openDetails_.insert(index);
            }
        }
        ImGui::SameLine(0.0F, gap);
    }
    if (changed && !reply.changes->undone) {
        const std::string busy = state.busyReason();
        const bool possible = canTakeBack(*reply.changes, state.newestChange);
        std::string why = "Takes back what this message has changed.";
        if (!busy.empty()) {
            why = busy;
        } else if (reply.changes->mark == 0) {
            why = "One undo does not take back all of this.";
        } else if (!possible) {
            why = "Something else was changed after it, or it was taken back already.";
        }
        if (button("Undo", 0.0F,
                   {.enabled = possible && busy.empty(), .hint = why, .small = true})) {
            actions.operation = operations::Undo{.only = reply.changes->mark};
        }
        ImGui::SameLine(0.0F, gap);
    }
    drawCopyButton(index, copyText(reply));
}

void ChatPanel::drawReply(const assistant::Reply& reply, std::size_t index, const UiState& state,
                          std::span<const assistant::ChatEntry> history, UiActions& actions) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{px(length::kGap), px(5.0F)});
    drawBlocks(reply);
    if (!reply.detail) {
        const std::vector<std::size_t> details = foldedUnder(history, index);
        drawReplyLine(reply, index, state, details, actions);
        if (openDetails_.contains(index)) {
            for (const std::size_t detail : details) {
                ImGui::PushID(static_cast<int>(detail));
                drawBlocks(std::get<assistant::Reply>(history[detail]));
                ImGui::PopID();
            }
        }
    }
    ImGui::PopStyleVar();
}

void ChatPanel::drawHistory(const UiState& state, const AssistantParts& parts, UiActions& actions) {
    const auto history = parts.assistant->history();
    const std::string& writing = parts.claude->text();
    if (history.empty()) {
        drawEmptyChat(parts);
    }
    const float width = ImGui::GetContentRegionAvail().x;
    if (width != rowWidth_) {
        rowHeights_.clear();
        rowWidth_ = width;
    }
    rowHeights_.resize(history.size(), 0.0F);
    // The user has not scrolled away from the end.
    const bool atEnd = ImGui::GetScrollY() >= lastScrollMax_ - 1.0F;

    const float top = ImGui::GetScrollY();
    const float bottom = top + ImGui::GetWindowHeight();
    for (std::size_t i = 0; i < history.size(); ++i) {
        if (isFolded(history, i)) {
            continue;
        }
        const float start = ImGui::GetCursorPosY();
        float& height = rowHeights_[i];
        if (height > 0.0F && (start + height < top || start > bottom)) {
            ImGui::Dummy({1.0F, height});
            continue;
        }
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginGroup();
        if (const auto* message = std::get_if<assistant::Message>(&history[i]);
            message != nullptr) {
            drawMessage(*message, i);
        } else {
            drawReply(std::get<assistant::Reply>(history[i]), i, state, history, actions);
        }
        ImGui::EndGroup();
        ImGui::PopID();
        height = ImGui::GetItemRectSize().y;
    }
    if (!writing.empty()) {
        text(writing);
    }
    if (atEnd || history.size() != shownEntries_) {
        ImGui::SetScrollHereY(1.0F);
    }
    shownEntries_ = history.size();
    lastScrollMax_ = ImGui::GetScrollMaxY();
}

bool ChatPanel::drawInput(const AssistantParts& parts, float height, float lines) {
    Assistant& assistant = *parts.assistant;
    assistant::Draft& draft = assistant.draft();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float padding = px(kInputPadding);
    const float line = ImGui::GetStyle().FrameBorderSize;
    ImDrawList& list = *ImGui::GetWindowDrawList();
    const ImVec2 end{origin.x + width, origin.y + height};
    list.AddRectFilled(origin, end, packed(graphite::kControl), px(length::kPanelRadius));

    if (focusInput_) {
        ImGui::SetKeyboardFocusHere();
        focusInput_ = false;
    }
    // The field has no frame of its own.
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32_BLACK_TRANS);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, IM_COL32_BLACK_TRANS);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0F);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{padding, padding});
    const ImVec2 field{width, (ImGui::GetTextLineHeight() * lines) + (2.0F * padding)};
    const bool enter = ImGui::InputTextMultiline(
        "##draft", &draft.text, field,
        ImGuiInputTextFlags_WordWrap | ImGuiInputTextFlags_EnterReturnsTrue |
            ImGuiInputTextFlags_CtrlEnterForNewLine | ImGuiInputTextFlags_CallbackAlways,
        &insertPending, &draft);
    const bool active = ImGui::IsItemActive();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    if (!active) {
        assistant::applyPending(draft);
    }
    list.AddRect(origin, end, packed(active ? graphite::kFocus : graphite::kBorder),
                 px(length::kPanelRadius), ImDrawFlags_None, line);
    if (draft.text.empty()) {
        list.AddText({origin.x + padding, origin.y + padding}, packed(graphite::kSecondaryText),
                     "Message");
    }

    // The line below the text: who answers or how loud it is, microphone, Send.
    const float control = px(length::kControlHeight);
    const float gap = px(length::kGap);
    const float send = buttonWidth("Send");
    const float left = std::max(1.0F, width - (2.0F * padding) - control - send - (2.0F * gap));
    ImGui::SetCursorScreenPos({origin.x + padding, end.y - padding - control});
    if (assistant.recording()) {
        const VoiceRecorder::Status status = assistant.recorderStatus();
        const float time = textWidth("00.0 s");
        lineLabel(std::format("{:.1f} s", status.seconds), Tone::Normal, time);
        ImGui::SameLine(0.0F, gap);
        levelBar(status.level, std::max(1.0F, left - time - gap));
    } else {
        ImGui::PushFont(nullptr, length::kSmallFont);
        lineLabel(answererName(parts), Tone::Secondary, left);
        ImGui::PopFont();
        hint(std::format("{} answers. {} Change it in Controls, under Voice and Claude.",
                         answererName(parts),
                         parts.responder->claude ? kSentToAnthropic : kStaysHere));
    }
    ImGui::SameLine(0.0F, gap);
    const bool held =
        holdButton("##talk", Icon::Microphone, length::kControlHeight,
                   {.enabled = assistant.canRecord(),
                    .hint = assistant.recording() ? std::string_view{} : microphoneHint(assistant),
                    .look = assistant.recording() ? Look::Recording : Look::Normal});
    ImGui::SameLine(0.0F, gap);
    const bool sendClicked = button("Send", send,
                                    {.enabled = !draft.text.empty(),
                                     .hint = "Enter sends, Ctrl+Enter begins a new line.",
                                     .look = Look::Accent});
    if (enter || sendClicked) {
        assistant.send();
        focusInput_ = true;
    }
    return held;
}

bool ChatPanel::draw(const UiState& state, const AssistantParts& parts, UiActions& actions) {
    const float gap = px(length::kRowGap);
    const float padding = px(kInputPadding);
    const float available = ImGui::GetContentRegionAvail().y;
    const float bottom = ImGui::GetCursorPosY() + available;

    // The field grows with its text.
    const std::string& written = parts.assistant->draft().text;
    const float wrap = std::max(1.0F, ImGui::GetContentRegionAvail().x - (2.0F * padding));
    const float textHeight = ImGui::CalcTextSize(written.c_str(), nullptr, false, wrap).y;
    float lines = std::round(textHeight / ImGui::GetTextLineHeight());
    if (written.ends_with('\n')) {
        lines += 1.0F;
    }
    const float around = (3.0F * padding) + px(length::kControlHeight);
    const float fitting = std::floor(((available * 0.6F) - around) / ImGui::GetTextLineHeight());
    lines = std::clamp(lines, 1.0F, std::max(1.0F, std::min(kMostLines, fitting)));
    lines = std::max(lines, std::min(kLeastLines, std::max(1.0F, fitting)));
    const float input = around + (lines * ImGui::GetTextLineHeight());

    const float statusMost = std::max(1.0F, (available - input) * 0.6F);
    const float status = std::min(statusHeight_, statusMost);
    const float history =
        std::max(1.0F, available - input - gap - (status > 0.0F ? status + gap : 0.0F));
    if (beginScrolled("##history", history)) {
        drawHistory(state, parts, actions);
    }
    endScrolled("##history");

    // Lines that come and go are above the field, so that its buttons stay in place.
    if (ImGui::BeginChild("##status", ImVec2{0.0F, std::max(1.0F, status)}, ImGuiChildFlags_None,
                          status < statusMost ? ImGuiWindowFlags_NoScrollbar
                                              : ImGuiWindowFlags_None)) {
        const float start = ImGui::GetCursorPosY();
        drawStatus(parts);
        statusHeight_ =
            std::max(0.0F, ImGui::GetCursorPosY() - start - ImGui::GetStyle().ItemSpacing.y);
    }
    ImGui::EndChild();

    ImGui::SetCursorPosY(bottom - input);
    return drawInput(parts, input, lines);
}

}  // namespace rtx::ui
