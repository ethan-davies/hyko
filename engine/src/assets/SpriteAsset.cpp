#include "hyko/SpriteAsset.h"

#include "hyko/AssetPack.h"
#include "hyko/Log.h"

#include <nlohmann/json.hpp>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "stb_image.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstring>
#include <fstream>
#include <utility>
#include <vector>

namespace hyko {
namespace {

unsigned char* LoadRgba(const std::filesystem::path& path, int* width, int* height, int* channels) {
    std::vector<std::uint8_t> bytes;
    if (!ReadFileBytes(path, bytes) || bytes.empty() || bytes.size() > static_cast<std::size_t>(INT_MAX)) {
        return nullptr;
    }
    return stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), width, height, channels, 4);
}

constexpr int kMaxImageSize = 4096;
constexpr int kMaxFrameSize = kMaxImageSize;
constexpr int kMaxFrames = 256;

using json = nlohmann::json;

int ClampFrameSize(int size) {
    return std::clamp(size, 1, kMaxFrameSize);
}

int PixelBytes(int width, int height) {
    return width * height * 4;
}

void CopyOverlap(
    std::vector<unsigned char>& dst,
    int dstWidth,
    int dstHeight,
    const std::vector<unsigned char>& src,
    int srcWidth,
    int srcHeight) {
    dst.assign(static_cast<std::size_t>(PixelBytes(dstWidth, dstHeight)), 0);
    const int copyWidth = std::min(dstWidth, srcWidth);
    const int copyHeight = std::min(dstHeight, srcHeight);
    for (int y = 0; y < copyHeight; ++y) {
        const std::size_t srcIndex = static_cast<std::size_t>(y * srcWidth * 4);
        const std::size_t dstIndex = static_cast<std::size_t>(y * dstWidth * 4);
        std::memcpy(dst.data() + dstIndex, src.data() + srcIndex, static_cast<std::size_t>(copyWidth * 4));
    }
}

std::string LowerExtension(const std::filesystem::path& path) {
    std::string extension = path.extension().string();
    for (char& character : extension) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return extension;
}

std::filesystem::path MetaPath(const std::filesystem::path& image) {
    std::filesystem::path meta = image;
    meta.replace_extension(".meta");
    return meta;
}

bool ReadMeta(const std::filesystem::path& path, json& doc) {
    std::ifstream in(path);
    if (!in) {
        return false;
    }
    try {
        doc = json::parse(in);
    } catch (const json::exception&) {
        return false;
    }
    return doc.is_object();
}

void ReadClips(const json& doc, int frameCount, std::vector<SpriteClip>& clips) {
    if (!doc.contains("animations") || !doc.at("animations").is_array()) {
        return;
    }
    for (const json& node : doc.at("animations")) {
        if (!node.is_object() || !node.contains("name") || !node.at("name").is_string()) {
            continue;
        }
        SpriteClip clip;
        clip.name = node.at("name").get<std::string>();
        if (node.contains("fps") && node.at("fps").is_number()) {
            clip.framesPerSecond = node.at("fps").get<float>();
        }
        if (node.contains("frames") && node.at("frames").is_array()) {
            for (const json& frame : node.at("frames")) {
                if (!frame.is_number_integer()) {
                    continue;
                }
                const int index = frame.get<int>();
                if (index >= 0 && index < frameCount) {
                    clip.frames.push_back(index);
                }
            }
        }
        if (!clip.name.empty()) {
            clips.push_back(std::move(clip));
        }
    }
}

