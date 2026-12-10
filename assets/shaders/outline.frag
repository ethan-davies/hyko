#version 330 core

// Pixel outline inside the quad. Transparent padding around the sprite is required
// for the outline to have room. Pair with sprite.vert.
// u_OutlineColor: outline color. Start at (0, 0, 0, 1).
// u_OutlinePixels: thickness in texels. Start at 1.

in vec4 v_Color;
in vec2 v_TexCoord;

uniform sampler2D u_Texture;
uniform vec2 u_TexelSize;
uniform vec4 u_OutlineColor;
uniform float u_OutlinePixels;

out vec4 FragColor;

void main() {
    vec4 texel = texture(u_Texture, v_TexCoord);
    vec2 offset = u_TexelSize * max(u_OutlinePixels, 0.0);
    float neighbor = texture(u_Texture, v_TexCoord + vec2(offset.x, 0.0)).a;
    neighbor = max(neighbor, texture(u_Texture, v_TexCoord - vec2(offset.x, 0.0)).a);
    neighbor = max(neighbor, texture(u_Texture, v_TexCoord + vec2(0.0, offset.y)).a);
    neighbor = max(neighbor, texture(u_Texture, v_TexCoord - vec2(0.0, offset.y)).a);
    if (texel.a < 0.1 && neighbor > 0.1) {
        FragColor = vec4(u_OutlineColor.rgb, u_OutlineColor.a * neighbor);
    } else {
        FragColor = texel * v_Color;
    }
}
