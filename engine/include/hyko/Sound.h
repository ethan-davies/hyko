#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace hyko {

// Immutable decoded PCM. Voices share this allocation instead of copying it.
struct PcmData {
    std::vector<float> samples;
    int channels = 0;
    int sampleRate = 0;
    std::uint64_t frameCount = 0;
};

// One decoded clip. Playback holds `Shared()`, so the samples stay alive if
// this object is destroyed while a voice is still playing.
class Sound {
public:
    Sound(const Sound&) = delete;
    Sound& operator=(const Sound&) = delete;

    bool IsValid() const {
        return m_Data != nullptr && m_Data->frameCount > 0 && !m_Data->samples.empty();
    }

    const float* Samples() const { return m_Data != nullptr ? m_Data->samples.data() : nullptr; }
    int Channels() const { return m_Data != nullptr ? m_Data->channels : 0; }
    int SampleRate() const { return m_Data != nullptr ? m_Data->sampleRate : 0; }
    std::uint64_t FrameCount() const { return m_Data != nullptr ? m_Data->frameCount : 0; }

    std::shared_ptr<const PcmData> Shared() const { return m_Data; }

    // Logs and returns null when the file cannot be decoded.
    static std::unique_ptr<Sound> TryLoad(const std::filesystem::path& path);
    // Replaces the decoded PCM in place. Active voices keep playing the old Shared() buffer.
    bool ReloadFromFile(const std::filesystem::path& path);

private:
    Sound() = default;

    std::shared_ptr<PcmData> m_Data;
};

}  // namespace hyko
