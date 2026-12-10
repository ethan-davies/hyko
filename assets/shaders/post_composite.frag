#version 330 core

in vec2 v_TexCoord;

uniform sampler2D u_Scene;
uniform sampler2D u_Bloom;
uniform sampler2D u_Lut;
uniform int u_Aces;
uniform int u_BloomEnabled;
uniform int u_LutEnabled;
uniform float u_Exposure;
uniform float u_Contrast;
uniform float u_Saturation;
uniform float u_BloomIntensity;
uniform float u_Vignette;
uniform float u_VignetteSmooth;

out vec4 FragColor;

vec3 AcesFit(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

vec3 FetchLut(int r, int g, int b, int size) {
    return texelFetch(u_Lut, ivec2(b * size + r, g), 0).rgb;
}

vec3 SampleLut(vec3 color) {
    ivec2 lutPixels = textureSize(u_Lut, 0);
    int size = max(lutPixels.y, 1);
    float sizeMinus = float(max(size - 1, 0));
    float red = clamp(color.r, 0.0, 1.0) * sizeMinus;
    float green = clamp(color.g, 0.0, 1.0) * sizeMinus;
    float blue = clamp(color.b, 0.0, 1.0) * sizeMinus;
    int r0 = int(floor(red));
    int g0 = int(floor(green));
    int b0 = int(floor(blue));
    int r1 = min(r0 + 1, size - 1);
    int g1 = min(g0 + 1, size - 1);
    int b1 = min(b0 + 1, size - 1);
    float rf = red - float(r0);
    float gf = green - float(g0);
    float bf = blue - float(b0);

    vec3 c00 = mix(FetchLut(r0, g0, b0, size), FetchLut(r1, g0, b0, size), rf);
    vec3 c10 = mix(FetchLut(r0, g1, b0, size), FetchLut(r1, g1, b0, size), rf);
    vec3 c01 = mix(FetchLut(r0, g0, b1, size), FetchLut(r1, g0, b1, size), rf);
    vec3 c11 = mix(FetchLut(r0, g1, b1, size), FetchLut(r1, g1, b1, size), rf);
    vec3 z0 = mix(c00, c10, gf);
    vec3 z1 = mix(c01, c11, gf);
    return mix(z0, z1, bf);
}

void main() {
    vec3 color = texture(u_Scene, v_TexCoord).rgb;
    if (u_BloomEnabled == 1) {
        color += texture(u_Bloom, v_TexCoord).rgb * u_BloomIntensity;
    }
    color *= max(u_Exposure, 0.0);
    if (u_Aces == 1) {
        color = AcesFit(max(color, 0.0));
    } else {
        color = clamp(color, 0.0, 1.0);
    }
    color = (color - 0.5) * max(u_Contrast, 0.0) + 0.5;
    float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = mix(vec3(luma), color, max(u_Saturation, 0.0));
    color = clamp(color, 0.0, 1.0);
    if (u_LutEnabled == 1) {
        color = clamp(SampleLut(color), 0.0, 1.0);
    }
    if (u_Vignette > 0.0) {
        float dist = length(v_TexCoord - vec2(0.5));
        float outer = mix(0.75, 0.35, clamp(u_Vignette, 0.0, 1.0));
        float inner = max(outer - u_VignetteSmooth * 0.75, 0.0);
        float vignette = smoothstep(inner, max(outer, inner + 0.0001), dist);
        color *= mix(1.0, 1.0 - clamp(u_Vignette, 0.0, 1.0), vignette);
    }
    FragColor = vec4(color, 1.0);
}
