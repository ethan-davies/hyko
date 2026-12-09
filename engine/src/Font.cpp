#include "hyko/Font.h"

#include "hyko/Log.h"
#include "hyko/Renderer2D.h"
#include "hyko/Texture.h"

#include <algorithm>
#include <fstream>
#include <utility>
#include <vector>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

namespace hyko {
namespace {

std::vector<unsigned char> ReadFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    std::vector<unsigned char> bytes(std::istreambuf_iterator<char>(in), {});
    if (in.bad()) {
        return {};
    }
    return bytes;
}

bool BakeAtlas(
    const unsigned char* data,
    float pixelHeight,
    int atlas,
    int first,
    int count,
    std::vector<unsigned char>& alpha,
    stbtt_bakedchar* glyphs) {
    alpha.assign(static_cast<std::size_t>(atlas) * static_cast<std::size_t>(atlas), 0);
    const int used = stbtt_BakeFontBitmap(data, 0, pixelHeight, alpha.data(), atlas, atlas, first, count, glyphs);
    return used > 0;
}

}  // namespace

std::unique_ptr<Font> Font::TryLoad(const std::filesystem::path& path, float pixelHeight) {
    if (pixelHeight <= 0.0f) {
        Error("Failed to read font: {}", path.generic_string());
        return nullptr;
    }
    const std::vector<unsigned char> bytes = ReadFile(path);
    if (bytes.empty()) {
        Error("Failed to read font: {}", path.generic_string());
        return nullptr;
    }

    stbtt_fontinfo info;
    if (stbtt_InitFont(&info, bytes.data(), 0) == 0) {
        Error("Failed to read font: {}", path.generic_string());
        return nullptr;
    }

    const float scale = stbtt_ScaleForPixelHeight(&info, pixelHeight);
    if (scale <= 0.0f) {
        Error("Failed to read font: {}", path.generic_string());
        return nullptr;
    }

    stbtt_bakedchar baked[kGlyphCount];
    std::vector<unsigned char> alpha;
    int atlas = 512;
    bool bakedOk = false;
    for (; atlas <= 2048; atlas *= 2) {
        if (BakeAtlas(bytes.data(), pixelHeight, atlas, kFirstCodepoint, kGlyphCount, alpha, baked)) {
            bakedOk = true;
            break;
        }
    }
    if (!bakedOk) {
        Error("Failed to bake font atlas: {}", path.generic_string());
        return nullptr;
    }

    auto font = std::unique_ptr<Font>(new Font());
    font->m_BakePixelHeight = pixelHeight;
    int ascent = 0;
    int descent = 0;
    int lineGap = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
    font->m_LineHeight = static_cast<float>(ascent - descent + lineGap) * scale;
    font->m_AtlasWidth = atlas;
    font->m_AtlasHeight = atlas;

    const float inverse = 1.0f / static_cast<float>(atlas);
    for (int index = 0; index < kGlyphCount; ++index) {
        const stbtt_bakedchar& glyph = baked[index];
        Glyph& out = font->m_Glyphs[index];
        const float width = static_cast<float>(glyph.x1 - glyph.x0);
        const float height = static_cast<float>(glyph.y1 - glyph.y0);
        out.xAdvance = glyph.xadvance;
        out.x0 = glyph.xoff;
        out.x1 = glyph.xoff + width;
        out.y1 = -glyph.yoff;
        out.y0 = out.y1 - height;
        out.visible = width > 0.0f && height > 0.0f;
        out.s0 = static_cast<float>(glyph.x0) * inverse;
        out.s1 = static_cast<float>(glyph.x1) * inverse;
        out.t0 = 1.0f - static_cast<float>(glyph.y1) * inverse;
        out.t1 = 1.0f - static_cast<float>(glyph.y0) * inverse;
    }

    for (int previous = 0; previous < kGlyphCount; ++previous) {
        for (int index = 0; index < kGlyphCount; ++index) {
            const int kern = stbtt_GetCodepointKernAdvance(
                &info,
                kFirstCodepoint + previous,
                kFirstCodepoint + index);
            font->m_Kerning[previous * kGlyphCount + index] = static_cast<float>(kern) * scale;
        }
    }

    font->m_Pixels.resize(static_cast<std::size_t>(atlas) * static_cast<std::size_t>(atlas) * 4);
    for (int y = 0; y < atlas; ++y) {
        const int sourceY = atlas - 1 - y;
        for (int x = 0; x < atlas; ++x) {
            const unsigned char coverage = alpha[static_cast<std::size_t>(sourceY * atlas + x)];
            unsigned char* pixel = font->m_Pixels.data() + static_cast<std::size_t>((y * atlas + x) * 4);
            pixel[0] = 255;
            pixel[1] = 255;
            pixel[2] = 255;
            pixel[3] = coverage;
        }
    }
    return font;
}

