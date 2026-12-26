#extension GL_EXT_nonuniform_qualifier : require

layout(set = 1, binding = 0) uniform sampler materialSampler;
layout(set = 1, binding = 1) uniform texture2D materialTextures[];

// Index 0 is a white pixel.
vec4 sampleMaterial(uint index, vec2 uv) {
    return texture(sampler2D(materialTextures[nonuniformEXT(index)], materialSampler), uv);
}
