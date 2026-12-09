#pragma once

#include "hyko/Texture.h"

#include <glm/vec2.hpp>

namespace hyko {

// A rectangle of a texture the caller already resolved. `texture` does not own
// the image and is valid only while that owner is alive.
struct TextureRegion {
    const Texture* texture = nullptr;
    glm::vec2 uvMin{0.0f, 0.0f};
    glm::vec2 uvMax{1.0f, 1.0f};
};

// Uniform grid over a texture the caller owns. Frame 0 is the top-left cell of
// the source image. File loads flip into OpenGL's bottom-left origin, so that
// cell sits at V = 1.
class SpriteSheet {
public:
    SpriteSheet(const Texture* texture, int columns, int rows);

    TextureRegion Frame(int index) const;

    int Columns() const { return m_Columns; }
    int Rows() const { return m_Rows; }
    int FrameCount() const { return m_Columns * m_Rows; }

private:
    const Texture* m_Texture = nullptr;
    int m_Columns = 1;
    int m_Rows = 1;
};

class SpriteAnimation {
public:
    SpriteAnimation(const SpriteSheet& sheet, float framesPerSecond);

    void Update(float dt);
    void SetFramesPerSecond(float framesPerSecond);

    float FramesPerSecond() const { return m_FramesPerSecond; }
    const TextureRegion& CurrentFrame() const { return m_Current; }
    int FrameIndex() const { return m_Frame; }

private:
    const SpriteSheet* m_Sheet = nullptr;
    float m_FramesPerSecond = 0.0f;
    float m_Accumulator = 0.0f;
    int m_Frame = 0;
    TextureRegion m_Current;
};

}  // namespace hyko
