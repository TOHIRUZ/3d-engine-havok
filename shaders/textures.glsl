#extension GL_EXT_nonuniform_qualifier : require

layout(set = 1, binding = 0) uniform sampler materialSampler;
layout(set = 1, binding = 1) uniform texture2D materialTextures[];

// Index 0 is a white pixel.
vec4 sampleMaterial(uint index, vec2 uv) {
    return texture(sampler2D(materialTextures[nonuniformEXT(index)], materialSampler), uv);
}

// For places that not every pixel reaches, where the change of uv across the screen is unknown.
vec4 sampleMaterialGrad(uint index, vec2 uv, vec2 dx, vec2 dy) {
    return textureGrad(sampler2D(materialTextures[nonuniformEXT(index)], materialSampler), uv, dx, dy);
}

vec4 sampleMaterialLod(uint index, vec2 uv, float lod) {
    return textureLod(sampler2D(materialTextures[nonuniformEXT(index)], materialSampler), uv, lod);
}

vec4 averageOfMaterial(uint index) { return sampleMaterialLod(index, vec2(0.5), 20.0); }
