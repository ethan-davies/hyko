#pragma once

#include "hyko/Audio.h"

#include <glm/vec3.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace hyko {

struct AudioEngineDetail;

class Sound;

struct SpatialAudioParams {
    glm::vec3 position{0.0f};
    float minDistance = 1.0f;
    float maxDistance = 50.0f;
    float rolloff = 1.0f;
    AudioRolloff model = AudioRolloff::Inverse;
    bool enabled = true;
};

// One voice that is currently reserved. Finished voices disappear on Update().
struct VoiceInfo {
    VoiceHandle handle;
    AudioBus bus = AudioBus::Sfx;
    std::string label;
    float volume = 1.0f;
    float pitch = 1.0f;
    float pan = 0.0f;
    bool looping = false;
    bool paused = false;
    bool playing = false;
    bool streaming = false;
    bool spatialized = false;
    glm::vec3 position{0.0f};
};

// Device playback. If no device is available, play calls return a null handle
// and bus levels are still stored.
class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool IsReady() const;

    // Drops voices that have reached the end. Paused voices stay reserved.
    void Update();
    void StopAll();

    // Shares the clip's PCM with the voice. Overlapping plays use the SFX pool.
    // Null when the device is missing or the clip cannot start.
    VoiceHandle Play(const Sound& sound, float volume = 1.0f, std::string_view label = {});

    // Plays a clip with optional 3D/2D spatialization on the requested bus.
    VoiceHandle PlaySpatial(
        const Sound& sound,
        float volume,
        bool loop,
        AudioBus bus,
        const SpatialAudioParams& spatial,
        std::string_view label = {});

    // Streams from disk on the Music bus without decoding the whole file.
    VoiceHandle PlayStream(const std::filesystem::path& path, float volume = 1.0f, bool loop = true);

    // Fades out music that is already playing and fades this stream in.
    // A non-positive duration cuts over immediately.
    VoiceHandle CrossfadeMusic(const std::filesystem::path& path, float seconds, float volume = 1.0f);

    void SetListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up);

    void Stop(VoiceHandle handle);
    void Pause(VoiceHandle handle);
    void Resume(VoiceHandle handle);
    void SetVolume(VoiceHandle handle, float volume);
    void SetPitch(VoiceHandle handle, float pitch);
    void SetPan(VoiceHandle handle, float pan);
    void SetLooping(VoiceHandle handle, bool loop);
    void SetSpatializationEnabled(VoiceHandle handle, bool enabled);
    void SetPosition(VoiceHandle handle, const glm::vec3& position);
    void SetDistanceAttenuation(
        VoiceHandle handle,
        float minDistance,
        float maxDistance,
        float rolloff,
        AudioRolloff model);
    void FadeOut(VoiceHandle handle, float seconds);
    bool IsPlaying(VoiceHandle handle) const;

    // Mute silences the bus and keeps the stored volume for when it is unmuted.
    void SetBusVolume(AudioBus bus, float volume);
    float BusVolume(AudioBus bus) const;
    void SetBusMuted(AudioBus bus, bool muted);
    bool BusMuted(AudioBus bus) const;

    bool SaveBuses(const std::filesystem::path& path) const;
    bool LoadBuses(const std::filesystem::path& path);

    std::vector<VoiceInfo> ActiveVoices() const;

private:
    struct Impl;
    friend struct AudioEngineDetail;
    std::unique_ptr<Impl> m_Impl;
};

}  // namespace hyko
