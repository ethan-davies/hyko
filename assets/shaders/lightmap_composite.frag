#version 330 core

in vec2 v_TexCoord;

uniform sampler2D u_Lightmap;

out vec4 FragColor;

void main() {
    vec3 light = texture(u_Lightmap, v_TexCoord).rgb;
    FragColor = vec4(light, 1.0);
}