void ReadMetadata(const json& doc, SpriteMetadata& meta) {
    if (doc.contains("name") && doc.at("name").is_string()) {
        meta.displayName = doc.at("name").get<std::string>();
    }
    if (doc.contains("tags") && doc.at("tags").is_array()) {
        meta.tags.clear();
        for (const json& tag : doc.at("tags")) {
            if (tag.is_string()) {
                std::string value = tag.get<std::string>();
                if (!value.empty()) {
                    meta.tags.push_back(std::move(value));
                }
            }
        }
    }
    if (doc.contains("pivot") && doc.at("pivot").is_array() && doc.at("pivot").size() == 2 &&
        doc.at("pivot")[0].is_number() && doc.at("pivot")[1].is_number()) {
        meta.pivot.x = doc.at("pivot")[0].get<float>();
        meta.pivot.y = doc.at("pivot")[1].get<float>();
    }
    if (doc.contains("pixelsPerUnit") && doc.at("pixelsPerUnit").is_number()) {
        meta.pixelsPerUnit = std::max(0.01f, doc.at("pixelsPerUnit").get<float>());
    }
    if (doc.contains("filter") && doc.at("filter").is_string()) {
        const std::string filter = doc.at("filter").get<std::string>();
        meta.filter = (filter == "linear" || filter == "Linear") ? SpriteFilter::Linear : SpriteFilter::Nearest;
    }
    if (doc.contains("defaultClip") && doc.at("defaultClip").is_string()) {
        meta.defaultClip = doc.at("defaultClip").get<std::string>();
    }
    if (doc.contains("notes") && doc.at("notes").is_string()) {
        meta.notes = doc.at("notes").get<std::string>();
    }
    if (doc.contains("palette") && doc.at("palette").is_array()) {
        meta.palette.clear();
        for (const json& color : doc.at("palette")) {
            if (!color.is_array() || color.size() < 3 || !color.at(0).is_number() || !color.at(1).is_number() ||
                !color.at(2).is_number()) {
                continue;
            }
            glm::vec4 value(color.at(0).get<float>(), color.at(1).get<float>(), color.at(2).get<float>(), 1.0f);
            if (color.size() >= 4 && color.at(3).is_number()) {
                value.w = color.at(3).get<float>();
            }
            meta.palette.push_back(value);
        }
    }
}

std::vector<unsigned char> Slice(
    const unsigned char* image,
    int imageWidth,
    int frameWidth,
    int frameHeight,
    int column,
    int row) {
    std::vector<unsigned char> frame(static_cast<std::size_t>(PixelBytes(frameWidth, frameHeight)), 0);
    for (int y = 0; y < frameHeight; ++y) {
        const int srcX = column * frameWidth;
        const int srcY = row * frameHeight + y;
        const std::size_t srcIndex = static_cast<std::size_t>((srcY * imageWidth + srcX) * 4);
        const std::size_t dstIndex = static_cast<std::size_t>(y * frameWidth * 4);
        std::memcpy(frame.data() + dstIndex, image + srcIndex, static_cast<std::size_t>(frameWidth * 4));
    }
    return frame;
}

}  // namespace

std::unique_ptr<SpriteAsset> SpriteAsset::CreateBlank(int frameWidth, int frameHeight) {
    auto sprite = std::make_unique<SpriteAsset>();
    sprite->m_FrameWidth = ClampFrameSize(frameWidth);
    sprite->m_FrameHeight = ClampFrameSize(frameHeight);
    sprite->m_Columns = 1;
    sprite->m_Frames.push_back(
        std::vector<unsigned char>(static_cast<std::size_t>(PixelBytes(sprite->m_FrameWidth, sprite->m_FrameHeight)), 0));
    sprite->m_Revision = 1;
    sprite->RebuildTexture();
    return sprite;
}

