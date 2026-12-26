// Single scattering in Earth's atmosphere plus an estimate of higher orders. Lengths are in
// kilometres. The constants must match engine/renderer/Atmosphere.cpp.
const float GROUND_RADIUS = 6360.0;
const float ATMOSPHERE_HEIGHT = 100.0;
const float VIEW_HEIGHT = 0.2;
const vec3 RAYLEIGH = vec3(5.802e-3, 13.558e-3, 33.1e-3);
const float MIE_SCATTERING = 3.996e-3;
const float MIE_EXTINCTION = 4.44e-3;
const vec3 OZONE = vec3(0.65e-3, 1.881e-3, 0.085e-3);
const float ATMOSPHERE_PI = 3.14159265359;

// Density of air, haze and ozone.
vec3 atmosphereDensity(float height) {
    return vec3(exp(-height / 8.0), exp(-height / 1.2), max(0.0, 1.0 - abs(height - 25.0) / 15.0));
}

vec3 atmosphereExtinction(vec3 density) {
    return RAYLEIGH * density.x + MIE_EXTINCTION * density.y + OZONE * density.z;
}

// Distance to a sphere that is `above` higher than the ground, from a point at `height` whose
// distance to the planet's centre is `radius`. Negative when the ray misses.
float distanceToShell(float radius, float height, float mu, float above, bool nearest) {
    float c = (height - above) * (2.0 * GROUND_RADIUS + height + above);
    float discriminant = radius * radius * mu * mu - c;
    if (discriminant < 0.0) {
        return -1.0;
    }
    return -radius * mu + (nearest ? -sqrt(discriminant) : sqrt(discriminant));
}

vec3 transmittanceToLight(float height, float mu) {
    float radius = GROUND_RADIUS + height;
    // The planet's shadow, softened a little.
    float horizon = -sqrt(max(height * (2.0 * GROUND_RADIUS + height), 0.0)) / radius;
    float visible = smoothstep(horizon - 0.01, horizon + 0.01, mu);
    if (visible == 0.0) {
        return vec3(0.0);
    }
    mu = max(mu, horizon);
    float len = distanceToShell(radius, height, mu, ATMOSPHERE_HEIGHT, false);
    const int STEPS = 6;
    vec3 depth = vec3(0.0);
    float previous = 0.0;
    for (int i = 1; i <= STEPS; ++i) {
        float fraction = float(i) / float(STEPS);
        float next = len * fraction * fraction;
        float t = (previous + next) * 0.5;
        float h = sqrt(radius * radius + t * t + 2.0 * radius * mu * t) - GROUND_RADIUS;
        depth += atmosphereDensity(max(h, 0.0)) * (next - previous);
        previous = next;
    }
    return exp(-atmosphereExtinction(depth)) * visible;
}

// Light arriving at the viewer from `direction`, caused by one distant light. Directions below
// the horizon see the lit ground.
vec3 atmosphereRadiance(vec3 direction, vec3 toLight, vec3 illuminance) {
    float radius = GROUND_RADIUS + VIEW_HEIGHT;
    float ground = distanceToShell(radius, VIEW_HEIGHT, direction.y, 0.0, true);
    bool hitsGround = direction.y < 0.0 && ground > 0.0;
    float len = hitsGround ? ground : distanceToShell(radius, VIEW_HEIGHT, direction.y, ATMOSPHERE_HEIGHT, false);

    float cosAngle = dot(direction, toLight);
    float rayleighPhase = 3.0 / (16.0 * ATMOSPHERE_PI) * (1.0 + cosAngle * cosAngle);
    const float g = 0.8;
    float miePhase = 3.0 / (8.0 * ATMOSPHERE_PI) * (1.0 - g * g) * (1.0 + cosAngle * cosAngle) /
                     ((2.0 + g * g) * pow(1.0 + g * g - 2.0 * g * cosAngle, 1.5));

    const int STEPS = 14;
    vec3 radiance = vec3(0.0);
    vec3 transmittance = vec3(1.0);
    float previous = 0.0;
    vec3 origin = vec3(0.0, radius, 0.0);
    for (int i = 1; i <= STEPS; ++i) {
        float fraction = float(i) / float(STEPS);
        float next = len * fraction * fraction;
        vec3 position = origin + direction * (previous + next) * 0.5;
        float distanceToCenter = length(position);
        float height = max(distanceToCenter - GROUND_RADIUS, 0.0);
        float lightHeight = dot(position, toLight) / distanceToCenter;

        vec3 density = atmosphereDensity(height);
        vec3 extinction = max(atmosphereExtinction(density), vec3(1e-7));
        vec3 rayleigh = RAYLEIGH * density.x;
        float mie = MIE_SCATTERING * density.y;
        vec3 direct = transmittanceToLight(height, lightHeight) * (rayleigh * rayleighPhase + mie * miePhase);
        // Light scattered more than once comes from everywhere and reaches into the shadow.
        vec3 multiple = (rayleigh + mie) * 0.045 * smoothstep(-0.18, 0.35, lightHeight);

        vec3 stepTransmittance = exp(-extinction * (next - previous));
        radiance += transmittance * (direct + multiple) * (1.0 - stepTransmittance) / extinction;
        transmittance *= stepTransmittance;
        previous = next;
    }
    if (hitsGround) {
        const vec3 GROUND_ALBEDO = vec3(0.18, 0.17, 0.15);
        vec3 arriving = transmittanceToLight(0.0, toLight.y) * max(toLight.y, 0.0) + 0.1 * smoothstep(-0.18, 0.35, toLight.y);
        radiance += transmittance * GROUND_ALBEDO / ATMOSPHERE_PI * arriving;
    }
    return radiance * illuminance;
}
