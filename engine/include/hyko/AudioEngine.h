#pragma once

#include "hyko/Audio.h"

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace hyko {

struct AudioEngineDetail;

class Sound;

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

    // Streams from disk on the Music bus without decoding the whole file.
    VoiceHandle PlayStream(const std::filesystem::path& path, float volume = 1.0f, bool loop = true);

    // Fades out music that is already playing and fades this stream in.
    // A non-positive duration cuts over immediately.
    VoiceHandle CrossfadeMusic(const std::filesystem::path& path, float seconds, float volume = 1.0f);

    void Stop(VoiceHandle handle);
    void Pause(VoiceHandle handle);
    void Resume(VoiceHandle handle);
    void SetVolume(VoiceHandle handle, float volume);
    void SetPitch(VoiceHandle handle, float pitch);
    void SetPan(VoiceHandle handle, float pan);
    void SetLooping(VoiceHandle handle, bool loop);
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
