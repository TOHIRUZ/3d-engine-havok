// Details of the landscape from texture maps. Needs projection.glsl and ground.glsl.

MapSet groundMapSet(int layer) {
    uvec4 maps = frame.groundMaps[layer];
    return MapSet(maps.x, maps.y, maps.z, frame.groundColors[layer].w, uintBitsToFloat(maps.w));
}

struct GroundLook {
    vec3 color;
    vec3 normal;
    float roughness;
    float occlusion;
};

GroundLook groundLook(Ground ground, ProjectedPoint point) {
    // Where materials meet, the higher parts of each show, so that sand fills the gaps between stones.
    const float BLEND = 0.25;
    // Far away the maps are enlarged, because small repeating patterns would stand out.
    const float FAR_SCALE = 5.0;
    float farther = smoothstep(18.0, 70.0, point.away);

    Look looks[4];
    vec3 normals[4];
    float heights[4];
    float highest = 0.0;
    for (int layer = 0; layer < 4; ++layer) {
        heights[layer] = 0.0;
        if (ground.cover[layer] <= 0.004) {
            continue;
        }
        MapSet maps = groundMapSet(layer);
        if (maps.color == 0u) {
            looks[layer] = Look(frame.groundColors[layer].rgb, vec3(0.0, 0.0, 1.0), vec4(1.0, 0.9, 0.0, 0.5));
            normals[layer] = point.normal;
        } else if (layer == ROCK) {
            MapSet large = maps;
            large.size *= FAR_SCALE;
            float alongNormal = 0.0;
            float alongNormalFar = 0.0;
            Look near = Look(vec3(0.0), vec3(0.0), vec4(0.0));
            Look away = near;
            if (farther < 1.0) {
                near = projectMaps(maps, point, true, alongNormal);
            }
            if (farther > 0.0) {
                away = projectMaps(large, point, true, alongNormalFar);
            }
            looks[layer] = farther <= 0.0 ? near : farther >= 1.0 ? away : mixLooks(near, away, farther);
            normals[layer] = normalize(point.normal * mix(alongNormal, alongNormalFar, farther) + looks[layer].bumps);
        } else {
            // Blades of grass hide the relief below them.
            MapPlace place = projectAlong(maps, point, 1, layer != GRASS && ground.cover[layer] > 0.3);
            MapPlace far = MapPlace(place.uv / FAR_SCALE, place.dx / FAR_SCALE, place.dy / FAR_SCALE, vec2(0.0), 0);
            Look near = Look(vec3(0.0), vec3(0.0), vec4(0.0));
            Look away = near;
            if (farther < 1.0) {
                near = sampleShifted(maps, place);
            }
            if (farther > 0.0) {
                away = sampleShifted(maps, far);
            }
            looks[layer] = farther <= 0.0 ? near : farther >= 1.0 ? away : mixLooks(near, away, farther);
            vec3 bumps = looks[layer].bumps;
            normals[layer] = normalize(point.normal * bumps.z + vec3(bumps.x, 0.0, -bumps.y));
        }
        heights[layer] = ground.cover[layer] + looks[layer].surface.a * 0.6 * min(ground.cover[layer] * 4.0, 1.0);
        highest = max(highest, heights[layer]);
    }

    GroundLook result = GroundLook(vec3(0.0), vec3(0.0), 0.0, 0.0);
    float total = 0.0;
    for (int layer = 0; layer < 4; ++layer) {
        float weight = max(heights[layer] - highest + BLEND, 0.0);
        if (ground.cover[layer] <= 0.004 || weight <= 0.0) {
            continue;
        }
        total += weight;
        result.color += weight * looks[layer].color;
        result.normal += weight * normals[layer];
        result.occlusion += weight * looks[layer].surface.r;
        result.roughness += weight * looks[layer].surface.g;
    }
    result.color = wetColor(result.color / total, ground.wet) * groundTint(point.position.xz);
    result.normal = normalize(result.normal);
    result.occlusion /= total;
    result.roughness = mix(result.roughness / total, 0.35, ground.wet * 0.8);
    return result;
}
