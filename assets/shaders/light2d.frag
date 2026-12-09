#version 330 core

in vec2 v_WorldPos;
in vec2 v_ScreenUv;

uniform vec3 u_LightPos;
uniform vec3 u_LightColor;
uniform float u_LightIntensity;
uniform float u_LightRadius;
uniform float u_LightFalloff;
uniform int u_LightType;
uniform vec3 u_SpotDir;
uniform float u_InnerCos;
uniform float u_OuterCos;
uniform int u_UseNormalMap;
uniform sampler2D u_NormalMap;

out vec4 FragColor;

void main() {
    vec2 toFrag = v_WorldPos - u_LightPos.xy;
    float dist = length(toFrag);
    if (dist >= u_LightRadius || u_LightRadius <= 1e-5) {
        discard;
    }

    float normDist = clamp(dist / u_LightRadius, 0.0, 1.0);
    float atten = pow(max(0.0, 1.0 - normDist * normDist), max(0.05, u_LightFalloff));

    if (u_LightType == 1) {
        vec2 dir = dist > 1e-5 ? (toFrag / dist) : u_SpotDir.xy;
        float cosAngle = dot(dir, normalize(u_SpotDir.xy));
        float spot = smoothstep(u_OuterCos, u_InnerCos, cosAngle);
        atten *= spot;
    }

    float ndotl = 1.0;
    if (u_UseNormalMap != 0) {
        vec3 n = texture(u_NormalMap, v_ScreenUv).rgb * 2.0 - 1.0;
        float nLen = length(n);
        n = nLen > 1e-4 ? (n / nLen) : vec3(0.0, 0.0, 1.0);
        vec3 lightDir = normalize(vec3(u_LightPos.xy - v_WorldPos, max(0.05, u_LightPos.z)));
        ndotl = max(dot(n, lightDir), 0.0);
    }

    vec3 contribution = u_LightColor * (u_LightIntensity * atten * ndotl);
    FragColor = vec4(contribution, 1.0);
}
