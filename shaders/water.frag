#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#include "common.glsl"
#include "lighting.glsl"
#include "terrain.glsl"
#include "ground.glsl"

layout(location = 0) in vec3 inWorldPosition;

layout(location = 0) out vec4 outColor;

// Slope of a few layers of waves that travel in different directions. Waves smaller than a pixel
// only make the surface look rougher.
vec2 waveSlope(vec2 position, float footprint, out float hidden) {
    vec2 slope = vec2(0.0);
    hidden = 0.0;
    float time = frame.time.x;
    float size = 14.0;
    float steepness = 0.05;
    for (int i = 0; i < 6; ++i) {
        float angle = float(i) * 2.4;
        vec2 direction = vec2(cos(angle), sin(angle));
        vec2 p = position / size + direction * time * 1.2 / sqrt(size) + float(i) * 17.3;
        float strength = steepness * (1.0 - smoothstep(0.15, 0.6, footprint / size));
        const float E = 0.08;
        float here = noise(p);
        slope += strength * vec2(noise(p + vec2(E, 0.0)) - here, noise(p + vec2(0.0, E)) - here) / E;
        hidden += (steepness - strength) * (steepness - strength);
        size *= 0.52;
        steepness *= 1.18;
    }
    return slope;
}

void main() {
    vec3 toCamera = frame.cameraPositionExposure.xyz - inWorldPosition;
    float away = length(toCamera);
    toCamera /= away;
    vec2 footprint = vec2(length(dFdx(inWorldPosition.xz)), length(dFdy(inWorldPosition.xz)));
    float hidden;
    vec2 slope = waveSlope(inWorldPosition.xz, max(footprint.x, footprint.y), hidden);
    float depth = max(inWorldPosition.y - terrainHeight(inWorldPosition.xz), 0.0);
    slope *= 0.35 + 0.65 * smoothstep(0.0, 3.0, depth); // Calmer at the shore.
    vec3 normal = normalize(vec3(-slope.x, 1.0, -slope.y));
    float NoV = max(dot(normal, toCamera), 0.02);
    float fresnel = 0.02 + 0.98 * pow(1.0 - NoV, 5.0);

    vec3 reflected = reflect(-toCamera, normal);
    reflected.y = abs(reflected.y);
    float blur = clamp(sqrt(hidden) * 2.0, 0.0, 1.0);
    vec3 reflection = textureLod(skyCube, reflected, blur * 3.0).rgb;
    if (frame.voxelUpdate.y != 0u) {
        float size = voxelSizeAt(inWorldPosition);
        vec4 cone = traceVoxelCone(inWorldPosition + vec3(0.0, size * 1.5, 0.0), reflected, 0.06 + blur * 0.2, size, size, 40);
        reflection = cone.rgb + (1.0 - cone.a) * reflection;
    }

    float visible = lightVisibility(inWorldPosition, vec3(0.0, 1.0, 0.0)) * cloudShadow(inWorldPosition);
    vec3 toLight = frame.directionToLight.xyz;
    vec3 halfway = normalize(toCamera + toLight);
    vec3 glitter = specularLobe(vec3(0.02), clamp(0.12 + blur * 0.5, 0.0, 1.0), max(dot(normal, toLight), 1e-3), NoV,
                                max(dot(normal, halfway), 0.0), max(dot(toCamera, halfway), 0.0)) *
                   frame.lightIlluminanceFog.rgb * max(toLight.y, 0.0) * visible;

    // Light that the water itself sends back, and what remains of the light from the bottom.
    vec3 skyLight = textureLod(skyCube, vec3(0.0, 1.0, 0.0), SKY_DIFFUSE_LEVEL).rgb;
    vec3 arriving = skyLight + frame.lightIlluminanceFog.rgb * max(toLight.y, 0.0) * mix(0.4, 1.0, visible) / PI;
    vec3 body = mix(vec3(0.05, 0.22, 0.2), vec3(0.008, 0.045, 0.07), smoothstep(0.5, 9.0, depth)) * arriving;
    float path = depth / max(toCamera.y, 0.25);
    float clearness = exp(-path * 0.42);

    // Foam washes up and down the beach.
    float wash = 0.35 + 0.25 * sin(frame.time.x * 0.8 + noise(inWorldPosition.xz * 0.08) * 12.0);
    float lace = noise(inWorldPosition.xz * 2.2 + frame.time.x * 0.15) * 0.6 + noise(inWorldPosition.xz * 6.1) * 0.4;
    float foam = (1.0 - smoothstep(0.0, wash, depth)) * smoothstep(0.35, 0.65, lace) * smoothstep(0.0, 0.04, depth);

    float opacity = 1.0 - (1.0 - fresnel) * clearness;
    vec3 color = fresnel * reflection + (1.0 - fresnel) * (1.0 - clearness) * body + glitter;
    color = mix(color, 0.75 * arriving, foam);
    opacity = clamp(mix(opacity, 1.0, foam), 0.02, 1.0);
    // Blending multiplies the color by the opacity once more.
    color = applyFog(color / opacity, inWorldPosition - frame.cameraPositionExposure.xyz, skyCube);
    outColor = vec4(color, opacity);
}
