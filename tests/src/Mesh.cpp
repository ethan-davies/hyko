#include "hyko/Mesh.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int g_Failures = 0;

void Expect(bool condition, const char* expression) {
    if (condition) {
        return;
    }
    std::cerr << "FAIL " << expression << '\n';
    ++g_Failures;
}

#define CHECK(condition) Expect(static_cast<bool>(condition), #condition)

bool Near(float a, float b, float epsilon = 1.0e-3f) {
    return std::abs(a - b) <= epsilon;
}

bool Near(const glm::vec3& a, const glm::vec3& b, float epsilon = 1.0e-3f) {
    return Near(a.x, b.x, epsilon) && Near(a.y, b.y, epsilon) && Near(a.z, b.z, epsilon);
}

bool WriteText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out << text;
    return static_cast<bool>(out);
}

bool WriteBytes(const std::filesystem::path& path, const std::vector<unsigned char>& bytes) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(out);
}

void AppendFloat(std::vector<unsigned char>& out, float value) {
    unsigned char bytes[sizeof(float)];
    std::memcpy(bytes, &value, sizeof(float));
    out.insert(out.end(), bytes, bytes + sizeof(float));
}

void AppendU16(std::vector<unsigned char>& out, std::uint16_t value) {
    out.push_back(static_cast<unsigned char>(value & 0xff));
    out.push_back(static_cast<unsigned char>((value >> 8) & 0xff));
}

void AppendU8(std::vector<unsigned char>& out, unsigned char value) {
    out.push_back(value);
}

void Pad4(std::vector<unsigned char>& out) {
    while (out.size() % 4 != 0) {
        out.push_back(0);
    }
}

void AppendMat4(std::vector<unsigned char>& out, float translationX) {
    const float matrix[16] = {
        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, translationX, 0.0f, 0.0f, 1.0f,
    };
    for (float value : matrix) {
        AppendFloat(out, value);
    }
}

bool NearIdentity(const glm::mat4& matrix) {
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            if (!Near(matrix[column][row], column == row ? 1.0f : 0.0f, 1.0e-3f)) {
                return false;
            }
        }
    }
    return true;
}

void CheckNormals(const hyko::MeshData& mesh) {
    CHECK(!mesh.vertices.empty());
    CHECK(mesh.indices.size() >= 3 && mesh.indices.size() % 3 == 0);
    for (const hyko::MeshVertex& vertex : mesh.vertices) {
        CHECK(std::isfinite(vertex.normal.x) && std::isfinite(vertex.normal.y) && std::isfinite(vertex.normal.z));
        CHECK(Near(glm::length(vertex.normal), 1.0f, 1.0e-4f));
    }
}

float OutwardScore(const hyko::MeshData& mesh) {
    float score = 0.0f;
    int triangles = 0;
    for (std::size_t index = 0; index + 2 < mesh.indices.size(); index += 3) {
        const glm::vec3& a = mesh.vertices[mesh.indices[index]].position;
        const glm::vec3& b = mesh.vertices[mesh.indices[index + 1]].position;
        const glm::vec3& c = mesh.vertices[mesh.indices[index + 2]].position;
        const glm::vec3 face = glm::cross(b - a, c - a);
        if (glm::dot(face, face) < 1.0e-8f) {
            continue;
        }
        const glm::vec3 center = (a + b + c) / 3.0f;
        score += glm::dot(glm::normalize(face), center);
        ++triangles;
    }
    return triangles == 0 ? 0.0f : score / static_cast<float>(triangles);
}

void CheckPrimitive(hyko::MeshPrimitive kind, std::size_t indexCount, const hyko::MeshBounds& bounds) {
    const hyko::MeshData mesh = hyko::MeshData::Primitive(kind);
    CHECK(mesh.indices.size() == indexCount);
    CheckNormals(mesh);
    CHECK(Near(mesh.bounds.min, bounds.min));
    CHECK(Near(mesh.bounds.max, bounds.max));
    CHECK(Near(mesh.bounds.min, hyko::MeshData::PrimitiveBounds(kind).min));
    CHECK(Near(mesh.bounds.max, hyko::MeshData::PrimitiveBounds(kind).max));
    if (kind == hyko::MeshPrimitive::Plane) {
        CHECK(mesh.vertices.front().normal.y > 0.9f);
        return;
    }
    const float outward = OutwardScore(mesh);
    if (!(outward > 0.05f)) {
        std::cerr << "FAIL outward " << hyko::MeshPrimitiveName(kind) << " = " << outward << '\n';
        ++g_Failures;
    }
}

