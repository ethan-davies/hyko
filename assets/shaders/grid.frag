#version 330 core

uniform mat4 u_InverseViewProjection;
uniform vec4 u_CameraPosition;
uniform vec4 u_Viewport;
uniform vec4 u_Color;
uniform float u_GridStep;

out vec4 FragColor;

void main() {
    if (u_Viewport.x <= 0.0 || u_Viewport.y <= 0.0 || u_Color.a <= 0.001) {
        discard;
    }
    vec2 ndc = vec2(gl_FragCoord.x / u_Viewport.x, gl_FragCoord.y / u_Viewport.y) * 2.0 - 1.0;
    vec4 nearClip = u_InverseViewProjection * vec4(ndc, -1.0, 1.0);
    vec4 farClip = u_InverseViewProjection * vec4(ndc, 1.0, 1.0);
    vec3 nearPoint = nearClip.xyz / nearClip.w;
    vec3 farPoint = farClip.xyz / farClip.w;
    vec3 direction = farPoint - nearPoint;
    if (abs(direction.y) < 1e-5) {
        discard;
    }
    float t = -nearPoint.y / direction.y;
    if (t < 0.0) {
        discard;
    }
    vec3 world = nearPoint + direction * t;
    float stepSize = max(u_GridStep, 0.0001);
    vec2 coord = world.xz / stepSize;
    vec2 grid = abs(fract(coord - 0.5) - 0.5);
    vec2 derivative = max(fwidth(coord), vec2(1e-4));
    vec2 line = grid / derivative;
    float minor = 1.0 - min(min(line.x, line.y), 1.0);
    vec2 majorGrid = abs(fract(coord / 10.0 - 0.5) - 0.5);
    vec2 majorLine = (majorGrid * 10.0) / derivative;
    float major = 1.0 - min(min(majorLine.x, majorLine.y), 1.0);
    float distance = length(world - u_CameraPosition.xyz);
    float fade = exp(-distance * 0.015);
    float opacity = clamp(u_Color.a * 6.0, 0.2, 0.85);
    float alpha = opacity * (minor * 0.55 + major * 0.85) * fade;
    if (alpha < 0.02) {
        discard;
    }
    FragColor = vec4(u_Color.rgb, alpha);
}
