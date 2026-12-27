// How surfaces react to light. Needs common.glsl and GL_EXT_nonuniform_qualifier.
#include "shadows.glsl"
#include "voxels.glsl"
#include "clouds.glsl"
#define FOG_APPLY
#include "fog.glsl"

layout(set = 0, binding = 4) uniform samplerCube skyCube;

const float PI = 3.14159265359;
const float SKY_ROUGHEST_LEVEL = 4.0; // See SkyEnvironment.h.
const float SKY_DIFFUSE_LEVEL = 5.0;

// Fraction of light from one cascade, filtered over 4x4 texels. `border` tells how close the
// point is to the edge of the cascade, from 0 to 1.
float cascadeVisibility(int cascade, vec3 surface, vec3 normal, out float border) {
    // Sampling slightly off the surface keeps it from shadowing itself.
    float slope = 1.0 - max(dot(normal, frame.directionToLight.xyz), 0.0);
    vec3 position = surface + normal * frame.shadowTexelSizes[cascade] * (1.0 + 2.0 * slope);
    vec4 projected = cascadePosition(cascade, position);
    border = projected.w;
    if (border >= 1.0) {
        return 1.0;
    }
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0).xy);
    float lit = 0.0;
    for (float y = -1.5; y <= 1.5; y += 1.0) {
        for (float x = -1.5; x <= 1.5; x += 1.0) {
            lit += texture(shadowMap, vec4(projected.xy + vec2(x, y) * texel, float(cascade), projected.z));
        }
    }
    return lit / 16.0;
}

float lightVisibility(vec3 surface, vec3 normal) {
    for (int cascade = 0; cascade < CASCADES; ++cascade) {
        float border;
        float visibility = cascadeVisibility(cascade, surface, normal, border);
        if (border < 0.97) {
            // Blends into the next cascade, and after the last one into no shadow.
            float blend = smoothstep(0.85, 0.97, border);
            if (blend > 0.0) {
                float ignored;
                float next = cascade + 1 < CASCADES ? cascadeVisibility(cascade + 1, surface, normal, ignored) : 1.0;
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

// Light that a surface sends to the camera, without the haze in between. Translucent things like
// leaves are also lit from behind.
vec3 shade(vec3 position, vec3 faceNormal, vec3 normal, vec3 baseColor, float metallic, float roughness, float occlusion,
           float translucency, bool sharpReflections) {
    bool plant = translucency > 0.0;
    vec3 toCamera = normalize(frame.cameraPositionExposure.xyz - position);
    vec3 toLight = frame.directionToLight.xyz;
    vec3 halfway = normalize(toCamera + toLight);
    float NoL = max(dot(normal, toLight), 0.0);
    float NoV = max(dot(normal, toCamera), 1e-4);
    vec3 f0 = mix(vec3(0.04), baseColor, metallic);
    vec3 diffuseColor = baseColor * (1.0 - metallic);

    vec3 color = vec3(0.0);
    bool lit = NoL > 0.0 && dot(faceNormal, toLight) > 0.0;
    if (lit || plant) {
        vec3 brdf = translucency * diffuseColor / PI * max(dot(-normal, toLight), 0.0);
        if (lit) {
            brdf += NoL * (diffuseColor / PI + specularLobe(f0, roughness, NoL, NoV, max(dot(normal, halfway), 0.0),
                                                            max(dot(toCamera, halfway), 0.0)));
        }
        color += brdf * frame.lightIlluminanceFog.rgb * lightVisibility(position, faceNormal) * cloudShadow(position);
    }

    // Light and reflections from the surroundings and the sky.
    vec3 reflectance = environmentReflectance(f0, roughness, NoV);
    vec3 reflected = reflect(-toCamera, normal);
    vec3 skyDiffuse;
    vec3 skySpecular = textureLod(skyCube, reflected, roughness * SKY_ROUGHEST_LEVEL).rgb;
    if (frame.voxelUpdate.y != 0u) {
        skyDiffuse = plant ? gatherDiffuseLightRoughly(skyCube, position, normal)
                           : gatherDiffuseLight(skyCube, position, faceNormal, normal);
        if (sharpReflections && !plant) {
            float size = voxelSizeAt(position);
            vec4 cone = traceVoxelCone(position + faceNormal * size * 1.5, reflected,
                                       clamp(roughness * roughness, 0.06, 0.8), size * 0.5, size, 48);
            skySpecular = cone.rgb + (1.0 - cone.a) * skySpecular;
        } else {
            skySpecular = skyDiffuse;
        }
    } else {
        skyDiffuse = textureLod(skyCube, normal, SKY_DIFFUSE_LEVEL).rgb;
    }
    return color + (diffuseColor * (1.0 - reflectance) * skyDiffuse + reflectance * skySpecular) * occlusion;
}
