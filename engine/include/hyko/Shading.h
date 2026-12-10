#pragma once

#include "hyko/Handle.h"

#include <glm/vec4.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hyko {

enum class BlendMode {
    Alpha,
    Additive,
    Multiply,
};

// Color factors are the ones used for the visible composite. Alpha factors stay
// independent so later passes can still read a sensible framebuffer alpha.
struct BlendFactors {
    std::uint32_t srcRgb = 0;
    std::uint32_t dstRgb = 0;
    std::uint32_t srcA = 0;
    std::uint32_t dstA = 0;

    friend bool operator==(const BlendFactors&, const BlendFactors&) = default;
};

BlendFactors FactorsFor(BlendMode mode);
void ApplyBlendMode(BlendMode mode);

const char* BlendModeName(BlendMode mode);
BlendMode BlendModeFromName(std::string_view name);

enum class ShaderUniformType {
    Float,
    Vec2,
    Vec3,
    Vec4,
    Int,
    Bool,
    Texture,
};

const char* ShaderUniformTypeName(ShaderUniformType type);
ShaderUniformType ShaderUniformTypeFromName(std::string_view name);

// `value.x` holds float, int, and bool. Texture uniforms use `texturePath`.
struct ShaderUniform {
    std::string name;
    ShaderUniformType type = ShaderUniformType::Float;
    glm::vec4 value{0.0f};
    std::string texturePath;
    TextureHandle texture;

    friend bool operator==(const ShaderUniform&, const ShaderUniform&) = default;
};

// Empty paths mean the built-in shader for that drawable.
struct ShaderBinding {
    std::string vertexPath;
    std::string fragmentPath;
    ShaderHandle shader;
    std::vector<ShaderUniform> uniforms;

    friend bool operator==(const ShaderBinding&, const ShaderBinding&) = default;
};

struct ShaderUniformDesc {
    std::string name;
    ShaderUniformType type = ShaderUniformType::Float;
};

// Names the renderer fills in. They stay out of the inspector.
bool IsEngineUniform(std::string_view name);

class Shader;
class ResourceManager;
class Texture;

// Sampler uniforms bind at `firstTextureUnit` and climb from there.
void ApplyUserUniforms(
    const Shader& shader,
    const std::vector<ShaderUniform>& uniforms,
    const ResourceManager& resources,
    const Texture& fallback,
    int firstTextureUnit);

}  // namespace hyko
