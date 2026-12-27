// Reading the shadow cascades. Needs common.glsl.
layout(set = 0, binding = 2) uniform sampler2DArrayShadow shadowMap;

// Position in a cascade: texture coordinates, depth, and how close to the border from 0 to 1.
vec4 cascadePosition(int cascade, vec3 position) {
    vec3 projected = (frame.shadowViewProjections[cascade] * vec4(position, 1.0)).xyz;
    float border = max(abs(projected.x), abs(projected.y));
    if (projected.z >= 1.0) {
        border = 1.0; // Behind the far end, which matters when the light comes in low.
    }
    return vec4(projected.xy * 0.5 + 0.5, projected.z, border);
}
