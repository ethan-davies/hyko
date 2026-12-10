#version 330 core

in vec2 v_TexCoord;

uniform sampler2D u_Source;
uniform vec4 u_Rect;
uniform vec2 u_DestSize;
uniform vec2 u_SceneSize;
uniform int u_Nearest;

out vec4 FragColor;

void main() {
    vec2 pixel = v_TexCoord * u_DestSize;
    vec2 local = pixel - u_Rect.xy;
    if (local.x < 0.0 || local.y < 0.0 || local.x >= u_Rect.z || local.y >= u_Rect.w) {
        FragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    vec2 uv = local / max(u_Rect.zw, vec2(1.0));
    if (u_Nearest == 1) {
        vec2 scene = max(u_SceneSize, vec2(1.0));
        uv = (floor(uv * scene) + 0.5) / scene;
    }
    FragColor = vec4(texture(u_Source, uv).rgb, 1.0);
}
