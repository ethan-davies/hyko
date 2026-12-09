#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>

#include <glm/mat4x4.hpp>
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
    void SetVec4(std::string_view name, const glm::vec4& value) const;
    void SetInt(std::string_view name, int value) const;
    void SetIntArray(std::string_view name, const int* values, int count) const;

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
