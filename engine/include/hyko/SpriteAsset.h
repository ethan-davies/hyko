#pragma once

#include "hyko/SpriteSheet.h"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace hyko {

enum class SpriteFilter {
    Nearest,
    Linear,
};

struct SpriteMetadata {
    std::string displayName;
    std::vector<std::string> tags;
    glm::vec2 pivot{0.5f, 0.5f};
    float pixelsPerUnit = 16.0f;
    SpriteFilter filter = SpriteFilter::Nearest;
    std::string defaultClip;
    std::string notes;
    // Empty uses the editor's built-in swatches. Stored only after the user edits them.
    std::vector<glm::vec4> palette;
};

// A named loop inside a sprite file. `frames` are indices into the sprite's grid.
struct SpriteClip {
    std::string name;
    float framesPerSecond = 8.0f;
    std::vector<int> frames;
};

// A PNG plus a sidecar `.meta` file that slices it into a uniform grid and stores metadata.
// Frame 0 is the top-left cell. Pixels are stored top-left origin, one buffer per frame.
// ResourceManager owns the object. Holders keep a SpriteHandle, so a paint is
// visible to every live handle and an unload cannot leave a dangling pointer.
class SpriteAsset {
public:
    struct Snapshot {
        int revision = 0;
        int frameWidth = 1;
        int frameHeight = 1;
        int columns = 1;
        std::vector<std::vector<unsigned char>> frames;
        std::vector<SpriteClip> clips;
        SpriteMetadata metadata;
    };

    static std::unique_ptr<SpriteAsset> CreateBlank(int frameWidth, int frameHeight);
    // Logs and returns null when the file cannot be read.
    static std::unique_ptr<SpriteAsset> TryLoad(const std::filesystem::path& path);

    // Writes the PNG and a `.meta` file beside it. `path` is the PNG. Remembers it for later reloads.
    bool Save(const std::filesystem::path& path);
    // Writes only the sidecar `.meta` file beside Path() without rewriting the PNG pixels.
    bool SaveMetadata() const;
    // Reads the file at Path() back into this object. False leaves it unchanged.
    bool Reload();

    TextureRegion Frame(int index) const;
    const unsigned char* Pixels(int frame) const;

    void SetPixel(int frame, int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a, bool refresh = true);
    // Uploads the current frames after a batch of SetPixel calls with refresh left false.
    void RefreshTexture();
    bool GetPixel(int frame, int x, int y, std::uint8_t& r, std::uint8_t& g, std::uint8_t& b, std::uint8_t& a) const;

    bool AddFrame();
    bool DuplicateFrame(int index);
    bool DeleteFrame(int index);
    bool SetFrameSize(int frameWidth, int frameHeight);
    // Replaces every frame by slicing `png` with the given cell size.
    bool ImportImage(const std::filesystem::path& png, int frameWidth, int frameHeight);

    int FrameCount() const { return static_cast<int>(m_Frames.size()); }
    int Columns() const { return m_Columns; }
    int Rows() const;
    int FrameWidth() const { return m_FrameWidth; }
    int FrameHeight() const { return m_FrameHeight; }
    int Revision() const { return m_Revision; }
    void Touch() { ++m_Revision; }

    const std::filesystem::path& Path() const { return m_Path; }
    const std::string& ImageName() const { return m_ImageName; }
    std::string DisplayName() const;
    const hyko::Texture* GetTexture() const { return m_Texture.get(); }

    SpriteMetadata& Metadata() { return m_Metadata; }
    const SpriteMetadata& Metadata() const { return m_Metadata; }
    void ApplyFilter();

    std::vector<SpriteClip>& Clips() { return m_Clips; }
    const std::vector<SpriteClip>& Clips() const { return m_Clips; }
    const SpriteClip* FindClip(const std::string& name) const;

    Snapshot Capture() const;
    void Restore(const Snapshot& snapshot);

private:
    bool WriteMeta(const std::filesystem::path& imagePath, int rows) const;
    void FitColumns();
    void RebuildTexture();

    int m_Revision = 0;
    int m_FrameWidth = 16;
    int m_FrameHeight = 16;
    int m_Columns = 1;
    std::vector<std::vector<unsigned char>> m_Frames;
    std::vector<SpriteClip> m_Clips;
    SpriteMetadata m_Metadata;
    std::unique_ptr<hyko::Texture> m_Texture;
    std::filesystem::path m_Path;
    std::string m_ImageName;
};

}  // namespace hyko
