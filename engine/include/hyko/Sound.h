#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace hyko {

// One decoded clip. Play copies the samples into the voice, so the clip can
// be unloaded while a copy is still playing.
class Sound {
public:
    Sound(const Sound&) = delete;
    Sound& operator=(const Sound&) = delete;

    bool IsValid() const { return m_FrameCount > 0; }

    const float* Samples() const { return m_Samples.data(); }
    int Channels() const { return m_Channels; }
    int SampleRate() const { return m_SampleRate; }
    std::uint64_t FrameCount() const { return m_FrameCount; }

    // Logs and returns null when the file cannot be decoded.
    static std::unique_ptr<Sound> TryLoad(const std::filesystem::path& path);

private:
    Sound() = default;

    std::vector<float> m_Samples;
    int m_Channels = 0;
    int m_SampleRate = 0;
    std::uint64_t m_FrameCount = 0;
};

}  // namespace hyko
