#pragma once

#include "hyko/Shading.h"

#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

namespace hyko {

class Shader {
public:
    Shader(std::filesystem::path vertexPath, std::filesystem::path fragmentPath);
    ~Shader();

    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;

    // Recompiles both files. On failure the previous program is left unchanged.
    bool Reload();
    void Bind() const;

    void SetMat4(std::string_view name, const glm::mat4& value) const;
    void SetMat3(std::string_view name, const glm::mat3& value) const;
    void SetVec4(std::string_view name, const glm::vec4& value) const;
    void SetVec3(std::string_view name, const glm::vec3& value) const;
    void SetVec2(std::string_view name, const glm::vec2& value) const;
    void SetFloat(std::string_view name, float value) const;
    void SetInt(std::string_view name, int value) const;
    void SetIntArray(std::string_view name, const int* values, int count) const;
    // No-op when the program has no block with this name.
    void BindUniformBlock(std::string_view name, unsigned binding) const;
    // Active non-array uniforms. Arrays and unsupported types are omitted.
    std::vector<ShaderUniformDesc> Reflect() const;

    bool IsValid() const { return m_Program != 0; }
    const std::filesystem::path& VertexPath() const { return m_VertexPath; }
    const std::filesystem::path& FragmentPath() const { return m_FragmentPath; }

private:
    bool Compile(std::uint32_t& outProgram) const;

    std::filesystem::path m_VertexPath;
    std::filesystem::path m_FragmentPath;
    std::uint32_t m_Program = 0;
};

}  // namespace hyko