void CheckPrimitives() {
    CheckPrimitive(hyko::MeshPrimitive::Cube, 36, {{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}});
    CheckPrimitive(hyko::MeshPrimitive::Plane, 6, {{-0.5f, 0.0f, -0.5f}, {0.5f, 0.0f, 0.5f}});
    CheckPrimitive(hyko::MeshPrimitive::Sphere, 16 * 24 * 6, {{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}});
    CheckPrimitive(hyko::MeshPrimitive::Cylinder, 24 * 6 + 24 * 3 * 2, {{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}});
    CheckPrimitive(hyko::MeshPrimitive::Capsule, 8 * 24 * 6 * 2 + 24 * 6, {{-0.5f, -1.0f, -0.5f}, {0.5f, 1.0f, 0.5f}});
}

void CheckGltf() {
    const std::filesystem::path directory = std::filesystem::temp_directory_path();
    const std::filesystem::path binPath = directory / "hyko-triangle.bin";
    const std::filesystem::path indexedPath = directory / "hyko-triangle.gltf";
    const std::filesystem::path plainPath = directory / "hyko-triangle-plain.gltf";

    std::vector<unsigned char> bytes;
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 1.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 1.0f);
    AppendFloat(bytes, 0.0f);
    AppendU16(bytes, 0);
    AppendU16(bytes, 1);
    AppendU16(bytes, 2);
    CHECK(WriteBytes(binPath, bytes));

    const char* indexed = R"({
  "asset": {"version": "2.0"},
  "scene": 0,
  "scenes": [{"nodes": [0]}],
  "nodes": [{"mesh": 0, "translation": [1.0, 2.0, 3.0]}],
  "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1}]}],
  "accessors": [
    {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"},
    {"bufferView": 1, "componentType": 5123, "count": 3, "type": "SCALAR"}
  ],
  "bufferViews": [
    {"buffer": 0, "byteOffset": 0, "byteLength": 36},
    {"buffer": 0, "byteOffset": 36, "byteLength": 6}
  ],
  "buffers": [{"uri": "hyko-triangle.bin", "byteLength": 42}]
})";
    CHECK(WriteText(indexedPath, indexed));
    const std::optional<hyko::MeshData> loaded = hyko::MeshData::TryLoad(indexedPath);
    CHECK(loaded.has_value());
    if (loaded) {
        CHECK(loaded->vertices.size() == 3);
        CHECK(loaded->indices.size() == 3);
        CHECK(Near(loaded->vertices[0].position, glm::vec3(1.0f, 2.0f, 3.0f), 1.0e-4f));
        CHECK(Near(loaded->vertices[1].position, glm::vec3(2.0f, 2.0f, 3.0f), 1.0e-4f));
        CHECK(Near(loaded->vertices[2].position, glm::vec3(1.0f, 3.0f, 3.0f), 1.0e-4f));
        CheckNormals(*loaded);
        CHECK(loaded->vertices[0].normal.z > 0.9f);
    }

    const char* plain = R"({
  "asset": {"version": "2.0"},
  "scene": 0,
  "scenes": [{"nodes": [0]}],
  "nodes": [{"mesh": 0}],
  "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
  "accessors": [
    {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"}
  ],
  "bufferViews": [
    {"buffer": 0, "byteOffset": 0, "byteLength": 36}
  ],
  "buffers": [{"uri": "hyko-triangle.bin", "byteLength": 42}]
})";
    CHECK(WriteText(plainPath, plain));
    const std::optional<hyko::MeshData> generated = hyko::MeshData::TryLoad(plainPath);
    CHECK(generated.has_value());
    if (generated) {
        CHECK(generated->vertices.size() == 3);
        CHECK(generated->indices.size() == 3);
        CheckNormals(*generated);
    }

    CHECK(!hyko::MeshData::TryLoad(directory / "hyko-missing-mesh.gltf").has_value());

    std::filesystem::remove(indexedPath);
    std::filesystem::remove(plainPath);
    std::filesystem::remove(binPath);
}

