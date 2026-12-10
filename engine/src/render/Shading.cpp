#include "hyko/Shading.h"

#include "hyko/ResourceManager.h"
#include "hyko/Shader.h"
#include "hyko/Texture.h"

#include <glad/gl.h>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cmath>
#include <string>

namespace hyko {
namespace {

std::string Lower(std::string_view text) {
    std::string out(text);
    for (char& character : out) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return out;
}

}  // namespace

BlendFactors FactorsFor(BlendMode mode) {
    BlendFactors factors;
    switch (mode) {
    case BlendMode::Additive:
        factors.srcRgb = GL_SRC_ALPHA;
        factors.dstRgb = GL_ONE;
        factors.srcA = GL_ONE;
        factors.dstA = GL_ONE_MINUS_SRC_ALPHA;
        break;
    case BlendMode::Multiply:
        factors.srcRgb = GL_DST_COLOR;
        factors.dstRgb = GL_ONE_MINUS_SRC_ALPHA;
        factors.srcA = GL_SRC_ALPHA;
        factors.dstA = GL_ONE_MINUS_SRC_ALPHA;
        break;
    case BlendMode::Alpha:
        factors.srcRgb = GL_SRC_ALPHA;
        factors.dstRgb = GL_ONE_MINUS_SRC_ALPHA;
        factors.srcA = GL_SRC_ALPHA;
        factors.dstA = GL_ONE_MINUS_SRC_ALPHA;
        break;
    }
    return factors;
}

void ApplyBlendMode(BlendMode mode) {
    const BlendFactors factors = FactorsFor(mode);
    glBlendFuncSeparate(factors.srcRgb, factors.dstRgb, factors.srcA, factors.dstA);
}

const char* BlendModeName(BlendMode mode) {
    switch (mode) {
    case BlendMode::Additive:
        return "additive";
    case BlendMode::Multiply:
        return "multiply";
    case BlendMode::Alpha:
        return "alpha";
    }
    return "alpha";
}

BlendMode BlendModeFromName(std::string_view name) {
    const std::string lower = Lower(name);
    if (lower == "additive") {
        return BlendMode::Additive;
    }
    if (lower == "multiply") {
        return BlendMode::Multiply;
    }
    return BlendMode::Alpha;
}

const char* ShaderUniformTypeName(ShaderUniformType type) {
    switch (type) {
    case ShaderUniformType::Vec2:
        return "vec2";
    case ShaderUniformType::Vec3:
        return "vec3";
    case ShaderUniformType::Vec4:
        return "vec4";
    case ShaderUniformType::Int:
        return "int";
    case ShaderUniformType::Bool:
        return "bool";
    case ShaderUniformType::Texture:
        return "texture";
    case ShaderUniformType::Float:
        return "float";
    }
    return "float";
}

ShaderUniformType ShaderUniformTypeFromName(std::string_view name) {
    const std::string lower = Lower(name);
    if (lower == "vec2") {
        return ShaderUniformType::Vec2;
    }
    if (lower == "vec3") {
        return ShaderUniformType::Vec3;
    }
    if (lower == "vec4") {
        return ShaderUniformType::Vec4;
    }
    if (lower == "int") {
        return ShaderUniformType::Int;
    }
    if (lower == "bool") {
        return ShaderUniformType::Bool;
    }
    if (lower == "texture" || lower == "sampler2d") {
        return ShaderUniformType::Texture;
    }
    return ShaderUniformType::Float;
}

bool IsEngineUniform(std::string_view name) {
    const auto bracket = name.find('[');
    if (bracket != std::string_view::npos) {
        name = name.substr(0, bracket);
    }
    static constexpr std::string_view kReserved[] = {
        "u_ViewProjection",
        "u_View",
        "u_Model",
        "u_NormalMatrix",
        "u_CameraPosition",
        "u_Time",
        "u_TexelSize",
        "u_Texture",
        "u_Textures",
        "u_Albedo",
        "u_Metallic",
        "u_Roughness",
        "u_Emissive",
        "u_AlbedoMap",
        "u_NormalMap",
        "u_MetallicRoughnessMap",
        "u_AoMap",
        "u_EmissiveMap",
        "u_Ibl",
        "u_PrefilterMaxMip",
        "u_IrradianceMap",
        "u_PrefilterMap",
        "u_BrdfLut",
        "u_DirLightDirection",
        "u_DirLightColor",
        "u_DirLightIntensity",
        "u_DirShadow",
        "u_CascadeCount",
        "u_DirShadowSize",
        "u_DirShadowMap",
        "u_CascadeMatrices",
        "u_CascadeSplits",
        "u_PointLightCount",
        "u_PointShadowSize",
        "u_PointLightPositions",
        "u_PointLightColors",
        "u_PointLightIntensities",
        "u_PointLightRanges",
        "u_PointShadowIndices",
        "u_SpotLightCount",
        "u_SpotShadowSize",
        "u_SpotLightPositions",
        "u_SpotLightDirections",
        "u_SpotLightColors",
        "u_SpotLightIntensities",
        "u_SpotLightRanges",
        "u_SpotLightInnerCos",
        "u_SpotLightOuterCos",
        "u_SpotShadowIndices",
        "u_SpotShadowMatrices",
        "u_SpotShadow0",
        "u_SpotShadow1",
        "u_PointShadow0",
        "u_PointShadow1",
    };
    return std::find(std::begin(kReserved), std::end(kReserved), name) != std::end(kReserved);
}

void ApplyUserUniforms(
    const Shader& shader,
    const std::vector<ShaderUniform>& uniforms,
    const ResourceManager& resources,
    const Texture& fallback,
    int firstTextureUnit) {
    int unit = firstTextureUnit;
    for (const ShaderUniform& uniform : uniforms) {
        if (uniform.name.empty() || IsEngineUniform(uniform.name)) {
            continue;
        }
        switch (uniform.type) {
        case ShaderUniformType::Float:
            shader.SetFloat(uniform.name, uniform.value.x);
            break;
        case ShaderUniformType::Vec2:
            shader.SetVec2(uniform.name, glm::vec2(uniform.value));
            break;
        case ShaderUniformType::Vec3:
            shader.SetVec3(uniform.name, glm::vec3(uniform.value));
            break;
        case ShaderUniformType::Vec4:
            shader.SetVec4(uniform.name, uniform.value);
            break;
        case ShaderUniformType::Int:
            shader.SetInt(uniform.name, static_cast<int>(std::lround(uniform.value.x)));
            break;
        case ShaderUniformType::Bool:
            shader.SetInt(uniform.name, uniform.value.x != 0.0f ? 1 : 0);
            break;
        case ShaderUniformType::Texture:
            if (unit > 15) {
                break;
            }
            {
                const Texture* texture = resources.Get(uniform.texture);
                (texture != nullptr ? texture : &fallback)->Bind(unit);
            }
            shader.SetInt(uniform.name, unit);
            ++unit;
            break;
        }
    }
}

}  // namespace hyko