std::unique_ptr<SpriteAsset> SpriteAsset::TryLoad(const std::filesystem::path& path) {
    std::filesystem::path imagePath = path;
    json doc;
    bool haveMeta = false;
    if (LowerExtension(path) == ".sprite") {
        if (!ReadMeta(path, doc) || !doc.contains("image") || !doc.at("image").is_string()) {
            Error("Could not read sprite {}", path.generic_string());
            return nullptr;
        }
        imagePath = path.parent_path() / std::filesystem::path(doc.at("image").get<std::string>());
        haveMeta = true;
    } else {
        const std::filesystem::path meta = MetaPath(path);
        std::error_code error;
        if (std::filesystem::exists(meta, error) && !error) {
            if (!ReadMeta(meta, doc)) {
                Warn("Could not read sprite metadata {}", meta.generic_string());
            } else {
                haveMeta = true;
            }
        }
    }

    stbi_set_flip_vertically_on_load(0);
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* pixels = LoadRgba(imagePath, &width, &height, &channels);
    stbi_set_flip_vertically_on_load(1);
    if (pixels == nullptr || width <= 0 || height <= 0 || width > kMaxImageSize || height > kMaxImageSize) {
        const char* reason = stbi_failure_reason();
        Error(
            "Failed to load sprite image: {} ({})",
            imagePath.generic_string(),
            pixels == nullptr ? (reason != nullptr ? reason : "unknown error") : "image is too large");
        if (pixels != nullptr) {
            stbi_image_free(pixels);
        }
        return nullptr;
    }

    int frameWidth = width;
    int frameHeight = height;
    int columns = 1;
    int rows = 1;
    if (haveMeta) {
        if (doc.contains("frameWidth") && doc.at("frameWidth").is_number_integer()) {
            frameWidth = doc.at("frameWidth").get<int>();
        }
        if (doc.contains("frameHeight") && doc.at("frameHeight").is_number_integer()) {
            frameHeight = doc.at("frameHeight").get<int>();
        }
        if (doc.contains("columns") && doc.at("columns").is_number_integer()) {
            columns = doc.at("columns").get<int>();
        }
        if (doc.contains("rows") && doc.at("rows").is_number_integer()) {
            rows = doc.at("rows").get<int>();
        }
        frameWidth = std::clamp(frameWidth, 1, width);
        frameHeight = std::clamp(frameHeight, 1, height);
        columns = std::clamp(columns, 1, width / frameWidth);
        rows = std::clamp(rows, 1, height / frameHeight);
        if (columns * rows > kMaxFrames) {
            rows = std::max(1, kMaxFrames / columns);
        }
    }

    auto sprite = std::make_unique<SpriteAsset>();
    sprite->m_Path = imagePath;
    sprite->m_ImageName = imagePath.filename().string();
    sprite->m_FrameWidth = frameWidth;
    sprite->m_FrameHeight = frameHeight;
    sprite->m_Columns = columns;
    sprite->m_Frames.reserve(static_cast<std::size_t>(columns * rows));
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            sprite->m_Frames.push_back(Slice(pixels, width, frameWidth, frameHeight, column, row));
        }
    }
    stbi_image_free(pixels);
    if (haveMeta) {
        ReadClips(doc, sprite->FrameCount(), sprite->m_Clips);
        ReadMetadata(doc, sprite->m_Metadata);
    }
    sprite->RebuildTexture();
    return sprite;
}

bool SpriteAsset::WriteMeta(const std::filesystem::path& imagePath, int rows) const {
    json animations = json::array();
    for (const SpriteClip& clip : m_Clips) {
        json node;
        node["name"] = clip.name;
        node["fps"] = clip.framesPerSecond;
        node["frames"] = clip.frames;
        animations.push_back(std::move(node));
    }

    json doc;
    doc["version"] = 2;
    doc["frameWidth"] = m_FrameWidth;
    doc["frameHeight"] = m_FrameHeight;
    doc["columns"] = m_Columns;
    doc["rows"] = rows;
    if (!m_Metadata.displayName.empty()) {
        doc["name"] = m_Metadata.displayName;
    }
    if (!m_Metadata.tags.empty()) {
        doc["tags"] = m_Metadata.tags;
    }
    doc["pivot"] = {m_Metadata.pivot.x, m_Metadata.pivot.y};
    doc["pixelsPerUnit"] = m_Metadata.pixelsPerUnit;
    doc["filter"] = m_Metadata.filter == SpriteFilter::Linear ? "linear" : "nearest";
    if (!m_Metadata.defaultClip.empty()) {
        doc["defaultClip"] = m_Metadata.defaultClip;
    }
    if (!m_Metadata.notes.empty()) {
        doc["notes"] = m_Metadata.notes;
    }
    if (!m_Metadata.palette.empty()) {
        json palette = json::array();
        for (const glm::vec4& color : m_Metadata.palette) {
            palette.push_back(json::array({color.r, color.g, color.b, color.a}));
        }
        doc["palette"] = std::move(palette);
    }
    doc["animations"] = std::move(animations);

    const std::filesystem::path metaPath = MetaPath(imagePath);
    std::ofstream out(metaPath, std::ios::binary);
    if (!out) {
        Error("Could not write sprite metadata {}", metaPath.generic_string());
        return false;
    }
    out << doc.dump(2) << '\n';
    if (!out) {
        Error("Could not write sprite metadata {}", metaPath.generic_string());
        return false;
    }
    return true;
}

bool SpriteAsset::SaveMetadata() const {
    if (m_Path.empty()) {
        return false;
    }
    return WriteMeta(m_Path, Rows());
}

std::string SpriteAsset::DisplayName() const {
    if (!m_Metadata.displayName.empty()) {
        return m_Metadata.displayName;
    }
    if (!m_Path.empty()) {
        const std::string stem = m_Path.stem().string();
        if (!stem.empty()) {
            return stem;
        }
        return m_Path.filename().string();
    }
    return "Untitled";
}

