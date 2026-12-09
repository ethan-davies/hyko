#pragma once

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <filesystem>
#include <memory>
#include <string_view>
#include <vector>

namespace hyko {

class Renderer2D;
class Texture;

enum class TextAlign {
    Left,
    Center,
    Right,
};

// ASCII glyph atlas. `size` is the em height in the active camera's units.
// Draw submits one quad per glyph through Renderer2D.
class Font {
public:
    // Logs and returns null when the file cannot be read or the atlas cannot be built.
    static std::unique_ptr<Font> TryLoad(const std::filesystem::path& path, float pixelHeight = 48.0f);
    ~Font();

    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;

    // Width and height of `text`. Alignment does not change the size; Draw uses it as the anchor.
    glm::vec2 Measure(std::string_view text, float size, TextAlign align = TextAlign::Left) const;
    // `position` is the baseline anchor of the first line. Later lines step down.
    void Draw(
        Renderer2D& renderer,
        std::string_view text,
        const glm::vec2& position,
        float size,
        const glm::vec4& color,
        TextAlign align = TextAlign::Left) const;

private:
    Font() = default;

    struct Glyph {
        float x0 = 0.0f;
        float y0 = 0.0f;
        float x1 = 0.0f;
        float y1 = 0.0f;
        float s0 = 0.0f;
        float t0 = 0.0f;
        float s1 = 0.0f;
        float t1 = 0.0f;
        float xAdvance = 0.0f;
        bool visible = false;
    };

    static constexpr int kFirstCodepoint = 32;
    static constexpr int kGlyphCount = 95;

    int GlyphIndex(char character) const;
    float LineWidth(std::string_view line, float scale) const;
    void EnsureTexture() const;

    float m_BakePixelHeight = 48.0f;
    float m_LineHeight = 0.0f;
    int m_AtlasWidth = 0;
    int m_AtlasHeight = 0;
    Glyph m_Glyphs[kGlyphCount]{};
    float m_Kerning[kGlyphCount * kGlyphCount]{};
    mutable std::unique_ptr<Texture> m_Texture;
    mutable std::vector<unsigned char> m_Pixels;
};

}  // namespace hyko
