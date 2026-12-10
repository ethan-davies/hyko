#version 330 core

in vec2 v_TexCoord;

uniform sampler2D u_Source;
uniform vec2 u_Texel;

out vec4 FragColor;

float Luma(vec3 color) {
    return dot(color, vec3(0.299, 0.587, 0.114));
}

void main() {
    vec3 rgbM = texture(u_Source, v_TexCoord).rgb;
    float lumaM = Luma(rgbM);
    float lumaN = Luma(texture(u_Source, v_TexCoord + vec2(0.0, u_Texel.y)).rgb);
    float lumaS = Luma(texture(u_Source, v_TexCoord - vec2(0.0, u_Texel.y)).rgb);
    float lumaE = Luma(texture(u_Source, v_TexCoord + vec2(u_Texel.x, 0.0)).rgb);
    float lumaW = Luma(texture(u_Source, v_TexCoord - vec2(u_Texel.x, 0.0)).rgb);
    float lumaNW = Luma(texture(u_Source, v_TexCoord + vec2(-u_Texel.x, u_Texel.y)).rgb);
    float lumaNE = Luma(texture(u_Source, v_TexCoord + vec2(u_Texel.x, u_Texel.y)).rgb);
    float lumaSW = Luma(texture(u_Source, v_TexCoord + vec2(-u_Texel.x, -u_Texel.y)).rgb);
    float lumaSE = Luma(texture(u_Source, v_TexCoord + vec2(u_Texel.x, -u_Texel.y)).rgb);

    float rangeMin = min(lumaM, min(min(lumaN, lumaS), min(lumaW, lumaE)));
    float rangeMax = max(lumaM, max(max(lumaN, lumaS), max(lumaW, lumaE)));
    float range = rangeMax - rangeMin;
    if (range < max(0.0312, rangeMax * 0.125)) {
        FragColor = vec4(rgbM, 1.0);
        return;
    }

    vec2 edge = vec2(
        (lumaNW + lumaSW) - (lumaNE + lumaSE),
        (lumaNW + lumaNE) - (lumaSW + lumaSE));
    float reduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * 0.0625, 0.0078125);
    float span = 1.0 / (min(abs(edge.x), abs(edge.y)) + reduce);
    edge = clamp(edge * span, vec2(-8.0), vec2(8.0)) * u_Texel;

    vec3 rgbA = 0.5 * (
        texture(u_Source, v_TexCoord + edge * (1.0 / 3.0 - 0.5)).rgb +
        texture(u_Source, v_TexCoord + edge * (2.0 / 3.0 - 0.5)).rgb);
    vec3 rgbB = rgbA * 0.5 + 0.25 * (
        texture(u_Source, v_TexCoord + edge * -0.5).rgb +
        texture(u_Source, v_TexCoord + edge * 0.5).rgb);
    float lumaB = Luma(rgbB);
    FragColor = vec4((lumaB < rangeMin || lumaB > rangeMax) ? rgbA : rgbB, 1.0);
}