Font::~Font() = default;

int Font::GlyphIndex(char character) const {
    const auto code = static_cast<unsigned char>(character);
    if (code < kFirstCodepoint || code >= kFirstCodepoint + kGlyphCount) {
        return static_cast<int>('?') - kFirstCodepoint;
    }
    return static_cast<int>(code) - kFirstCodepoint;
}

float Font::LineWidth(std::string_view line, float scale) const {
    float width = 0.0f;
    int previous = -1;
    for (char character : line) {
        if (character == '\r') {
            continue;
        }
        const int index = GlyphIndex(character);
        if (previous >= 0) {
            width += m_Kerning[previous * kGlyphCount + index] * scale;
        }
        width += m_Glyphs[index].xAdvance * scale;
        previous = index;
    }
    return width;
}

glm::vec2 Font::Measure(std::string_view text, float size, TextAlign align) const {
    (void)align;
    if (text.empty() || size <= 0.0f || m_BakePixelHeight <= 0.0f) {
        return glm::vec2(0.0f);
    }
    const float scale = size / m_BakePixelHeight;
    float maxWidth = 0.0f;
    int lines = 0;
    std::size_t cursor = 0;
    bool more = true;
    while (more) {
        const std::size_t newline = text.find('\n', cursor);
        more = newline != std::string_view::npos;
        const std::string_view line = text.substr(cursor, more ? newline - cursor : std::string_view::npos);
        maxWidth = std::max(maxWidth, LineWidth(line, scale));
        ++lines;
        if (!more) {
            break;
        }
        cursor = newline + 1;
    }
    return glm::vec2(maxWidth, static_cast<float>(lines) * m_LineHeight * scale);
}

void Font::EnsureTexture() const {
    if (m_Texture != nullptr || m_Pixels.empty() || m_AtlasWidth <= 0 || m_AtlasHeight <= 0) {
        return;
    }
    m_Texture = std::make_unique<Texture>(Texture::Create(m_AtlasWidth, m_AtlasHeight, m_Pixels.data()));
    m_Pixels.clear();
    m_Pixels.shrink_to_fit();
}

void Font::Draw(
    Renderer2D& renderer,
    std::string_view text,
    const glm::vec2& position,
    float size,
    const glm::vec4& color,
    TextAlign align) const {
    if (text.empty() || size <= 0.0f || m_BakePixelHeight <= 0.0f) {
        return;
    }
    EnsureTexture();
    if (m_Texture == nullptr) {
        return;
    }

    const float scale = size / m_BakePixelHeight;
    const float lineHeight = m_LineHeight * scale;
    float baseline = position.y;
    std::size_t cursor = 0;
    bool more = true;
    while (more) {
        const std::size_t newline = text.find('\n', cursor);
        more = newline != std::string_view::npos;
        const std::string_view line = text.substr(cursor, more ? newline - cursor : std::string_view::npos);
        const float width = LineWidth(line, scale);
        float pen = position.x;
        if (align == TextAlign::Center) {
            pen -= width * 0.5f;
        } else if (align == TextAlign::Right) {
            pen -= width;
        }

        int previous = -1;
        for (char character : line) {
            if (character == '\r') {
                continue;
            }
            const int index = GlyphIndex(character);
            if (previous >= 0) {
                pen += m_Kerning[previous * kGlyphCount + index] * scale;
            }
            const Glyph& glyph = m_Glyphs[index];
            const float quadWidth = (glyph.x1 - glyph.x0) * scale;
            const float quadHeight = (glyph.y1 - glyph.y0) * scale;
            if (glyph.visible && quadWidth > 0.0f && quadHeight > 0.0f) {
                const glm::vec2 center(
                    pen + (glyph.x0 + glyph.x1) * 0.5f * scale,
                    baseline + (glyph.y0 + glyph.y1) * 0.5f * scale);
                renderer.DrawQuad(
                    center,
                    0.0f,
                    glm::vec2(quadWidth, quadHeight),
                    color,
                    m_Texture.get(),
                    glm::vec2(glyph.s0, glyph.t0),
                    glm::vec2(glyph.s1, glyph.t1));
            }
            pen += glyph.xAdvance * scale;
            previous = index;
        }

        if (!more) {
            break;
        }
        cursor = newline + 1;
        baseline -= lineHeight;
    }
}

}  // namespace hyko
