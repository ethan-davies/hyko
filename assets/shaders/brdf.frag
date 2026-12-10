#version 330 core

in vec2 v_Uv;

out vec4 FragColor;

const float PI = 3.14159265359;

float RadicalInverse(uint bits) {
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return float(bits) * 2.3283064365386963e-10;
}

vec2 Hammersley(uint i, uint count) {
    return vec2(float(i) / float(count), RadicalInverse(i));
}

vec3 ImportanceSampleGGX(vec2 xi, float roughness) {
    float a = roughness * roughness;
    float phi = 2.0 * PI * xi.x;
    float cosTheta = sqrt((1.0 - xi.y) / max(1.0 + (a * a - 1.0) * xi.y, 0.0001));
    float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    return vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
}

float GeometrySchlickGGX(float ndot, float roughness) {
    float a = roughness;
    float k = (a * a) / 2.0;
    return ndot / max(ndot * (1.0 - k) + k, 0.0001);
}

float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness) {
    return GeometrySchlickGGX(max(dot(N, V), 0.0), roughness) * GeometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

vec2 IntegrateBRDF(float ndotV, float roughness) {
    vec3 V = vec3(sqrt(max(1.0 - ndotV * ndotV, 0.0)), 0.0, ndotV);
    float A = 0.0;
    float B = 0.0;
    vec3 N = vec3(0.0, 0.0, 1.0);
    const uint samples = 256u;
    for (uint i = 0u; i < samples; ++i) {
        vec2 xi = Hammersley(i, samples);
        vec3 H = ImportanceSampleGGX(xi, roughness);
        vec3 L = normalize(2.0 * dot(V, H) * H - V);
        float ndotL = max(L.z, 0.0);
        float ndotH = max(H.z, 0.0);
        float vdotH = max(dot(V, H), 0.0);
        if (ndotL > 0.0) {
            float G = GeometrySmith(N, V, L, roughness);
            float GVis = (G * vdotH) / max(ndotH * ndotV, 0.0001);
            float Fc = pow(1.0 - vdotH, 5.0);
            A += (1.0 - Fc) * GVis;
            B += Fc * GVis;
        }
    }
    return vec2(A, B) / float(samples);
}

void main() {
    vec2 integrated = IntegrateBRDF(max(v_Uv.x, 0.001), v_Uv.y);
    FragColor = vec4(integrated, 0.0, 1.0);
}
