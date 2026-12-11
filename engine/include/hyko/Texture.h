#pragma once

#include "hyko/AssetDatabase.h"

#include <cstdint>
#include <filesystem>
#include <optional>

namespace hyko {

class Texture {
public:
    // Logs and returns nullopt when the file cannot be read.
    static std::optional<Texture> TryLoad(const std::filesystem::path& path);
    static std::optional<Texture> TryLoad(const std::filesystem::path& path, const TextureImportSettings& settings);
    static Texture White();
    static Texture Create(int width, int height, const unsigned char* rgba);

    ~Texture();

    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
    Texture(Texture&& other) noexcept;
    Texture& operator=(Texture&& other) noexcept;

    void Bind(int slot = 0) const;
    // Replaces the pixels. The size may change. `rgba` is bottom-left origin, matching Create.
    void SetPixels(int width, int height, const unsigned char* rgba);
    // Keeps this texture's id and filter. False leaves the pixels unchanged.
    bool ReloadFromFile(const std::filesystem::path& path);
    bool ReloadFromFile(const std::filesystem::path& path, const TextureImportSettings& settings);
    void ApplyImportSettings(const TextureImportSettings& settings);
    void SetNearest(bool nearest);

    std::uint32_t Id() const { return m_Id; }
    int Width() const { return m_Width; }
    int Height() const { return m_Height; }

private:
    Texture(std::uint32_t id, int width, int height);

    std::uint32_t m_Id = 0;
    int m_Width = 0;
    int m_Height = 0;
    bool m_Nearest = false;
    TextureImportSettings m_Settings;
};

}  // namespace hyko
