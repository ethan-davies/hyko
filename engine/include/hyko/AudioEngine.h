#pragma once

#include <memory>

namespace hyko {

class Sound;

// Device playback. If no device is available, Play does nothing.
class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool IsReady() const;
    // Copies `sound` into a voice. Overlapping calls use a small pool of voices.
    void Play(const Sound& sound, float volume = 1.0f);

private:
    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};

}  // namespace hyko
