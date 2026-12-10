#version 330 core

// Unlit fresnel rim. Pair with mesh.vert.
// u_RimColor: rim tint. Start at (0.45, 0.75, 1, 1).
// u_RimPower: tighter rims use a higher power. Start at 3.

in vec3 v_WorldPos;
in vec3 v_Normal;
in vec2 v_TexCoord;
in vec4 v_Tangent;

uniform vec4 u_Albedo;
uniform sampler2D u_AlbedoMap;
uniform vec3 u_CameraPosition;
uniform vec4 u_RimColor;
uniform float u_RimPower;

out vec4 FragColor;

void main() {
    vec4 albedo = texture(u_AlbedoMap, v_TexCoord) * u_Albedo;
    vec3 normal = normalize(v_Normal + v_Tangent.xyz * 0.0);
    vec3 viewDir = normalize(u_CameraPosition - v_WorldPos);
    float fresnel = pow(1.0 - clamp(dot(normal, viewDir), 0.0, 1.0), max(u_RimPower, 0.001));
    FragColor = vec4(albedo.rgb + u_RimColor.rgb * fresnel, albedo.a);
}
