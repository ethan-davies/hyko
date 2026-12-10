#version 330 core

layout(location = 0) in vec3 a_Position;

uniform mat4 u_View;
uniform mat4 u_Projection;

out vec3 v_Dir;

void main() {
    mat4 rotation = mat4(mat3(u_View));
    vec4 clip = u_Projection * rotation * vec4(a_Position, 1.0);
    gl_Position = clip.xyww;
    v_Dir = a_Position;
}
