#version 330 core

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Normal;
layout(location = 2) in vec2 a_TexCoord;
layout(location = 3) in vec4 a_Tangent;
layout(location = 4) in uvec4 a_Joints;
layout(location = 5) in vec4 a_Weights;

uniform mat4 u_Model;
uniform mat4 u_ViewProjection;
uniform mat3 u_NormalMatrix;
uniform int u_Skinned;

layout(std140) uniform BonePalette {
    mat4 bones[128];
};

out vec3 v_WorldPos;
out vec3 v_Normal;
out vec2 v_TexCoord;
out vec4 v_Tangent;

mat4 SkinMatrix() {
    float weight = a_Weights.x + a_Weights.y + a_Weights.z + a_Weights.w;
    if (u_Skinned == 0 || weight <= 0.0) {
        return mat4(1.0);
    }
    return a_Weights.x * bones[a_Joints.x] + a_Weights.y * bones[a_Joints.y] + a_Weights.z * bones[a_Joints.z] +
        a_Weights.w * bones[a_Joints.w];
}

void main() {
    mat4 skin = SkinMatrix();
    vec3 position = a_Position;
    vec3 normal = a_Normal;
    vec3 tangent = a_Tangent.xyz;
    float weight = a_Weights.x + a_Weights.y + a_Weights.z + a_Weights.w;
    if (u_Skinned != 0 && weight > 0.0) {
        position = vec3(skin * vec4(a_Position, 1.0));
        mat3 linear = mat3(skin);
        float det = determinant(linear);
        mat3 skinNormal = abs(det) > 1e-8 ? transpose(inverse(linear)) : linear;
        normal = skinNormal * a_Normal;
        tangent = skinNormal * a_Tangent.xyz;
    }
    vec4 world = u_Model * vec4(position, 1.0);
    v_WorldPos = world.xyz;
    v_Normal = u_NormalMatrix * normal;
    v_Tangent = vec4(u_NormalMatrix * tangent, a_Tangent.w);
    v_TexCoord = a_TexCoord;
    gl_Position = u_ViewProjection * world;
}
