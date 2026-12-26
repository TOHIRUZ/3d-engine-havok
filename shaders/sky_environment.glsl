// Shared by the passes in engine/renderer/SkyEnvironment.cpp.
layout(set = 0, binding = 0, rgba16f) uniform writeonly image2DArray outputCube;
layout(set = 0, binding = 1) uniform samplerCube sharpCube;

layout(push_constant) uniform Push {
    vec4 directionToSun;
    vec4 sunIlluminance;
    vec4 directionToMoon;
    vec4 moonIlluminance;
    float roughness;
    uint diffuse;
} push;

// Direction through a point of a cube face, in Vulkan's face order and orientation.
vec3 cubeDirection(vec2 p, int face) {
    vec3 direction;
    switch (face) {
    case 0: direction = vec3(1.0, -p.y, -p.x); break;
    case 1: direction = vec3(-1.0, -p.y, p.x); break;
    case 2: direction = vec3(p.x, 1.0, p.y); break;
    case 3: direction = vec3(p.x, -1.0, -p.y); break;
    case 4: direction = vec3(p.x, -p.y, 1.0); break;
    default: direction = vec3(-p.x, -p.y, -1.0); break;
    }
    return normalize(direction);
}
