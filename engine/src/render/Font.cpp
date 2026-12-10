#include "hyko/Font.h"

#include "hyko/Log.h"
#include "hyko/Renderer2D.h"
#include "hyko/Texture.h"

#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <utility>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

namespace hyko {
namespace {

constexpr int kAtlasMin = 512;
constexpr int kAtlasMax = 4096;
constexpr float kDiagonal = 0.70710678f;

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

bool DecodeUtf8(std::string_view text, std::size_t& index, std::uint32_t& codepoint) {
    if (index >= text.size()) {
        return false;
    }
    const auto lead = static_cast<unsigned char>(text[index]);
    if (lead < 0x80) {
        codepoint = lead;
        ++index;
        return true;
    }

    int extra = 0;
    std::uint32_t value = 0;
    if ((lead & 0xE0) == 0xC0) {
        extra = 1;
        value = lead & 0x1F;
    } else if ((lead & 0xF0) == 0xE0) {
        extra = 2;
        value = lead & 0x0F;
    } else if ((lead & 0xF8) == 0xF0) {
        extra = 3;
        value = lead & 0x07;
    } else {
        codepoint = static_cast<std::uint32_t>('?');
        ++index;
        return true;
    }
    if (index + static_cast<std::size_t>(extra) >= text.size()) {
        codepoint = static_cast<std::uint32_t>('?');
        ++index;
        return true;
    }
    for (int step = 0; step < extra; ++step) {
        const auto next = static_cast<unsigned char>(text[index + 1 + static_cast<std::size_t>(step)]);
        if ((next & 0xC0) != 0x80) {
            codepoint = static_cast<std::uint32_t>('?');
            ++index;
            return true;
        }
        value = (value << 6) | (next & 0x3F);
    }
    const bool overlong = (extra == 1 && value < 0x80) || (extra == 2 && value < 0x800) || (extra == 3 && value < 0x10000);
    if (overlong || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) {
        codepoint = static_cast<std::uint32_t>('?');
        ++index;
        return true;
    }
    codepoint = value;
    index += static_cast<std::size_t>(extra) + 1;
    return true;
}

}  // namespace

struct Font::Face {
    std::vector<unsigned char> bytes;
    stbtt_fontinfo info{};
    float pixelScale = 1.0f;
};

std::unique_ptr<Font> Font::TryLoad(const std::filesystem::path& path, float pixelHeight) {
    if (pixelHeight <= 0.0f) {
        Error("Failed to read font: {}", path.generic_string());
        return nullptr;
    }

    auto face = std::make_unique<Face>();
    face->bytes = ReadFile(path);
    if (face->bytes.empty() || stbtt_InitFont(&face->info, face->bytes.data(), 0) == 0) {
        Error("Failed to read font: {}", path.generic_string());
        return nullptr;
    }
    face->pixelScale = stbtt_ScaleForPixelHeight(&face->info, pixelHeight);
    if (face->pixelScale <= 0.0f) {
        Error("Failed to read font: {}", path.generic_string());
        return nullptr;
    }

    auto font = std::unique_ptr<Font>(new Font());
    int ascent = 0;
    int descent = 0;
    int lineGap = 0;
    stbtt_GetFontVMetrics(&face->info, &ascent, &descent, &lineGap);
    font->m_Face = std::move(face);
    font->m_BakePixelHeight = pixelHeight;
    font->m_Ascent = static_cast<float>(ascent) * font->m_Face->pixelScale;
    font->m_LineHeight = static_cast<float>(ascent - descent + lineGap) * font->m_Face->pixelScale;
    font->m_AtlasSize = kAtlasMin;
    font->m_Alpha.assign(static_cast<std::size_t>(kAtlasMin) * static_cast<std::size_t>(kAtlasMin), 0);
    font->m_PenX = 1;
    font->m_PenY = 1;
    font->m_RowHeight = 0;

    for (int codepoint = 32; codepoint <= 126; ++codepoint) {
        if (!font->BakeGlyph(static_cast<std::uint32_t>(codepoint)) && codepoint == static_cast<int>('?')) {
            Error("Failed to bake font atlas: {}", path.generic_string());
            return nullptr;
        }
    }
    return font;
}

Font::~Font() = default;

bool Font::GrowAtlas() const {
    if (m_AtlasSize >= kAtlasMax) {
        return false;
    }
    const int next = m_AtlasSize * 2;
    std::vector<unsigned char> bigger(static_cast<std::size_t>(next) * static_cast<std::size_t>(next), 0);
    for (int row = 0; row < m_AtlasSize; ++row) {
        std::memcpy(
            bigger.data() + static_cast<std::size_t>(row * next),
            m_Alpha.data() + static_cast<std::size_t>(row * m_AtlasSize),
            static_cast<std::size_t>(m_AtlasSize));
    }
    m_Alpha = std::move(bigger);
    m_AtlasSize = next;
    m_Dirty = true;
    return true;
}

bool Font::Place(int width, int height, int& x, int& y) const {
    if (width <= 0 || height <= 0) {
        x = 0;
        y = 0;
        return true;
    }
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (m_PenX > 1 && m_PenX + width > m_AtlasSize) {
            const int nextY = m_PenY + m_RowHeight + 1;
            if (nextY + height <= m_AtlasSize) {
                m_PenX = 1;
                m_PenY = nextY;
                m_RowHeight = 0;
            }
        }
        if (m_PenX + width <= m_AtlasSize && m_PenY + height <= m_AtlasSize) {
            x = m_PenX;
            y = m_PenY;
            m_PenX += width + 1;
            m_RowHeight = std::max(m_RowHeight, height);
            return true;
        }
        if (!GrowAtlas()) {
            return false;
        }
    }
    return false;
}

