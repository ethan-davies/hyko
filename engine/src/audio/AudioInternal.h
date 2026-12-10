#pragma once

#include "hyko/AudioEngine.h"

#include "hyko/AssetPack.h"
#include "hyko/Log.h"
#include "hyko/Sound.h"

#include <miniaudio.h>

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace hyko {

using json = nlohmann::json;

constexpr std::uint32_t kSfxCount = 32;
constexpr std::uint32_t kMusicCount = 2;

struct BusState {
    float volume = 1.0f;
    bool muted = false;
};

struct Voice {
    ma_audio_buffer buffer{};
    ma_sound sound{};
    std::shared_ptr<const PcmData> pcm;
    std::string label;
    std::uint32_t generation = 1;
    float volume = 1.0f;
    float pitch = 1.0f;
    float pan = 0.0f;
    glm::vec3 position{0.0f};
    AudioBus bus = AudioBus::Sfx;
    bool active = false;
    bool paused = false;
    bool looping = false;
    bool streaming = false;
    bool spatialized = false;
    bool bufferReady = false;
    bool packedDecoderReady = false;
    ma_decoder packedDecoder{};
    std::vector<std::uint8_t> packedBytes;
};

struct BusKey {
    AudioBus bus;
    const char* key;
};

constexpr BusKey kBusKeys[] = {
    {AudioBus::Master, "master"},
    {AudioBus::Music, "music"},
    {AudioBus::Sfx, "sfx"},
};

inline int BusIndex(AudioBus bus) {
    switch (bus) {
    case AudioBus::Master:
        return 0;
    case AudioBus::Music:
        return 1;
    case AudioBus::Sfx:
        return 2;
    }
    return -1;
}

inline float SanitizeVolume(float volume) {
    if (!std::isfinite(volume) || volume < 0.0f) {
        return 0.0f;
    }
    return volume;
}

inline ma_attenuation_model ToMiniaudioAttenuation(AudioRolloff model) {
    switch (model) {
    case AudioRolloff::Inverse:
        return ma_attenuation_model_inverse;
    case AudioRolloff::Linear:
        return ma_attenuation_model_linear;
    case AudioRolloff::Exponential:
        return ma_attenuation_model_exponential;
    }
    return ma_attenuation_model_inverse;
}

inline bool FiniteVec3(const glm::vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline void ApplyDistanceAttenuation(
    ma_sound& sound,
    float minDistance,
    float maxDistance,
    float rolloff,
    AudioRolloff model) {
    const float minD = (std::isfinite(minDistance) && minDistance > 0.0f) ? minDistance : 0.01f;
    const float maxD = (std::isfinite(maxDistance) && maxDistance >= minD) ? maxDistance : minD;
    const float rf = (std::isfinite(rolloff) && rolloff >= 0.0f) ? rolloff : 1.0f;
    ma_sound_set_attenuation_model(&sound, ToMiniaudioAttenuation(model));
    ma_sound_set_min_distance(&sound, minD);
    ma_sound_set_max_distance(&sound, maxD);
    ma_sound_set_rolloff(&sound, rf);
}

inline bool PositiveSeconds(float seconds) {
    return std::isfinite(seconds) && seconds > 0.0f;
}

inline ma_uint64 FadeMilliseconds(float seconds) {
    const double milliseconds = static_cast<double>(seconds) * 1000.0;
    if (!(milliseconds > 0.0) || milliseconds >= static_cast<double>(UINT64_MAX)) {
        return 0;
    }
    return static_cast<ma_uint64>(milliseconds + 0.5);
}

inline void ReleaseVoice(Voice& voice) {
    if (!voice.active) {
        return;
    }
    ma_sound_uninit(&voice.sound);
    if (voice.packedDecoderReady) {
        ma_decoder_uninit(&voice.packedDecoder);
        voice.packedDecoderReady = false;
    }
    voice.packedBytes.clear();
    if (voice.bufferReady) {
        ma_audio_buffer_uninit(&voice.buffer);
        voice.bufferReady = false;
    }
    voice.pcm.reset();
    voice.label.clear();
    voice.active = false;
    voice.paused = false;
    voice.looping = false;
    voice.streaming = false;
    voice.spatialized = false;
    voice.position = glm::vec3(0.0f);
    voice.volume = 1.0f;
    voice.pitch = 1.0f;
    voice.pan = 0.0f;
    voice.generation += 1;
    if (voice.generation == 0) {
        voice.generation = 1;
    }
}

inline VoiceHandle MakeHandle(const Voice& voice, std::uint32_t index) {
    VoiceHandle handle;
    handle.index = index;
    handle.generation = voice.generation;
    return handle;
}

inline std::uint32_t SfxIndex(std::size_t slot) {
    return static_cast<std::uint32_t>(slot) + 1;
}

inline std::uint32_t MusicIndex(std::size_t slot) {
    return kSfxCount + static_cast<std::uint32_t>(slot) + 1;
}

template <std::size_t N>
inline Voice* Acquire(std::array<Voice, N>& voices, int& steal) {
    for (Voice& candidate : voices) {
        if (!candidate.active) {
            return &candidate;
        }
    }
    for (Voice& candidate : voices) {
        if (!candidate.paused && !ma_sound_is_playing(&candidate.sound)) {
            return &candidate;
        }
    }
    Voice* voice = &voices[static_cast<std::size_t>(steal)];
    steal = (steal + 1) % static_cast<int>(N);
    return voice;
}

inline std::size_t SlotOf(const Voice* voice, const Voice* begin, std::size_t count) {
    if (voice == nullptr || begin == nullptr || voice < begin) {
        return count;
    }
    const std::size_t slot = static_cast<std::size_t>(voice - begin);
    return slot < count ? slot : count;
}

inline bool StartCommon(Voice& voice, float volume, bool loop) {
    const float applied = SanitizeVolume(volume);
    ma_sound_set_volume(&voice.sound, applied);
    ma_sound_set_pitch(&voice.sound, 1.0f);
    ma_sound_set_pan(&voice.sound, 0.0f);
    ma_sound_set_looping(&voice.sound, loop ? MA_TRUE : MA_FALSE);
    if (ma_sound_start(&voice.sound) != MA_SUCCESS) {
        return false;
    }
    voice.volume = applied;
    voice.pitch = 1.0f;
    voice.pan = 0.0f;
    voice.looping = loop;
    voice.paused = false;
    voice.active = true;
    return true;
}

inline void Abandon(Voice& voice, bool soundInited) {
    if (soundInited) {
        ma_sound_uninit(&voice.sound);
    }
    if (voice.packedDecoderReady) {
        ma_decoder_uninit(&voice.packedDecoder);
        voice.packedDecoderReady = false;
    }
    voice.packedBytes.clear();
    if (voice.bufferReady) {
        ma_audio_buffer_uninit(&voice.buffer);
        voice.bufferReady = false;
    }
    voice.pcm.reset();
    voice.label.clear();
    voice.streaming = false;
    voice.active = false;
    voice.paused = false;
}

inline VoiceInfo Describe(const Voice& voice, std::uint32_t index) {
    VoiceInfo info;
    info.handle = MakeHandle(voice, index);
    info.bus = voice.bus;
    info.label = voice.label.empty() ? std::string("Sound") : voice.label;
    info.volume = voice.volume;
    info.pitch = voice.pitch;
    info.pan = voice.pan;
    info.looping = voice.looping;
    info.paused = voice.paused;
    info.playing = !voice.paused && ma_sound_is_playing(&voice.sound) == MA_TRUE;
    info.streaming = voice.streaming;
    info.spatialized = voice.spatialized;
    info.position = voice.position;
    return info;
}

inline bool ReadBusNode(const json& node, BusState& state) {
    if (!node.is_object()) {
        return false;
    }
    if (node.contains("volume") && node["volume"].is_number()) {
        state.volume = SanitizeVolume(node["volume"].get<float>());
    }
    if (node.contains("muted") && node["muted"].is_boolean()) {
        state.muted = node["muted"].get<bool>();
    }
    return true;
}


struct AudioEngine::Impl {
    ma_engine engine{};
    ma_sound_group masterGroup{};
    ma_sound_group musicGroup{};
    ma_sound_group sfxGroup{};
    std::array<Voice, kSfxCount> sfxVoices{};
    std::array<Voice, kMusicCount> musicVoices{};
    std::array<BusState, 3> buses{};
    int sfxSteal = 0;
    int musicSteal = 0;
    bool ready = false;
    bool groups = false;
};

struct AudioEngineDetail {
    static ma_sound_group* GroupFor(AudioEngine::Impl& impl, AudioBus bus) {
        switch (bus) {
        case AudioBus::Master:
            return &impl.masterGroup;
        case AudioBus::Music:
            return &impl.musicGroup;
        case AudioBus::Sfx:
            return &impl.sfxGroup;
        }
        return nullptr;
    }

    static void ApplyBus(AudioEngine::Impl& impl, AudioBus bus) {
        if (!impl.groups) {
            return;
        }
        const int index = BusIndex(bus);
        ma_sound_group* group = GroupFor(impl, bus);
        if (index < 0 || group == nullptr) {
            return;
        }
        const BusState& state = impl.buses[static_cast<std::size_t>(index)];
        ma_sound_group_set_volume(group, state.muted ? 0.0f : state.volume);
    }

    static void ApplyBuses(AudioEngine::Impl& impl) {
        ApplyBus(impl, AudioBus::Master);
        ApplyBus(impl, AudioBus::Music);
        ApplyBus(impl, AudioBus::Sfx);
    }

    static Voice* FindVoice(AudioEngine::Impl& impl, VoiceHandle handle) {
        if (handle.IsNull() || handle.generation == 0) {
            return nullptr;
        }
        Voice* voice = nullptr;
        if (handle.index >= 1 && handle.index <= kSfxCount) {
            voice = &impl.sfxVoices[handle.index - 1];
        } else if (handle.index > kSfxCount && handle.index <= kSfxCount + kMusicCount) {
            voice = &impl.musicVoices[handle.index - kSfxCount - 1];
        }
        if (voice == nullptr || !voice->active || voice->generation != handle.generation) {
            return nullptr;
        }
        return voice;
    }

    static const Voice* FindVoice(const AudioEngine::Impl& impl, VoiceHandle handle) {
        return FindVoice(const_cast<AudioEngine::Impl&>(impl), handle);
    }

    static void StopMusic(AudioEngine::Impl& impl) {
        for (Voice& voice : impl.musicVoices) {
            ReleaseVoice(voice);
        }
    }

    static VoiceHandle StartDecoded(
        AudioEngine::Impl& impl,
        const Sound& sound,
        float volume,
        bool loop,
        AudioBus bus,
        const SpatialAudioParams* spatial,
        std::string_view label) {
        const std::shared_ptr<const PcmData> pcm = sound.Shared();
        if (!impl.ready || pcm == nullptr || pcm->samples.empty() || pcm->channels <= 0 || pcm->sampleRate <= 0 ||
            pcm->frameCount == 0) {
            return {};
        }

        Voice* voice = Acquire(impl.sfxVoices, impl.sfxSteal);
        ReleaseVoice(*voice);
        voice->pcm = pcm;
        voice->bus = bus;
        voice->streaming = false;
        voice->label = std::string(label);

        ma_audio_buffer_config bufferConfig = ma_audio_buffer_config_init(
            ma_format_f32,
            static_cast<ma_uint32>(pcm->channels),
            pcm->frameCount,
            pcm->samples.data(),
            nullptr);
        bufferConfig.sampleRate = static_cast<ma_uint32>(pcm->sampleRate);
        if (ma_audio_buffer_init(&bufferConfig, &voice->buffer) != MA_SUCCESS) {
            voice->pcm.reset();
            voice->label.clear();
            Error("Failed to start sound");
            return {};
        }
        voice->bufferReady = true;

        ma_sound_group* group = GroupFor(impl, bus);
        if (group == nullptr) {
            group = &impl.sfxGroup;
        }

        const bool allowSpatial = spatial != nullptr;
        const ma_uint32 flags = allowSpatial ? 0u : static_cast<ma_uint32>(MA_SOUND_FLAG_NO_SPATIALIZATION);
        if (ma_sound_init_from_data_source(&impl.engine, &voice->buffer, flags, group, &voice->sound) != MA_SUCCESS) {
            Abandon(*voice, false);
            Error("Failed to start sound");
            return {};
        }

        if (spatial != nullptr) {
            ma_sound_set_spatialization_enabled(&voice->sound, spatial->enabled ? MA_TRUE : MA_FALSE);
            const glm::vec3 pos = FiniteVec3(spatial->position) ? spatial->position : glm::vec3(0.0f);
            ma_sound_set_position(&voice->sound, pos.x, pos.y, pos.z);
            ApplyDistanceAttenuation(
                voice->sound,
                spatial->minDistance,
                spatial->maxDistance,
                spatial->rolloff,
                spatial->model);
            voice->spatialized = spatial->enabled;
            voice->position = pos;
        }

        if (!StartCommon(*voice, volume, loop)) {
            Abandon(*voice, true);
            Error("Failed to start sound");
            return {};
        }

        const std::size_t slot = SlotOf(voice, impl.sfxVoices.data(), impl.sfxVoices.size());
        return MakeHandle(*voice, SfxIndex(slot));
    }

    static VoiceHandle StartStream(
        AudioEngine::Impl& impl,
        const std::filesystem::path& path,
        float volume,
        bool loop,
        float fadeInSeconds) {
        if (!impl.ready || path.empty()) {
            return {};
        }

        Voice* voice = Acquire(impl.musicVoices, impl.musicSteal);
        ReleaseVoice(*voice);
        voice->bus = AudioBus::Music;
        voice->streaming = true;
        voice->label = path.filename().string();
        if (voice->label.empty()) {
            voice->label = path.generic_string();
        }

        std::error_code diskError;
        const bool onDisk = std::filesystem::is_regular_file(path, diskError) && !diskError;
        if (!onDisk) {
            if (!ReadFileBytes(path, voice->packedBytes) || voice->packedBytes.empty()) {
                voice->label.clear();
                voice->streaming = false;
                Error("Failed to stream sound: {}", path.generic_string());
                return {};
            }
            const ma_decoder_config config = ma_decoder_config_init(ma_format_unknown, 0, 0);
            if (ma_decoder_init_memory(voice->packedBytes.data(), voice->packedBytes.size(), &config, &voice->packedDecoder) !=
                MA_SUCCESS) {
                voice->packedBytes.clear();
                voice->label.clear();
                voice->streaming = false;
                Error("Failed to stream sound: {}", path.generic_string());
                return {};
            }
            voice->packedDecoderReady = true;
            if (ma_sound_init_from_data_source(
                    &impl.engine,
                    &voice->packedDecoder,
                    MA_SOUND_FLAG_NO_SPATIALIZATION,
                    &impl.musicGroup,
                    &voice->sound) != MA_SUCCESS) {
                ma_decoder_uninit(&voice->packedDecoder);
                voice->packedDecoderReady = false;
                voice->packedBytes.clear();
                voice->label.clear();
                voice->streaming = false;
                Error("Failed to stream sound: {}", path.generic_string());
                return {};
            }
        } else {
        const std::string file = path.string();
        const ma_uint32 flags = MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_NO_SPATIALIZATION;
        if (ma_sound_init_from_file(&impl.engine, file.c_str(), flags, &impl.musicGroup, nullptr, &voice->sound) != MA_SUCCESS) {
            voice->label.clear();
            voice->streaming = false;
            Error("Failed to stream sound: {}", path.generic_string());
            return {};
        }
        }

        const float target = SanitizeVolume(volume);
        const ma_uint64 fadeMs = PositiveSeconds(fadeInSeconds) ? FadeMilliseconds(fadeInSeconds) : 0;
        if (!StartCommon(*voice, fadeMs > 0 ? 0.0f : target, loop)) {
            Abandon(*voice, true);
            Error("Failed to stream sound: {}", path.generic_string());
            return {};
        }
        voice->volume = target;
        if (fadeMs > 0) {
            ma_sound_set_fade_in_milliseconds(&voice->sound, 0.0f, target, fadeMs);
        }

        const std::size_t slot = SlotOf(voice, impl.musicVoices.data(), impl.musicVoices.size());
        return MakeHandle(*voice, MusicIndex(slot));
    }
};

}  // namespace hyko
