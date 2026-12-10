#include "hyko/Mesh.h"

#include "hyko/Log.h"

#include <glad/gl.h>

#include <cgltf.h>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec4.hpp>

#include "stb_image.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

namespace hyko {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr int kSphereStacks = 16;
constexpr int kSphereSlices = 24;
constexpr int kCylinderSlices = 24;
constexpr int kCapsuleRings = 8;

void AddVertex(MeshData& mesh, const glm::vec3& position, const glm::vec3& normal, const glm::vec2& uv) {
    MeshVertex vertex;
    vertex.position = position;
    vertex.normal = normal;
    vertex.uv = uv;
    mesh.vertices.push_back(vertex);
}

void AddTriangle(MeshData& mesh, std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    mesh.indices.push_back(a);
    mesh.indices.push_back(b);
    mesh.indices.push_back(c);
}

void AddQuad(
    MeshData& mesh,
    const glm::vec3& normal,
    const glm::vec3& tangent,
    const glm::vec3& bitangent) {
    const glm::vec3 center = normal * 0.5f;
    const glm::vec3 corners[4] = {
        center - tangent * 0.5f - bitangent * 0.5f,
        center + tangent * 0.5f - bitangent * 0.5f,
        center + tangent * 0.5f + bitangent * 0.5f,
        center - tangent * 0.5f + bitangent * 0.5f,
    };
    const glm::vec2 uvs[4] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int corner = 0; corner < 4; ++corner) {
        AddVertex(mesh, corners[corner], normal, uvs[corner]);
    }
    AddTriangle(mesh, base, base + 1, base + 2);
    AddTriangle(mesh, base, base + 2, base + 3);
}

MeshData MakeCube() {
    MeshData mesh;
    AddQuad(mesh, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f});
    AddQuad(mesh, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f});
    AddQuad(mesh, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f});
    AddQuad(mesh, {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    AddQuad(mesh, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    AddQuad(mesh, {0.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    mesh.RecalculateBounds();
    return mesh;
}

MeshData MakePlane() {
    MeshData mesh;
    const glm::vec3 normal(0.0f, 1.0f, 0.0f);
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    AddVertex(mesh, {-0.5f, 0.0f, -0.5f}, normal, {0.0f, 0.0f});
    AddVertex(mesh, {0.5f, 0.0f, -0.5f}, normal, {1.0f, 0.0f});
    AddVertex(mesh, {0.5f, 0.0f, 0.5f}, normal, {1.0f, 1.0f});
    AddVertex(mesh, {-0.5f, 0.0f, 0.5f}, normal, {0.0f, 1.0f});
    AddTriangle(mesh, base, base + 1, base + 2);
    AddTriangle(mesh, base, base + 2, base + 3);
    mesh.RecalculateBounds();
    return mesh;
}

void AddRingSurface(
    MeshData& mesh,
    int stacks,
    int slices,
    const glm::vec3& center,
    float radius,
    float phi0,
    float phi1) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int stack = 0; stack <= stacks; ++stack) {
        const float v = static_cast<float>(stack) / static_cast<float>(stacks);
        const float phi = phi0 + (phi1 - phi0) * v;
        const float ring = std::sin(phi);
        const float y = std::cos(phi);
        for (int slice = 0; slice <= slices; ++slice) {
            const float u = static_cast<float>(slice) / static_cast<float>(slices);
            const float theta = u * 2.0f * kPi;
            const glm::vec3 normal(ring * std::cos(theta), y, ring * std::sin(theta));
            AddVertex(mesh, center + normal * radius, normal, {u, 1.0f - v});
        }
    }
    const int stride = slices + 1;
    for (int stack = 0; stack < stacks; ++stack) {
        for (int slice = 0; slice < slices; ++slice) {
            const auto i0 = base + static_cast<std::uint32_t>(stack * stride + slice);
            const auto i1 = i0 + static_cast<std::uint32_t>(stride);
            AddTriangle(mesh, i0, i0 + 1, i1);
            AddTriangle(mesh, i0 + 1, i1 + 1, i1);
        }
    }
}

MeshData MakeSphere() {
    MeshData mesh;
    AddRingSurface(mesh, kSphereStacks, kSphereSlices, glm::vec3(0.0f), 0.5f, 0.0f, kPi);
    mesh.RecalculateBounds();
    return mesh;
}

void AddCylinderSide(MeshData& mesh, float y0, float y1, float radius, int slices) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int slice = 0; slice <= slices; ++slice) {
        const float u = static_cast<float>(slice) / static_cast<float>(slices);
        const float theta = u * 2.0f * kPi;
        const glm::vec3 normal(std::cos(theta), 0.0f, std::sin(theta));
        const glm::vec3 radial = normal * radius;
        AddVertex(mesh, glm::vec3(radial.x, y0, radial.z), normal, {u, 0.0f});
        AddVertex(mesh, glm::vec3(radial.x, y1, radial.z), normal, {u, 1.0f});
    }
    for (int slice = 0; slice < slices; ++slice) {
        const auto b0 = base + static_cast<std::uint32_t>(slice * 2);
        const auto t0 = b0 + 1;
        const auto b1 = b0 + 2;
        const auto t1 = b0 + 3;
        AddTriangle(mesh, b0, t0, b1);
        AddTriangle(mesh, t0, t1, b1);
    }
}

void AddCap(MeshData& mesh, float y, float radius, int slices, bool top) {
    const glm::vec3 normal(0.0f, top ? 1.0f : -1.0f, 0.0f);
    const auto center = static_cast<std::uint32_t>(mesh.vertices.size());
    AddVertex(mesh, {0.0f, y, 0.0f}, normal, {0.5f, 0.5f});
    const auto ring = center + 1;
    for (int slice = 0; slice <= slices; ++slice) {
        const float u = static_cast<float>(slice) / static_cast<float>(slices);
        const float theta = u * 2.0f * kPi;
        const float x = std::cos(theta) * radius;
        const float z = std::sin(theta) * radius;
        AddVertex(mesh, {x, y, z}, normal, {x + 0.5f, z + 0.5f});
    }
    for (int slice = 0; slice < slices; ++slice) {
        const auto a = ring + static_cast<std::uint32_t>(slice);
        const auto b = a + 1;
        if (top) {
            AddTriangle(mesh, center, b, a);
        } else {
            AddTriangle(mesh, center, a, b);
        }
    }
}

MeshData MakeCylinder() {
    MeshData mesh;
    AddCylinderSide(mesh, -0.5f, 0.5f, 0.5f, kCylinderSlices);
    AddCap(mesh, 0.5f, 0.5f, kCylinderSlices, true);
    AddCap(mesh, -0.5f, 0.5f, kCylinderSlices, false);
    mesh.RecalculateBounds();
    return mesh;
}

