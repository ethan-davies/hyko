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
VoiceHandle AudioEngine::Play(const Sound& sound, float volume, std::string_view label) {
    if (m_Impl == nullptr) {
        return {};
    }
    return AudioEngineDetail::StartDecoded(*m_Impl, sound, volume, false, AudioBus::Sfx, nullptr, label);
}

VoiceHandle AudioEngine::PlaySpatial(
    const Sound& sound,
    float volume,
    bool loop,
    AudioBus bus,
    const SpatialAudioParams& spatial,
    std::string_view label) {
    if (m_Impl == nullptr) {
        return {};
    }
    return AudioEngineDetail::StartDecoded(*m_Impl, sound, volume, loop, bus, &spatial, label);
}

VoiceHandle AudioEngine::PlayStream(const std::filesystem::path& path, float volume, bool loop) {
    if (m_Impl == nullptr) {
        return {};
    }
    return AudioEngineDetail::StartStream(*m_Impl, path, volume, loop, 0.0f);
}

VoiceHandle AudioEngine::CrossfadeMusic(const std::filesystem::path& path, float seconds, float volume) {
    if (m_Impl == nullptr || !m_Impl->ready || path.empty()) {
        return {};
    }
    const float target = SanitizeVolume(volume);
    if (!PositiveSeconds(seconds)) {
        AudioEngineDetail::StopMusic(*m_Impl);
        return AudioEngineDetail::StartStream(*m_Impl, path, target, true, 0.0f);
    }

    int activeMusic = 0;
    for (const Voice& voice : m_Impl->musicVoices) {
        if (voice.active) {
            ++activeMusic;
        }
    }
    if (activeMusic == static_cast<int>(kMusicCount)) {
        ReleaseVoice(m_Impl->musicVoices[static_cast<std::size_t>(m_Impl->musicSteal)]);
        m_Impl->musicSteal = (m_Impl->musicSteal + 1) % static_cast<int>(kMusicCount);
    }

    const VoiceHandle next = AudioEngineDetail::StartStream(*m_Impl, path, target, true, seconds);
    if (next.IsNull()) {
        return {};
    }
    for (std::size_t slot = 0; slot < m_Impl->musicVoices.size(); ++slot) {
        Voice& voice = m_Impl->musicVoices[slot];
        if (!voice.active) {
            continue;
        }
        const VoiceHandle handle = MakeHandle(voice, MusicIndex(slot));
        if (handle == next) {
            continue;
        }
        FadeOut(handle, seconds);
    }
    return next;
}


void AudioEngine::Stop(VoiceHandle handle) {
    if (m_Impl == nullptr) {
        return;
    }
    Voice* voice = AudioEngineDetail::FindVoice(*m_Impl, handle);
    if (voice == nullptr) {
        return;
    }
    ReleaseVoice(*voice);
}

void AudioEngine::Pause(VoiceHandle handle) {
    if (m_Impl == nullptr) {
        return;
    }
    Voice* voice = AudioEngineDetail::FindVoice(*m_Impl, handle);
    if (voice == nullptr || voice->paused) {
        return;
    }
    ma_sound_stop(&voice->sound);
    voice->paused = true;
}

void AudioEngine::Resume(VoiceHandle handle) {
    if (m_Impl == nullptr) {
        return;
    }
    Voice* voice = AudioEngineDetail::FindVoice(*m_Impl, handle);
    if (voice == nullptr || !voice->paused) {
        return;
    }
    if (ma_sound_start(&voice->sound) != MA_SUCCESS) {
        Error("Failed to resume sound");
        return;
    }
    voice->paused = false;
}

void AudioEngine::SetVolume(VoiceHandle handle, float volume) {
    if (m_Impl == nullptr) {
        return;
    }
    Voice* voice = AudioEngineDetail::FindVoice(*m_Impl, handle);
    if (voice == nullptr) {
        return;
    }
    voice->volume = SanitizeVolume(volume);
    ma_sound_set_volume(&voice->sound, voice->volume);
}

void AudioEngine::SetPitch(VoiceHandle handle, float pitch) {
    if (m_Impl == nullptr) {
        return;
    }
    Voice* voice = AudioEngineDetail::FindVoice(*m_Impl, handle);
    if (voice == nullptr || !std::isfinite(pitch) || !(pitch > 0.0f)) {
        return;
    }
    voice->pitch = pitch;
    ma_sound_set_pitch(&voice->sound, pitch);
}

