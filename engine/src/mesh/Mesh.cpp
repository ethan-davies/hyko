#include "hyko/Mesh.h"

#include "mesh/MeshBuild.h"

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
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hyko {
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
    , m_VertexCount(other.m_VertexCount)
    , m_Bounds(other.m_Bounds)
    , m_Skeleton(std::move(other.m_Skeleton))
    , m_AlbedoPath(std::move(other.m_AlbedoPath))
    , m_Maps(other.m_Maps) {
    other.m_Vao = 0;
    other.m_Vbo = 0;
    other.m_Ebo = 0;
    other.m_IndexCount = 0;
    other.m_VertexCount = 0;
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
    m_VertexCount = other.m_VertexCount;
    m_Bounds = other.m_Bounds;
    m_Skeleton = std::move(other.m_Skeleton);
    m_AlbedoPath = std::move(other.m_AlbedoPath);
    m_Maps = other.m_Maps;
    other.m_Vao = 0;
    other.m_Vbo = 0;
    other.m_Ebo = 0;
    other.m_IndexCount = 0;
    other.m_VertexCount = 0;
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
    m_VertexCount = static_cast<std::uint32_t>(data.vertices.size());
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
    m_VertexCount = 0;
}
}  // namespace hyko
