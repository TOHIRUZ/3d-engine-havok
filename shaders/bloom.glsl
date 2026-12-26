// Shared by the passes in engine/renderer/Bloom.cpp.
layout(local_size_x = 8, local_size_y = 8) in;

layout(set = 0, binding = 0) uniform sampler2D source;
layout(set = 0, binding = 1, rgba16f) uniform image2D target;

layout(push_constant) uniform Push {
    ivec2 sourceOffset;
    ivec2 sourceSize;
    ivec2 targetSize;
    uint first;
} push;

// Position in pixels of the used part of the source; the rest of the image is never touched.
vec3 readSource(vec2 position) {
    position = clamp(position, vec2(0.5), vec2(push.sourceSize) - 0.5) + vec2(push.sourceOffset);
    return textureLod(source, position / vec2(textureSize(source, 0)), 0.0).rgb;
}