bool Font::BakeGlyph(std::uint32_t codepoint) const {
    if (m_Face == nullptr || m_Glyphs.find(codepoint) != m_Glyphs.end()) {
        return m_Glyphs.find(codepoint) != m_Glyphs.end();
    }
    const int glyphIndex = stbtt_FindGlyphIndex(&m_Face->info, static_cast<int>(codepoint));
    if (glyphIndex == 0) {
        return false;
    }

    int advance = 0;
    int leftBearing = 0;
    stbtt_GetGlyphHMetrics(&m_Face->info, glyphIndex, &advance, &leftBearing);
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
    stbtt_GetGlyphBitmapBox(&m_Face->info, glyphIndex, m_Face->pixelScale, m_Face->pixelScale, &x0, &y0, &x1, &y1);

    Glyph glyph;
    glyph.xAdvance = static_cast<float>(advance) * m_Face->pixelScale;
    glyph.x0 = static_cast<float>(x0);
    glyph.x1 = static_cast<float>(x1);
    glyph.y1 = static_cast<float>(-y0);
    glyph.y0 = static_cast<float>(-y1);

    const int width = x1 - x0;
    const int height = y1 - y0;
    if (width > 0 && height > 0) {
        int placeX = 0;
        int placeY = 0;
        if (!Place(width + 2, height + 2, placeX, placeY)) {
            return false;
        }
        std::vector<unsigned char> bitmap(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
        stbtt_MakeGlyphBitmap(
            &m_Face->info,
            bitmap.data(),
            width,
            height,
            width,
            m_Face->pixelScale,
            m_Face->pixelScale,
            glyphIndex);
        const int destX = placeX + 1;
        const int destY = placeY + 1;
        for (int row = 0; row < height; ++row) {
            std::memcpy(
                m_Alpha.data() + static_cast<std::size_t>((destY + row) * m_AtlasSize + destX),
                bitmap.data() + static_cast<std::size_t>(row * width),
                static_cast<std::size_t>(width));
        }
        glyph.px = destX;
        glyph.py = destY;
        glyph.gw = width;
        glyph.gh = height;
        glyph.visible = true;
        m_Dirty = true;
    }
    m_Glyphs.emplace(codepoint, glyph);
    return true;
}

const Font::Glyph& Font::GlyphFor(std::uint32_t codepoint) const {
    if (const auto found = m_Glyphs.find(codepoint); found != m_Glyphs.end()) {
        return found->second;
    }
    if (BakeGlyph(codepoint)) {
        return m_Glyphs.at(codepoint);
    }
    if (codepoint != static_cast<std::uint32_t>('?')) {
        const Glyph fallback = GlyphFor(static_cast<std::uint32_t>('?'));
        return m_Glyphs.emplace(codepoint, fallback).first->second;
    }
    Glyph empty;
    empty.xAdvance = m_BakePixelHeight * 0.5f;
    return m_Glyphs.emplace(codepoint, empty).first->second;
}

float Font::Kern(std::uint32_t previous, std::uint32_t current) const {
    const std::uint64_t key = (static_cast<std::uint64_t>(previous) << 32) | current;
    if (const auto found = m_Kerning.find(key); found != m_Kerning.end()) {
        return found->second;
    }
    float value = 0.0f;
    if (m_Face != nullptr) {
        value = static_cast<float>(stbtt_GetCodepointKernAdvance(
                    &m_Face->info,
                    static_cast<int>(previous),
                    static_cast<int>(current))) *
            m_Face->pixelScale;
    }
    return m_Kerning.emplace(key, value).first->second;
}

float Font::LineWidth(std::string_view line, float scale) const {
    float width = 0.0f;
    std::uint32_t previous = 0;
    bool hasPrevious = false;
    std::size_t index = 0;
    std::uint32_t codepoint = 0;
    while (DecodeUtf8(line, index, codepoint)) {
        if (codepoint == '\r') {
            continue;
        }
        if (hasPrevious) {
            width += Kern(previous, codepoint) * scale;
        }
        const Glyph glyph = GlyphFor(codepoint);
        width += glyph.xAdvance * scale;
        previous = codepoint;
        hasPrevious = true;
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

float Font::Ascent(float size) const {
    if (size <= 0.0f || m_BakePixelHeight <= 0.0f) {
        return 0.0f;
    }
    return m_Ascent * (size / m_BakePixelHeight);
}

void Font::Prepare(std::string_view text) const {
    std::size_t index = 0;
    std::uint32_t codepoint = 0;
    while (DecodeUtf8(text, index, codepoint)) {
        if (codepoint == '\n' || codepoint == '\r') {
            continue;
        }
        (void)GlyphFor(codepoint);
    }
}

void Font::EnsureTexture() const {
    if (!m_Dirty || m_Alpha.empty() || m_AtlasSize <= 0) {
        return;
    }
    std::vector<unsigned char> rgba(static_cast<std::size_t>(m_AtlasSize) * static_cast<std::size_t>(m_AtlasSize) * 4);
    for (int y = 0; y < m_AtlasSize; ++y) {
        const int sourceY = m_AtlasSize - 1 - y;
        for (int x = 0; x < m_AtlasSize; ++x) {
            const unsigned char coverage = m_Alpha[static_cast<std::size_t>(sourceY * m_AtlasSize + x)];
            unsigned char* pixel = rgba.data() + static_cast<std::size_t>((y * m_AtlasSize + x) * 4);
            pixel[0] = 255;
            pixel[1] = 255;
            pixel[2] = 255;
            pixel[3] = coverage;
        }
    }
    if (m_Texture == nullptr) {
        m_Texture = std::make_unique<Texture>(Texture::Create(m_AtlasSize, m_AtlasSize, rgba.data()));
    } else {
        m_Texture->SetPixels(m_AtlasSize, m_AtlasSize, rgba.data());
    }
    m_Dirty = false;
}

void Font::DrawRun(
    Renderer2D& renderer,
    std::string_view text,
    const glm::vec3& origin,
    const glm::vec3& axisX,
    const glm::vec3& axisY,
    float size,
    const glm::vec4& color,
    TextAlign align) const {
    if (m_Texture == nullptr || color.a <= 0.0f) {
        return;
    }
    const float scale = size / m_BakePixelHeight;
    const float lineHeight = m_LineHeight * scale;
    float baseline = 0.0f;
    std::size_t cursor = 0;
    bool more = true;
    while (more) {
        const std::size_t newline = text.find('\n', cursor);
        more = newline != std::string_view::npos;
        const std::string_view line = text.substr(cursor, more ? newline - cursor : std::string_view::npos);
        const float width = LineWidth(line, scale);
        float pen = 0.0f;
        if (align == TextAlign::Center) {
            pen -= width * 0.5f;
        } else if (align == TextAlign::Right) {
            pen -= width;
        }

        std::uint32_t previous = 0;
        bool hasPrevious = false;
        std::size_t index = 0;
        std::uint32_t codepoint = 0;
        while (DecodeUtf8(line, index, codepoint)) {
            if (codepoint == '\r') {
                continue;
            }
            if (hasPrevious) {
                pen += Kern(previous, codepoint) * scale;
            }
            const Glyph glyph = GlyphFor(codepoint);
            const float quadWidth = (glyph.x1 - glyph.x0) * scale;
            const float quadHeight = (glyph.y1 - glyph.y0) * scale;
            if (glyph.visible && quadWidth > 0.0f && quadHeight > 0.0f && glyph.gw > 0 && glyph.gh > 0) {
                const float localX = pen + (glyph.x0 + glyph.x1) * 0.5f * scale;
                const float localY = baseline + (glyph.y0 + glyph.y1) * 0.5f * scale;
                const glm::vec3 center = origin + axisX * localX + axisY * localY;
                const float inverse = 1.0f / static_cast<float>(m_AtlasSize);
                const glm::vec2 uvMin(
                    static_cast<float>(glyph.px) * inverse,
                    1.0f - static_cast<float>(glyph.py + glyph.gh) * inverse);
                const glm::vec2 uvMax(
                    static_cast<float>(glyph.px + glyph.gw) * inverse,
                    1.0f - static_cast<float>(glyph.py) * inverse);
                glm::vec3 axisZ = glm::cross(axisX, axisY);
                if (glm::dot(axisZ, axisZ) > 1.0e-8f) {
                    axisZ = glm::normalize(axisZ);
                }
                glm::mat4 transform(1.0f);
                transform[0] = glm::vec4(axisX * quadWidth, 0.0f);
                transform[1] = glm::vec4(axisY * quadHeight, 0.0f);
                transform[2] = glm::vec4(axisZ, 0.0f);
                transform[3] = glm::vec4(center, 1.0f);
                renderer.DrawQuad(transform, color, m_Texture.get(), uvMin, uvMax);
            }
            pen += glyph.xAdvance * scale;
            previous = codepoint;
            hasPrevious = true;
        }

        if (!more) {
            break;
        }
        cursor = newline + 1;
        baseline -= lineHeight;
    }
}

void Font::Draw(
    Renderer2D& renderer,
    std::string_view text,
    const glm::vec2& position,
    float size,
    const glm::vec4& color,
    TextAlign align) const {
    TextStyle style;
    style.color = color;
    Draw(renderer, text, glm::vec3(position, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), size, style, align);
}

void Font::Draw(
    Renderer2D& renderer,
    std::string_view text,
    const glm::vec2& position,
    float size,
    const TextStyle& style,
    TextAlign align) const {
    Draw(renderer, text, glm::vec3(position, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), size, style, align);
}

void Font::Draw(
    Renderer2D& renderer,
    std::string_view text,
    const glm::vec3& origin,
    const glm::vec3& axisX,
    const glm::vec3& axisY,
    float size,
    const TextStyle& style,
    TextAlign align) const {
    if (text.empty() || size <= 0.0f || m_BakePixelHeight <= 0.0f) {
        return;
    }
    Prepare(text);
    EnsureTexture();
    if (m_Texture == nullptr) {
        return;
    }

    const bool shadow = style.shadowColor.a > 0.0f && (style.shadowOffset.x != 0.0f || style.shadowOffset.y != 0.0f);
    if (shadow) {
        const glm::vec3 shadowOrigin = origin + axisX * style.shadowOffset.x + axisY * style.shadowOffset.y;
        DrawRun(renderer, text, shadowOrigin, axisX, axisY, size, style.shadowColor, align);
    }
    if (style.outline > 0.0f && style.outlineColor.a > 0.0f) {
        const glm::vec2 directions[8] = {
            {1.0f, 0.0f},
            {-1.0f, 0.0f},
            {0.0f, 1.0f},
            {0.0f, -1.0f},
            {kDiagonal, kDiagonal},
            {kDiagonal, -kDiagonal},
            {-kDiagonal, kDiagonal},
            {-kDiagonal, -kDiagonal},
        };
        for (const glm::vec2& direction : directions) {
            const glm::vec3 outlineOrigin = origin + axisX * (direction.x * style.outline) + axisY * (direction.y * style.outline);
            DrawRun(renderer, text, outlineOrigin, axisX, axisY, size, style.outlineColor, align);
        }
    }
    DrawRun(renderer, text, origin, axisX, axisY, size, style.color, align);
}

}  // namespace hyko