MeshData MakeCapsule() {
    MeshData mesh;
    constexpr float kRadius = 0.5f;
    constexpr float kBody = 0.5f;
    AddRingSurface(mesh, kCapsuleRings, kCylinderSlices, glm::vec3(0.0f, kBody, 0.0f), kRadius, 0.0f, kPi * 0.5f);
    AddCylinderSide(mesh, -kBody, kBody, kRadius, kCylinderSlices);
    AddRingSurface(mesh, kCapsuleRings, kCylinderSlices, glm::vec3(0.0f, -kBody, 0.0f), kRadius, kPi * 0.5f, kPi);
    mesh.RecalculateBounds();
    return mesh;
}

glm::mat4 FromCgltf(const cgltf_float* matrix) {
    return glm::make_mat4(matrix);
}

const cgltf_accessor* FindAttribute(const cgltf_primitive& primitive, cgltf_attribute_type type, cgltf_int index) {
    for (cgltf_size attribute = 0; attribute < primitive.attributes_count; ++attribute) {
        const cgltf_attribute& item = primitive.attributes[attribute];
        if (item.type == type && item.index == index) {
            return item.data;
        }
    }
    return nullptr;
}

bool ReadVec3(const cgltf_accessor* accessor, cgltf_size index, glm::vec3& out) {
    cgltf_float value[3] = {0.0f, 0.0f, 0.0f};
    if (accessor == nullptr || !cgltf_accessor_read_float(accessor, index, value, 3)) {
        return false;
    }
    out = glm::vec3(value[0], value[1], value[2]);
    return true;
}

void AccumulateNormals(MeshData& mesh, std::size_t indexBegin, std::uint32_t vertexBegin, std::uint32_t vertexCount) {
    for (std::size_t index = indexBegin; index + 2 < mesh.indices.size(); index += 3) {
        const std::uint32_t i0 = mesh.indices[index];
        const std::uint32_t i1 = mesh.indices[index + 1];
        const std::uint32_t i2 = mesh.indices[index + 2];
        const glm::vec3 edge1 = mesh.vertices[i1].position - mesh.vertices[i0].position;
        const glm::vec3 edge2 = mesh.vertices[i2].position - mesh.vertices[i0].position;
        const glm::vec3 face = glm::cross(edge1, edge2);
        mesh.vertices[i0].normal += face;
        mesh.vertices[i1].normal += face;
        mesh.vertices[i2].normal += face;
    }
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex) {
        glm::vec3& normal = mesh.vertices[vertexBegin + vertex].normal;
        if (glm::dot(normal, normal) > 1.0e-12f) {
            normal = glm::normalize(normal);
        } else {
            normal = glm::vec3(0.0f, 1.0f, 0.0f);
        }
    }
}

