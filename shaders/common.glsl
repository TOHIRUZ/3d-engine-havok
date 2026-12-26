// Must match FrameUniforms and InstanceData in engine/renderer/Renderer.cpp.
layout(set = 0, binding = 0, std140) uniform Frame {
    mat4 viewProjection;
    mat4 sunViewProjection;
    vec4 cameraPosition;
    vec4 cameraRight;    // Scaled so that ndc.x * right + ndc.y * down + forward is the view ray.
    vec4 cameraDown;
    vec4 cameraForward;
    vec4 directionToSun;
    vec4 sunColor;
    vec4 shadowParams;   // x: world size of a shadow texel
} frame;

struct Instance {
    mat4 model;
    vec4 baseColorRoughness;
    vec4 metallicGrid;
};

layout(set = 0, binding = 1, std430) readonly buffer Instances {
    Instance instances[];
};

// Simple analytic sky, shared by the background and the ambient light.
vec3 skyRadiance(vec3 direction) {
    const vec3 zenith = vec3(0.06, 0.18, 0.52);
    const vec3 horizon = vec3(0.50, 0.66, 0.88);
    const vec3 ground = vec3(0.22, 0.21, 0.20);
    float up = direction.y;
    vec3 sky = mix(horizon, zenith, pow(clamp(up, 0.0, 1.0), 0.55));
    return mix(sky, ground, smoothstep(0.0, 0.12, -up));
}
