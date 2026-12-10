#include "hyko/AudioEngine.h"

#include "audio/AudioInternal.h"

#include "hyko/Log.h"
#include "hyko/Sound.h"

#include <miniaudio.h>

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace hyko {
AudioEngine::AudioEngine()
    : m_Impl(std::make_unique<Impl>()) {
    const ma_engine_config config = ma_engine_config_init();
    if (ma_engine_init(&config, &m_Impl->engine) != MA_SUCCESS) {
        Warn("Audio device unavailable; playback disabled");
        return;
    }

    const ma_uint32 groupFlags = 0;
    const bool masterOk = ma_sound_group_init(&m_Impl->engine, groupFlags, nullptr, &m_Impl->masterGroup) == MA_SUCCESS;
    const bool musicOk =
        masterOk && ma_sound_group_init(&m_Impl->engine, groupFlags, &m_Impl->masterGroup, &m_Impl->musicGroup) == MA_SUCCESS;
    const bool sfxOk =
        musicOk && ma_sound_group_init(&m_Impl->engine, groupFlags, &m_Impl->masterGroup, &m_Impl->sfxGroup) == MA_SUCCESS;
    if (!sfxOk) {
        if (musicOk) {
            ma_sound_group_uninit(&m_Impl->musicGroup);
        }
        if (masterOk) {
            ma_sound_group_uninit(&m_Impl->masterGroup);
        }
        ma_engine_uninit(&m_Impl->engine);
        Error("Failed to create audio buses");
        return;
    }

    m_Impl->groups = true;
    m_Impl->ready = true;
    AudioEngineDetail::ApplyBuses(*m_Impl);
}

AudioEngine::~AudioEngine() {
    if (m_Impl == nullptr) {
        return;
    }
    for (Voice& voice : m_Impl->sfxVoices) {
        ReleaseVoice(voice);
    }
    for (Voice& voice : m_Impl->musicVoices) {
        ReleaseVoice(voice);
    }
    if (m_Impl->groups) {
        ma_sound_group_uninit(&m_Impl->sfxGroup);
        ma_sound_group_uninit(&m_Impl->musicGroup);
        ma_sound_group_uninit(&m_Impl->masterGroup);
        m_Impl->groups = false;
    }
    if (m_Impl->ready) {
        ma_engine_uninit(&m_Impl->engine);
        m_Impl->ready = false;
    }
}

bool AudioEngine::IsReady() const {
    return m_Impl != nullptr && m_Impl->ready;
}

void AudioEngine::Update() {
    if (m_Impl == nullptr) {
        return;
    }
    auto reap = [](Voice& voice) {
        if (!voice.active || voice.paused) {
            return;
        }
        if (ma_sound_is_playing(&voice.sound) != MA_TRUE) {
            ReleaseVoice(voice);
        }
    };
    for (Voice& voice : m_Impl->sfxVoices) {
        reap(voice);
    }
    for (Voice& voice : m_Impl->musicVoices) {
        reap(voice);
    }
}

void AudioEngine::StopAll() {
    if (m_Impl == nullptr) {
        return;
    }
    for (Voice& voice : m_Impl->sfxVoices) {
        ReleaseVoice(voice);
    }
    AudioEngineDetail::StopMusic(*m_Impl);
}


void AudioEngine::SetListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up) {
    if (m_Impl == nullptr || !m_Impl->ready) {
        return;
    }
    if (FiniteVec3(position)) {
        ma_engine_listener_set_position(&m_Impl->engine, 0, position.x, position.y, position.z);
    }
    if (FiniteVec3(forward)) {
        ma_engine_listener_set_direction(&m_Impl->engine, 0, forward.x, forward.y, forward.z);
    }
    if (FiniteVec3(up)) {
        ma_engine_listener_set_world_up(&m_Impl->engine, 0, up.x, up.y, up.z);
    }
}


void AudioEngine::SetBusVolume(AudioBus bus, float volume) {
    if (m_Impl == nullptr) {
        return;
    }
    const int index = BusIndex(bus);
    if (index < 0) {
        return;
    }
    m_Impl->buses[static_cast<std::size_t>(index)].volume = SanitizeVolume(volume);
    AudioEngineDetail::ApplyBus(*m_Impl, bus);
}

float AudioEngine::BusVolume(AudioBus bus) const {
    if (m_Impl == nullptr) {
        return 1.0f;
    }
    const int index = BusIndex(bus);
    if (index < 0) {
        return 1.0f;
    }
    return m_Impl->buses[static_cast<std::size_t>(index)].volume;
}

void AudioEngine::SetBusMuted(AudioBus bus, bool muted) {
    if (m_Impl == nullptr) {
        return;
    }
    const int index = BusIndex(bus);
    if (index < 0) {
        return;
    }
    m_Impl->buses[static_cast<std::size_t>(index)].muted = muted;
    AudioEngineDetail::ApplyBus(*m_Impl, bus);
}

bool AudioEngine::BusMuted(AudioBus bus) const {
    if (m_Impl == nullptr) {
        return false;
    }
    const int index = BusIndex(bus);
    if (index < 0) {
        return false;
    }
    return m_Impl->buses[static_cast<std::size_t>(index)].muted;
}

bool AudioEngine::SaveBuses(const std::filesystem::path& path) const {
    if (m_Impl == nullptr || path.empty()) {
        return false;
    }
    if (path.has_parent_path()) {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            Error("Could not create audio settings directory {}: {}", path.parent_path().generic_string(), error.message());
            return false;
        }
    }

    json document = json::object();
    for (const BusKey& entry : kBusKeys) {
        const BusState& state = m_Impl->buses[static_cast<std::size_t>(BusIndex(entry.bus))];
        document[entry.key] = {
            {"volume", state.volume},
            {"muted", state.muted},
        };
    }

    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        Error("Could not write {}", path.generic_string());
        return false;
    }
    out << document.dump(2) << '\n';
    if (!out) {
        Error("Could not write {}", path.generic_string());
        return false;
    }
    return true;
}

bool AudioEngine::LoadBuses(const std::filesystem::path& path) {
    if (m_Impl == nullptr || path.empty()) {
        return false;
    }
    std::ifstream in(path);
    if (!in) {
        return false;
    }

    json document;
    try {
        document = json::parse(in);
    } catch (const json::exception&) {
        return false;
    }
    if (!document.is_object()) {
        return false;
    }

    std::array<BusState, 3> next = m_Impl->buses;
    bool recognized = false;
    for (const BusKey& entry : kBusKeys) {
        if (!document.contains(entry.key)) {
            continue;
        }
        const int index = BusIndex(entry.bus);
        if (ReadBusNode(document[entry.key], next[static_cast<std::size_t>(index)])) {
            recognized = true;
        }
    }
    if (!recognized) {
        return false;
    }

    m_Impl->buses = next;
    AudioEngineDetail::ApplyBuses(*m_Impl);
    return true;
}
}  // namespace hyko
