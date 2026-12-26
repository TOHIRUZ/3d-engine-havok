#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(set = 0, binding = 2) uniform sampler2DShadow shadowMap;

layout(location = 0) in vec3 inWorldPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) flat in vec4 inBaseColorRoughness;
layout(location = 3) flat in vec2 inMetallicGrid;

layout(location = 0) out vec4 outColor;

const float PI = 3.14159265359;

// Fraction of sunlight that reaches the surface, filtered over 4x4 texels.
float sunVisibility(vec3 normal) {
    // Sampling slightly off the surface keeps it from shadowing itself.
    float slope = 1.0 - max(dot(normal, frame.directionToSun.xyz), 0.0);
    vec3 position = inWorldPosition + normal * frame.shadowParams.x * (1.0 + 2.0 * slope);
    vec3 projected = (frame.sunViewProjection * vec4(position, 1.0)).xyz;
    vec2 uv = projected.xy * 0.5 + 0.5;
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0));
    float lit = 0.0;
    for (float y = -1.5; y <= 1.5; y += 1.0) {
        for (float x = -1.5; x <= 1.5; x += 1.0) {
            lit += textureLod(shadowMap, vec3(uv + vec2(x, y) * texel, projected.z), 0.0);
        }
    }
    // Fades out towards the border of the shadowed area instead of ending abruptly.
    float border = max(abs(projected.x), abs(projected.y));
    return mix(lit / 16.0, 1.0, smoothstep(0.85, 0.98, border));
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

void main() {
    vec3 normal = normalize(inNormal);
    vec3 toCamera = normalize(frame.cameraPosition.xyz - inWorldPosition);
    vec3 toSun = frame.directionToSun.xyz;
    vec3 halfway = normalize(toCamera + toSun);

    vec3 baseColor = inBaseColorRoughness.rgb;
    float roughness = clamp(inBaseColorRoughness.a, 0.05, 1.0);
    float metallic = inMetallicGrid.x;
    if (inMetallicGrid.y > 0.5) {
        float lines = max(0.35 * gridLines(inWorldPosition.xz, 1.0, 0.02),
                          0.7 * gridLines(inWorldPosition.xz, 10.0, 0.06));
        baseColor *= 1.0 - lines;
    }

    float NoL = max(dot(normal, toSun), 0.0);
    float NoV = max(dot(normal, toCamera), 1e-4);
    vec3 f0 = mix(vec3(0.04), baseColor, metallic);
    vec3 diffuseColor = baseColor * (1.0 - metallic);

    vec3 color = vec3(0.0);
    if (NoL > 0.0) {
        vec3 brdf = diffuseColor / PI + specularLobe(f0, roughness, NoL, NoV, max(dot(normal, halfway), 0.0),
                                                     max(dot(toCamera, halfway), 0.0));
        color += brdf * frame.sunColor.rgb * NoL * sunVisibility(normal);
    }

    // Ambient light from the sky; step 3 of the roadmap replaces it with global illumination.
    vec3 ambientDiffuse = mix(vec3(0.17, 0.16, 0.15), vec3(0.28, 0.37, 0.52), normal.y * 0.5 + 0.5);
    vec3 reflected = mix(skyRadiance(reflect(-toCamera, normal)), ambientDiffuse, roughness);
    vec3 ambientFresnel = f0 + (max(vec3(1.0 - roughness), f0) - f0) * pow(1.0 - NoV, 5.0);
    color += diffuseColor * ambientDiffuse + reflected * ambientFresnel;

    // Haze that blends distant ground into the horizon.
    float distanceToCamera = length(frame.cameraPosition.xyz - inWorldPosition);
    float haze = 1.0 - exp(-pow(distanceToCamera / 450.0, 1.5));
    color = mix(color, skyRadiance(vec3(0.0)), haze);

    outColor = vec4(color, 1.0);
}
