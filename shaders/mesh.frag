#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "textures.glsl"

layout(set = 0, binding = 2) uniform sampler2DArrayShadow shadowMap;
layout(set = 0, binding = 4) uniform samplerCube skyCube;

layout(location = 0) in vec3 inWorldPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inTangent;
layout(location = 3) in vec2 inUv;
layout(location = 4) flat in uint inInstance;

layout(location = 0) out vec4 outColor;

const float PI = 3.14159265359;
const float SKY_ROUGHEST_LEVEL = 4.0; // See SkyEnvironment.h.
const float SKY_DIFFUSE_LEVEL = 5.0;

// Fraction of light from one cascade, filtered over 4x4 texels. `border` tells how close the
// point is to the edge of the cascade, from 0 to 1.
float cascadeVisibility(int cascade, vec3 normal, out float border) {
    // Sampling slightly off the surface keeps it from shadowing itself.
    float slope = 1.0 - max(dot(normal, frame.directionToLight.xyz), 0.0);
    vec3 position = inWorldPosition + normal * frame.shadowTexelSizes[cascade] * (1.0 + 2.0 * slope);
    vec3 projected = (frame.shadowViewProjections[cascade] * vec4(position, 1.0)).xyz;
    border = max(abs(projected.x), abs(projected.y));
    if (border >= 1.0 || projected.z >= 1.0) {
        border = 1.0; // Also behind the far end, which matters when the light comes in low.
        return 1.0;
    }
    vec2 uv = projected.xy * 0.5 + 0.5;
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0).xy);
    float lit = 0.0;
    for (float y = -1.5; y <= 1.5; y += 1.0) {
        for (float x = -1.5; x <= 1.5; x += 1.0) {
            lit += texture(shadowMap, vec4(uv + vec2(x, y) * texel, float(cascade), projected.z));
        }
    }
    return lit / 16.0;
}

float lightVisibility(vec3 normal) {
    for (int cascade = 0; cascade < CASCADES; ++cascade) {
        float border;
        float visibility = cascadeVisibility(cascade, normal, border);
        if (border < 0.97) {
            // Blends into the next cascade, and after the last one into no shadow.
            float blend = smoothstep(0.85, 0.97, border);
            if (blend > 0.0) {
                float ignored;
                float next = cascade + 1 < CASCADES ? cascadeVisibility(cascade + 1, normal, ignored) : 1.0;
                visibility = mix(visibility, next, blend);
            }
            return visibility;
        }
    }
    return 1.0;
}

// GGX specular lobe, including the 1 / (4 NoL NoV) term.
vec3 specularLobe(vec3 f0, float roughness, float NoL, float NoV, float NoH, float VoH) {
    float a = roughness * roughness;
    float a2 = a * a;
    float d = NoH * NoH * (a2 - 1.0) + 1.0;
    float distribution = a2 / (PI * d * d);
    float visibility = 0.5 / (NoL * sqrt(NoV * NoV * (1.0 - a2) + a2) + NoV * sqrt(NoL * NoL * (1.0 - a2) + a2));
    vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - VoH, 5.0);
    return distribution * visibility * fresnel;
}

// How much of a uniformly bright environment a rough surface reflects (fit by Brian Karis).
vec3 environmentReflectance(vec3 f0, float roughness, float NoV) {
    vec4 r = roughness * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    float a = min(r.x * r.x, exp2(-9.28 * NoV)) * r.x + r.y;
    vec2 scaleBias = vec2(-1.04, 1.04) * a + r.zw;
    return f0 * scaleBias.x + scaleBias.y;
}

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
    vec3 toCamera = normalize(frame.cameraPositionExposure.xyz - inWorldPosition);
    vec3 toLight = frame.directionToLight.xyz;
    vec3 halfway = normalize(toCamera + toLight);

    vec3 baseColor = base.rgb;
    if (instance.more.y != 0u) {
        float lines = max(0.35 * gridLines(inWorldPosition.xz, 1.0, 0.02),
                          0.7 * gridLines(inWorldPosition.xz, 10.0, 0.06));
        baseColor *= 1.0 - lines;
    }
    vec2 metallicRoughness = sampleMaterial(instance.textures.z, inUv).bg;
    float metallic = clamp(instance.surface.y * metallicRoughness.x, 0.0, 1.0);
    float roughness = clamp(instance.surface.x * metallicRoughness.y, 0.045, 1.0);
    float occlusion = mix(1.0, sampleMaterial(instance.more.x, inUv).r, instance.surface.z);

    float NoL = max(dot(normal, toLight), 0.0);
    float NoV = max(dot(normal, toCamera), 1e-4);
    vec3 f0 = mix(vec3(0.04), baseColor, metallic);
    vec3 diffuseColor = baseColor * (1.0 - metallic);

    vec3 color = vec3(0.0);
    if (NoL > 0.0 && dot(faceNormal, toLight) > 0.0) {
        vec3 brdf = diffuseColor / PI + specularLobe(f0, roughness, NoL, NoV, max(dot(normal, halfway), 0.0),
                                                     max(dot(toCamera, halfway), 0.0));
        color += brdf * frame.lightIlluminanceFog.rgb * NoL * lightVisibility(faceNormal);
    }

    // Light and reflections from the whole sky, as if nothing stood in the way.
    vec3 reflectance = environmentReflectance(f0, roughness, NoV);
    vec3 skyDiffuse = textureLod(skyCube, normal, SKY_DIFFUSE_LEVEL).rgb;
    vec3 skySpecular = textureLod(skyCube, reflect(-toCamera, normal), roughness * SKY_ROUGHEST_LEVEL).rgb;
    color += (diffuseColor * (1.0 - reflectance) * skyDiffuse + reflectance * skySpecular) * occlusion;
    color += instance.emissiveNormalScale.rgb * sampleMaterial(instance.textures.w, inUv).rgb;

    // Distant objects fade into the sky behind them.
    vec3 fromCamera = -toCamera;
    float distanceToCamera = length(frame.cameraPositionExposure.xyz - inWorldPosition);
    float haze = 1.0 - exp(-frame.lightIlluminanceFog.w * distanceToCamera);
    vec3 hazeDirection = normalize(vec3(fromCamera.x, max(fromCamera.y, 0.02), fromCamera.z));
    color = mix(color, textureLod(skyCube, hazeDirection, 1.0).rgb, haze);

    outColor = vec4(color, alpha);
}
