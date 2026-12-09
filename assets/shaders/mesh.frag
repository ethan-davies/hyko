#version 330 core

in vec3 v_WorldPos;
in vec3 v_Normal;
in vec2 v_TexCoord;

uniform vec4 u_Albedo;
uniform float u_Metallic;
uniform float u_Roughness;
uniform vec3 u_Emissive;
uniform sampler2D u_AlbedoMap;

uniform vec3 u_CameraPosition;
uniform vec3 u_DirLightDirection;
uniform vec3 u_DirLightColor;
uniform float u_DirLightIntensity;

uniform int u_PointLightCount;
uniform vec3 u_PointLightPositions[4];
uniform vec3 u_PointLightColors[4];
uniform float u_PointLightIntensities[4];
uniform float u_PointLightRanges[4];

out vec4 FragColor;

void main() {
    vec4 albedo = u_Albedo * texture(u_AlbedoMap, v_TexCoord);
    float nLen2 = dot(v_Normal, v_Normal);
    vec3 N = nLen2 > 1e-8 ? normalize(v_Normal) : vec3(0.0, 1.0, 0.0);
    vec3 viewDelta = u_CameraPosition - v_WorldPos;
    float vLen2 = dot(viewDelta, viewDelta);
    vec3 V = vLen2 > 1e-8 ? normalize(viewDelta) : vec3(0.0, 0.0, 1.0);

    float metallic = clamp(u_Metallic, 0.0, 1.0);
    float roughness = clamp(u_Roughness, 0.0, 1.0);
    float shininess = mix(8.0, 256.0, 1.0 - roughness);
    vec3 specColor = mix(vec3(0.04), albedo.rgb, metallic);
    vec3 diffuseColor = albedo.rgb * (1.0 - metallic);

    vec3 lit = diffuseColor * 0.08;

    vec3 dir = u_DirLightDirection;
    float dirLen2 = dot(dir, dir);
    vec3 L = dirLen2 > 1e-8 ? normalize(-dir) : vec3(0.0, 1.0, 0.0);
    float ndotl = max(dot(N, L), 0.0);
    vec3 H = normalize(L + V);
    float spec = pow(max(dot(N, H), 0.0), shininess) * ndotl;
    vec3 radiance = u_DirLightColor * u_DirLightIntensity;
    lit += (diffuseColor * ndotl + specColor * spec) * radiance;

    for (int i = 0; i < 4; ++i) {
        if (i >= u_PointLightCount) {
            break;
        }
        vec3 toLight = u_PointLightPositions[i] - v_WorldPos;
        float dist = length(toLight);
        float range = max(u_PointLightRanges[i], 0.001);
        float window = clamp(1.0 - pow(dist / range, 4.0), 0.0, 1.0);
        window = window * window;
        float atten = window / max(dist * dist, 0.01);
        L = dist > 1e-4 ? toLight / dist : vec3(0.0, 1.0, 0.0);
        ndotl = max(dot(N, L), 0.0);
        H = normalize(L + V);
        spec = pow(max(dot(N, H), 0.0), shininess) * ndotl;
        radiance = u_PointLightColors[i] * u_PointLightIntensities[i] * atten;
        lit += (diffuseColor * ndotl + specColor * spec) * radiance;
    }

    FragColor = vec4(lit + u_Emissive, albedo.a);
}
