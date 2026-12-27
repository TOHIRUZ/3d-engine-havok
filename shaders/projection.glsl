// Texture maps projected along the axes of an object or of the world, so that they have the same
// size everywhere and need no texture coordinates. Needs common.glsl and textures.glsl.
#include "noise.glsl"

struct MapSet {
    uint color;
    uint normal;
    uint surface; // Occlusion, roughness, metal and height.
    float size;   // Metres after which the maps repeat.
    float depth;  // Metres between the lowest and the highest point, or zero.
};

struct Look {
    vec3 color;
    vec3 bumps; // Sideways parts of the mapped normal along the axes, and its length along the surface normal.
    vec4 surface;
};

// Where a point lies on the maps, and how that changes across the screen.
struct MapPlace {
    vec2 uv;
    vec2 dx;
    vec2 dy;
    vec2 slope; // How far the view ray moves across the maps from the highest to the lowest point.
    int steps;  // To follow the ray into the relief; zero for a flat surface.
};

float mapHeight(MapSet maps, vec2 uv, float lod) { return sampleMaterialLod(maps.surface, uv, lod).a; }

// Follows the view ray into the relief and returns where it meets the surface.
vec2 parallax(MapSet maps, MapPlace place) {
    vec2 size = vec2(textureSize(sampler2D(materialTextures[nonuniformEXT(maps.surface)], materialSampler), 0));
    float lod = 0.5 * log2(max(max(dot(place.dx * size, place.dx * size), dot(place.dy * size, place.dy * size)), 1.0));
    float stepSize = 1.0 / float(place.steps);
    float depth = 0.0;
    float previousGap = 0.0;
    for (int i = 0; i <= place.steps; ++i) {
        depth = float(i) * stepSize;
        float gap = depth - (1.0 - mapHeight(maps, place.uv + place.slope * depth, lod));
        if (gap >= 0.0) {
            // The ray went under the surface between the last two steps.
            float back = i == 0 ? 0.0 : gap / max(gap - previousGap, 1e-4);
            return place.uv + place.slope * (depth - back * stepSize);
        }
        previousGap = gap;
    }
    return place.uv + place.slope;
}

Look sampleMaps(MapSet maps, MapPlace place) {
    if (place.steps > 0) {
        place.uv = parallax(maps, place);
    }
    Look look;
    look.color = sampleMaterialGrad(maps.color, place.uv, place.dx, place.dy).rgb;
    look.bumps = maps.normal == 0u ? vec3(0.0, 0.0, 1.0)
                                   : sampleMaterialGrad(maps.normal, place.uv, place.dx, place.dy).xyz * 2.0 - 1.0;
    look.surface = sampleMaterialGrad(maps.surface, place.uv, place.dx, place.dy);
    return look;
}

Look mixLooks(Look a, Look b, float amount) {
    return Look(mix(a.color, b.color, amount), mix(a.bumps, b.bumps, amount), mix(a.surface, b.surface, amount));
}

// Shifts the maps by another amount in every patch, which hides that they repeat.
Look sampleShifted(MapSet maps, MapPlace place) {
    float patches = roughNoise(place.uv * 0.37 + 3.0) * 8.0;
    float patchIndex = floor(patches);
    float blend = smoothstep(0.35, 0.65, patches - patchIndex);
    MapPlace first = place;
    first.uv += sin(vec2(3.0, 7.0) * patchIndex);
    MapPlace second = place;
    second.uv += sin(vec2(3.0, 7.0) * (patchIndex + 1.0));
    if (blend <= 0.0) {
        return sampleMaps(maps, first);
    }
    if (blend >= 1.0) {
        return sampleMaps(maps, second);
    }
    return mixLooks(sampleMaps(maps, first), sampleMaps(maps, second), blend);
}

// A point on an object, in metres along its axes, and how it changes across the screen.
struct ProjectedPoint {
    vec3 position;
    vec3 dx;
    vec3 dy;
    vec3 normal;
    vec3 toCamera; // Unit vector.
    float away;    // Distance from the camera.
};

// The directions in which u grows and v falls when looking along an axis.
void projectionAxes(int axis, float side, out vec3 right, out vec3 up) {
    right = axis == 0 ? vec3(0.0, 0.0, -side) : vec3(side, 0.0, 0.0);
    up = axis == 1 ? vec3(0.0, 0.0, -1.0) : vec3(0.0, 1.0, 0.0);
}

// Looks along one axis.
MapPlace projectAlong(MapSet maps, ProjectedPoint point, int axis, bool relief) {
    const float RELIEF_END = 14.0; // Metres after which the relief is flat.
    vec3 right, up;
    projectionAxes(axis, point.normal[axis] < 0.0 ? -1.0 : 1.0, right, up);
    vec2 scale = vec2(1.0, -1.0) / maps.size;
    MapPlace place;
    place.uv = vec2(dot(point.position, right), dot(point.position, up)) * scale;
    place.dx = vec2(dot(point.dx, right), dot(point.dx, up)) * scale;
    place.dy = vec2(dot(point.dy, right), dot(point.dy, up)) * scale;
    place.slope = vec2(0.0);
    place.steps = 0;
    float depth = maps.depth * (1.0 - smoothstep(RELIEF_END * 0.6, RELIEF_END, point.away));
    if (relief && depth > 0.0) {
        float towards = max(abs(point.toCamera[axis]), 0.2);
        place.slope = -vec2(dot(point.toCamera, right), dot(point.toCamera, up)) / towards * depth * scale;
        place.steps = int(mix(28.0, 10.0, towards));
    }
    return place;
}

// Mixes the projections along all three axes by the direction of the surface. The bumps of the
// result are a vector along the axes that has to be added to the normal, times `alongNormal`.
Look projectMaps(MapSet maps, ProjectedPoint point, bool shifted, out float alongNormal) {
    vec3 weights = pow(abs(point.normal), vec3(6.0));
    weights = max(weights / (weights.x + weights.y + weights.z) - 0.02, 0.0);
    weights /= weights.x + weights.y + weights.z;

    Look result = Look(vec3(0.0), vec3(0.0), vec4(0.0));
    alongNormal = 0.0;
    for (int axis = 0; axis < 3; ++axis) {
        if (weights[axis] <= 0.0) {
            continue;
        }
        MapPlace place = projectAlong(maps, point, axis, weights[axis] > 0.2);
        Look look = shifted ? sampleShifted(maps, place) : sampleMaps(maps, place);
        vec3 right, up;
        projectionAxes(axis, point.normal[axis] < 0.0 ? -1.0 : 1.0, right, up);
        result.color += weights[axis] * look.color;
        result.surface += weights[axis] * look.surface;
        result.bumps += weights[axis] * (right * look.bumps.x + up * look.bumps.y);
        alongNormal += weights[axis] * look.bumps.z;
    }
    return result;
}
