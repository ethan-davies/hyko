#include "hyko/AudioEngine.h"

#include "hyko/Log.h"
#include "hyko/Sound.h"

#include <miniaudio.h>

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace hyko {
namespace {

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

int BusIndex(AudioBus bus) {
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

float SanitizeVolume(float volume) {
    if (!std::isfinite(volume) || volume < 0.0f) {
        return 0.0f;
    }
    return volume;
}

ma_attenuation_model ToMiniaudioAttenuation(AudioRolloff model) {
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

bool FiniteVec3(const glm::vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

void ApplyDistanceAttenuation(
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

bool PositiveSeconds(float seconds) {
    return std::isfinite(seconds) && seconds > 0.0f;
}

ma_uint64 FadeMilliseconds(float seconds) {
    const double milliseconds = static_cast<double>(seconds) * 1000.0;
    if (!(milliseconds > 0.0) || milliseconds >= static_cast<double>(UINT64_MAX)) {
        return 0;
    }
    return static_cast<ma_uint64>(milliseconds + 0.5);
}

void ReleaseVoice(Voice& voice) {
    if (!voice.active) {
        return;
    }
    ma_sound_uninit(&voice.sound);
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

VoiceHandle MakeHandle(const Voice& voice, std::uint32_t index) {
    VoiceHandle handle;
    handle.index = index;
    handle.generation = voice.generation;
    return handle;
}

std::uint32_t SfxIndex(std::size_t slot) {
    return static_cast<std::uint32_t>(slot) + 1;
}

std::uint32_t MusicIndex(std::size_t slot) {
    return kSfxCount + static_cast<std::uint32_t>(slot) + 1;
}

template <std::size_t N>
Voice* Acquire(std::array<Voice, N>& voices, int& steal) {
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

std::size_t SlotOf(const Voice* voice, const Voice* begin, std::size_t count) {
    if (voice == nullptr || begin == nullptr || voice < begin) {
        return count;
    }
    const std::size_t slot = static_cast<std::size_t>(voice - begin);
    return slot < count ? slot : count;
}

bool StartCommon(Voice& voice, float volume, bool loop) {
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

void Abandon(Voice& voice, bool soundInited) {
    if (soundInited) {
        ma_sound_uninit(&voice.sound);
    }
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

VoiceInfo Describe(const Voice& voice, std::uint32_t index) {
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

bool ReadBusNode(const json& node, BusState& state) {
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

}  // namespace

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

        const std::string file = path.string();
        const ma_uint32 flags = MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_NO_SPATIALIZATION;
        if (ma_sound_init_from_file(&impl.engine, file.c_str(), flags, &impl.musicGroup, nullptr, &voice->sound) != MA_SUCCESS) {
            voice->label.clear();
            voice->streaming = false;
            Error("Failed to stream sound: {}", path.generic_string());
            return {};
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

std::unique_ptr<Sound> Sound::TryLoad(const std::filesystem::path& path) {
    const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
    ma_decoder decoder;
    const std::string file = path.string();
    if (ma_decoder_init_file(file.c_str(), &config, &decoder) != MA_SUCCESS) {
        Error("Failed to load sound: {}", path.generic_string());
        return nullptr;
    }

    ma_uint64 frameCount = 0;
    ma_decoder_get_length_in_pcm_frames(&decoder, &frameCount);
    const int channels = static_cast<int>(decoder.outputChannels);
    const int sampleRate = static_cast<int>(decoder.outputSampleRate);
    if (frameCount == 0 || channels <= 0 || sampleRate <= 0) {
        ma_decoder_uninit(&decoder);
        Error("Failed to load sound: {}", path.generic_string());
        return nullptr;
    }

    auto data = std::make_shared<PcmData>();
    data->channels = channels;
    data->sampleRate = sampleRate;
    data->frameCount = frameCount;
    data->samples.resize(static_cast<std::size_t>(frameCount) * static_cast<std::size_t>(channels));

    ma_uint64 framesRead = 0;
    const ma_result read = ma_decoder_read_pcm_frames(&decoder, data->samples.data(), frameCount, &framesRead);
    ma_decoder_uninit(&decoder);
    if (read != MA_SUCCESS || framesRead == 0) {
        Error("Failed to decode sound: {}", path.generic_string());
        return nullptr;
    }

    data->frameCount = framesRead;
    data->samples.resize(static_cast<std::size_t>(framesRead) * static_cast<std::size_t>(channels));

    auto sound = std::unique_ptr<Sound>(new Sound());
    sound->m_Data = std::move(data);
    return sound;
}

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