void SpriteAsset::ApplyFilter() {
    if (m_Texture != nullptr) {
        m_Texture->SetNearest(m_Metadata.filter == SpriteFilter::Nearest);
    }
}

bool SpriteAsset::Save(const std::filesystem::path& path) {
    if (path.empty() || FrameCount() <= 0) {
        return false;
    }

    std::filesystem::path imagePath = path;
    if (LowerExtension(imagePath) != ".png") {
        imagePath.replace_extension(".png");
    }

    std::error_code error;
    if (imagePath.has_parent_path()) {
        std::filesystem::create_directories(imagePath.parent_path(), error);
        if (error) {
            Error("Could not create {}: {}", imagePath.parent_path().generic_string(), error.message());
            return false;
        }
    }

    m_ImageName = imagePath.filename().string();

    FitColumns();
    const int rows = Rows();
    const int width = m_Columns * m_FrameWidth;
    const int height = rows * m_FrameHeight;
    std::vector<unsigned char> image(static_cast<std::size_t>(PixelBytes(width, height)), 0);
    for (int index = 0; index < FrameCount(); ++index) {
        const int column = index % m_Columns;
        const int row = index / m_Columns;
        const std::vector<unsigned char>& frame = m_Frames[static_cast<std::size_t>(index)];
        for (int y = 0; y < m_FrameHeight; ++y) {
            const int dstX = column * m_FrameWidth;
            const int dstY = row * m_FrameHeight + y;
            const std::size_t dst = static_cast<std::size_t>((dstY * width + dstX) * 4);
            const std::size_t src = static_cast<std::size_t>(y * m_FrameWidth * 4);
            std::memcpy(image.data() + dst, frame.data() + src, static_cast<std::size_t>(m_FrameWidth * 4));
        }
    }

    if (stbi_write_png(imagePath.string().c_str(), width, height, 4, image.data(), width * 4) == 0) {
        Error("Could not write sprite image {}", imagePath.generic_string());
        return false;
    }

    if (!WriteMeta(imagePath, rows)) {
        return false;
    }

    m_Path = imagePath;
    RebuildTexture();
    return true;
}

bool SpriteAsset::Reload() {
    if (m_Path.empty()) {
        return false;
    }
    const std::unique_ptr<SpriteAsset> loaded = TryLoad(m_Path);
    if (loaded == nullptr) {
        return false;
    }
    m_FrameWidth = loaded->m_FrameWidth;
    m_FrameHeight = loaded->m_FrameHeight;
    m_Columns = loaded->m_Columns;
    m_Frames = std::move(loaded->m_Frames);
    m_Clips = std::move(loaded->m_Clips);
    m_Metadata = std::move(loaded->m_Metadata);
    m_ImageName = loaded->m_ImageName;
    Touch();
    RebuildTexture();
    return true;
}

int SpriteAsset::Rows() const {
    if (m_Columns <= 0 || m_Frames.empty()) {
        return 1;
    }
    return std::max(1, (FrameCount() + m_Columns - 1) / m_Columns);
}

TextureRegion SpriteAsset::Frame(int index) const {
    if (m_Texture == nullptr || FrameCount() <= 0) {
        return {};
    }
    const SpriteSheet sheet(m_Texture.get(), m_Columns, Rows());
    return sheet.Frame(index);
}

const unsigned char* SpriteAsset::Pixels(int frame) const {
    if (frame < 0 || frame >= FrameCount()) {
        return nullptr;
    }
    return m_Frames[static_cast<std::size_t>(frame)].data();
}

void SpriteAsset::SetPixel(
    int frame, int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a, bool refresh) {
    if (frame < 0 || frame >= FrameCount() || x < 0 || y < 0 || x >= m_FrameWidth || y >= m_FrameHeight) {
        return;
    }
    unsigned char* pixel = m_Frames[static_cast<std::size_t>(frame)].data() + static_cast<std::size_t>((y * m_FrameWidth + x) * 4);
    if (pixel[0] == r && pixel[1] == g && pixel[2] == b && pixel[3] == a) {
        return;
    }
    pixel[0] = r;
    pixel[1] = g;
    pixel[2] = b;
    pixel[3] = a;
    if (refresh) {
        RebuildTexture();
    }
}

void SpriteAsset::RefreshTexture() {
    RebuildTexture();
}

