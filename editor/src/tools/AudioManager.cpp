#include "tools/AudioManager.h"

#include <imgui.h>

#include <string>

namespace {

const char* BusName(hyko::AudioBus bus) {
    switch (bus) {
    case hyko::AudioBus::Master:
        return "Master";
    case hyko::AudioBus::Music:
        return "Music";
    case hyko::AudioBus::Sfx:
        return "SFX";
    }
    return "SFX";
}

void DrawBus(hyko::AudioEngine& audio, hyko::AudioBus bus, const std::function<void()>& onMixChanged) {
    const std::string name = BusName(bus);
    ImGui::PushID(name.c_str());
    float volume = audio.BusVolume(bus);
    ImGui::SetNextItemWidth(180.0f);
    if (ImGui::SliderFloat(name.c_str(), &volume, 0.0f, 1.0f, "%.2f")) {
        audio.SetBusVolume(bus, volume);
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && onMixChanged) {
        onMixChanged();
    }
    ImGui::SameLine();
    bool muted = audio.BusMuted(bus);
    if (ImGui::Checkbox("Mute", &muted)) {
        audio.SetBusMuted(bus, muted);
        if (onMixChanged) {
            onMixChanged();
        }
    }
    ImGui::PopID();
}

}  // namespace

void AudioManager::Draw(hyko::AudioEngine& audio, const std::function<void()>& onMixChanged) {
    if (!m_Open) {
        return;
    }
    if (!ImGui::Begin("Audio Manager###HykoAudioManager", &m_Open)) {
        ImGui::End();
        return;
    }

    ImGui::TextUnformatted("Buses");
    DrawBus(audio, hyko::AudioBus::Master, onMixChanged);
    DrawBus(audio, hyko::AudioBus::Music, onMixChanged);
    DrawBus(audio, hyko::AudioBus::Sfx, onMixChanged);

    ImGui::Separator();
    const std::vector<hyko::VoiceInfo> voices = audio.ActiveVoices();
    ImGui::Text("Active sources (%d)", static_cast<int>(voices.size()));
    if (voices.empty()) {
        ImGui::TextUnformatted("No active voices");
        ImGui::End();
        return;
    }

    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollY |
        ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable;
    const float height = ImGui::GetContentRegionAvail().y;
    if (ImGui::BeginTable("HykoActiveVoices", 8, flags, ImVec2(0.0f, height))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Source");
        ImGui::TableSetupColumn("Bus");
        ImGui::TableSetupColumn("State");
        ImGui::TableSetupColumn("Volume");
        ImGui::TableSetupColumn("Pitch");
        ImGui::TableSetupColumn("Pan");
        ImGui::TableSetupColumn("Loop");
        ImGui::TableSetupColumn("Actions");
        ImGui::TableHeadersRow();

        for (const hyko::VoiceInfo& voice : voices) {
            ImGui::TableNextRow();
            ImGui::PushID(static_cast<int>(voice.handle.index));
            ImGui::PushID(static_cast<int>(voice.handle.generation));

            ImGui::TableNextColumn();
            ImGui::TextUnformatted(voice.label.c_str());

            ImGui::TableNextColumn();
            ImGui::TextUnformatted(BusName(voice.bus));

            ImGui::TableNextColumn();
            const char* state = voice.paused ? "Paused" : (voice.playing ? "Playing" : "Stopped");
            ImGui::TextUnformatted(state);

            ImGui::TableNextColumn();
            float volume = voice.volume;
            ImGui::SetNextItemWidth(90.0f);
            if (ImGui::SliderFloat("##volume", &volume, 0.0f, 1.0f, "%.2f")) {
                audio.SetVolume(voice.handle, volume);
            }

            ImGui::TableNextColumn();
            ImGui::Text("%.2f", static_cast<double>(voice.pitch));

            ImGui::TableNextColumn();
            ImGui::Text("%.2f", static_cast<double>(voice.pan));

            ImGui::TableNextColumn();
            ImGui::TextUnformatted(voice.looping ? "Yes" : "No");

            ImGui::TableNextColumn();
            if (voice.paused) {
                if (ImGui::SmallButton("Resume")) {
                    audio.Resume(voice.handle);
                }
            } else if (ImGui::SmallButton("Pause")) {
                audio.Pause(voice.handle);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("Stop")) {
                audio.Stop(voice.handle);
            }

            ImGui::PopID();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    ImGui::End();
}
