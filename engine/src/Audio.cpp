#include "hyko/AudioEngine.h"

#include "hyko/Log.h"
#include "hyko/Sound.h"

#include <miniaudio.h>

#include <array>
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

namespace hyko {
namespace {

constexpr int kVoiceCount = 16;

struct Voice {
    ma_audio_buffer buffer{};
    ma_sound sound{};
    std::vector<float> samples;
    bool active = false;
};

void ReleaseVoice(Voice& voice) {
    if (!voice.active) {
        return;
    }
    ma_sound_uninit(&voice.sound);
    ma_audio_buffer_uninit(&voice.buffer);
    voice.samples.clear();
    voice.active = false;
}

}  // namespace

struct AudioEngine::Impl {
    ma_engine engine{};
    bool ready = false;
    std::array<Voice, kVoiceCount> voices{};
    int steal = 0;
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

    auto sound = std::unique_ptr<Sound>(new Sound());
    sound->m_Channels = channels;
    sound->m_SampleRate = sampleRate;
    sound->m_FrameCount = frameCount;
    sound->m_Samples.resize(static_cast<std::size_t>(frameCount) * static_cast<std::size_t>(channels));

    ma_uint64 framesRead = 0;
    const ma_result read = ma_decoder_read_pcm_frames(&decoder, sound->m_Samples.data(), frameCount, &framesRead);
    ma_decoder_uninit(&decoder);
    if (read != MA_SUCCESS || framesRead == 0) {
        Error("Failed to decode sound: {}", path.generic_string());
        return nullptr;
    }

    sound->m_FrameCount = framesRead;
    sound->m_Samples.resize(static_cast<std::size_t>(framesRead) * static_cast<std::size_t>(channels));
    return sound;
}

AudioEngine::AudioEngine()
    : m_Impl(std::make_unique<Impl>()) {
    const ma_engine_config config = ma_engine_config_init();
    if (ma_engine_init(&config, &m_Impl->engine) != MA_SUCCESS) {
        Warn("Audio device unavailable; playback disabled");
        return;
    }
    m_Impl->ready = true;
}

AudioEngine::~AudioEngine() {
    if (m_Impl == nullptr) {
        return;
    }
    for (Voice& voice : m_Impl->voices) {
        ReleaseVoice(voice);
    }
    if (m_Impl->ready) {
        ma_engine_uninit(&m_Impl->engine);
        m_Impl->ready = false;
    }
}

bool AudioEngine::IsReady() const {
    return m_Impl != nullptr && m_Impl->ready;
}

void AudioEngine::Play(const Sound& sound, float volume) {
    if (!IsReady() || !sound.IsValid() || sound.Samples() == nullptr) {
        return;
    }
    if (volume < 0.0f) {
        volume = 0.0f;
    }

    Voice* voice = nullptr;
    for (Voice& candidate : m_Impl->voices) {
        if (!candidate.active || !ma_sound_is_playing(&candidate.sound)) {
            voice = &candidate;
            break;
        }
    }
    if (voice == nullptr) {
        voice = &m_Impl->voices[static_cast<std::size_t>(m_Impl->steal)];
        m_Impl->steal = (m_Impl->steal + 1) % kVoiceCount;
    }

    ReleaseVoice(*voice);

    const std::size_t sampleCount =
        static_cast<std::size_t>(sound.FrameCount()) * static_cast<std::size_t>(sound.Channels());
    voice->samples.assign(sound.Samples(), sound.Samples() + sampleCount);

    ma_audio_buffer_config bufferConfig = ma_audio_buffer_config_init(
        ma_format_f32,
        static_cast<ma_uint32>(sound.Channels()),
        sound.FrameCount(),
        voice->samples.data(),
        nullptr);
    bufferConfig.sampleRate = static_cast<ma_uint32>(sound.SampleRate());
    if (ma_audio_buffer_init(&bufferConfig, &voice->buffer) != MA_SUCCESS) {
        voice->samples.clear();
        Error("Failed to start sound");
        return;
    }

    const ma_uint32 flags = MA_SOUND_FLAG_NO_SPATIALIZATION | MA_SOUND_FLAG_NO_PITCH;
    if (ma_sound_init_from_data_source(&m_Impl->engine, &voice->buffer, flags, nullptr, &voice->sound) != MA_SUCCESS) {
        ma_audio_buffer_uninit(&voice->buffer);
        voice->samples.clear();
        Error("Failed to start sound");
        return;
    }

    ma_sound_set_volume(&voice->sound, volume);
    if (ma_sound_start(&voice->sound) != MA_SUCCESS) {
        ma_sound_uninit(&voice->sound);
        ma_audio_buffer_uninit(&voice->buffer);
        voice->samples.clear();
        Error("Failed to start sound");
        return;
    }
    voice->active = true;
}

}  // namespace hyko
