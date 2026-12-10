#version 330 core

in vec3 v_Dir;

uniform vec3 u_Zenith;
uniform vec3 u_Horizon;
uniform vec3 u_Ground;
uniform vec3 u_SunDirection;
uniform float u_SunSize;
uniform float u_Exposure;

out vec4 FragColor;

void main() {
    vec3 dir = normalize(v_Dir);
    float height = dir.y;
    vec3 color = mix(u_Ground, u_Horizon, smoothstep(-0.45, 0.0, height));
    color = mix(color, u_Zenith, smoothstep(0.0, 0.55, height));

    vec3 sunDir = u_SunDirection;
    float sunLen2 = dot(sunDir, sunDir);
    if (sunLen2 > 1e-8) {
        sunDir = normalize(sunDir);
        float cosEdge = cos(max(u_SunSize, 0.001));
        float sun = smoothstep(cosEdge, mix(cosEdge, 1.0, 0.65), dot(dir, -sunDir));
        color += vec3(sun * 8.0);
    }
    color *= max(u_Exposure, 0.0);
    // The scene target is 8-bit, so the cubemap is stored display-referred.
    color = color / (color + vec3(1.0));
    FragColor = vec4(color, 1.0);
}
