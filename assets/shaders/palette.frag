#version 330 core

// Luminance lookup into a horizontal palette strip. Pair with sprite.vert.
// u_Palette: 1-pixel-tall texture. Dark pixels sample the left, bright pixels the right.

in vec4 v_Color;
in vec2 v_TexCoord;

uniform sampler2D u_Texture;
uniform sampler2D u_Palette;

out vec4 FragColor;

void main() {
    vec4 texel = texture(u_Texture, v_TexCoord) * v_Color;
    float luminance = dot(texel.rgb, vec3(0.299, 0.587, 0.114));
    vec3 mapped = texture(u_Palette, vec2(clamp(luminance, 0.0, 1.0), 0.5)).rgb;
    FragColor = vec4(mapped, texel.a);
}
