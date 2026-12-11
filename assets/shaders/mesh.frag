#version 330 core

in vec3 v_WorldPos;
in vec3 v_Normal;
in vec2 v_TexCoord;
in vec4 v_Tangent;

uniform vec4 u_Albedo;
uniform float u_Metallic;
uniform float u_Roughness;
uniform vec3 u_Emissive;

uniform sampler2D u_AlbedoMap;
uniform sampler2D u_NormalMap;
uniform sampler2D u_MetallicRoughnessMap;
uniform sampler2D u_AoMap;
uniform sampler2D u_EmissiveMap;

uniform vec3 u_CameraPosition;
uniform mat4 u_View;
uniform int u_ViewMode;
uniform float u_Ibl;
uniform float u_PrefilterMaxMip;
uniform samplerCube u_IrradianceMap;
uniform samplerCube u_PrefilterMap;
uniform sampler2D u_BrdfLut;

uniform vec3 u_DirLightDirection;
uniform vec3 u_DirLightColor;
uniform float u_DirLightIntensity;
uniform int u_DirShadow;
uniform int u_CascadeCount;
uniform mat4 u_CascadeMatrices[4];
uniform float u_CascadeSplits[4];
uniform float u_DirShadowSize;
uniform sampler2DArrayShadow u_DirShadowMap;

uniform int u_PointLightCount;
uniform vec3 u_PointLightPositions[4];
uniform vec3 u_PointLightColors[4];
uniform float u_PointLightIntensities[4];
uniform float u_PointLightRanges[4];
uniform int u_PointShadowIndices[4];
uniform float u_PointShadowSize;
uniform samplerCube u_PointShadow0;
uniform samplerCube u_PointShadow1;

uniform int u_SpotLightCount;
uniform vec3 u_SpotLightPositions[4];
uniform vec3 u_SpotLightDirections[4];
uniform vec3 u_SpotLightColors[4];
uniform float u_SpotLightIntensities[4];
uniform float u_SpotLightRanges[4];
uniform float u_SpotLightInnerCos[4];
uniform float u_SpotLightOuterCos[4];
uniform int u_SpotShadowIndices[4];
uniform float u_SpotShadowSize;
uniform sampler2DShadow u_SpotShadow0;
uniform sampler2DShadow u_SpotShadow1;
uniform mat4 u_SpotShadowMatrices[2];

out vec4 FragColor;

const float PI = 3.14159265359;

float DistributionGGX(vec3 N, vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float ndotH = max(dot(N, H), 0.0);
    float denom = ndotH * ndotH * (a2 - 1.0) + 1.0;
    return a2 / max(PI * denom * denom, 0.0001);
}

float GeometrySchlickGGX(float ndot, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return ndot / max(ndot * (1.0 - k) + k, 0.0001);
}

float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness) {
    return GeometrySchlickGGX(max(dot(N, V), 0.0), roughness) * GeometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

vec3 FresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 FresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness) {
    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

float SampleDirectional(int index, vec3 worldPos, float ndotL) {
    if (index < 0 || index >= 4) {
        return 1.0;
    }
    vec4 lightClip = u_CascadeMatrices[index] * vec4(worldPos, 1.0);
    vec3 proj = lightClip.xyz / max(lightClip.w, 0.0001);
    vec2 uv = proj.xy * 0.5 + 0.5;
    float bias = max(0.0025 * (1.0 - ndotL), 0.0004);
    float ref = proj.z * 0.5 + 0.5 - bias;
    float texel = 1.0 / max(u_DirShadowSize, 1.0);
    float sum = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            sum += texture(u_DirShadowMap, vec4(uv + vec2(float(x), float(y)) * texel, float(index), ref));
        }
    }
    return sum / 9.0;
}

float DirectionalShadow(vec3 worldPos, float ndotL) {
    if (u_DirShadow == 0 || u_CascadeCount <= 0) {
        return 1.0;
    }
    float depth = -(u_View * vec4(worldPos, 1.0)).z;
    int index = u_CascadeCount - 1;
    for (int i = 0; i < 4; ++i) {
        if (i >= u_CascadeCount) {
            break;
        }
        if (depth < u_CascadeSplits[i]) {
            index = i;
            break;
        }
    }
    float shadow = SampleDirectional(index, worldPos, ndotL);
    if (index + 1 < u_CascadeCount) {
        float start = index == 0 ? u_CascadeSplits[0] * 0.0 : u_CascadeSplits[index - 1];
        float end = u_CascadeSplits[index];
        float band = max((end - start) * 0.15, 0.001);
        float fade = clamp((end - depth) / band, 0.0, 1.0);
        if (fade < 1.0) {
            shadow = mix(SampleDirectional(index + 1, worldPos, ndotL), shadow, fade);
        }
    }
    return shadow;
}

