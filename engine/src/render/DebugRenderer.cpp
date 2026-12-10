#include "hyko/DebugRenderer.h"

#include "hyko/Log.h"

#include <glad/gl.h>

#include <glm/gtc/type_ptr.hpp>

#include <cstddef>
#include <string>
#include <vector>

namespace hyko {
namespace {

const char* kVertexSource = R"(#version 330 core
layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec4 a_Color;

uniform mat4 u_ViewProjection;

out vec4 v_Color;

void main() {
    v_Color = a_Color;
    gl_Position = u_ViewProjection * vec4(a_Position, 1.0);
}
)";

const char* kFragmentSource = R"(#version 330 core
in vec4 v_Color;
out vec4 FragColor;

void main() {
    FragColor = v_Color;
}
)";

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

std::uint32_t CompileStage(std::uint32_t type, const char* source) {
    const std::uint32_t shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    int ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok == GL_TRUE) {
        return shader;
    }
    const char* stage = type == GL_VERTEX_SHADER ? "Vertex" : "Fragment";
    Error("Debug {} shader compile failed: {}", stage, InfoLog(shader, false));
    glDeleteShader(shader);
    return 0;
}

struct Vertex {
    float position[3];
    float color[4];
};

}  // namespace

DebugRenderer::DebugRenderer() {
    const std::uint32_t vertex = CompileStage(GL_VERTEX_SHADER, kVertexSource);
    const std::uint32_t fragment = CompileStage(GL_FRAGMENT_SHADER, kFragmentSource);
    if (vertex == 0 || fragment == 0) {
        if (vertex != 0) {
            glDeleteShader(vertex);
        }
        if (fragment != 0) {
            glDeleteShader(fragment);
        }
        return;
    }

    m_Program = glCreateProgram();
    glAttachShader(m_Program, vertex);
    glAttachShader(m_Program, fragment);
    glLinkProgram(m_Program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);

    int linked = 0;
    glGetProgramiv(m_Program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        Error("Debug line shader link failed: {}", InfoLog(m_Program, true));
        glDeleteProgram(m_Program);
        m_Program = 0;
        return;
    }
    m_ViewProjection = glGetUniformLocation(m_Program, "u_ViewProjection");

    glGenVertexArrays(1, &m_Vao);
    glGenBuffers(1, &m_Vbo);
    glBindVertexArray(m_Vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_Vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, color)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

DebugRenderer::~DebugRenderer() {
    if (m_Vbo != 0) {
        glDeleteBuffers(1, &m_Vbo);
        m_Vbo = 0;
    }
    if (m_Vao != 0) {
        glDeleteVertexArrays(1, &m_Vao);
        m_Vao = 0;
    }
    if (m_Program != 0) {
        glDeleteProgram(m_Program);
        m_Program = 0;
    }
}

void DebugRenderer::Draw(const DebugDraw& draw, const glm::mat4& viewProjection) {
    const std::span<const DebugSegment> segments = draw.Segments();
    if (segments.empty() || m_Program == 0 || m_Vao == 0) {
        return;
    }

    std::vector<Vertex> vertices;
    vertices.reserve(segments.size() * 2);
    for (const DebugSegment& segment : segments) {
        Vertex start;
        start.position[0] = segment.a.x;
        start.position[1] = segment.a.y;
        start.position[2] = segment.a.z;
        start.color[0] = segment.color.r;
        start.color[1] = segment.color.g;
        start.color[2] = segment.color.b;
        start.color[3] = segment.color.a;
        Vertex end = start;
        end.position[0] = segment.b.x;
        end.position[1] = segment.b.y;
        end.position[2] = segment.b.z;
        vertices.push_back(start);
        vertices.push_back(end);
    }

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(m_Program);
    glUniformMatrix4fv(m_ViewProjection, 1, GL_FALSE, glm::value_ptr(viewProjection));
    glBindVertexArray(m_Vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_Vbo);
    glBufferData(
        GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)),
        vertices.data(),
        GL_DYNAMIC_DRAW);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(vertices.size()));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDepthMask(GL_TRUE);
}

}  // namespace hyko
