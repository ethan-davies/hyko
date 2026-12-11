#include "hyko/Texture.h"

#include "hyko/AssetPack.h"
#include "hyko/Log.h"

#include <glad/gl.h>

#include <cstdint>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

namespace hyko {

namespace {

GLint GlWrap(TextureWrapMode mode) {
    switch (mode) {
        case TextureWrapMode::Repeat:
            return GL_REPEAT;
        case TextureWrapMode::MirroredRepeat:
            return GL_MIRRORED_REPEAT;
        case TextureWrapMode::ClampToEdge:
        default:
            return GL_CLAMP_TO_EDGE;
    }
}

void ApplyGlParams(const TextureImportSettings& settings) {
    const bool nearest = settings.filter == TextureFilterMode::Nearest;
    const GLint minFilter = settings.mipmaps
        ? (nearest ? GL_NEAREST_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_LINEAR)
        : (nearest ? GL_NEAREST : GL_LINEAR);
    const GLint magFilter = nearest ? GL_NEAREST : GL_LINEAR;
    const GLint wrap = GlWrap(settings.wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
}

std::uint32_t UploadRgba(int width, int height, const unsigned char* rgba, const TextureImportSettings& settings = {}) {
    std::uint32_t id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    const GLint internalFormat = settings.srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8;
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (settings.mipmaps) {
        glGenerateMipmap(GL_TEXTURE_2D);
    }
    ApplyGlParams(settings);
    glBindTexture(GL_TEXTURE_2D, 0);
    return id;
}

}  // namespace

Texture::Texture(std::uint32_t id, int width, int height)
    : m_Id(id)
    , m_Width(width)
    , m_Height(height) {}

std::optional<Texture> Texture::TryLoad(const std::filesystem::path& path) {
    return TryLoad(path, TextureImportSettings{});
}

std::optional<Texture> Texture::TryLoad(const std::filesystem::path& path, const TextureImportSettings& settings) {
    std::vector<std::uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        Error("Failed to load texture: {}", path.generic_string());
        return std::nullopt;
    }
    stbi_set_flip_vertically_on_load(1);
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* pixels = stbi_load_from_memory(
        bytes.empty() ? nullptr : bytes.data(),
        static_cast<int>(bytes.size()),
        &width,
        &height,
        &channels,
        4);
    if (pixels == nullptr || width <= 0 || height <= 0) {
        const char* reason = stbi_failure_reason();
        Error("Failed to load texture: {} ({})", path.generic_string(), reason != nullptr ? reason : "unknown error");
        if (pixels != nullptr) {
            stbi_image_free(pixels);
        }
        return std::nullopt;
    }

    Texture texture(UploadRgba(width, height, pixels, settings), width, height);
    texture.m_Settings = settings;
    texture.m_Nearest = settings.filter == TextureFilterMode::Nearest;
    stbi_image_free(pixels);
    return texture;
}

Texture Texture::White() {
    const unsigned char pixel[4] = {255, 255, 255, 255};
    return Create(1, 1, pixel);
}

Texture Texture::Create(int width, int height, const unsigned char* rgba) {
    if (width <= 0 || height <= 0 || rgba == nullptr) {
        Error("Failed to create texture ({}x{})", width, height);
        const unsigned char magenta[4] = {255, 0, 255, 255};
        return Texture(UploadRgba(1, 1, magenta), 1, 1);
    }
    return Texture(UploadRgba(width, height, rgba), width, height);
}

Texture::~Texture() {
    if (m_Id != 0) {
        glDeleteTextures(1, &m_Id);
        m_Id = 0;
    }
}

Texture::Texture(Texture&& other) noexcept
    : m_Id(other.m_Id)
    , m_Width(other.m_Width)
    , m_Height(other.m_Height)
    , m_Nearest(other.m_Nearest)
    , m_Settings(other.m_Settings) {
    other.m_Id = 0;
    other.m_Width = 0;
    other.m_Height = 0;
    other.m_Nearest = false;
    other.m_Settings = {};
}

Texture& Texture::operator=(Texture&& other) noexcept {
    if (this == &other) {
        return *this;
    }
    if (m_Id != 0) {
        glDeleteTextures(1, &m_Id);
    }
    m_Id = other.m_Id;
    m_Width = other.m_Width;
    m_Height = other.m_Height;
    m_Nearest = other.m_Nearest;
    m_Settings = other.m_Settings;
    other.m_Id = 0;
    other.m_Width = 0;
    other.m_Height = 0;
    other.m_Nearest = false;
    other.m_Settings = {};
    return *this;
}

void Texture::Bind(int slot) const {
    glActiveTexture(GL_TEXTURE0 + static_cast<unsigned>(slot));
    glBindTexture(GL_TEXTURE_2D, m_Id);
}

void Texture::SetPixels(int width, int height, const unsigned char* rgba) {
    if (width <= 0 || height <= 0 || rgba == nullptr) {
        Error("Failed to update texture ({}x{})", width, height);
        return;
    }
    if (m_Id == 0) {
        m_Id = UploadRgba(width, height, rgba);
    } else {
        glBindTexture(GL_TEXTURE_2D, m_Id);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    m_Width = width;
    m_Height = height;
    SetNearest(m_Nearest);
}

bool Texture::ReloadFromFile(const std::filesystem::path& path) {
    return ReloadFromFile(path, m_Settings);
}

bool Texture::ReloadFromFile(const std::filesystem::path& path, const TextureImportSettings& settings) {
    std::vector<std::uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        Error("Failed to load texture: {}", path.generic_string());
        return false;
    }
    stbi_set_flip_vertically_on_load(1);
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* pixels = stbi_load_from_memory(
        bytes.empty() ? nullptr : bytes.data(),
        static_cast<int>(bytes.size()),
        &width,
        &height,
        &channels,
        4);
    if (pixels == nullptr || width <= 0 || height <= 0) {
        const char* reason = stbi_failure_reason();
        Error("Failed to load texture: {} ({})", path.generic_string(), reason != nullptr ? reason : "unknown error");
        if (pixels != nullptr) {
            stbi_image_free(pixels);
        }
        return false;
    }
    m_Settings = settings;
    m_Nearest = settings.filter == TextureFilterMode::Nearest;
    if (m_Id == 0) {
        m_Id = UploadRgba(width, height, pixels, settings);
    } else {
        const GLint internalFormat = settings.srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8;
        glBindTexture(GL_TEXTURE_2D, m_Id);
        glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        if (settings.mipmaps) {
            glGenerateMipmap(GL_TEXTURE_2D);
        }
        ApplyGlParams(settings);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    m_Width = width;
    m_Height = height;
    stbi_image_free(pixels);
    return true;
}

void Texture::ApplyImportSettings(const TextureImportSettings& settings) {
    m_Settings = settings;
    m_Nearest = settings.filter == TextureFilterMode::Nearest;
    if (m_Id == 0) {
        return;
    }
    glBindTexture(GL_TEXTURE_2D, m_Id);
    if (settings.mipmaps) {
        glGenerateMipmap(GL_TEXTURE_2D);
    }
    ApplyGlParams(settings);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Texture::SetNearest(bool nearest) {
    m_Nearest = nearest;
    m_Settings.filter = nearest ? TextureFilterMode::Nearest : TextureFilterMode::Linear;
    if (m_Id == 0) {
        return;
    }
    glBindTexture(GL_TEXTURE_2D, m_Id);
    ApplyGlParams(m_Settings);
    glBindTexture(GL_TEXTURE_2D, 0);
}

}  // namespace hyko