float SamplePoint(samplerCube cube, vec3 worldPos, vec3 lightPos, float range) {
    vec3 toFrag = worldPos - lightPos;
    float dist = length(toFrag);
    float bias = 0.03;
    vec3 dir = toFrag / max(dist, 0.001);
    vec3 helper = abs(dir.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 right = normalize(cross(helper, dir));
    vec3 up = cross(dir, right);
    float radius = (2.0 / max(u_PointShadowSize, 1.0)) * dist;
    float sum = 0.0;
    vec3 taps[5];
    taps[0] = vec3(0.0);
    taps[1] = right;
    taps[2] = -right;
    taps[3] = up;
    taps[4] = -up;
    for (int i = 0; i < 5; ++i) {
        float closest = texture(cube, toFrag + taps[i] * radius).r * range;
        sum += dist - bias > closest ? 0.0 : 1.0;
    }
    return sum / 5.0;
}

float SampleSpot(sampler2DShadow map, mat4 lightMatrix, vec3 worldPos, float ndotL) {
    vec4 lightClip = lightMatrix * vec4(worldPos, 1.0);
    vec3 proj = lightClip.xyz / max(lightClip.w, 0.0001);
    vec2 uv = proj.xy * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0 || proj.z < -1.0 || proj.z > 1.0) {
        return 1.0;
    }
    float bias = max(0.002 * (1.0 - ndotL), 0.0004);
    float ref = proj.z * 0.5 + 0.5 - bias;
    float texel = 1.0 / max(u_SpotShadowSize, 1.0);
    float sum = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            sum += texture(map, vec3(uv + vec2(float(x), float(y)) * texel, ref));
        }
    }
    return sum / 9.0;
}

float WindowAttenuation(float dist, float range) {
    float window = clamp(1.0 - pow(dist / max(range, 0.001), 4.0), 0.0, 1.0);
    window = window * window;
    return window / max(dist * dist, 0.01);
}

void Accumulate(inout vec3 color, vec3 N, vec3 V, vec3 L, vec3 radiance, vec3 albedo, float metallic, float roughness, vec3 F0) {
    float ndotL = max(dot(N, L), 0.0);
    if (ndotL <= 0.0 || dot(radiance, radiance) <= 0.0) {
        return;
    }
    vec3 H = normalize(V + L);
    float ndf = DistributionGGX(N, H, roughness);
    float geometry = GeometrySmith(N, V, L, roughness);
    vec3 F = FresnelSchlick(max(dot(H, V), 0.0), F0);
    vec3 specular = (ndf * geometry * F) / max(4.0 * max(dot(N, V), 0.0) * ndotL, 0.001);
    vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
    color += (kD * albedo / PI + specular) * radiance * ndotL;
}

