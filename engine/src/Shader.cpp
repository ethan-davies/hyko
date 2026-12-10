#include "hyko/Shader.h"

#include "hyko/Log.h"

#include <glad/gl.h>

#include <glm/gtc/type_ptr.hpp>

#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <utility>

namespace hyko {

namespace {

std::optional<std::string> ReadFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::string text(std::istreambuf_iterator<char>(in), {});
    if (in.bad()) {
        return std::nullopt;
    }
    return text;
}

std::string InfoLog(std::uint32_t object, bool program) {
    int length = 0;
    if (program) {
        glGetProgramiv(object, GL_INFO_LOG_LENGTH, &length);
    } else {
        glGetShaderiv(object, GL_INFO_LOG_LENGTH, &length);
    }
    if (length <= 1) {
        return {};
    }

    std::string log(static_cast<std::size_t>(length), '\0');
    if (program) {
        glGetProgramInfoLog(object, length, nullptr, log.data());
    } else {
        glGetShaderInfoLog(object, length, nullptr, log.data());
    }
    while (!log.empty() && (log.back() == '\0' || log.back() == '\n' || log.back() == '\r')) {
        log.pop_back();
    }
    return log;
}

std::uint32_t CompileStage(std::uint32_t type, const std::filesystem::path& path, const std::string& source) {
    const std::uint32_t shader = glCreateShader(type);
    const char* text = source.c_str();
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);

    int ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok == GL_TRUE) {
        return shader;
    }

    const char* stage = type == GL_VERTEX_SHADER ? "Vertex" : "Fragment";
    Error("{} shader compile failed: {}\n{}", stage, path.generic_string(), InfoLog(shader, false));
    glDeleteShader(shader);
    return 0;
}

}  // namespace

Shader::Shader(std::filesystem::path vertexPath, std::filesystem::path fragmentPath)
    : m_VertexPath(std::move(vertexPath))
    , m_FragmentPath(std::move(fragmentPath)) {
    Reload();
}

Shader::~Shader() {
    if (m_Program != 0) {
        glDeleteProgram(m_Program);
        m_Program = 0;
    }
}

bool Shader::Reload() {
    std::uint32_t program = 0;
    if (!Compile(program)) {
        return false;
    }
    if (m_Program != 0) {
        glDeleteProgram(m_Program);
    }
    m_Program = program;
    return true;
}

void Shader::Bind() const {
    glUseProgram(m_Program);
}

void Shader::SetMat4(std::string_view name, const glm::mat4& value) const {
    if (m_Program == 0) {
        return;
    }
    const std::string key(name);
    const int location = glGetUniformLocation(m_Program, key.c_str());
    glUniformMatrix4fv(location, 1, GL_FALSE, glm::value_ptr(value));
}

void Shader::SetMat3(std::string_view name, const glm::mat3& value) const {
    if (m_Program == 0) {
        return;
    }
    const std::string key(name);
    const int location = glGetUniformLocation(m_Program, key.c_str());
    glUniformMatrix3fv(location, 1, GL_FALSE, glm::value_ptr(value));
}

void Shader::SetVec4(std::string_view name, const glm::vec4& value) const {
    if (m_Program == 0) {
        return;
    }
    const std::string key(name);
    const int location = glGetUniformLocation(m_Program, key.c_str());
    glUniform4fv(location, 1, glm::value_ptr(value));
}

void Shader::SetVec3(std::string_view name, const glm::vec3& value) const {
    if (m_Program == 0) {
        return;
    }
    const std::string key(name);
    const int location = glGetUniformLocation(m_Program, key.c_str());
    glUniform3fv(location, 1, glm::value_ptr(value));
}

void Shader::SetVec2(std::string_view name, const glm::vec2& value) const {
    if (m_Program == 0) {
        return;
    }
    const std::string key(name);
    const int location = glGetUniformLocation(m_Program, key.c_str());
    glUniform2fv(location, 1, glm::value_ptr(value));
}

void Shader::SetFloat(std::string_view name, float value) const {
    if (m_Program == 0) {
        return;
    }
    const std::string key(name);
    const int location = glGetUniformLocation(m_Program, key.c_str());
    glUniform1f(location, value);
}

