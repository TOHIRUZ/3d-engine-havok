#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 0) in vec2 inNdc;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 direction = normalize(frame.cameraForward.xyz + inNdc.x * frame.cameraRight.xyz + inNdc.y * frame.cameraDown.xyz);
    vec3 color = skyRadiance(direction);

    float towardsSun = max(dot(direction, frame.directionToSun.xyz), 0.0);
    color += frame.sunColor.rgb * (0.05 * pow(towardsSun, 64.0) + 8.0 * smoothstep(0.99985, 0.99995, towardsSun));
    outColor = vec4(color, 1.0);
}