void AudioEngine::SetPan(VoiceHandle handle, float pan) {
    if (m_Impl == nullptr) {
        return;
    }
    Voice* voice = AudioEngineDetail::FindVoice(*m_Impl, handle);
    if (voice == nullptr || !std::isfinite(pan)) {
        return;
    }
    if (pan < -1.0f) {
        pan = -1.0f;
    } else if (pan > 1.0f) {
        pan = 1.0f;
    }
    voice->pan = pan;
    ma_sound_set_pan(&voice->sound, pan);
}

void AudioEngine::SetLooping(VoiceHandle handle, bool loop) {
    if (m_Impl == nullptr) {
        return;
    }
    Voice* voice = AudioEngineDetail::FindVoice(*m_Impl, handle);
    if (voice == nullptr) {
        return;
    }
    voice->looping = loop;
    ma_sound_set_looping(&voice->sound, loop ? MA_TRUE : MA_FALSE);
}

void AudioEngine::SetSpatializationEnabled(VoiceHandle handle, bool enabled) {
    if (m_Impl == nullptr) {
        return;
    }
    Voice* voice = AudioEngineDetail::FindVoice(*m_Impl, handle);
    if (voice == nullptr) {
        return;
    }
    voice->spatialized = enabled;
    ma_sound_set_spatialization_enabled(&voice->sound, enabled ? MA_TRUE : MA_FALSE);
}

void AudioEngine::SetPosition(VoiceHandle handle, const glm::vec3& position) {
    if (m_Impl == nullptr || !FiniteVec3(position)) {
        return;
    }
    Voice* voice = AudioEngineDetail::FindVoice(*m_Impl, handle);
    if (voice == nullptr) {
        return;
    }
    voice->position = position;
    ma_sound_set_position(&voice->sound, position.x, position.y, position.z);
}

void AudioEngine::SetDistanceAttenuation(
    VoiceHandle handle,
    float minDistance,
    float maxDistance,
    float rolloff,
    AudioRolloff model) {
    if (m_Impl == nullptr) {
        return;
    }
    Voice* voice = AudioEngineDetail::FindVoice(*m_Impl, handle);
    if (voice == nullptr) {
        return;
    }
    ApplyDistanceAttenuation(voice->sound, minDistance, maxDistance, rolloff, model);
}

void AudioEngine::FadeOut(VoiceHandle handle, float seconds) {
    if (m_Impl == nullptr) {
        return;
    }
    Voice* voice = AudioEngineDetail::FindVoice(*m_Impl, handle);
    if (voice == nullptr) {
        return;
    }
    const ma_uint64 fadeMs = PositiveSeconds(seconds) ? FadeMilliseconds(seconds) : 0;
    if (fadeMs == 0) {
        ReleaseVoice(*voice);
        return;
    }
    if (voice->paused) {
        if (ma_sound_start(&voice->sound) != MA_SUCCESS) {
            ReleaseVoice(*voice);
            return;
        }
        voice->paused = false;
    }
    if (ma_sound_stop_with_fade_in_milliseconds(&voice->sound, fadeMs) != MA_SUCCESS) {
        ReleaseVoice(*voice);
    }
}

bool AudioEngine::IsPlaying(VoiceHandle handle) const {
    if (m_Impl == nullptr) {
        return false;
    }
    const Voice* voice = AudioEngineDetail::FindVoice(*m_Impl, handle);
    if (voice == nullptr || voice->paused) {
        return false;
    }
    return ma_sound_is_playing(&voice->sound) == MA_TRUE;
}


std::vector<VoiceInfo> AudioEngine::ActiveVoices() const {
    std::vector<VoiceInfo> voices;
    if (m_Impl == nullptr) {
        return voices;
    }
    for (std::size_t slot = 0; slot < m_Impl->sfxVoices.size(); ++slot) {
        const Voice& voice = m_Impl->sfxVoices[slot];
        if (voice.active) {
            voices.push_back(Describe(voice, SfxIndex(slot)));
        }
    }
    for (std::size_t slot = 0; slot < m_Impl->musicVoices.size(); ++slot) {
        const Voice& voice = m_Impl->musicVoices[slot];
        if (voice.active) {
            voices.push_back(Describe(voice, MusicIndex(slot)));
        }
    }
    return voices;
}
}  // namespace hyko
