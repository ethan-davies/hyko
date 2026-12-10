#version 330 core

in vec3 v_Dir;

uniform samplerCube u_Environment;
uniform float u_Roughness;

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

vec3 ImportanceSampleGGX(vec2 xi, vec3 N, float roughness) {
    float a = roughness * roughness;
    float phi = 2.0 * PI * xi.x;
    float cosTheta = sqrt((1.0 - xi.y) / max(1.0 + (a * a - 1.0) * xi.y, 0.0001));
    float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    vec3 H = vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
    vec3 up = abs(N.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 tangent = normalize(cross(up, N));
    vec3 bitangent = cross(N, tangent);
    return normalize(tangent * H.x + bitangent * H.y + N * H.z);
}

void main() {
    vec3 N = normalize(v_Dir);
    vec3 R = N;
    vec3 V = R;
    const uint samples = 256u;
    float total = 0.0;
    vec3 prefiltered = vec3(0.0);
    for (uint i = 0u; i < samples; ++i) {
        vec2 xi = Hammersley(i, samples);
        vec3 H = ImportanceSampleGGX(xi, N, u_Roughness);
        vec3 L = normalize(2.0 * dot(V, H) * H - V);
        float ndotL = max(dot(N, L), 0.0);
        if (ndotL > 0.0) {
            prefiltered += texture(u_Environment, L).rgb * ndotL;
            total += ndotL;
        }
    }
    FragColor = vec4(prefiltered / max(total, 0.001), 1.0);
}
