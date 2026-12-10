#version 330 core

in vec3 v_Dir;

uniform sampler2D u_Equirect;
uniform float u_Exposure;

out vec4 FragColor;

const float PI = 3.14159265359;

void main() {
    vec3 dir = normalize(v_Dir);
    vec2 uv = vec2(atan(dir.z, dir.x) / (2.0 * PI) + 0.5, asin(clamp(dir.y, -1.0, 1.0)) / PI + 0.5);
    vec3 color = texture(u_Equirect, uv).rgb * max(u_Exposure, 0.0);
    color = color / (color + vec3(1.0));
    FragColor = vec4(color, 1.0);
}
