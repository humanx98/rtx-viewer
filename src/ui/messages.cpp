#include "ui/messages.hpp"

#include <imgui.h>

#include <utility>

namespace rtx::ui {

void MessageLog::add(std::string message) {
    messages_.insert(messages_.begin(), std::move(message));
}

void MessageLog::draw() {
    ImGui::SeparatorText("Messages");
    if (ImGui::Button("Clear")) {
        clear();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%zu message(s)", messages_.size());
    ImGui::BeginChild("##messages", ImVec2(0, 0), ImGuiChildFlags_Borders);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0F, 0.6F, 0.4F, 1.0F));
    for (const std::string& m : messages_) {
        ImGui::TextWrapped("%s", m.c_str());
    }
    ImGui::PopStyleColor();
    ImGui::EndChild();
}

}  // namespace rtx::ui
