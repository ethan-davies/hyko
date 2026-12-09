#include "hyko/SpriteSheet.h"

namespace hyko {

SpriteSheet::SpriteSheet(const Texture* texture, int columns, int rows)
    : m_Texture(texture)
    , m_Columns(columns > 0 ? columns : 1)
    , m_Rows(rows > 0 ? rows : 1) {}

TextureRegion SpriteSheet::Frame(int index) const {
    const int count = FrameCount();
    int wrapped = count > 0 ? index % count : 0;
    if (wrapped < 0) {
        wrapped += count;
    }

    const int column = wrapped % m_Columns;
    const int row = wrapped / m_Columns;
    const float columns = static_cast<float>(m_Columns);
    const float rows = static_cast<float>(m_Rows);
    const float u0 = static_cast<float>(column) / columns;
    const float u1 = static_cast<float>(column + 1) / columns;
    // Row 0 is the top of the source image, which is the high end of V.
    const float v1 = 1.0f - static_cast<float>(row) / rows;
    const float v0 = 1.0f - static_cast<float>(row + 1) / rows;
    return TextureRegion{m_Texture, glm::vec2(u0, v0), glm::vec2(u1, v1)};
}

SpriteAnimation::SpriteAnimation(const SpriteSheet& sheet, float framesPerSecond)
    : m_Sheet(&sheet)
    , m_FramesPerSecond(framesPerSecond > 0.0f ? framesPerSecond : 0.0f)
    , m_Current(sheet.Frame(0)) {}

void SpriteAnimation::Update(float dt) {
    if (m_Sheet == nullptr || m_FramesPerSecond <= 0.0f || dt <= 0.0f) {
        return;
    }
    const int count = m_Sheet->FrameCount();
    if (count <= 0) {
        return;
    }

    m_Accumulator += dt;
    const float frameDuration = 1.0f / m_FramesPerSecond;
    while (m_Accumulator >= frameDuration) {
        m_Accumulator -= frameDuration;
        m_Frame = (m_Frame + 1) % count;
    }
    m_Current = m_Sheet->Frame(m_Frame);
}

void SpriteAnimation::SetFramesPerSecond(float framesPerSecond) {
    m_FramesPerSecond = framesPerSecond > 0.0f ? framesPerSecond : 0.0f;
}

}  // namespace hyko
