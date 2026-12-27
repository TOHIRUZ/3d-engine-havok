#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "textures.glsl"
#include "ground.glsl"

layout(set = 2, binding = 0, r32ui) uniform uimage3D voxelColor;
layout(set = 2, binding = 1, r32ui) uniform uimage3D voxelNormal;

layout(location = 0) in vec3 inWorldPosition;
layout(location = 1) in vec2 inUv;
layout(location = 2) flat in uint inInstance;
layout(location = 3) flat in uint inAxis;

// Unpacked in voxel_light.comp.
void main() {
    Instance instance = instances[inInstance];
    vec4 base = instance.baseColor * sampleMaterial(instance.textures.x, inUv);
    vec3 emissive = instance.emissiveNormalScale.rgb * sampleMaterial(instance.textures.w, inUv).rgb;
    float metallic = instance.surface.y * sampleMaterial(instance.textures.z, inUv).b;
    vec3 normal = cross(dFdx(inWorldPosition), dFdy(inWorldPosition));
    if (instance.more.z == ALPHA_MASK && base.a < instance.surface.w) {
        return;
    }
    // Each triangle is drawn along all axes, but only used where it covers the most pixels.
    vec3 size = abs(normal);
    uint dominant = size.x >= size.y && size.x >= size.z ? 0u : size.y >= size.z ? 1u : 2u;
    float len = length(normal);
    if (dominant != inAxis || !(len > 0.0)) {
        return;
    }
    vec4 grid = frame.voxelGrids[frame.voxelUpdate.x];
    ivec3 voxel = ivec3(floor((inWorldPosition - grid.xyz) / grid.w));
    if (any(lessThan(voxel, ivec3(0))) || any(greaterThanEqual(voxel, imageSize(voxelColor)))) {
        return;
    }

    normal /= len;
    if ((instance.more.y & FLAG_TERRAIN) != 0u) {
        base.rgb = averageGroundColor(groundAt(inWorldPosition, abs(normal.y)), inWorldPosition.xz);
    } else if ((instance.more.y & FLAG_PROJECTED) != 0u) {
        base.rgb = instance.baseColor.rgb * averageOfMaterial(instance.textures.x).rgb;
        metallic = instance.surface.y * averageOfMaterial(instance.textures.z).b;
    }

    // The largest value wins, so the result does not depend on the drawing order. Lamps come first.
    vec3 color = base.rgb * (1.0 - 0.4 * metallic);
    uint brightness = 0u;
    float glow = max(emissive.r, max(emissive.g, emissive.b));
    if (glow > 0.01) {
        color = emissive / glow;
        brightness = uint(clamp((log2(glow) + 10.0) / 20.0, 0.0, 1.0) * 254.0) + 1u;
    }
    uvec3 channels = uvec3(sqrt(clamp(color, 0.0, 1.0)) * 255.0 + 0.5);
    imageAtomicMax(voxelColor, voxel, brightness << 24 | channels.r << 16 | channels.g << 8 | max(channels.b, 1u));

    // Both sides of a surface may be lit, so opposite normals count as the same.
    normal *= dominant == 0u ? sign(normal.x) : dominant == 1u ? sign(normal.y) : sign(normal.z);
    uvec3 bits = uvec3((normal * 0.5 + 0.5) * 1023.0 + 0.5);
    imageAtomicMax(voxelNormal, voxel, bits.x << 20 | bits.y << 10 | bits.z);
}
