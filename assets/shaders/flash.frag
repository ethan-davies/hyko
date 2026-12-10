#version 330 core

// Hit flash. Pair with sprite.vert.
// u_FlashColor: replacement color. Start at (1, 1, 1, 1).
// u_FlashAmount: 0 keeps the sprite, 1 replaces its color. Start at 0.

in vec4 v_Color;
in vec2 v_TexCoord;

uniform sampler2D u_Texture;
uniform vec4 u_FlashColor;
uniform float u_FlashAmount;

out vec4 FragColor;

void main() {
    vec4 texel = texture(u_Texture, v_TexCoord) * v_Color;
    float amount = clamp(u_FlashAmount, 0.0, 1.0);
    FragColor = vec4(mix(texel.rgb, u_FlashColor.rgb, amount), texel.a);
}
