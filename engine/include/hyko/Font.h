#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace hyko {

class Renderer2D;
class Texture;

enum class TextAlign {
    Left,
    Center,
    Right,
};

// Extra passes drawn behind the fill. Widths are in the same units as `size`.
// A zero outline, a zero shadow offset, or an alpha of 0 skips that pass.
struct TextStyle {
    glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float outline = 0.0f;
    glm::vec4 outlineColor{0.0f, 0.0f, 0.0f, 1.0f};
    glm::vec2 shadowOffset{0.0f, 0.0f};
    glm::vec4 shadowColor{0.0f, 0.0f, 0.0f, 0.0f};
};

// Glyph atlas. ASCII is baked at load. Other codepoints are rasterized on demand
// into the same atlas. `size` is the em height in the units of the draw basis.
// Draw submits one quad per glyph through Renderer2D.
class Font {
public:
    // Logs and returns null when the file cannot be read or the atlas cannot be built.
    static std::unique_ptr<Font> TryLoad(const std::filesystem::path& path, float pixelHeight = 48.0f);
    ~Font();

    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;

    // Width and height of `text`. Alignment does not change the size. Draw uses it as the anchor.
    glm::vec2 Measure(std::string_view text, float size, TextAlign align = TextAlign::Left) const;
    // Distance from the baseline to the top of a line, in the same units as `size`.
    float Ascent(float size) const;

    // `position` is the baseline anchor of the first line. Later lines step down.
    void Draw(
        Renderer2D& renderer,
        std::string_view text,
        const glm::vec2& position,
        float size,
        const glm::vec4& color,
        TextAlign align = TextAlign::Left) const;
    void Draw(
        Renderer2D& renderer,
        std::string_view text,
        const glm::vec2& position,
        float size,
        const TextStyle& style,
        TextAlign align = TextAlign::Left) const;
    // `origin` is the first baseline. `axisX` and `axisY` are the local unit axes,
    // already scaled by the entity when the caller wants that.
    void Draw(
        Renderer2D& renderer,
        std::string_view text,
        const glm::vec3& origin,
        const glm::vec3& axisX,
        const glm::vec3& axisY,
        float size,
        const TextStyle& style,
        TextAlign align = TextAlign::Left) const;

private:
    Font() = default;

    struct Face;

    struct Glyph {
        float x0 = 0.0f;
        float y0 = 0.0f;
        float x1 = 0.0f;
        float y1 = 0.0f;
        float xAdvance = 0.0f;
        int px = 0;
        int py = 0;
        int gw = 0;
        int gh = 0;
        bool visible = false;
    };

    bool BakeGlyph(std::uint32_t codepoint) const;
    const Glyph& GlyphFor(std::uint32_t codepoint) const;
    float Kern(std::uint32_t previous, std::uint32_t current) const;
    float LineWidth(std::string_view line, float scale) const;
    bool Place(int width, int height, int& x, int& y) const;
    bool GrowAtlas() const;
    void Prepare(std::string_view text) const;
    void EnsureTexture() const;
    void DrawRun(
        Renderer2D& renderer,
        std::string_view text,
        const glm::vec3& origin,
        const glm::vec3& axisX,
        const glm::vec3& axisY,
        float size,
        const glm::vec4& color,
        TextAlign align) const;

    std::unique_ptr<Face> m_Face;
    float m_BakePixelHeight = 48.0f;
    float m_Ascent = 0.0f;
    float m_LineHeight = 0.0f;
    mutable int m_AtlasSize = 0;
    mutable int m_PenX = 1;
    mutable int m_PenY = 1;
    mutable int m_RowHeight = 0;
    mutable bool m_Dirty = false;
    mutable std::unordered_map<std::uint32_t, Glyph> m_Glyphs;
    mutable std::unordered_map<std::uint64_t, float> m_Kerning;
    mutable std::vector<unsigned char> m_Alpha;
    mutable std::unique_ptr<Texture> m_Texture;
};

}  // namespace hyko
