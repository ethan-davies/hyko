#include "hyko/ScriptRuntime.h"

#include "script/ScriptRuntimeImpl.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/Log.h"
#include "hyko/SceneSerializer.h"
#include "hyko/PhysicsWorld.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Progress.h"
#include "hyko/ResourceManager.h"
#include "hyko/Sound.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cstring>
#include <unordered_set>
#include <utility>

namespace hyko {
namespace {

bool BusFromScript(int bus, AudioBus& out) {
    switch (bus) {
    case static_cast<int>(AudioBus::Master):
        out = AudioBus::Master;
        return true;
    case static_cast<int>(AudioBus::Music):
        out = AudioBus::Music;
        return true;
    case static_cast<int>(AudioBus::Sfx):
        out = AudioBus::Sfx;
        return true;
    default:
        return false;
    }
}

}  // namespace

void ScriptRuntime::Impl::PlaySound(const char* path, float volume) {
    if (services.resources == nullptr || services.audio == nullptr) {
        return;
    }
    const std::filesystem::path file = ResolveAssetPath(path);
    if (file.empty()) {
        return;
    }
    const SoundHandle handle = services.resources->LoadSound(file);
    const Sound* sound = services.resources->Get(handle);
    if (sound != nullptr) {
        services.audio->Play(*sound, volume, path);
    }
}

std::uint64_t ScriptRuntime::Impl::PlayMusic(const char* path, float volume, int loop) {
    if (services.audio == nullptr) {
        return 0;
    }
    const std::filesystem::path file = ResolveAssetPath(path);
    if (file.empty()) {
        return 0;
    }
    return services.audio->PlayStream(file, volume, loop != 0).Pack();
}

std::uint64_t ScriptRuntime::Impl::CrossfadeMusic(const char* path, float seconds, float volume) {
    if (services.audio == nullptr) {
        return 0;
    }
    const std::filesystem::path file = ResolveAssetPath(path);
    if (file.empty()) {
        return 0;
    }
    return services.audio->CrossfadeMusic(file, seconds, volume).Pack();
}

void ScriptRuntime::Impl::FadeOutVoice(std::uint64_t voice, float seconds) {
    if (services.audio != nullptr) {
        services.audio->FadeOut(VoiceHandle::Unpack(voice), seconds);
    }
}

void ScriptRuntime::Impl::StopVoice(std::uint64_t voice) {
    if (services.audio != nullptr) {
        services.audio->Stop(VoiceHandle::Unpack(voice));
    }
}

void ScriptRuntime::Impl::PauseVoice(std::uint64_t voice) {
    if (services.audio != nullptr) {
        services.audio->Pause(VoiceHandle::Unpack(voice));
    }
}

void ScriptRuntime::Impl::ResumeVoice(std::uint64_t voice) {
    if (services.audio != nullptr) {
        services.audio->Resume(VoiceHandle::Unpack(voice));
    }
}

void ScriptRuntime::Impl::SetVoiceVolume(std::uint64_t voice, float volume) {
    if (services.audio != nullptr) {
        services.audio->SetVolume(VoiceHandle::Unpack(voice), volume);
    }
}

void ScriptRuntime::Impl::SetVoicePitch(std::uint64_t voice, float pitch) {
    if (services.audio != nullptr) {
        services.audio->SetPitch(VoiceHandle::Unpack(voice), pitch);
    }
}

void ScriptRuntime::Impl::SetVoicePan(std::uint64_t voice, float pan) {
    if (services.audio != nullptr) {
        services.audio->SetPan(VoiceHandle::Unpack(voice), pan);
    }
}

void ScriptRuntime::Impl::SetVoiceLooping(std::uint64_t voice, int loop) {
    if (services.audio != nullptr) {
        services.audio->SetLooping(VoiceHandle::Unpack(voice), loop != 0);
    }
}

void ScriptRuntime::Impl::SetAudioBusVolume(int bus, float volume) {
    AudioBus decoded;
    if (services.audio != nullptr && BusFromScript(bus, decoded)) {
        services.audio->SetBusVolume(decoded, volume);
    }
}

float ScriptRuntime::Impl::AudioBusVolume(int bus) const {
    AudioBus decoded;
    if (services.audio == nullptr || !BusFromScript(bus, decoded)) {
        return 1.0f;
    }
    return services.audio->BusVolume(decoded);
}

void ScriptRuntime::Impl::SetAudioBusMuted(int bus, int muted) {
    AudioBus decoded;
    if (services.audio != nullptr && BusFromScript(bus, decoded)) {
        services.audio->SetBusMuted(decoded, muted != 0);
    }
}

int ScriptRuntime::Impl::AudioBusMuted(int bus) const {
    AudioBus decoded;
    if (services.audio == nullptr || !BusFromScript(bus, decoded)) {
        return 0;
    }
    return services.audio->BusMuted(decoded) ? 1 : 0;
}

int ScriptRuntime::Impl::SaveAudioSettings() {
    if (services.audio == nullptr || !services.audioSettingsPath) {
        return 0;
    }
    const std::filesystem::path path = services.audioSettingsPath();
    if (path.empty()) {
        return 0;
    }
    return services.audio->SaveBuses(path) ? 1 : 0;
}

int ScriptRuntime::Impl::LoadAudioSettings() {
    if (services.audio == nullptr || !services.audioSettingsPath) {
        return 0;
    }
    const std::filesystem::path path = services.audioSettingsPath();
    if (path.empty()) {
        return 0;
    }
    return services.audio->LoadBuses(path) ? 1 : 0;
}
}  // namespace hyko