bool SpriteAsset::GetPixel(int frame, int x, int y, std::uint8_t& r, std::uint8_t& g, std::uint8_t& b, std::uint8_t& a) const {
    const unsigned char* pixels = Pixels(frame);
    if (pixels == nullptr || x < 0 || y < 0 || x >= m_FrameWidth || y >= m_FrameHeight) {
        return false;
    }
    const unsigned char* pixel = pixels + static_cast<std::size_t>((y * m_FrameWidth + x) * 4);
    r = pixel[0];
    g = pixel[1];
    b = pixel[2];
    a = pixel[3];
    return true;
}

bool SpriteAsset::AddFrame() {
    if (FrameCount() >= kMaxFrames) {
        Warn("A sprite cannot have more than {} frames", kMaxFrames);
        return false;
    }
    m_Frames.push_back(std::vector<unsigned char>(static_cast<std::size_t>(PixelBytes(m_FrameWidth, m_FrameHeight)), 0));
    FitColumns();
    RebuildTexture();
    return true;
}

bool SpriteAsset::DuplicateFrame(int index) {
    if (index < 0 || index >= FrameCount() || FrameCount() >= kMaxFrames) {
        return false;
    }
    m_Frames.insert(m_Frames.begin() + index + 1, m_Frames[static_cast<std::size_t>(index)]);
    for (SpriteClip& clip : m_Clips) {
        for (int& frame : clip.frames) {
            if (frame > index) {
                ++frame;
            }
        }
    }
    FitColumns();
    RebuildTexture();
    return true;
}

bool SpriteAsset::DeleteFrame(int index) {
    if (FrameCount() <= 1 || index < 0 || index >= FrameCount()) {
        return false;
    }
    m_Frames.erase(m_Frames.begin() + index);
    for (SpriteClip& clip : m_Clips) {
        std::vector<int> next;
        next.reserve(clip.frames.size());
        for (int frame : clip.frames) {
            if (frame == index) {
                continue;
            }
            if (frame > index) {
                --frame;
            }
            next.push_back(frame);
        }
        clip.frames = std::move(next);
    }
    FitColumns();
    RebuildTexture();
    return true;
}

bool SpriteAsset::SetFrameSize(int frameWidth, int frameHeight) {
    frameWidth = ClampFrameSize(frameWidth);
    frameHeight = ClampFrameSize(frameHeight);
    if (frameWidth == m_FrameWidth && frameHeight == m_FrameHeight) {
        return true;
    }
    for (std::vector<unsigned char>& frame : m_Frames) {
        std::vector<unsigned char> resized;
        CopyOverlap(resized, frameWidth, frameHeight, frame, m_FrameWidth, m_FrameHeight);
        frame = std::move(resized);
    }
    m_FrameWidth = frameWidth;
    m_FrameHeight = frameHeight;
    RebuildTexture();
    return true;
}

bool SpriteAsset::ImportImage(const std::filesystem::path& png, int frameWidth, int frameHeight) {
    frameWidth = ClampFrameSize(frameWidth);
    frameHeight = ClampFrameSize(frameHeight);
    stbi_set_flip_vertically_on_load(0);
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* pixels = LoadRgba(png, &width, &height, &channels);
    stbi_set_flip_vertically_on_load(1);
    if (pixels == nullptr || width <= 0 || height <= 0) {
        const char* reason = stbi_failure_reason();
        Error("Failed to import image: {} ({})", png.generic_string(), reason != nullptr ? reason : "unknown error");
        if (pixels != nullptr) {
            stbi_image_free(pixels);
        }
        return false;
    }
    if (width > kMaxImageSize || height > kMaxImageSize) {
        Error("Image {} is larger than {} pixels on a side", png.generic_string(), kMaxImageSize);
        stbi_image_free(pixels);
        return false;
    }
    if (frameWidth > width) {
        frameWidth = width;
    }
    if (frameHeight > height) {
        frameHeight = height;
    }
    int columns = std::max(1, width / frameWidth);
    int rows = std::max(1, height / frameHeight);
    if (columns * rows > kMaxFrames) {
        rows = std::max(1, kMaxFrames / columns);
    }
    if (width % frameWidth != 0 || height % frameHeight != 0) {
        Warn("Imported {} cropped to a {} x {} grid of {}x{} frames", png.generic_string(), columns, rows, frameWidth, frameHeight);
    }

    std::vector<std::vector<unsigned char>> frames;
    frames.reserve(static_cast<std::size_t>(columns * rows));
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            frames.push_back(Slice(pixels, width, frameWidth, frameHeight, column, row));
        }
    }
    stbi_image_free(pixels);

    m_FrameWidth = frameWidth;
    m_FrameHeight = frameHeight;
    m_Columns = columns;
    m_Frames = std::move(frames);
    const int count = FrameCount();
    for (SpriteClip& clip : m_Clips) {
        std::vector<int> next;
        for (int frame : clip.frames) {
            if (frame >= 0 && frame < count) {
                next.push_back(frame);
            }
        }
        clip.frames = std::move(next);
    }
    RebuildTexture();
    return true;
}