void CheckSceneRoundTrip() {
    hyko::Scene scene;
    const hyko::EntityId id = scene.CreateEntity("Prop");
    CHECK(scene.AddComponent(id, hyko::ComponentType::Mesh));
    CHECK(scene.AddComponent(id, hyko::ComponentType::Material));
    hyko::Entity* entity = scene.Find(id);
    CHECK(entity != nullptr && entity->mesh && entity->material);
    if (entity == nullptr || !entity->mesh || !entity->material) {
        return;
    }
    entity->mesh->primitive = hyko::MeshPrimitive::Sphere;
    entity->mesh->meshPath = "models/hero.glb";
    entity->material->albedo = glm::vec4(0.2f, 0.4f, 0.6f, 0.8f);
    entity->material->albedoPath = "textures/hero.png";
    entity->material->metallic = 0.25f;
    entity->material->roughness = 0.7f;
    entity->material->emissive = glm::vec3(0.1f, 0.0f, 0.2f);
    entity->material->shaderVertex = "shaders/custom.vert";
    entity->material->shaderFragment = "shaders/custom.frag";
    entity->material->blend = hyko::BlendMode::Additive;
    hyko::ShaderUniform flash;
    flash.name = "u_FlashAmount";
    flash.type = hyko::ShaderUniformType::Float;
    flash.value.x = 0.5f;
    entity->material->uniforms.push_back(flash);

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-mesh-roundtrip.hyko";
    const glm::vec4 color(0.2f, 0.3f, 0.4f, 1.0f);
    CHECK(hyko::SaveScene(scene, path, {}, color));

    hyko::Scene loaded;
    glm::vec4 loadedColor(0.0f);
    CHECK(hyko::LoadScene(loaded, path, {}, loadedColor));
    const hyko::Entity* saved = loaded.Find(id);
    CHECK(saved != nullptr && saved->mesh && saved->material);
    if (saved != nullptr && saved->mesh && saved->material) {
        CHECK(saved->mesh->primitive == hyko::MeshPrimitive::Sphere);
        CHECK(saved->mesh->meshPath == "models/hero.glb");
        CHECK(saved->mesh->mesh.IsNull());
        CHECK(Near(saved->material->albedo.x, 0.2f, 1.0e-4f));
        CHECK(Near(saved->material->albedo.w, 0.8f, 1.0e-4f));
        CHECK(saved->material->albedoPath == "textures/hero.png");
        CHECK(saved->material->albedoTexture.IsNull());
        CHECK(Near(saved->material->metallic, 0.25f, 1.0e-4f));
        CHECK(Near(saved->material->roughness, 0.7f, 1.0e-4f));
        CHECK(Near(saved->material->emissive, glm::vec3(0.1f, 0.0f, 0.2f), 1.0e-4f));
        CHECK(saved->material->shaderVertex == "shaders/custom.vert");
        CHECK(saved->material->shaderFragment == "shaders/custom.frag");
        CHECK(saved->material->shader.IsNull());
        CHECK(saved->material->blend == hyko::BlendMode::Additive);
        CHECK(saved->material->uniforms.size() == 1);
        CHECK(saved->material->uniforms[0].name == "u_FlashAmount");
        CHECK(saved->material->uniforms[0].type == hyko::ShaderUniformType::Float);
        CHECK(Near(saved->material->uniforms[0].value.x, 0.5f, 1.0e-4f));
    }
    std::filesystem::remove(path);

    const std::filesystem::path legacyPath = std::filesystem::temp_directory_path() / "hyko-mesh-legacy.hyko";
    const char* legacy = R"({
  "version": 3,
  "nextId": 2,
  "clearColor": [0.1, 0.2, 0.3, 1.0],
  "entities": [{"id": 1, "name": "Old", "transform": {"position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 0.0, 1.0], "scale": [1.0, 1.0, 1.0]}}]
})";
    CHECK(WriteText(legacyPath, legacy));
    hyko::Scene oldScene;
    glm::vec4 oldColor(0.0f);
    CHECK(hyko::LoadScene(oldScene, legacyPath, {}, oldColor));
    const hyko::Entity* old = oldScene.Find(1);
    CHECK(old != nullptr);
    if (old != nullptr) {
        CHECK(!old->mesh.has_value());
        CHECK(!old->material.has_value());
    }
    std::filesystem::remove(legacyPath);
}

void CheckSkin() {
    const std::filesystem::path directory = std::filesystem::temp_directory_path();
    const std::filesystem::path binPath = directory / "hyko-skin.bin";
    const std::filesystem::path gltfPath = directory / "hyko-skin.gltf";

    std::vector<unsigned char> bytes;
    const auto lengthFrom = [&](std::size_t offset) { return bytes.size() - offset; };
    const std::size_t positionOffset = bytes.size();
    const glm::vec3 corners[3] = {{2.0f, 0.0f, 0.0f}, {2.0f, 1.0f, 0.0f}, {2.0f, 0.0f, 1.0f}};
    for (const glm::vec3& corner : corners) {
        AppendFloat(bytes, corner.x);
        AppendFloat(bytes, corner.y);
        AppendFloat(bytes, corner.z);
    }
    const std::size_t positionLength = lengthFrom(positionOffset);
    Pad4(bytes);

    const std::size_t indexOffset = bytes.size();
    AppendU16(bytes, 0);
    AppendU16(bytes, 1);
    AppendU16(bytes, 2);
    const std::size_t indexLength = lengthFrom(indexOffset);
    Pad4(bytes);

    const std::size_t jointOffset = bytes.size();
    for (int vertex = 0; vertex < 3; ++vertex) {
        AppendU8(bytes, 1);
        AppendU8(bytes, 0);
        AppendU8(bytes, 0);
        AppendU8(bytes, 0);
    }
    const std::size_t jointLength = lengthFrom(jointOffset);
    Pad4(bytes);

    const std::size_t weightOffset = bytes.size();
    for (int vertex = 0; vertex < 3; ++vertex) {
        AppendFloat(bytes, 1.0f);
        AppendFloat(bytes, 0.0f);
        AppendFloat(bytes, 0.0f);
        AppendFloat(bytes, 0.0f);
    }
    const std::size_t weightLength = lengthFrom(weightOffset);

    const std::size_t bindOffset = bytes.size();
    AppendMat4(bytes, 0.0f);
    AppendMat4(bytes, -1.0f);
    const std::size_t bindLength = lengthFrom(bindOffset);

    const std::size_t timeOffset = bytes.size();
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 1.0f);
    const std::size_t timeLength = lengthFrom(timeOffset);

    const float halfTurn = std::sqrt(0.5f);
    const std::size_t rotationOffset = bytes.size();
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 1.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, halfTurn);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, halfTurn);
    const std::size_t rotationLength = lengthFrom(rotationOffset);
    CHECK(WriteBytes(binPath, bytes));

    std::ostringstream json;
    json << "{\n"
         << "  \"asset\": {\"version\": \"2.0\"},\n"
         << "  \"scene\": 0,\n"
         << "  \"scenes\": [{\"nodes\": [0, 1]}],\n"
         << "  \"nodes\": [\n"
         << "    {\"name\": \"Mesh\", \"mesh\": 0, \"skin\": 0},\n"
         << "    {\"name\": \"Root\", \"children\": [2]},\n"
         << "    {\"name\": \"Bone\", \"translation\": [1.0, 0.0, 0.0]}\n"
         << "  ],\n"
         << "  \"meshes\": [{\"primitives\": [{\"attributes\": {\"POSITION\": 0, \"JOINTS_0\": 2, \"WEIGHTS_0\": 3}, "
            "\"indices\": 1}]}],\n"
         << "  \"skins\": [{\"joints\": [1, 2], \"inverseBindMatrices\": 4}],\n"
         << "  \"animations\": [{\"name\": \"Swing\", \"channels\": [{\"sampler\": 0, \"target\": {\"node\": 2, "
            "\"path\": \"rotation\"}}], \"samplers\": [{\"input\": 5, \"output\": 6, \"interpolation\": "
            "\"LINEAR\"}]}],\n"
         << "  \"accessors\": [\n"
         << "    {\"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"},\n"
         << "    {\"bufferView\": 1, \"componentType\": 5123, \"count\": 3, \"type\": \"SCALAR\"},\n"
         << "    {\"bufferView\": 2, \"componentType\": 5121, \"count\": 3, \"type\": \"VEC4\"},\n"
         << "    {\"bufferView\": 3, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC4\"},\n"
         << "    {\"bufferView\": 4, \"componentType\": 5126, \"count\": 2, \"type\": \"MAT4\"},\n"
         << "    {\"bufferView\": 5, \"componentType\": 5126, \"count\": 2, \"type\": \"SCALAR\"},\n"
         << "    {\"bufferView\": 6, \"componentType\": 5126, \"count\": 2, \"type\": \"VEC4\"}\n"
         << "  ],\n"
         << "  \"bufferViews\": [\n"
         << "    {\"buffer\": 0, \"byteOffset\": " << positionOffset << ", \"byteLength\": " << positionLength << "},\n"
         << "    {\"buffer\": 0, \"byteOffset\": " << indexOffset << ", \"byteLength\": " << indexLength << "},\n"
         << "    {\"buffer\": 0, \"byteOffset\": " << jointOffset << ", \"byteLength\": " << jointLength << "},\n"
         << "    {\"buffer\": 0, \"byteOffset\": " << weightOffset << ", \"byteLength\": " << weightLength << "},\n"
         << "    {\"buffer\": 0, \"byteOffset\": " << bindOffset << ", \"byteLength\": " << bindLength << "},\n"
         << "    {\"buffer\": 0, \"byteOffset\": " << timeOffset << ", \"byteLength\": " << timeLength << "},\n"
         << "    {\"buffer\": 0, \"byteOffset\": " << rotationOffset << ", \"byteLength\": " << rotationLength << "}\n"
         << "  ],\n"
         << "  \"buffers\": [{\"uri\": \"hyko-skin.bin\", \"byteLength\": " << bytes.size() << "}]\n"
         << "}\n";
    CHECK(WriteText(gltfPath, json.str()));

    const std::optional<hyko::MeshData> loaded = hyko::MeshData::TryLoad(gltfPath);
    CHECK(loaded.has_value());
    if (loaded) {
        CHECK(loaded->vertices.size() == 3);
        CHECK(Near(loaded->vertices[0].position, glm::vec3(2.0f, 0.0f, 0.0f), 1.0e-4f));
        CHECK(loaded->vertices[0].joints == glm::uvec4(1, 0, 0, 0));
        CHECK(Near(loaded->vertices[0].weights.x, 1.0f, 1.0e-4f));
        CHECK(Near(loaded->vertices[0].weights.y, 0.0f, 1.0e-4f));
        CHECK(Near(loaded->vertices[0].weights.z, 0.0f, 1.0e-4f));
        CHECK(Near(loaded->vertices[0].weights.w, 0.0f, 1.0e-4f));
        CHECK(loaded->skeleton.joints.size() == 2);
        CHECK(loaded->skeleton.joints[1].parent == 0);
        CHECK(Near(loaded->skeleton.joints[1].translation, glm::vec3(1.0f, 0.0f, 0.0f)));
        const hyko::SkeletalClip* clip = loaded->skeleton.FindClip("Swing");
        CHECK(clip != nullptr);
        if (clip != nullptr) {
            CHECK(Near(clip->duration, 1.0f));
            std::vector<hyko::JointPose> local;
            std::vector<glm::mat4> palette;
            hyko::SampleClip(loaded->skeleton, *clip, 0.0f, local);
            hyko::BuildBonePalette(loaded->skeleton, local, palette);
            CHECK(palette.size() == 2);
            if (palette.size() == 2) {
                CHECK(NearIdentity(palette[0]));
                CHECK(NearIdentity(palette[1]));
            }
            const glm::vec3 bind =
                hyko::SkinPosition(loaded->vertices[0].position, loaded->vertices[0].joints, loaded->vertices[0].weights, palette);
            CHECK(Near(bind, glm::vec3(2.0f, 0.0f, 0.0f), 1.0e-3f));

            hyko::SampleClip(loaded->skeleton, *clip, 0.5f, local);
            hyko::BuildBonePalette(loaded->skeleton, local, palette);
            const glm::vec3 posed =
                hyko::SkinPosition(loaded->vertices[0].position, loaded->vertices[0].joints, loaded->vertices[0].weights, palette);
            const float axis = std::sqrt(0.5f);
            const glm::vec3 expected(1.0f + axis, 0.0f, -axis);
            if (!Near(posed, expected, 2.0e-2f)) {
                std::cerr << "skinned mid " << posed.x << ' ' << posed.y << ' ' << posed.z << '\n';
            }
            CHECK(Near(posed, expected, 2.0e-2f));
            CHECK(glm::length(posed - bind) > 0.2f);
        }
    }

    std::filesystem::remove(gltfPath);
    std::filesystem::remove(binPath);
}

