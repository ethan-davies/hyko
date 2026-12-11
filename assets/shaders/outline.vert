#version 330 core

layout(location = 0) in vec3 a_Position;
layout(location = 4) in uvec4 a_Joints;
layout(location = 5) in vec4 a_Weights;

uniform mat4 u_Model;
uniform mat4 u_ViewProjection;
uniform int u_Skinned;
uniform vec2 u_ScreenOffset;

layout(std140) uniform BonePalette {
    mat4 bones[128];
};

void main() {
    vec3 position = a_Position;
    float weight = a_Weights.x + a_Weights.y + a_Weights.z + a_Weights.w;
    if (u_Skinned != 0 && weight > 0.0) {
        mat4 skin = a_Weights.x * bones[a_Joints.x] + a_Weights.y * bones[a_Joints.y] +
            a_Weights.z * bones[a_Joints.z] + a_Weights.w * bones[a_Joints.w];
        position = vec3(skin * vec4(a_Position, 1.0));
    }
    vec4 clip = u_ViewProjection * (u_Model * vec4(position, 1.0));
    clip.xy += u_ScreenOffset * clip.w;
    gl_Position = clip;
}
