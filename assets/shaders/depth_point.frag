#version 330 core

in vec3 v_WorldPos;

uniform vec3 u_LightPosition;
uniform float u_Range;

out vec4 FragColor;

void main() {
    float dist = length(v_WorldPos - u_LightPosition) / max(u_Range, 0.001);
    FragColor = vec4(dist, 0.0, 0.0, 1.0);
}
