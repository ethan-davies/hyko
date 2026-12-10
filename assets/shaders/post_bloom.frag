#version 330 core

in vec2 v_TexCoord;

uniform sampler2D u_Source;
uniform vec2 u_Texel;
uniform vec2 u_Direction;
uniform float u_Threshold;
uniform float u_Knee;
uniform int u_Mode;

out vec4 FragColor;

vec3 Prefilter(vec3 color) {
    float brightness = max(color.r, max(color.g, color.b));
    float knee = u_Threshold * clamp(u_Knee, 0.0, 1.0);
    float soft = brightness - u_Threshold + knee;
    soft = clamp(soft, 0.0, 2.0 * knee);
    soft = soft * soft / max(4.0 * knee, 0.0001);
    float contribution = max(soft, brightness - u_Threshold);
    contribution /= max(brightness, 0.0001);
    return color * max(contribution, 0.0);
}

void main() {
    if (u_Mode == 0) {
        FragColor = vec4(Prefilter(texture(u_Source, v_TexCoord).rgb), 1.0);
        return;
    }

    float weight0 = 0.227027;
    float weight1 = 0.1945946;
    float weight2 = 0.1216216;
    float weight3 = 0.054054;
    float weight4 = 0.016216;
    vec3 result = texture(u_Source, v_TexCoord).rgb * weight0;
    vec2 step1 = u_Direction * u_Texel;
    vec2 step2 = step1 * 2.0;
    vec2 step3 = step1 * 3.0;
    vec2 step4 = step1 * 4.0;
    result += (texture(u_Source, v_TexCoord + step1).rgb + texture(u_Source, v_TexCoord - step1).rgb) * weight1;
    result += (texture(u_Source, v_TexCoord + step2).rgb + texture(u_Source, v_TexCoord - step2).rgb) * weight2;
    result += (texture(u_Source, v_TexCoord + step3).rgb + texture(u_Source, v_TexCoord - step3).rgb) * weight3;
    result += (texture(u_Source, v_TexCoord + step4).rgb + texture(u_Source, v_TexCoord - step4).rgb) * weight4;
    FragColor = vec4(result, 1.0);
}
