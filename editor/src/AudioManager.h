#pragma once

#include "hyko/AudioEngine.h"

#include <functional>

class AudioManager {
public:
    void Draw(hyko::AudioEngine& audio, const std::function<void()>& onMixChanged);

    bool IsOpen() const { return m_Open; }
    void SetOpen(bool open) { m_Open = open; }

private:
    bool m_Open = false;
};
