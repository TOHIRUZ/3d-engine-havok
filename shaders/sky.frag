#version 460
#extension GL_GOOGLE_include_directive : require
#include "atmosphere.glsl"
#include "common.glsl"
#define FOG_APPLY
#include "fog.glsl"
#include "ground.glsl"

layout(set = 0, binding = 4) uniform samplerCube skyCube;

layout(location = 0) in vec2 inNdc;
layout(location = 0) out vec4 outColor;

float hash(vec3 p) {
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.x + p.y) * p.z);
}

// At most one star in each cell of a grid laid over the faces of a cube.
float stars(vec3 direction) {
    vec3 size = abs(direction);
    float largest = max(size.x, max(size.y, size.z));
    vec3 onCube = direction / largest;
    float face = size.x == largest ? sign(direction.x) : size.y == largest ? 2.0 + sign(direction.y) : 5.0 + sign(direction.z);
    vec2 plane = size.x == largest ? onCube.yz : size.y == largest ? onCube.xz : onCube.xy;
    vec2 scaled = plane * 110.0;
    vec3 cell = vec3(floor(scaled) + 200.0, face * 17.0 + 60.0);
    float chance = hash(cell);
    if (chance < 0.955) {
        return 0.0;
    }
    vec2 center = 0.25 + 0.5 * vec2(hash(cell + 7.1), hash(cell + 13.7));
    float brightness = pow((chance - 0.955) / 0.045, 5.0) + 0.08;
    float width = max(length(fwidth(scaled)), 0.05);
    float falloff = length(fract(scaled) - center) / width;
    return brightness * exp(-falloff * falloff * 1.5);
}

float cloudThickness(vec2 position, int octaves) {
    vec2 p = position / 1500.0 + frame.time.x * vec2(0.004, 0.0025);
    float sum = 0.0;
    float weight = 0.5;
    for (int i = 0; i < octaves; ++i) {
        sum += weight * noise(p);
        p = mat2(1.6, 1.2, -1.2, 1.6) * p + 11.3;
        weight *= 0.5;
    }
    float amount = frame.time.y;
    return smoothstep(0.78 - 0.55 * amount, 1.05 - 0.4 * amount, sum) * min(amount * 8.0, 1.0);
}

// A layer of clouds high above; alpha tells how much of the sky it hides.
vec4 clouds(vec3 direction) {
    const float HEIGHT = 1600.0;
    if (direction.y < 0.02 || frame.time.y <= 0.0) {
        return vec4(0.0);
    }
    vec2 position = frame.cameraPositionExposure.xz + direction.xz / direction.y * HEIGHT;
    float thickness = cloudThickness(position, 7);
    if (thickness <= 0.0) {
        return vec4(0.0);
    }
    // Towards the light the cloud is brighter where less of it stands in the way.
    vec3 toLight = frame.directionToLight.xyz;
    float between = 0.0;
    for (int i = 1; i <= 3; ++i) {
        between += cloudThickness(position + toLight.xz / max(toLight.y, 0.25) * 70.0 * float(i), 5);
    }
    float cosAngle = dot(direction, toLight);
    float rim = 0.35 / pow(1.3 - cosAngle, 1.5) * exp(-thickness * 2.0);
    vec3 fromLight = frame.lightIlluminanceFog.rgb / 3.14159265 * (0.95 * exp(-between * 0.75) + min(rim, 6.0));
    vec3 fromSky = textureLod(skyCube, vec3(0.0, 1.0, 0.0), 5.0).rgb * 0.75;
    float cover = 1.0 - exp(-thickness * 4.5);
    return vec4(fromLight + fromSky, cover * smoothstep(0.02, 0.16, direction.y));
}

void main() {
    vec3 direction = normalize(frame.cameraForward.xyz + inNdc.x * frame.cameraRight.xyz + inNdc.y * frame.cameraDown.xyz);
    vec3 toSun = frame.directionToSun.xyz;
    vec3 toMoon = frame.directionToMoon.xyz;
    // Taken before any branch, where derivatives are defined.
    float starlight = stars(direction);

    // The horizon is slightly raised, so the ground that ends there does not leave a dark gap.
    vec3 raised = normalize(vec3(direction.x, max(direction.y, 0.004), direction.z));
    vec3 color = atmosphereRadiance(raised, toSun, frame.sunIlluminance.rgb);
    if (frame.moonIlluminance.g > 0.0) {
        color += atmosphereRadiance(raised, toMoon, frame.moonIlluminance.rgb);
    }

    float exposure = frame.cameraPositionExposure.w;
    if (direction.y > -0.01) {
        vec3 transmittance = transmittanceToLight(VIEW_HEIGHT, direction.y);
        // The real sun is far brighter still; this is enough to saturate the image.
        float sunDisk = smoothstep(0.99996, 0.99998, dot(direction, toSun));
        color += frame.sunIlluminance.rgb * transmittance * sunDisk * 60.0;
        float moonDisk = smoothstep(0.99991, 0.99993, dot(direction, toMoon));
        // Bright enough to see by night, invisible against the day sky.
        float night = 1.0 - smoothstep(-0.18, 0.02, toSun.y);
        color += vec3(0.9, 0.93, 1.0) * transmittance * night * (moonDisk * 1.6 + starlight * (1.0 - moonDisk)) / exposure;
    }
    vec4 cloud = clouds(direction);
    color = mix(color, cloud.rgb, cloud.a);
    // The haze near the camera, lit and shadowed by the scene.
    outColor = vec4(applyFog(color, direction * (FOG_RANGE / dot(direction, frame.cameraForward.xyz)), skyCube), 1.0);
}
