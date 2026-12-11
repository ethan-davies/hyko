#include "hyko/Sound.h"

#include "hyko/AssetPack.h"
#include "hyko/Log.h"

#include <miniaudio.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace hyko {
std::unique_ptr<Sound> Sound::TryLoad(const std::filesystem::path& path) {
    std::vector<std::uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        Error("Failed to load sound: {}", path.generic_string());
        return nullptr;
    }
    const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
    ma_decoder decoder;
    if (ma_decoder_init_memory(bytes.data(), bytes.size(), &config, &decoder) != MA_SUCCESS) {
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

bool Sound::ReloadFromFile(const std::filesystem::path& path) {
    std::unique_ptr<Sound> fresh = TryLoad(path);
    if (!fresh || !fresh->IsValid()) {
        return false;
    }
    m_Data = std::move(fresh->m_Data);
    return true;
}
}  // namespace hyko
