#pragma once

#include "hyko/Components.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hyko {

struct MeshBounds {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};
};

struct MeshVertex {
    glm::vec3 position{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    glm::vec2 uv{0.0f};
};

// Decoded RGBA, bottom-left origin, matching Texture::Create.
struct MeshImage {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> rgba;
};

// CPU geometry. Safe to build without a GL context.
// A glTF file is baked into one mesh: node transforms are applied, and skinned
// meshes stay in bind pose. The first base-color image is kept as a default albedo.
struct MeshData {
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    MeshBounds bounds;
    std::string albedoPath;
    std::optional<MeshImage> embeddedAlbedo;

    static MeshData Primitive(MeshPrimitive kind);
    static MeshBounds PrimitiveBounds(MeshPrimitive kind);
    // Logs and returns nullopt when the file cannot be read or has no triangles.
    static std::optional<MeshData> TryLoad(const std::filesystem::path& path);

    void RecalculateBounds();
};

const char* MeshPrimitiveName(MeshPrimitive kind);
bool MeshPrimitiveFromName(std::string_view name, MeshPrimitive& out);

// GPU buffers for a MeshData. Construct only while a GL context is current.
class Mesh {
public:
    explicit Mesh(const MeshData& data);
    ~Mesh();

    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    Mesh(Mesh&& other) noexcept;
    Mesh& operator=(Mesh&& other) noexcept;

    // Replaces the vertex buffers. False leaves the previous buffers in place
    // when `data` has no triangles.
    bool Upload(const MeshData& data);
    void Draw() const;

    const MeshBounds& Bounds() const { return m_Bounds; }
    const std::string& AlbedoPath() const { return m_AlbedoPath; }
    TextureHandle DefaultAlbedo() const { return m_DefaultAlbedo; }
    void SetDefaultAlbedo(TextureHandle handle) { m_DefaultAlbedo = handle; }
    std::uint32_t IndexCount() const { return m_IndexCount; }

private:
    void Destroy();

    std::uint32_t m_Vao = 0;
    std::uint32_t m_Vbo = 0;
    std::uint32_t m_Ebo = 0;
    std::uint32_t m_IndexCount = 0;
    MeshBounds m_Bounds;
    std::string m_AlbedoPath;
    TextureHandle m_DefaultAlbedo;
};

}  // namespace hyko
