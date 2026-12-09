#version 330 core

layout(location = 0) in vec2 a_Position;

uniform mat4 u_ViewProjection;

out vec2 v_WorldPos;
out vec2 v_ScreenUv;

void main() {
    v_WorldPos = a_Position;
    vec4 clip = u_ViewProjection * vec4(a_Position, 0.0, 1.0);
    gl_Position = clip;
    v_ScreenUv = (clip.xy / max(clip.w, 1e-6)) * 0.5 + 0.5;
}
