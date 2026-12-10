#version 330 core

in vec3 v_Dir;

uniform samplerCube u_Sky;

out vec4 FragColor;

void main() {
    FragColor = vec4(texture(u_Sky, normalize(v_Dir)).rgb, 1.0);
}
