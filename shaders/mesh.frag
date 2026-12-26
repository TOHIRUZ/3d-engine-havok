#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "textures.glsl"
#include "lighting.glsl"
#include "ground.glsl"

layout(location = 0) in vec3 inWorldPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inTangent;
layout(location = 3) in vec2 inUv;
layout(location = 4) flat in uint inInstance;

layout(location = 0) out vec4 outColor;

float gridLines(vec2 position, float spacing, float width) {
    vec2 cell = position / spacing;
    vec2 footprint = max(fwidth(cell), 1e-5);
    vec2 toLine = abs(fract(cell - 0.5) - 0.5);
    vec2 halfWidth = max(vec2(width / spacing), footprint) * 0.5;
    vec2 line = 1.0 - smoothstep(halfWidth, halfWidth + footprint, toLine);
    // Lines thinner than a pixel would shimmer, so they fade with distance.
    line *= clamp(1.0 - 2.0 * footprint, 0.0, 1.0);
    return max(line.x, line.y);
}

vec3 mappedNormal(Instance instance, vec3 normal) {
    if (instance.textures.y == 0u) {
        return normal;
    }
    vec3 tangent = inTangent.xyz;
    vec3 bitangent;
    if (inTangent.w != 0.0) {
        bitangent = cross(inNormal, tangent) * inTangent.w * (gl_FrontFacing ? 1.0 : -1.0);
    } else {
        // Derives the directions in which the texture runs from its change across the screen.
        vec3 dx = dFdx(inWorldPosition);
        vec3 dy = dFdy(inWorldPosition);
        vec2 du = dFdx(inUv);
        vec2 dv = dFdy(inUv);
        vec3 perpendicularX = cross(normal, dx);
        vec3 perpendicularY = cross(dy, normal);
        tangent = perpendicularY * du.x + perpendicularX * dv.x;
        bitangent = perpendicularY * du.y + perpendicularX * dv.y;
        float longest = max(dot(tangent, tangent), dot(bitangent, bitangent));
        if (longest <= 0.0) {
            return normal;
        }
        float scale = inversesqrt(longest) * (dot(dx, perpendicularY) < 0.0 ? -1.0 : 1.0);
        tangent *= scale;
        bitangent *= -scale; // Green points up in a normal map, while v grows downwards.
    }
    vec3 mapped = sampleMaterial(instance.textures.y, inUv).xyz * 2.0 - 1.0;
    mapped.xy *= instance.emissiveNormalScale.w;
    vec3 result = tangent * mapped.x + bitangent * mapped.y + normal * mapped.z;
    return dot(result, result) > 0.0 ? normalize(result) : normal;
}

void main() {
    Instance instance = instances[inInstance];
    vec4 base = instance.baseColor * sampleMaterial(instance.textures.x, inUv);
    uint alphaMode = instance.more.z;
    float alpha = 1.0;
    if (alphaMode == ALPHA_BLEND) {
        alpha = base.a;
    } else if (alphaMode == ALPHA_MASK) {
        // Turned into a one pixel wide edge that multisampling smooths.
        alpha = clamp((base.a - instance.surface.w) / max(fwidth(base.a), 1e-4) + 0.5, 0.0, 1.0);
        if (alpha <= 0.0) {
            discard;
        }
    }

    vec3 faceNormal = normalize(inNormal) * (gl_FrontFacing ? 1.0 : -1.0);
    vec3 normal = mappedNormal(instance, faceNormal);

    vec3 baseColor = base.rgb;
    if ((instance.more.y & FLAG_GRID) != 0u) {
        float lines = max(0.35 * gridLines(inWorldPosition.xz, 1.0, 0.02),
                          0.7 * gridLines(inWorldPosition.xz, 10.0, 0.06));
        baseColor *= 1.0 - lines;
    }
    vec2 metallicRoughness = sampleMaterial(instance.textures.z, inUv).bg;
    float metallic = clamp(instance.surface.y * metallicRoughness.x, 0.0, 1.0);
    float roughness = clamp(instance.surface.x * metallicRoughness.y, 0.045, 1.0);
    float occlusion = mix(1.0, sampleMaterial(instance.more.x, inUv).r, instance.surface.z);

    float translucency = 0.0;
    if ((instance.more.y & FLAG_FOLIAGE) != 0u) {
        // The normals of leaves describe the whole crown and are the same for both sides.
        faceNormal = normal = normalize(inNormal);
        translucency = 0.6;
    }
    if ((instance.more.y & FLAG_TERRAIN) != 0u) {
        Ground ground = groundAt(inWorldPosition, faceNormal.y);
        float away = distance(inWorldPosition, frame.cameraPositionExposure.xyz);
        float variation = 0.75 + 0.5 * noise(inWorldPosition.xz * 3.7 + inWorldPosition.y * 2.9);
        baseColor = ground.color * mix(variation, 1.0, smoothstep(30.0, 120.0, away));
        roughness = ground.roughness;
        float strength = ground.bumps * (1.0 - smoothstep(20.0, 90.0, away));
        if (strength > 0.0) {
            vec2 p = inWorldPosition.xz * 2.3 + inWorldPosition.y * vec2(1.7, 1.3);
            const float E = 0.15;
            vec2 slope = vec2(noise(p + vec2(E, 0.0)), noise(p + vec2(0.0, E))) - noise(p);
            p *= 3.1;
            slope += 0.4 * (vec2(noise(p + vec2(E, 0.0)), noise(p + vec2(0.0, E))) - noise(p));
            normal = normalize(normal - vec3(slope.x, 0.0, slope.y) / E * 0.25 * strength);
        }
    }

    vec3 color = shade(inWorldPosition, faceNormal, normal, baseColor, metallic, roughness, occlusion, translucency,
                       roughness < 0.7);
    color += instance.emissiveNormalScale.rgb * sampleMaterial(instance.textures.w, inUv).rgb;

    color = applyFog(color, inWorldPosition - frame.cameraPositionExposure.xyz, skyCube);
    outColor = vec4(color, alpha);
}
