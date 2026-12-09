#include "hyko/AudioEngine.h"
#include "hyko/Sound.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <vector>

namespace {

int g_Failures = 0;

void Expect(bool condition, const char* expression) {
    if (condition) {
        return;
    }
    std::cerr << "FAIL " << expression << '\n';
    ++g_Failures;
}

#define CHECK(condition) Expect(static_cast<bool>(condition), #condition)

void WriteWav(const std::filesystem::path& path) {
    constexpr std::uint32_t sampleRate = 44100;
    constexpr std::uint16_t channels = 1;
    constexpr std::uint16_t bits = 16;
    constexpr std::uint32_t frames = 64;
    constexpr std::uint32_t dataBytes = frames * channels * (bits / 8);
    constexpr std::uint32_t riffSize = 36 + dataBytes;

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    auto write = [&](const void* data, std::size_t size) {
        out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    };
    auto write16 = [&](std::uint16_t value) { write(&value, sizeof(value)); };
    auto write32 = [&](std::uint32_t value) { write(&value, sizeof(value)); };

    write("RIFF", 4);
    write32(riffSize);
    write("WAVE", 4);
    write("fmt ", 4);
    write32(16);
    write16(1);
    write16(channels);
    write32(sampleRate);
    write32(sampleRate * channels * bits / 8);
    write16(channels * bits / 8);
    write16(bits);
    write("data", 4);
    write32(dataBytes);
    const std::vector<std::int16_t> samples(frames, 1000);
    write(samples.data(), dataBytes);
}

void CheckClip(const std::filesystem::path& wav) {
    const std::unique_ptr<hyko::Sound> sound = hyko::Sound::TryLoad(wav);
    CHECK(sound != nullptr);
    if (sound == nullptr) {
        return;
    }
    CHECK(sound->IsValid());
    CHECK(sound->Channels() == 1);
    CHECK(sound->SampleRate() == 44100);
    CHECK(sound->FrameCount() == 64);

    const std::shared_ptr<const hyko::PcmData> clip = sound->Shared();
    CHECK(clip != nullptr);
    CHECK(clip.use_count() == 2);
    CHECK(clip->samples.data() == sound->Samples());

    {
        hyko::AudioEngine engine;
        engine.Stop({});
        engine.Pause({});
        engine.Resume({});
        engine.FadeOut({}, 0.25f);
        engine.SetVolume({}, 1.0f);
        engine.SetPitch({}, 0.0f);
        engine.SetPan({}, 4.0f);
        engine.SetLooping({}, true);
        CHECK(!engine.IsPlaying({}));
        CHECK(engine.ActiveVoices().empty());
        CHECK(engine.PlayStream({}, 1.0f).IsNull());
        CHECK(engine.CrossfadeMusic({}, 0.5f).IsNull());

        if (engine.IsReady()) {
            const hyko::VoiceHandle first = engine.Play(*sound, 1.0f, "a");
            const hyko::VoiceHandle second = engine.Play(*sound, 0.5f, "b");
            CHECK(!first.IsNull());
            CHECK(!second.IsNull());
            CHECK(first != second);
            CHECK(clip.use_count() == 4);

            engine.SetPitch(first, 1.25f);
            engine.SetPan(second, -0.5f);
            engine.SetLooping(first, true);
            engine.Pause(first);
            CHECK(!engine.IsPlaying(first));
            engine.Resume(first);

            bool foundFirst = false;
            bool foundSecond = false;
            for (const hyko::VoiceInfo& info : engine.ActiveVoices()) {
                if (info.handle == first) {
                    foundFirst = true;
                    CHECK(info.label == "a");
                    CHECK(info.pitch == 1.25f);
                    CHECK(info.looping);
                    CHECK(info.bus == hyko::AudioBus::Sfx);
                }
                if (info.handle == second) {
                    foundSecond = true;
                    CHECK(info.pan == -0.5f);
                    CHECK(!info.streaming);
                }
            }
            CHECK(foundFirst);
            CHECK(foundSecond);

            engine.Stop(second);
            CHECK(clip.use_count() == 3);
            engine.SetVolume(second, 0.2f);
            CHECK(!engine.IsPlaying(second));
        }
    }
    CHECK(clip.use_count() == 2);
}

void CheckBuses(const std::filesystem::path& settings, const std::filesystem::path& garbage) {
    hyko::AudioEngine engine;
    engine.SetBusVolume(hyko::AudioBus::Music, -2.0f);
    CHECK(engine.BusVolume(hyko::AudioBus::Music) == 0.0f);
    engine.SetBusVolume(hyko::AudioBus::Music, std::numeric_limits<float>::quiet_NaN());
    CHECK(engine.BusVolume(hyko::AudioBus::Music) == 0.0f);

    engine.SetBusVolume(hyko::AudioBus::Master, 0.5f);
    engine.SetBusVolume(hyko::AudioBus::Music, 0.25f);
    engine.SetBusVolume(hyko::AudioBus::Sfx, 0.5f);
    engine.SetBusMuted(hyko::AudioBus::Sfx, true);
    CHECK(engine.BusMuted(hyko::AudioBus::Sfx));
    CHECK(engine.BusVolume(hyko::AudioBus::Sfx) == 0.5f);
    CHECK(!engine.BusMuted(hyko::AudioBus::Master));

    CHECK(!engine.SaveBuses({}));
    CHECK(!engine.LoadBuses({}));
    CHECK(!engine.LoadBuses(settings));
    CHECK(engine.SaveBuses(settings));

    {
        std::ofstream out(garbage, std::ios::trunc);
        out << "{";
    }
    CHECK(!engine.LoadBuses(garbage));
    CHECK(engine.BusVolume(hyko::AudioBus::Music) == 0.25f);

    hyko::AudioEngine loaded;
    CHECK(loaded.LoadBuses(settings));
    CHECK(loaded.BusVolume(hyko::AudioBus::Master) == 0.5f);
    CHECK(loaded.BusVolume(hyko::AudioBus::Music) == 0.25f);
    CHECK(loaded.BusVolume(hyko::AudioBus::Sfx) == 0.5f);
    CHECK(loaded.BusMuted(hyko::AudioBus::Sfx));
    CHECK(!loaded.BusMuted(hyko::AudioBus::Music));
}

}  // namespace

int main() {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "hyko_audio_test";
    std::error_code error;
    std::filesystem::create_directories(root, error);
    const std::filesystem::path wav = root / "tone.wav";
    const std::filesystem::path settings = root / "buses.json";
    const std::filesystem::path garbage = root / "broken.json";
    WriteWav(wav);

    CheckClip(wav);
    CheckBuses(settings, garbage);

    std::filesystem::remove_all(root, error);
    if (g_Failures != 0) {
        std::cerr << g_Failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}