const SpriteClip* SpriteAsset::FindClip(const std::string& name) const {
    if (name.empty()) {
        return nullptr;
    }
    for (const SpriteClip& clip : m_Clips) {
        if (clip.name == name) {
            return &clip;
        }
    }
    return nullptr;
}

SpriteAsset::Snapshot SpriteAsset::Capture() const {
    Snapshot snapshot;
    snapshot.revision = m_Revision;
    snapshot.frameWidth = m_FrameWidth;
    snapshot.frameHeight = m_FrameHeight;
    snapshot.columns = m_Columns;
    snapshot.frames = m_Frames;
    snapshot.clips = m_Clips;
    snapshot.metadata = m_Metadata;
    return snapshot;
}

void SpriteAsset::Restore(const Snapshot& snapshot) {
    m_Revision = snapshot.revision;
    m_FrameWidth = std::max(snapshot.frameWidth, 1);
    m_FrameHeight = std::max(snapshot.frameHeight, 1);
    m_Columns = std::max(snapshot.columns, 1);
    m_Frames = snapshot.frames;
    m_Clips = snapshot.clips;
    m_Metadata = snapshot.metadata;
    if (m_Frames.empty()) {
        m_Frames.push_back(std::vector<unsigned char>(static_cast<std::size_t>(PixelBytes(m_FrameWidth, m_FrameHeight)), 0));
        m_Columns = 1;
    }
    FitColumns();
    RebuildTexture();
}

void SpriteAsset::FitColumns() {
    const int count = FrameCount();
    if (count <= 0) {
        m_Columns = 1;
        return;
    }
    if (m_Columns < 1) {
        m_Columns = 1;
    }
    if (count % m_Columns != 0) {
        m_Columns = count;
    }
}

void SpriteAsset::RebuildTexture() {
    FitColumns();
    const int rows = Rows();
    const int width = std::max(1, m_Columns * m_FrameWidth);
    const int height = std::max(1, rows * m_FrameHeight);
    std::vector<unsigned char> image(static_cast<std::size_t>(PixelBytes(width, height)), 0);
    for (int index = 0; index < FrameCount(); ++index) {
        const int column = index % m_Columns;
        const int row = index / m_Columns;
        const std::vector<unsigned char>& frame = m_Frames[static_cast<std::size_t>(index)];
        if (static_cast<int>(frame.size()) < PixelBytes(m_FrameWidth, m_FrameHeight)) {
            continue;
        }
        for (int y = 0; y < m_FrameHeight; ++y) {
            const int dstX = column * m_FrameWidth;
            const int dstY = row * m_FrameHeight + y;
            const std::size_t dst = static_cast<std::size_t>((dstY * width + dstX) * 4);
            const std::size_t src = static_cast<std::size_t>(y * m_FrameWidth * 4);
            std::memcpy(image.data() + dst, frame.data() + src, static_cast<std::size_t>(m_FrameWidth * 4));
        }
    }

    // OpenGL's first row is the bottom of the image. Frame 0 stays at the top of the file.
    std::vector<unsigned char> flipped(image.size());
    const std::size_t stride = static_cast<std::size_t>(width * 4);
    for (int y = 0; y < height; ++y) {
        const std::size_t src = static_cast<std::size_t>(y) * stride;
        const std::size_t dst = static_cast<std::size_t>(height - 1 - y) * stride;
        std::memcpy(flipped.data() + dst, image.data() + src, stride);
    }

    if (m_Texture == nullptr || m_Texture->Width() != width || m_Texture->Height() != height) {
        m_Texture = std::make_unique<Texture>(Texture::Create(width, height, flipped.data()));
    } else {
        m_Texture->SetPixels(width, height, flipped.data());
    }
    m_Texture->SetNearest(m_Metadata.filter == SpriteFilter::Nearest);
}

}  // namespace hyko