std::string Base64Encode(const std::vector<unsigned char>& input) {
    static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((input.size() + 2) / 3) * 4);
    for (std::size_t i = 0; i < input.size(); i += 3) {
        const std::uint32_t b0 = input[i];
        const std::uint32_t b1 = (i + 1 < input.size()) ? input[i + 1] : 0;
        const std::uint32_t b2 = (i + 2 < input.size()) ? input[i + 2] : 0;
        const std::uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kAlphabet[(triple >> 18) & 0x3F]);
        out.push_back(kAlphabet[(triple >> 12) & 0x3F]);
        out.push_back(i + 1 < input.size() ? kAlphabet[(triple >> 6) & 0x3F] : '=');
        out.push_back(i + 2 < input.size() ? kAlphabet[triple & 0x3F] : '=');
    }
    return out;
}

void CheckGltfEmbeddedAndErrors() {
    const std::filesystem::path directory = std::filesystem::temp_directory_path();
    const std::filesystem::path embeddedPath = directory / "hyko-embedded-scaled.gltf";
    const std::filesystem::path brokenJsonPath = directory / "hyko-truncated.gltf";
    const std::filesystem::path missingBufPath = directory / "hyko-missing-buf.gltf";

    std::vector<unsigned char> bytes;
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 1.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 0.0f);
    AppendFloat(bytes, 1.0f);
    AppendFloat(bytes, 0.0f);
    const std::string encoded = Base64Encode(bytes);

    std::ostringstream json;
    json << "{\n"
         << "  \"asset\": {\"version\": \"2.0\"},\n"
         << "  \"scene\": 0,\n"
         << "  \"scenes\": [{\"nodes\": [0]}],\n"
         << "  \"nodes\": [{\"mesh\": 0, \"scale\": [2.0, 2.0, 2.0]}],\n"
         << "  \"images\": [{\"uri\": \"textures/albedo.png\"}],\n"
         << "  \"textures\": [{\"source\": 0}],\n"
         << "  \"materials\": [{\"pbrMetallicRoughness\": {\"baseColorTexture\": {\"index\": 0}}}],\n"
         << "  \"meshes\": [{\"primitives\": [{\"attributes\": {\"POSITION\": 0}, \"material\": 0}]}],\n"
         << "  \"accessors\": [{\"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\"}],\n"
         << "  \"bufferViews\": [{\"buffer\": 0, \"byteOffset\": 0, \"byteLength\": 36}],\n"
         << "  \"buffers\": [{\"uri\": \"data:application/octet-stream;base64," << encoded << "\", \"byteLength\": 36}]\n"
         << "}\n";
    CHECK(WriteText(embeddedPath, json.str()));

    const std::optional<hyko::MeshData> loaded = hyko::MeshData::TryLoad(embeddedPath);
    CHECK(loaded.has_value());
    if (loaded) {
        CHECK(loaded->vertices.size() == 3);
        CHECK(Near(loaded->vertices[0].position, glm::vec3(0.0f, 0.0f, 0.0f), 1.0e-4f));
        CHECK(Near(loaded->vertices[1].position, glm::vec3(2.0f, 0.0f, 0.0f), 1.0e-4f));
        CHECK(Near(loaded->vertices[2].position, glm::vec3(0.0f, 2.0f, 0.0f), 1.0e-4f));
        CheckNormals(*loaded);
        CHECK(loaded->albedoPath.ends_with("textures/albedo.png"));
    }

    CHECK(WriteText(brokenJsonPath, R"({"asset": {"version": "2.0"}, "meshes": [)"));
    CHECK(!hyko::MeshData::TryLoad(brokenJsonPath).has_value());

    const char* missingBuf = R"({
  "asset": {"version": "2.0"},
  "scene": 0,
  "scenes": [{"nodes": [0]}],
  "nodes": [{"mesh": 0}],
  "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
  "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"}],
  "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36}],
  "buffers": [{"uri": "definitely_missing_buffer.bin", "byteLength": 36}]
})";
    CHECK(WriteText(missingBufPath, missingBuf));
    CHECK(!hyko::MeshData::TryLoad(missingBufPath).has_value());

    std::filesystem::remove(embeddedPath);
    std::filesystem::remove(brokenJsonPath);
    std::filesystem::remove(missingBufPath);
}

}  // namespace

int main() {
    CheckPrimitives();
    CheckGltf();
    CheckSceneRoundTrip();
    CheckSkin();
    CheckGltfEmbeddedAndErrors();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " checks failed\n";
        return 1;
    }
    std::cout << "mesh ok\n";
    return 0;
}
