#version 330 core

// Procedural dissolve. Pair with sprite.vert.
// u_Dissolve: 0 is intact, 1 is gone. Start at 0.
// u_EdgeColor: color of the burning edge. Start at (1, 0.45, 0.1, 1).
// u_EdgeWidth: width of that edge in noise units. Start at 0.08.

in vec4 v_Color;
in vec2 v_TexCoord;

uniform sampler2D u_Texture;
uniform float u_Dissolve;
uniform vec4 u_EdgeColor;
uniform float u_EdgeWidth;

out vec4 FragColor;

float Hash(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

void main() {
    vec4 texel = texture(u_Texture, v_TexCoord) * v_Color;
    float noise = Hash(floor(v_TexCoord * 64.0));
    float threshold = clamp(u_Dissolve, 0.0, 1.0);
    if (noise < threshold) {
        discard;
    }
    float width = max(u_EdgeWidth, 0.0);
    if (noise < threshold + width) {
        FragColor = vec4(u_EdgeColor.rgb, texel.a);
    } else {
        FragColor = texel;
    }
}