void main() {
    vec4 albedoSample = texture(u_AlbedoMap, v_TexCoord);
    vec3 albedo = u_Albedo.rgb * albedoSample.rgb;
    float alpha = u_Albedo.a * albedoSample.a;

    float nLen2 = dot(v_Normal, v_Normal);
    vec3 geometric = nLen2 > 1e-8 ? normalize(v_Normal) : vec3(0.0, 1.0, 0.0);
    vec3 tangent = v_Tangent.xyz;
    float tLen2 = dot(tangent, tangent);
    vec3 N = geometric;
    if (tLen2 > 1e-8) {
        tangent = normalize(tangent - geometric * dot(geometric, tangent));
        vec3 bitangent = cross(geometric, tangent) * v_Tangent.w;
        vec3 mapped = texture(u_NormalMap, v_TexCoord).xyz * 2.0 - 1.0;
        N = normalize(mat3(tangent, bitangent, geometric) * mapped);
    }

    vec3 viewDelta = u_CameraPosition - v_WorldPos;
    float vLen2 = dot(viewDelta, viewDelta);
    vec3 V = vLen2 > 1e-8 ? normalize(viewDelta) : vec3(0.0, 0.0, 1.0);

    vec3 mr = texture(u_MetallicRoughnessMap, v_TexCoord).rgb;
    float metallic = clamp(u_Metallic * mr.b, 0.0, 1.0);
    float roughness = clamp(u_Roughness * mr.g, 0.045, 1.0);
    float ao = texture(u_AoMap, v_TexCoord).r;
    vec3 emissive = u_Emissive * texture(u_EmissiveMap, v_TexCoord).rgb;

    if (u_ViewMode == 1) {
        FragColor = vec4(albedo + emissive, alpha);
        return;
    }
    if (u_ViewMode == 3) {
        FragColor = vec4(N * 0.5 + 0.5, alpha);
        return;
    }
    if (u_ViewMode == 4) {
        albedo = vec3(1.0);
        emissive = vec3(0.0);
    }

    vec3 F0 = mix(vec3(0.04), albedo, metallic);

    vec3 color = vec3(0.0);
    vec3 dir = u_DirLightDirection;
    float dirLen2 = dot(dir, dir);
    vec3 L = dirLen2 > 1e-8 ? normalize(-dir) : vec3(0.0, 1.0, 0.0);
    float dirNdotL = max(dot(N, L), 0.0);
    float dirShadow = DirectionalShadow(v_WorldPos, dirNdotL);
    Accumulate(color, N, V, L, u_DirLightColor * u_DirLightIntensity * dirShadow, albedo, metallic, roughness, F0);

    for (int i = 0; i < 4; ++i) {
        if (i >= u_PointLightCount) {
            break;
        }
        vec3 toLight = u_PointLightPositions[i] - v_WorldPos;
        float dist = length(toLight);
        L = dist > 1e-4 ? toLight / dist : vec3(0.0, 1.0, 0.0);
        float shadow = 1.0;
        int shadowIndex = u_PointShadowIndices[i];
        if (shadowIndex == 0) {
            shadow = SamplePoint(u_PointShadow0, v_WorldPos, u_PointLightPositions[i], u_PointLightRanges[i]);
        } else if (shadowIndex == 1) {
            shadow = SamplePoint(u_PointShadow1, v_WorldPos, u_PointLightPositions[i], u_PointLightRanges[i]);
        }
        vec3 radiance = u_PointLightColors[i] * u_PointLightIntensities[i] * WindowAttenuation(dist, u_PointLightRanges[i]) * shadow;
        Accumulate(color, N, V, L, radiance, albedo, metallic, roughness, F0);
    }

    for (int i = 0; i < 4; ++i) {
        if (i >= u_SpotLightCount) {
            break;
        }
        vec3 toLight = u_SpotLightPositions[i] - v_WorldPos;
        float dist = length(toLight);
        L = dist > 1e-4 ? toLight / dist : vec3(0.0, 1.0, 0.0);
        float cone = dot(-L, normalize(u_SpotLightDirections[i]));
        float spot = smoothstep(u_SpotLightOuterCos[i], u_SpotLightInnerCos[i], cone);
        float shadow = 1.0;
        int shadowIndex = u_SpotShadowIndices[i];
        if (shadowIndex == 0) {
            shadow = SampleSpot(u_SpotShadow0, u_SpotShadowMatrices[0], v_WorldPos, max(dot(N, L), 0.0));
        } else if (shadowIndex == 1) {
            shadow = SampleSpot(u_SpotShadow1, u_SpotShadowMatrices[1], v_WorldPos, max(dot(N, L), 0.0));
        }
        vec3 radiance = u_SpotLightColors[i] * u_SpotLightIntensities[i] * WindowAttenuation(dist, u_SpotLightRanges[i]) * spot * shadow;
        Accumulate(color, N, V, L, radiance, albedo, metallic, roughness, F0);
    }

    vec3 flatAmbient = albedo * (1.0 - metallic) * 0.08 * ao;
    if (u_Ibl > 0.0) {
        float ndotV = max(dot(N, V), 0.0);
        vec3 F = FresnelSchlickRoughness(ndotV, F0, roughness);
        vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
        vec3 irradiance = texture(u_IrradianceMap, N).rgb;
        vec3 diffuse = irradiance * albedo * kD;
        vec3 reflection = reflect(-V, N);
        vec3 prefiltered = textureLod(u_PrefilterMap, reflection, roughness * u_PrefilterMaxMip).rgb;
        vec2 brdf = texture(u_BrdfLut, vec2(ndotV, roughness)).rg;
        vec3 specular = prefiltered * (F * brdf.x + brdf.y);
        color += mix(flatAmbient, (diffuse + specular) * ao, clamp(u_Ibl, 0.0, 1.0));
    } else {
        color += flatAmbient;
    }
    color += emissive;

    FragColor = vec4(color, alpha);
}