bool DecodeImage(const unsigned char* bytes, int size, MeshImage& image) {
    if (bytes == nullptr || size <= 0) {
        return false;
    }
    stbi_set_flip_vertically_on_load(1);
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* pixels = stbi_load_from_memory(bytes, size, &width, &height, &channels, 4);
    if (pixels == nullptr || width <= 0 || height <= 0) {
        if (pixels != nullptr) {
            stbi_image_free(pixels);
        }
        return false;
    }
    image.width = width;
    image.height = height;
    image.rgba.assign(pixels, pixels + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    stbi_image_free(pixels);
    return true;
}

void TakeTexture(
    const cgltf_texture* texture,
    const std::filesystem::path& directory,
    std::string& path,
    std::optional<MeshImage>& imageSlot) {
    if (!path.empty() || imageSlot || texture == nullptr || texture->image == nullptr) {
        return;
    }
    const cgltf_image* image = texture->image;
    if (image->buffer_view != nullptr && image->buffer_view->buffer != nullptr && image->buffer_view->buffer->data != nullptr) {
        const auto* bytes = static_cast<const unsigned char*>(image->buffer_view->buffer->data) + image->buffer_view->offset;
        MeshImage decoded;
        if (DecodeImage(bytes, static_cast<int>(image->buffer_view->size), decoded)) {
            imageSlot = std::move(decoded);
        }
        return;
    }
    if (image->uri == nullptr || image->uri[0] == '\0') {
        return;
    }
    std::string uri = image->uri;
    cgltf_decode_uri(uri.data());
    uri.resize(std::strlen(uri.c_str()));
    if (uri.rfind("data:", 0) == 0) {
        const std::size_t comma = uri.find(',');
        if (comma == std::string::npos || comma + 1 >= uri.size()) {
            return;
        }
        const char* encoded = uri.c_str() + comma + 1;
        const std::size_t length = std::strlen(encoded);
        cgltf_size decodedSize = (length / 4) * 3;
        if (length >= 1 && encoded[length - 1] == '=') {
            --decodedSize;
        }
        if (length >= 2 && encoded[length - 2] == '=') {
            --decodedSize;
        }
        void* bytes = nullptr;
        cgltf_options options{};
        if (decodedSize == 0 || cgltf_load_buffer_base64(&options, decodedSize, encoded, &bytes) != cgltf_result_success) {
            return;
        }
        MeshImage decoded;
        const bool ok = DecodeImage(static_cast<const unsigned char*>(bytes), static_cast<int>(decodedSize), decoded);
        std::free(bytes);
        if (ok) {
            imageSlot = std::move(decoded);
        }
        return;
    }
    const std::filesystem::path file(uri.c_str());
    path = (file.is_absolute() ? file : directory / file).generic_string();
}

void TakeMaterialMaps(const cgltf_primitive& primitive, const std::filesystem::path& directory, MeshData& mesh) {
    const cgltf_material* material = primitive.material;
    if (material == nullptr) {
        return;
    }
    if (material->has_pbr_metallic_roughness) {
        const cgltf_pbr_metallic_roughness& pbr = material->pbr_metallic_roughness;
        TakeTexture(pbr.base_color_texture.texture, directory, mesh.albedoPath, mesh.embeddedAlbedo);
        TakeTexture(
            pbr.metallic_roughness_texture.texture,
            directory,
            mesh.metallicRoughnessPath,
            mesh.embeddedMetallicRoughness);
    }
    TakeTexture(material->normal_texture.texture, directory, mesh.normalPath, mesh.embeddedNormal);
    TakeTexture(material->occlusion_texture.texture, directory, mesh.occlusionPath, mesh.embeddedOcclusion);
    TakeTexture(material->emissive_texture.texture, directory, mesh.emissivePath, mesh.embeddedEmissive);
}

bool AppendPrimitive(
    const cgltf_primitive& primitive,
    const glm::mat4& world,
    const std::filesystem::path& directory,
    MeshData& mesh,
    const cgltf_skin* skin) {
    if (primitive.type != cgltf_primitive_type_triangles) {
        return false;
    }
    const cgltf_accessor* positions = FindAttribute(primitive, cgltf_attribute_type_position, 0);
    if (positions == nullptr || positions->count == 0) {
        return false;
    }
    const cgltf_accessor* normals = FindAttribute(primitive, cgltf_attribute_type_normal, 0);
    const cgltf_accessor* uvs = FindAttribute(primitive, cgltf_attribute_type_texcoord, 0);
    const cgltf_accessor* tangents = FindAttribute(primitive, cgltf_attribute_type_tangent, 0);
    const cgltf_accessor* joints = skin != nullptr ? FindAttribute(primitive, cgltf_attribute_type_joints, 0) : nullptr;
    const cgltf_accessor* weights = skin != nullptr ? FindAttribute(primitive, cgltf_attribute_type_weights, 0) : nullptr;
    const cgltf_size jointCount = skin != nullptr ? skin->joints_count : 0;

    glm::mat3 normalMatrix(1.0f);
    const glm::mat3 linear(world);
    if (std::abs(glm::determinant(linear)) > 1.0e-8f) {
        normalMatrix = glm::transpose(glm::inverse(linear));
    }

    const auto vertexMark = mesh.vertices.size();
    const auto indexMark = mesh.indices.size();
    const auto rollback = [&]() {
        mesh.vertices.resize(vertexMark);
        mesh.indices.resize(indexMark);
    };
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto count = static_cast<std::uint32_t>(positions->count);
    mesh.vertices.reserve(mesh.vertices.size() + positions->count);
    for (cgltf_size index = 0; index < positions->count; ++index) {
        glm::vec3 position(0.0f);
        if (!ReadVec3(positions, index, position)) {
            rollback();
            return false;
        }
        position = glm::vec3(world * glm::vec4(position, 1.0f));
        glm::vec3 normal(0.0f);
        if (normals != nullptr && ReadVec3(normals, index, normal)) {
            normal = normalMatrix * normal;
            if (glm::dot(normal, normal) > 1.0e-12f) {
                normal = glm::normalize(normal);
            } else {
                normal = glm::vec3(0.0f, 1.0f, 0.0f);
            }
        }
        glm::vec2 uv(0.0f);
        if (uvs != nullptr && index < uvs->count) {
            cgltf_float value[2] = {0.0f, 0.0f};
            if (cgltf_accessor_read_float(uvs, index, value, 2)) {
                uv = glm::vec2(value[0], 1.0f - value[1]);
            }
        }
        AddVertex(mesh, position, normal, uv);
        if (tangents != nullptr && index < tangents->count) {
            cgltf_float value[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            if (cgltf_accessor_read_float(tangents, index, value, 4)) {
                glm::vec3 tangent = glm::mat3(world) * glm::vec3(value[0], value[1], value[2]);
                if (glm::dot(tangent, tangent) > 1.0e-12f) {
                    tangent = glm::normalize(tangent);
                }
                float handedness = value[3] >= 0.0f ? 1.0f : -1.0f;
                if (glm::determinant(glm::mat3(world)) < 0.0f) {
                    handedness = -handedness;
                }
                mesh.vertices.back().tangent = glm::vec4(tangent, handedness);
            }
        }
        if (skin != nullptr) {
            cgltf_uint ids[4] = {0, 0, 0, 0};
            cgltf_float weight[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            if (joints != nullptr && index < joints->count) {
                cgltf_accessor_read_uint(joints, index, ids, 4);
            }
            if (weights != nullptr && index < weights->count) {
                cgltf_accessor_read_float(weights, index, weight, 4);
            }
            glm::uvec4 jointIds(0);
            glm::vec4 jointWeights(0.0f);
            for (int channel = 0; channel < 4; ++channel) {
                if (ids[channel] < jointCount) {
                    jointIds[channel] = ids[channel];
                    jointWeights[channel] = weight[channel];
                }
            }
            mesh.vertices.back().joints = jointIds;
            mesh.vertices.back().weights = jointWeights;
        }
    }

    const std::size_t indexBegin = mesh.indices.size();
    const cgltf_size indexCount = primitive.indices != nullptr ? primitive.indices->count : positions->count;
    mesh.indices.reserve(mesh.indices.size() + indexCount);
    for (cgltf_size index = 0; index < indexCount; ++index) {
        const std::uint32_t local = primitive.indices != nullptr
            ? static_cast<std::uint32_t>(cgltf_accessor_read_index(primitive.indices, index))
            : static_cast<std::uint32_t>(index);
        if (local >= count) {
            rollback();
            return false;
        }
        mesh.indices.push_back(base + local);
    }
    if (normals == nullptr) {
        AccumulateNormals(mesh, indexBegin, base, count);
    }
    TakeMaterialMaps(primitive, directory, mesh);
    return true;
}

void VisitNode(const cgltf_node* node, const std::filesystem::path& directory, MeshData& mesh) {
    if (node == nullptr) {
        return;
    }
    if (node->mesh != nullptr) {
        cgltf_float raw[16];
        cgltf_node_transform_world(node, raw);
        const glm::mat4 world = FromCgltf(raw);
        for (cgltf_size primitive = 0; primitive < node->mesh->primitives_count; ++primitive) {
            AppendPrimitive(node->mesh->primitives[primitive], world, directory, mesh, nullptr);
        }
    }
    for (cgltf_size child = 0; child < node->children_count; ++child) {
        VisitNode(node->children[child], directory, mesh);
    }
}

int JointIndex(const cgltf_skin& skin, const cgltf_node* node) {
    if (node == nullptr) {
        return -1;
    }
    for (cgltf_size index = 0; index < skin.joints_count; ++index) {
        if (skin.joints[index] == node) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

void DecomposeMatrix(const glm::mat4& matrix, glm::vec3& translation, glm::quat& rotation, glm::vec3& scale) {
    translation = glm::vec3(matrix[3]);
    glm::vec3 columns[3] = {glm::vec3(matrix[0]), glm::vec3(matrix[1]), glm::vec3(matrix[2])};
    scale = glm::vec3(glm::length(columns[0]), glm::length(columns[1]), glm::length(columns[2]));
    for (int axis = 0; axis < 3; ++axis) {
        if (scale[axis] > 1.0e-8f) {
            columns[axis] /= scale[axis];
        } else {
            columns[axis] = glm::vec3(0.0f);
            columns[axis][axis] = 1.0f;
            scale[axis] = 1.0f;
        }
    }
    rotation = glm::normalize(glm::quat_cast(glm::mat3(columns[0], columns[1], columns[2])));
}

void ReadNodeLocal(const cgltf_node* node, glm::vec3& translation, glm::quat& rotation, glm::vec3& scale) {
    translation = glm::vec3(0.0f);
    rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    scale = glm::vec3(1.0f);
    if (node == nullptr) {
        return;
    }
    if (node->has_matrix) {
        DecomposeMatrix(FromCgltf(node->matrix), translation, rotation, scale);
        return;
    }
    if (node->has_translation) {
        translation = glm::vec3(node->translation[0], node->translation[1], node->translation[2]);
    }
    if (node->has_rotation) {
        rotation = glm::quat(node->rotation[3], node->rotation[0], node->rotation[1], node->rotation[2]);
        if (glm::dot(rotation, rotation) > 1.0e-8f) {
            rotation = glm::normalize(rotation);
        } else {
            rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        }
    }
    if (node->has_scale) {
        scale = glm::vec3(node->scale[0], node->scale[1], node->scale[2]);
    }
}

glm::mat4 NodeWorld(const cgltf_node* node) {
    if (node == nullptr) {
        return glm::mat4(1.0f);
    }
    cgltf_float raw[16];
    cgltf_node_transform_world(node, raw);
    return FromCgltf(raw);
}

const cgltf_skin* ChooseSkin(const cgltf_data* data) {
    if (data == nullptr || data->skins_count == 0) {
        return nullptr;
    }
    if (data->skins_count > 1) {
        Warn("Mesh has {} skins; loading the first skin with at most {} joints", data->skins_count, kMaxBones);
    }
    for (cgltf_size index = 0; index < data->skins_count; ++index) {
        const cgltf_skin& skin = data->skins[index];
        if (skin.joints_count == 0 || skin.joints == nullptr) {
            continue;
        }
        if (skin.joints_count > static_cast<cgltf_size>(kMaxBones)) {
            Warn(
                "Skin has {} joints, above the limit of {}. Baking the bind pose instead",
                skin.joints_count,
                kMaxBones);
            continue;
        }
        return &skin;
    }
    return nullptr;
}

const cgltf_node* FindSkinnedNode(const cgltf_data* data, const cgltf_skin* skin) {
    if (data == nullptr || skin == nullptr) {
        return nullptr;
    }
    for (cgltf_size index = 0; index < data->nodes_count; ++index) {
        const cgltf_node& node = data->nodes[index];
        if (node.skin == skin && node.mesh != nullptr) {
            return &node;
        }
    }
    return nullptr;
}

bool BuildSkeleton(const cgltf_skin* skin, const glm::mat4& meshBindWorld, Skeleton& skeleton) {
    if (skin == nullptr || skin->joints == nullptr || skin->joints_count == 0) {
        return false;
    }
    skeleton.joints.resize(skin->joints_count);
    skeleton.meshBindWorld = meshBindWorld;
    for (cgltf_size index = 0; index < skin->joints_count; ++index) {
        const cgltf_node* node = skin->joints[index];
        SkeletonJoint& joint = skeleton.joints[index];
        if (node != nullptr && node->name != nullptr && node->name[0] != '\0') {
            joint.name = node->name;
        } else {
            joint.name = "Joint" + std::to_string(index);
        }
        ReadNodeLocal(node, joint.translation, joint.rotation, joint.scale);
        joint.parent = node != nullptr ? JointIndex(*skin, node->parent) : -1;
        if (joint.parent < 0 && node != nullptr && node->parent != nullptr) {
            joint.ancestorWorld = NodeWorld(node->parent);
        }
        bool haveBind = false;
        if (skin->inverse_bind_matrices != nullptr && index < skin->inverse_bind_matrices->count) {
            cgltf_float raw[16] = {};
            if (cgltf_accessor_read_float(skin->inverse_bind_matrices, index, raw, 16)) {
                joint.inverseBind = FromCgltf(raw);
                haveBind = true;
            }
        }
        if (!haveBind) {
            const glm::mat4 jointWorld = NodeWorld(node);
            const float det = glm::determinant(jointWorld);
            joint.inverseBind = (std::abs(det) > 1.0e-8f ? glm::inverse(jointWorld) : glm::mat4(1.0f)) * meshBindWorld;
        }
    }
    return true;
}

std::string UniqueClipName(const Skeleton& skeleton, std::string name) {
    if (name.empty()) {
        name = "Clip";
    }
    if (skeleton.FindClip(name) == nullptr) {
        return name;
    }
    for (int suffix = 1; suffix < 1000; ++suffix) {
        const std::string candidate = name + "." + std::to_string(suffix);
        if (skeleton.FindClip(candidate) == nullptr) {
            return candidate;
        }
    }
    return name;
}

bool ReadChannel(const cgltf_animation_channel& channel, const cgltf_skin& skin, SkeletalChannel& out) {
    if (channel.sampler == nullptr || channel.target_node == nullptr) {
        return false;
    }
    const int joint = JointIndex(skin, channel.target_node);
    if (joint < 0) {
        return false;
    }
    SkeletalPath path = SkeletalPath::Translation;
    int width = 3;
    if (channel.target_path == cgltf_animation_path_type_translation) {
        path = SkeletalPath::Translation;
    } else if (channel.target_path == cgltf_animation_path_type_rotation) {
        path = SkeletalPath::Rotation;
        width = 4;
    } else if (channel.target_path == cgltf_animation_path_type_scale) {
        path = SkeletalPath::Scale;
    } else {
        return false;
    }
    const cgltf_animation_sampler* sampler = channel.sampler;
    if (sampler->input == nullptr || sampler->output == nullptr || sampler->input->count == 0) {
        return false;
    }
    SkeletalInterp interpolation = SkeletalInterp::Linear;
    cgltf_size stride = 1;
    if (sampler->interpolation == cgltf_interpolation_type_step) {
        interpolation = SkeletalInterp::Step;
    } else if (sampler->interpolation == cgltf_interpolation_type_cubic_spline) {
        interpolation = SkeletalInterp::CubicSpline;
        stride = 3;
    }
    if (sampler->output->count < sampler->input->count * stride) {
        return false;
    }

    out.joint = joint;
    out.path = path;
    out.interpolation = interpolation;
    out.keys.clear();
    out.keys.reserve(sampler->input->count);
    for (cgltf_size key = 0; key < sampler->input->count; ++key) {
        SkeletalKeyframe frame;
        cgltf_float time = 0.0f;
        if (!cgltf_accessor_read_float(sampler->input, key, &time, 1)) {
            return false;
        }
        frame.time = time;
        const cgltf_size base = key * stride;
        auto readValue = [&](cgltf_size element, glm::vec4& value) {
            cgltf_float raw[4] = {0.0f, 0.0f, 0.0f, width == 4 ? 1.0f : 0.0f};
            if (!cgltf_accessor_read_float(sampler->output, element, raw, static_cast<cgltf_size>(width))) {
                return false;
            }
            value = glm::vec4(raw[0], raw[1], raw[2], width == 4 ? raw[3] : 0.0f);
            return true;
        };
        if (stride == 3) {
            if (!readValue(base, frame.inTangent) || !readValue(base + 1, frame.value) || !readValue(base + 2, frame.outTangent)) {
                return false;
            }
        } else if (!readValue(base, frame.value)) {
            return false;
        }
        out.keys.push_back(frame);
    }
    std::sort(out.keys.begin(), out.keys.end(), [](const SkeletalKeyframe& a, const SkeletalKeyframe& b) {
        return a.time < b.time;
    });
    return !out.keys.empty();
}

void LoadClips(const cgltf_data* data, const cgltf_skin& skin, Skeleton& skeleton) {
    if (data == nullptr) {
        return;
    }
    for (cgltf_size index = 0; index < data->animations_count; ++index) {
        const cgltf_animation& animation = data->animations[index];
        SkeletalClip clip;
        clip.name = UniqueClipName(skeleton, animation.name != nullptr ? animation.name : "");
        for (cgltf_size channel = 0; channel < animation.channels_count; ++channel) {
            SkeletalChannel parsed;
            if (!ReadChannel(animation.channels[channel], skin, parsed)) {
                continue;
            }
            clip.duration = std::max(clip.duration, parsed.keys.back().time);
            clip.channels.push_back(std::move(parsed));
        }
        if (!clip.channels.empty()) {
            skeleton.clips.push_back(std::move(clip));
        }
    }
}

void VisitSkinned(
    const cgltf_node* node,
    const cgltf_skin* skin,
    const glm::mat4& toReference,
    const std::filesystem::path& directory,
    MeshData& mesh) {
    if (node == nullptr || skin == nullptr) {
        return;
    }
    if (node->mesh != nullptr) {
        const bool otherSkin = node->skin != nullptr && node->skin != skin;
        if (otherSkin) {
            Warn("Skipping a mesh node bound to a different skin");
        } else {
            const glm::mat4 placed = toReference * NodeWorld(node);
            const cgltf_skin* weights = node->skin == skin ? skin : nullptr;
            for (cgltf_size primitive = 0; primitive < node->mesh->primitives_count; ++primitive) {
                AppendPrimitive(node->mesh->primitives[primitive], placed, directory, mesh, weights);
            }
        }
    }
    for (cgltf_size child = 0; child < node->children_count; ++child) {
        VisitSkinned(node->children[child], skin, toReference, directory, mesh);
    }
}

void PadSkinnedBounds(MeshData& mesh) {
    if (mesh.skeleton.empty() || mesh.vertices.empty()) {
        return;
    }
    std::vector<JointPose> bind(mesh.skeleton.joints.size());
    for (std::size_t index = 0; index < bind.size(); ++index) {
        const SkeletonJoint& joint = mesh.skeleton.joints[index];
        bind[index].translation = joint.translation;
        bind[index].rotation = joint.rotation;
        bind[index].scale = joint.scale;
    }
    std::vector<glm::mat4> worlds;
    std::vector<char> ready(bind.size(), 0);
    worlds.assign(bind.size(), glm::mat4(1.0f));
    for (int pass = 0; pass < static_cast<int>(bind.size()); ++pass) {
        bool progress = false;
        for (std::size_t index = 0; index < bind.size(); ++index) {
            if (ready[index] != 0) {
                continue;
            }
            const int parent = mesh.skeleton.joints[index].parent;
            if (parent >= 0 && (static_cast<std::size_t>(parent) >= bind.size() || ready[static_cast<std::size_t>(parent)] == 0)) {
                continue;
            }
            const JointPose& pose = bind[index];
            const glm::mat4 local = glm::translate(glm::mat4(1.0f), pose.translation) * glm::mat4_cast(pose.rotation) *
                glm::scale(glm::mat4(1.0f), pose.scale);
            if (parent >= 0) {
                worlds[index] = worlds[static_cast<std::size_t>(parent)] * local;
            } else {
                worlds[index] = mesh.skeleton.joints[index].ancestorWorld * local;
            }
            ready[index] = 1;
            progress = true;
        }
        if (!progress) {
            break;
        }
    }

    const float det = glm::determinant(mesh.skeleton.meshBindWorld);
    const glm::mat4 toMesh = std::abs(det) > 1.0e-8f ? glm::inverse(mesh.skeleton.meshBindWorld) : glm::mat4(1.0f);
    std::vector<glm::vec3> origins(bind.size());
    for (std::size_t index = 0; index < bind.size(); ++index) {
        origins[index] = glm::vec3(toMesh * worlds[index] * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
        mesh.bounds.min = glm::min(mesh.bounds.min, origins[index]);
        mesh.bounds.max = glm::max(mesh.bounds.max, origins[index]);
    }
    float longest = 0.0f;
    for (std::size_t index = 0; index < bind.size(); ++index) {
        const int parent = mesh.skeleton.joints[index].parent;
        if (parent < 0 || static_cast<std::size_t>(parent) >= origins.size()) {
            continue;
        }
        longest = std::max(longest, glm::length(origins[index] - origins[static_cast<std::size_t>(parent)]));
    }
    if (longest > 0.0f) {
        mesh.bounds.min -= glm::vec3(longest);
        mesh.bounds.max += glm::vec3(longest);
    }
}

bool LoadSkinned(const cgltf_data* data, const cgltf_skin* skin, const std::filesystem::path& directory, MeshData& mesh) {
    const cgltf_node* reference = FindSkinnedNode(data, skin);
    if (reference == nullptr) {
        Warn("Skin has no mesh node; baking the bind pose");
        return false;
    }
    const glm::mat4 meshBindWorld = NodeWorld(reference);
    if (!BuildSkeleton(skin, meshBindWorld, mesh.skeleton)) {
        return false;
    }
    const float det = glm::determinant(meshBindWorld);
    const glm::mat4 toReference = std::abs(det) > 1.0e-8f ? glm::inverse(meshBindWorld) : glm::mat4(1.0f);
    const cgltf_scene* scene = data->scene != nullptr ? data->scene : (data->scenes_count > 0 ? &data->scenes[0] : nullptr);
    if (scene != nullptr) {
        for (cgltf_size node = 0; node < scene->nodes_count; ++node) {
            VisitSkinned(scene->nodes[node], skin, toReference, directory, mesh);
        }
    } else {
        for (cgltf_size node = 0; node < data->nodes_count; ++node) {
            if (data->nodes[node].parent == nullptr) {
                VisitSkinned(&data->nodes[node], skin, toReference, directory, mesh);
            }
        }
    }
    LoadClips(data, *skin, mesh.skeleton);
    return true;
}

}  // namespace

const SkeletalClip* Skeleton::FindClip(std::string_view name) const {
    for (const SkeletalClip& clip : clips) {
        if (clip.name == name) {
            return &clip;
        }
    }
    return nullptr;
}

namespace {

void WritePoseValue(JointPose& pose, SkeletalPath path, const glm::vec4& value) {
    if (path == SkeletalPath::Translation) {
        pose.translation = glm::vec3(value);
        return;
    }
    if (path == SkeletalPath::Scale) {
        pose.scale = glm::vec3(value);
        return;
    }
    glm::quat rotation(value.w, value.x, value.y, value.z);
    if (glm::dot(rotation, rotation) > 1.0e-8f) {
        pose.rotation = glm::normalize(rotation);
    } else {
        pose.rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    }
}

glm::vec4 MixVec4(const glm::vec4& a, const glm::vec4& b, float t) {
    return glm::mix(a, b, t);
}

glm::vec4 CubicValue(const SkeletalKeyframe& a, const SkeletalKeyframe& b, float time) {
    const float span = b.time - a.time;
    if (span <= 1.0e-8f) {
        return a.value;
    }
    const float t = std::clamp((time - a.time) / span, 0.0f, 1.0f);
    const float t2 = t * t;
    const float t3 = t2 * t;
    const glm::vec4 m0 = a.outTangent * span;
    const glm::vec4 m1 = b.inTangent * span;
    return (2.0f * t3 - 3.0f * t2 + 1.0f) * a.value + (t3 - 2.0f * t2 + t) * m0 + (-2.0f * t3 + 3.0f * t2) * b.value +
        (t3 - t2) * m1;
}

void ApplyChannel(const SkeletalChannel& channel, float time, JointPose& pose) {
    if (channel.keys.empty()) {
        return;
    }
    if (channel.keys.size() == 1 || time <= channel.keys.front().time) {
        WritePoseValue(pose, channel.path, channel.keys.front().value);
        return;
    }
    if (time >= channel.keys.back().time) {
        WritePoseValue(pose, channel.path, channel.keys.back().value);
        return;
    }
    std::size_t upper = 1;
    while (upper + 1 < channel.keys.size() && channel.keys[upper].time < time) {
        ++upper;
    }
    const SkeletalKeyframe& a = channel.keys[upper - 1];
    const SkeletalKeyframe& b = channel.keys[upper];
    if (channel.interpolation == SkeletalInterp::Step || b.time <= a.time) {
        WritePoseValue(pose, channel.path, a.value);
        return;
    }
    if (channel.interpolation == SkeletalInterp::CubicSpline) {
        glm::vec4 value = CubicValue(a, b, time);
        if (channel.path == SkeletalPath::Rotation) {
            const glm::quat rotation(value.w, value.x, value.y, value.z);
            if (glm::dot(rotation, rotation) > 1.0e-8f) {
                const glm::quat normalized = glm::normalize(rotation);
                value = glm::vec4(normalized.x, normalized.y, normalized.z, normalized.w);
            }
        }
        WritePoseValue(pose, channel.path, value);
        return;
    }
    const float t = std::clamp((time - a.time) / (b.time - a.time), 0.0f, 1.0f);
    if (channel.path == SkeletalPath::Rotation) {
        const glm::quat from(a.value.w, a.value.x, a.value.y, a.value.z);
        const glm::quat to(b.value.w, b.value.x, b.value.y, b.value.z);
        const glm::quat mixed = glm::normalize(glm::slerp(glm::normalize(from), glm::normalize(to), t));
        WritePoseValue(pose, channel.path, glm::vec4(mixed.x, mixed.y, mixed.z, mixed.w));
        return;
    }
    WritePoseValue(pose, channel.path, MixVec4(a.value, b.value, t));
}

}  // namespace

void SampleClip(const Skeleton& skeleton, const SkeletalClip& clip, float time, std::vector<JointPose>& local) {
    local.resize(skeleton.joints.size());
    for (std::size_t index = 0; index < skeleton.joints.size(); ++index) {
        const SkeletonJoint& joint = skeleton.joints[index];
        local[index].translation = joint.translation;
        local[index].rotation = joint.rotation;
        local[index].scale = joint.scale;
    }
    for (const SkeletalChannel& channel : clip.channels) {
        if (channel.joint < 0 || static_cast<std::size_t>(channel.joint) >= local.size()) {
            continue;
        }
        ApplyChannel(channel, time, local[static_cast<std::size_t>(channel.joint)]);
    }
}

void BlendJointPoses(
    std::span<const JointPose> from,
    std::span<const JointPose> to,
    float toWeight,
    std::vector<JointPose>& out) {
    const float weight = std::clamp(toWeight, 0.0f, 1.0f);
    const std::size_t count = std::max(from.size(), to.size());
    out.resize(count);
    for (std::size_t index = 0; index < count; ++index) {
        const JointPose& a = index < from.size() ? from[index] : JointPose{};
        const JointPose& b = index < to.size() ? to[index] : JointPose{};
        out[index].translation = glm::mix(a.translation, b.translation, weight);
        out[index].scale = glm::mix(a.scale, b.scale, weight);
        out[index].rotation = glm::normalize(glm::slerp(a.rotation, b.rotation, weight));
    }
}

void BuildBonePalette(const Skeleton& skeleton, std::span<const JointPose> local, std::vector<glm::mat4>& palette) {
    const std::size_t count = skeleton.joints.size();
    palette.assign(count, glm::mat4(1.0f));
    if (count == 0) {
        return;
    }
    std::vector<glm::mat4> worlds(count, glm::mat4(1.0f));
    std::vector<char> ready(count, 0);
    for (int pass = 0; pass < static_cast<int>(count); ++pass) {
        bool progress = false;
        for (std::size_t index = 0; index < count; ++index) {
            if (ready[index] != 0) {
                continue;
            }
            const int parent = skeleton.joints[index].parent;
            if (parent >= 0 && (static_cast<std::size_t>(parent) >= count || ready[static_cast<std::size_t>(parent)] == 0)) {
                continue;
            }
            const JointPose pose = index < local.size() ? local[index] : JointPose{};
            const glm::mat4 jointLocal = glm::translate(glm::mat4(1.0f), pose.translation) * glm::mat4_cast(pose.rotation) *
                glm::scale(glm::mat4(1.0f), pose.scale);
            if (parent >= 0) {
                worlds[index] = worlds[static_cast<std::size_t>(parent)] * jointLocal;
            } else {
                worlds[index] = skeleton.joints[index].ancestorWorld * jointLocal;
            }
            ready[index] = 1;
            progress = true;
        }
        if (!progress) {
            break;
        }
    }
    const float det = glm::determinant(skeleton.meshBindWorld);
    const glm::mat4 toMesh = std::abs(det) > 1.0e-8f ? glm::inverse(skeleton.meshBindWorld) : glm::mat4(1.0f);
    for (std::size_t index = 0; index < count; ++index) {
        palette[index] = toMesh * worlds[index] * skeleton.joints[index].inverseBind;
    }
}

glm::vec3 SkinPosition(
    const glm::vec3& position,
    const glm::uvec4& joints,
    const glm::vec4& weights,
    std::span<const glm::mat4> palette) {
    const float sum = weights.x + weights.y + weights.z + weights.w;
    if (sum <= 1.0e-8f || palette.empty()) {
        return position;
    }
    const auto weighted = [&](std::uint32_t joint, float weight) {
        if (weight == 0.0f || joint >= palette.size()) {
            return glm::mat4(0.0f);
        }
        return palette[joint] * weight;
    };
    const glm::mat4 skin = weighted(joints.x, weights.x) + weighted(joints.y, weights.y) + weighted(joints.z, weights.z) +
        weighted(joints.w, weights.w);
    return glm::vec3(skin * glm::vec4(position, 1.0f));
}

const char* MeshPrimitiveName(MeshPrimitive kind) {
    switch (kind) {
    case MeshPrimitive::Cube:
        return "cube";
    case MeshPrimitive::Sphere:
        return "sphere";
    case MeshPrimitive::Plane:
        return "plane";
    case MeshPrimitive::Capsule:
        return "capsule";
    case MeshPrimitive::Cylinder:
        return "cylinder";
    }
    return "cube";
}

bool MeshPrimitiveFromName(std::string_view name, MeshPrimitive& out) {
    if (name == "cube") {
        out = MeshPrimitive::Cube;
        return true;
    }
    if (name == "sphere") {
        out = MeshPrimitive::Sphere;
        return true;
    }
    if (name == "plane") {
        out = MeshPrimitive::Plane;
        return true;
    }
    if (name == "capsule") {
        out = MeshPrimitive::Capsule;
        return true;
    }
    if (name == "cylinder") {
        out = MeshPrimitive::Cylinder;
        return true;
    }
    return false;
}

MeshBounds MeshData::PrimitiveBounds(MeshPrimitive kind) {
    switch (kind) {
    case MeshPrimitive::Plane:
        return {{-0.5f, 0.0f, -0.5f}, {0.5f, 0.0f, 0.5f}};
    case MeshPrimitive::Capsule:
        return {{-0.5f, -1.0f, -0.5f}, {0.5f, 1.0f, 0.5f}};
    case MeshPrimitive::Cube:
    case MeshPrimitive::Sphere:
    case MeshPrimitive::Cylinder:
        return {{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}};
    }
    return {{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}};
}

MeshData MeshData::Primitive(MeshPrimitive kind) {
    MeshData mesh;
    switch (kind) {
    case MeshPrimitive::Cube:
        mesh = MakeCube();
        break;
    case MeshPrimitive::Sphere:
        mesh = MakeSphere();
        break;
    case MeshPrimitive::Plane:
        mesh = MakePlane();
        break;
    case MeshPrimitive::Capsule:
        mesh = MakeCapsule();
        break;
    case MeshPrimitive::Cylinder:
        mesh = MakeCylinder();
        break;
    }
    mesh.GenerateTangents();
    return mesh;
}

void MeshData::RecalculateBounds() {
    if (vertices.empty()) {
        bounds = {};
        return;
    }
    bounds.min = vertices.front().position;
    bounds.max = vertices.front().position;
    for (const MeshVertex& vertex : vertices) {
        bounds.min = glm::min(bounds.min, vertex.position);
        bounds.max = glm::max(bounds.max, vertex.position);
    }
}

std::optional<MeshData> MeshData::TryLoad(const std::filesystem::path& path) {
    cgltf_options options{};
    cgltf_data* data = nullptr;
    const std::string native = path.string();
    if (cgltf_parse_file(&options, native.c_str(), &data) != cgltf_result_success || data == nullptr) {
        Error("Failed to parse mesh {}", path.generic_string());
        return std::nullopt;
    }
    struct Release {
        cgltf_data* data = nullptr;
        ~Release() {
            if (data != nullptr) {
                cgltf_free(data);
            }
        }
    } release{data};

    if (cgltf_load_buffers(&options, data, native.c_str()) != cgltf_result_success) {
        Error("Failed to load mesh buffers {}", path.generic_string());
        return std::nullopt;
    }

    MeshData mesh;
    const std::filesystem::path directory = path.parent_path();
    const cgltf_skin* skin = ChooseSkin(data);
    bool skinned = false;
    if (skin != nullptr) {
        skinned = LoadSkinned(data, skin, directory, mesh);
        if (!skinned) {
            mesh = MeshData{};
        }
    }
    if (!skinned) {
        const cgltf_scene* scene = data->scene != nullptr ? data->scene : (data->scenes_count > 0 ? &data->scenes[0] : nullptr);
        if (scene != nullptr) {
            for (cgltf_size node = 0; node < scene->nodes_count; ++node) {
                VisitNode(scene->nodes[node], directory, mesh);
            }
        } else {
            for (cgltf_size node = 0; node < data->nodes_count; ++node) {
                if (data->nodes[node].parent == nullptr) {
                    VisitNode(&data->nodes[node], directory, mesh);
                }
            }
        }
    }
    if (mesh.indices.size() < 3 || mesh.indices.size() % 3 != 0) {
        Error("Mesh {} has no triangles", path.generic_string());
        return std::nullopt;
    }
    mesh.RecalculateBounds();
    if (skinned) {
        PadSkinnedBounds(mesh);
    }
    mesh.GenerateTangents();
    return mesh;
}

void MeshData::GenerateTangents() {
    const std::size_t count = vertices.size();
    if (count == 0 || indices.size() < 3) {
        return;
    }
    std::vector<glm::vec3> tangentSum(count);
    std::vector<glm::vec3> bitangentSum(count);
    std::vector<char> needs(count, 0);
    bool any = false;
    for (std::size_t index = 0; index < count; ++index) {
        const glm::vec3 tangent(vertices[index].tangent);
        needs[index] = glm::dot(tangent, tangent) < 1.0e-8f ? 1 : 0;
        any = any || needs[index] != 0;
    }
    if (!any) {
        return;
    }

    for (std::size_t index = 0; index + 2 < indices.size(); index += 3) {
        const std::uint32_t i0 = indices[index];
        const std::uint32_t i1 = indices[index + 1];
        const std::uint32_t i2 = indices[index + 2];
        if (i0 >= count || i1 >= count || i2 >= count) {
            continue;
        }
        if (needs[i0] == 0 && needs[i1] == 0 && needs[i2] == 0) {
            continue;
        }
        const glm::vec3 edge1 = vertices[i1].position - vertices[i0].position;
        const glm::vec3 edge2 = vertices[i2].position - vertices[i0].position;
        const glm::vec2 uv1 = vertices[i1].uv - vertices[i0].uv;
        const glm::vec2 uv2 = vertices[i2].uv - vertices[i0].uv;
        const float det = uv1.x * uv2.y - uv2.x * uv1.y;
        if (std::abs(det) < 1.0e-8f) {
            continue;
        }
        const float inv = 1.0f / det;
        const glm::vec3 tangent = (edge1 * uv2.y - edge2 * uv1.y) * inv;
        const glm::vec3 bitangent = (edge2 * uv1.x - edge1 * uv2.x) * inv;
        const std::uint32_t ids[3] = {i0, i1, i2};
        for (const std::uint32_t id : ids) {
            if (needs[id] == 0) {
                continue;
            }
            tangentSum[id] += tangent;
            bitangentSum[id] += bitangent;
        }
    }

    for (std::size_t index = 0; index < count; ++index) {
        if (needs[index] == 0) {
            continue;
        }
        const glm::vec3 normal = vertices[index].normal;
        const glm::vec3 axis = std::abs(normal.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
        glm::vec3 tangent = tangentSum[index];
        if (glm::dot(tangent, tangent) < 1.0e-12f) {
            tangent = glm::cross(axis, normal);
        }
        tangent -= normal * glm::dot(normal, tangent);
        if (glm::dot(tangent, tangent) < 1.0e-12f) {
            tangent = glm::cross(axis, normal);
        }
        if (glm::dot(tangent, tangent) < 1.0e-12f) {
            tangent = glm::vec3(1.0f, 0.0f, 0.0f);
        } else {
            tangent = glm::normalize(tangent);
        }
        const float handedness = glm::dot(glm::cross(normal, tangent), bitangentSum[index]) < 0.0f ? -1.0f : 1.0f;
        vertices[index].tangent = glm::vec4(tangent, handedness);
    }
}

Mesh::Mesh(const MeshData& data) {
    Upload(data);
}

Mesh::~Mesh() {
    Destroy();
}

Mesh::Mesh(Mesh&& other) noexcept
    : m_Vao(other.m_Vao)
    , m_Vbo(other.m_Vbo)
    , m_Ebo(other.m_Ebo)
    , m_IndexCount(other.m_IndexCount)
    , m_Bounds(other.m_Bounds)
    , m_Skeleton(std::move(other.m_Skeleton))
    , m_AlbedoPath(std::move(other.m_AlbedoPath))
    , m_Maps(other.m_Maps) {
    other.m_Vao = 0;
    other.m_Vbo = 0;
    other.m_Ebo = 0;
    other.m_IndexCount = 0;
    other.m_Maps = {};
}

Mesh& Mesh::operator=(Mesh&& other) noexcept {
    if (this == &other) {
        return *this;
    }
    Destroy();
    m_Vao = other.m_Vao;
    m_Vbo = other.m_Vbo;
    m_Ebo = other.m_Ebo;
    m_IndexCount = other.m_IndexCount;
    m_Bounds = other.m_Bounds;
    m_Skeleton = std::move(other.m_Skeleton);
    m_AlbedoPath = std::move(other.m_AlbedoPath);
    m_Maps = other.m_Maps;
    other.m_Vao = 0;
    other.m_Vbo = 0;
    other.m_Ebo = 0;
    other.m_IndexCount = 0;
    other.m_Maps = {};
    return *this;
}

TextureHandle Mesh::DefaultMap(MeshMap map) const {
    const auto slot = static_cast<std::size_t>(map);
    if (slot >= m_Maps.size()) {
        return {};
    }
    return m_Maps[slot];
}

void Mesh::SetDefaultMap(MeshMap map, TextureHandle handle) {
    const auto slot = static_cast<std::size_t>(map);
    if (slot >= m_Maps.size()) {
        return;
    }
    m_Maps[slot] = handle;
}

bool Mesh::Upload(const MeshData& data) {
    if (data.vertices.empty() || data.indices.empty()) {
        return false;
    }
    if (m_Vao == 0) {
        glGenVertexArrays(1, &m_Vao);
        glGenBuffers(1, &m_Vbo);
        glGenBuffers(1, &m_Ebo);
    }
    glBindVertexArray(m_Vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_Vbo);
    glBufferData(
        GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(data.vertices.size() * sizeof(MeshVertex)),
        data.vertices.data(),
        GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_Ebo);
    glBufferData(
        GL_ELEMENT_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(data.indices.size() * sizeof(std::uint32_t)),
        data.indices.data(),
        GL_STATIC_DRAW);

    const auto stride = static_cast<GLsizei>(sizeof(MeshVertex));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(MeshVertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(MeshVertex, normal)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(MeshVertex, uv)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(MeshVertex, tangent)));
    glEnableVertexAttribArray(4);
    glVertexAttribIPointer(4, 4, GL_UNSIGNED_INT, stride, reinterpret_cast<void*>(offsetof(MeshVertex, joints)));
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(MeshVertex, weights)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    m_IndexCount = static_cast<std::uint32_t>(data.indices.size());
    m_Bounds = data.bounds;
    m_Skeleton = data.skeleton;
    m_AlbedoPath = data.albedoPath;
    return true;
}

void Mesh::Draw() const {
    if (m_Vao == 0 || m_IndexCount == 0) {
        return;
    }
    glBindVertexArray(m_Vao);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(m_IndexCount), GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}

void Mesh::Destroy() {
    if (m_Ebo != 0) {
        glDeleteBuffers(1, &m_Ebo);
        m_Ebo = 0;
    }
    if (m_Vbo != 0) {
        glDeleteBuffers(1, &m_Vbo);
        m_Vbo = 0;
    }
    if (m_Vao != 0) {
        glDeleteVertexArrays(1, &m_Vao);
        m_Vao = 0;
    }
    m_IndexCount = 0;
}

}  // namespace hyko
