#version 330 core

// Sine warp of the texture coordinates. Pair with sprite.vert.
// u_Strength: UV offset. Start at 0.02.
// u_Speed: radians per second. Start at 1.
// u_Scale: waves across the quad. Start at 8.

in vec4 v_Color;
in vec2 v_TexCoord;

uniform sampler2D u_Texture;
uniform float u_Time;
uniform float u_Strength;
uniform float u_Speed;
uniform float u_Scale;

out vec4 FragColor;

void main() {
    float wave = u_Time * u_Speed;
    vec2 uv = v_TexCoord;
    uv.x += sin(v_TexCoord.y * u_Scale + wave) * u_Strength;
    uv.y += cos(v_TexCoord.x * u_Scale + wave) * u_Strength;
    FragColor = texture(u_Texture, uv) * v_Color;
}
