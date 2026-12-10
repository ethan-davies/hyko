#version 330 core

in vec2 v_TexCoord;

uniform vec3 u_Color;
uniform vec2 u_Direction;
uniform float u_Progress;
uniform float u_Softness;
uniform int u_Kind;

out vec4 FragColor;

void main() {
    float cover = clamp(u_Progress, 0.0, 1.0);
    if (u_Kind == 2) {
        vec2 direction = u_Direction;
        if (dot(direction, direction) < 1e-6) {
            direction = vec2(1.0, 0.0);
        }
        direction = normalize(direction);
        float coord = dot(v_TexCoord - vec2(0.5), direction) + 0.5;
        float soft = max(u_Softness, 0.0001);
        float edge = cover * (1.0 + soft);
        cover = 1.0 - smoothstep(edge - soft, edge, coord);
    }
    FragColor = vec4(u_Color, cover);
}
