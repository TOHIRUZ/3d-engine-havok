// Must match FrameUniforms and InstanceData in engine/renderer/Renderer.cpp.
const int CASCADES = 4;

layout(set = 0, binding = 0, std140) uniform Frame {
    mat4 viewProjection;
    mat4 shadowViewProjections[CASCADES];
    vec4 shadowTexelSizes;       // World size of a texel in each cascade.
    vec4 cameraPositionExposure;
    vec4 cameraRight;            // Scaled so that ndc.x * right + ndc.y * down + forward is the view ray.
    vec4 cameraDown;
    vec4 cameraForward;
    vec4 directionToLight;       // The sun or the moon, whichever casts shadows.
    vec4 lightIlluminanceFog;    // At the ground; w: fraction of light lost to fog per metre.
    vec4 directionToSun;
    vec4 sunIlluminance;         // Outside the atmosphere.
    vec4 directionToMoon;
    vec4 moonIlluminance;
} frame;

const uint ALPHA_OPAQUE = 0u;
const uint ALPHA_MASK = 1u;
const uint ALPHA_BLEND = 2u;

struct Instance {
    mat4 model;
    vec4 baseColor;
    vec4 emissiveNormalScale;
    vec4 surface;   // Roughness, metallic, occlusion strength, alpha cutoff.
    uvec4 textures; // Base color, normal, metallic-roughness, emissive.
    uvec4 more;     // Occlusion texture, grid flag, alpha mode.
};

layout(set = 0, binding = 1, std430) readonly buffer Instances {
    Instance instances[];
};
