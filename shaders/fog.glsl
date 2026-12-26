// The haze of engine/renderer/VolumetricFog.cpp. Needs common.glsl. Cells follow the view and get
// longer with distance; behind the last one the haze is computed without shadows.
const vec3 FOG_CELLS = vec3(160.0, 90.0, 64.0);
const float FOG_RANGE = 160.0; // Metres along the viewing direction.
const float FOG_CURVE = 4.0;

float fogDepth(float slice) {
    return FOG_RANGE * (exp(FOG_CURVE * slice) - 1.0) / (exp(FOG_CURVE) - 1.0);
}

float fogSlice(float depth) {
    return log(1.0 + max(depth, 0.0) / FOG_RANGE * (exp(FOG_CURVE) - 1.0)) / FOG_CURVE;
}

// Fraction of light lost per metre. Haze lies on the ground and thins out upwards.
float fogDensityAt(float height) {
    return frame.lightIlluminanceFog.w * exp(-max(height, 0.0) / frame.directionToLight.w);
}

// Fraction of light that remains after a part of a ray through the same haze.
float fogTransmittance(vec3 from, vec3 direction, float len) {
    float scale = frame.directionToLight.w;
    float start = max(from.y, 0.0);
    float end = max(from.y + direction.y * len, 0.0);
    float change = (end - start) / scale;
    float average = abs(change) < 1e-3 ? exp(-start / scale) : (exp(-start / scale) - exp(-end / scale)) / change;
    return exp(-frame.lightIlluminanceFog.w * average * len);
}

#ifdef FOG_APPLY
layout(set = 0, binding = 5) uniform sampler3D fogVolume;

// Puts the haze between the camera and a surface over the color of the surface.
vec3 applyFog(vec3 color, vec3 toSurface, samplerCube sky) {
    float depth = dot(toSurface, frame.cameraForward.xyz);
    float len = length(toSurface);
    vec3 direction = toSurface / len;
    vec2 view = (gl_FragCoord.xy - frame.viewRect.xy) / frame.viewRect.zw;
    if (depth > FOG_RANGE) {
        float inside = len * FOG_RANGE / depth;
        float remaining = fogTransmittance(frame.cameraPositionExposure.xyz + direction * inside, direction, len - inside);
        // Distant haze has the color of the sky behind it.
        vec3 horizon = normalize(vec3(direction.x, max(direction.y, 0.02), direction.z));
        color = mix(textureLod(sky, horizon, 1.0).rgb, color, remaining);
    }
    // Texels hold the haze up to the far end of their cell.
    float slice = clamp(fogSlice(depth), 0.0, 1.0) - 0.5 / FOG_CELLS.z;
    vec4 fog = textureLod(fogVolume, vec3(view, slice), 0.0);
    // There is less haze in front of what is nearer than the end of the first cell.
    float nearest = clamp(fogSlice(depth) * FOG_CELLS.z, 0.0, 1.0);
    return color * mix(1.0, fog.a, nearest) + fog.rgb * nearest;
}
#endif