void Shader::SetInt(std::string_view name, int value) const {
    if (m_Program == 0) {
        return;
    }
    const std::string key(name);
    const int location = glGetUniformLocation(m_Program, key.c_str());
    glUniform1i(location, value);
}

void Shader::BindUniformBlock(std::string_view name, unsigned binding) const {
    if (m_Program == 0) {
        return;
    }
    const std::string key(name);
    const unsigned index = glGetUniformBlockIndex(m_Program, key.c_str());
    if (index == GL_INVALID_INDEX) {
        return;
    }
    glUniformBlockBinding(m_Program, index, binding);
}

std::vector<ShaderUniformDesc> Shader::Reflect() const {
    std::vector<ShaderUniformDesc> reflected;
    if (m_Program == 0) {
        return reflected;
    }

    const auto mapType = [](unsigned int type, ShaderUniformType& out) {
        switch (type) {
        case GL_FLOAT:
            out = ShaderUniformType::Float;
            return true;
        case GL_FLOAT_VEC2:
            out = ShaderUniformType::Vec2;
            return true;
        case GL_FLOAT_VEC3:
            out = ShaderUniformType::Vec3;
            return true;
        case GL_FLOAT_VEC4:
            out = ShaderUniformType::Vec4;
            return true;
        case GL_INT:
            out = ShaderUniformType::Int;
            return true;
        case GL_BOOL:
            out = ShaderUniformType::Bool;
            return true;
        case GL_SAMPLER_2D:
            out = ShaderUniformType::Texture;
            return true;
        default:
            return false;
        }
    };

    int count = 0;
    glGetProgramiv(m_Program, GL_ACTIVE_UNIFORMS, &count);
    for (int index = 0; index < count; ++index) {
        char buffer[256];
        int length = 0;
        int size = 0;
        unsigned int type = 0;
        glGetActiveUniform(m_Program, static_cast<unsigned int>(index), static_cast<int>(sizeof(buffer)), &length, &size, &type, buffer);
        if (size != 1 || length <= 0) {
            continue;
        }
        const std::string name(buffer, static_cast<std::size_t>(length));
        if (name.find('[') != std::string::npos) {
            continue;
        }
        ShaderUniformType mapped = ShaderUniformType::Float;
        if (!mapType(type, mapped)) {
            continue;
        }
        ShaderUniformDesc desc;
        desc.name = name;
        desc.type = mapped;
        reflected.push_back(std::move(desc));
    }
    return reflected;
}

void Shader::SetIntArray(std::string_view name, const int* values, int count) const {
    if (m_Program == 0 || values == nullptr || count <= 0) {
        return;
    }
    const std::string key(name);
    const int location = glGetUniformLocation(m_Program, key.c_str());
    glUniform1iv(location, count, values);
}

bool Shader::Compile(std::uint32_t& outProgram) const {
    outProgram = 0;

    const std::optional<std::string> vertexSource = ReadFile(m_VertexPath);
    if (!vertexSource) {
        Error("Failed to read shader: {}", m_VertexPath.generic_string());
        return false;
    }
    const std::optional<std::string> fragmentSource = ReadFile(m_FragmentPath);
    if (!fragmentSource) {
        Error("Failed to read shader: {}", m_FragmentPath.generic_string());
        return false;
    }

    const std::uint32_t vertex = CompileStage(GL_VERTEX_SHADER, m_VertexPath, *vertexSource);
    if (vertex == 0) {
        return false;
    }
    const std::uint32_t fragment = CompileStage(GL_FRAGMENT_SHADER, m_FragmentPath, *fragmentSource);
    if (fragment == 0) {
        glDeleteShader(vertex);
        return false;
    }

    const std::uint32_t program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);

    int linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        Error(
            "Shader link failed: {} and {}\n{}",
            m_VertexPath.generic_string(),
            m_FragmentPath.generic_string(),
            InfoLog(program, true));
        glDeleteProgram(program);
        return false;
    }

    outProgram = program;
    return true;
}

}  // namespace hyko
