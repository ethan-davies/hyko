#pragma once

#include <cstdint>

namespace hyko {

// Mixer buses. Master is the parent of Music and Sfx.
enum class AudioBus : int {
    Master = 0,
    Music = 1,
    Sfx = 2,
};

enum class AudioRolloff : int {
    Inverse = 0,
    Linear = 1,
    Exponential = 2,
};

// Index plus generation. Index 0 is null. A stopped voice bumps its generation
// so a stale handle no longer changes that slot.
struct VoiceHandle {
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    constexpr bool IsNull() const { return index == 0; }

    friend constexpr bool operator==(VoiceHandle, VoiceHandle) = default;

    // Packed form used across the script ABI. 0 is null.
    constexpr std::uint64_t Pack() const {
        return (static_cast<std::uint64_t>(generation) << 32) | index;
    }

    static constexpr VoiceHandle Unpack(std::uint64_t packed) {
        VoiceHandle handle;
        handle.index = static_cast<std::uint32_t>(packed);
        handle.generation = static_cast<std::uint32_t>(packed >> 32);
        return handle;
    }
};

}  // namespace hyko
