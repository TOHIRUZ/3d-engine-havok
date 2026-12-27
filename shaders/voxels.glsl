// Gathering light from the voxel grids of engine/renderer/GlobalIllumination.cpp. Needs
// common.glsl. With VOXELS_BEFORE_UPDATE, the grids are read as they were before this frame.
const int VOXEL_GRIDS = 4;
const float VOXEL_RESOLUTION = 128.0;
const float VOXEL_COARSEST_LOD = 3.0;

layout(set = 2, binding = 3) uniform sampler3D voxelRadiance[VOXEL_GRIDS];

vec4 voxelGrid(int index) {
#ifdef VOXELS_BEFORE_UPDATE
    return frame.previousVoxelGrids[index];
#else
    return frame.voxelGrids[index];
#endif
}

vec4 sampleVoxelGrid(int index, vec3 local, float diameter) {
    float lod = clamp(log2(diameter / voxelGrid(index).w), 0.0, VOXEL_COARSEST_LOD);
    return textureLod(voxelRadiance[nonuniformEXT(index)], local, lod);
}

// Light leaving the surfaces inside a small ball, multiplied by how much of the ball they fill.
vec4 sampleVoxels(vec3 position, float diameter) {
    for (int i = 0; i < VOXEL_GRIDS; ++i) {
        vec4 grid = voxelGrid(i);
        if (i + 1 < VOXEL_GRIDS && grid.w * 8.0 < diameter) {
            continue;
        }
        vec3 local = (position - grid.xyz) / (grid.w * VOXEL_RESOLUTION);
        vec3 fromCenter = abs(local - 0.5) * 2.0;
        float border = max(fromCenter.x, max(fromCenter.y, fromCenter.z));
        if (border >= 0.95) {
            continue;
        }
        vec4 result = sampleVoxelGrid(i, local, diameter);
        // Grids blend into each other near their borders.
        float blend = smoothstep(0.75, 0.95, border);
        if (blend > 0.0) {
            vec4 next = vec4(0.0);
            if (i + 1 < VOXEL_GRIDS) {
                vec4 outer = voxelGrid(i + 1);
                next = sampleVoxelGrid(i + 1, (position - outer.xyz) / (outer.w * VOXEL_RESOLUTION), diameter);
            }
            result = mix(result, next, blend);
        }
        return result;
    }
    return vec4(0.0);
}

// Size of the voxels around a point, without jumps between the grids.
float voxelSizeAt(vec3 position) {
    vec4 grid = voxelGrid(0);
    float halfSize = grid.w * VOXEL_RESOLUTION * 0.5;
    vec3 fromCenter = abs(position - grid.xyz - halfSize) / halfSize;
    return grid.w * max(max(fromCenter.x, max(fromCenter.y, fromCenter.z)) / 0.75, 1.0);
}

// Light arriving through a cone, and in alpha how much of the cone is blocked.
vec4 traceVoxelCone(vec3 origin, vec3 direction, float tangent, float start, float smallest, int maxSteps) {
    const float FARTHEST = 150.0;
    vec4 gathered = vec4(0.0);
    float along = start;
    for (int i = 0; i < maxSteps && gathered.a < 0.97 && along < FARTHEST; ++i) {
        float diameter = max(smallest, 2.0 * tangent * along);
        vec4 found = sampleVoxels(origin + direction * along, diameter);
        float stride = diameter * 0.6;
        if (found.a > 0.0) {
            // Steps shorter than a voxel see it several times.
            float opacity = 1.0 - pow(1.0 - min(found.a, 0.999), 0.6);
            gathered += (1.0 - gathered.a) * vec4(found.rgb * opacity / found.a, opacity);
        }
        along += stride;
    }
    return gathered;
}

// A cheaper version of the function below, with a single wide cone, for leaves and grass that
// cover each other many times.
vec3 gatherDiffuseLightRoughly(samplerCube sky, vec3 position, vec3 normal) {
    float size = voxelSizeAt(position);
    vec4 cone = traceVoxelCone(position + normal * size * 1.5, normal, 0.9, size * 0.5, size, 10);
    return cone.rgb + (1.0 - cone.a) * textureLod(sky, normal, 5.0).rgb;
}

// Average light over the hemisphere around the normal, including the sky where it is visible.
vec3 gatherDiffuseLight(samplerCube sky, vec3 position, vec3 faceNormal, vec3 normal) {
    float size = voxelSizeAt(position);
    vec3 origin = position + faceNormal * size * 1.5;
    vec3 up = abs(normal.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 tangent = normalize(cross(up, normal));
    vec3 bitangent = cross(normal, tangent);
    vec3 sum = vec3(0.0);
    const float SKY_LOD = 4.0; // Blurred about as much as a cone is wide.
    for (int i = 0; i < 6; ++i) {
        vec3 direction = normal;
        float weight = 0.25;
        if (i > 0) {
            float angle = float(i) * 1.2566371;
            direction = normal * 0.5 + (tangent * cos(angle) + bitangent * sin(angle)) * 0.8660254;
            weight = 0.15;
        }
        vec4 cone = traceVoxelCone(origin, direction, 0.57735, size * 0.5, size, 16);
        sum += weight * (cone.rgb + (1.0 - cone.a) * textureLod(sky, direction, SKY_LOD).rgb);
    }
    return sum;
}
