#include "renderer/Atmosphere.h"

#include <algorithm>
#include <cmath>

namespace engine {
namespace {

// Kilometres.
constexpr float kGroundRadius = 6360.0f;
constexpr float kAtmosphereHeight = 100.0f;
constexpr float kViewHeight = 0.2f;
constexpr float kRayleighHeight = 8.0f;
constexpr float kMieHeight = 1.2f;

const glm::vec3 kRayleigh(5.802e-3f, 13.558e-3f, 33.1e-3f);
constexpr float kMieExtinction = 4.44e-3f;
const glm::vec3 kOzone(0.65e-3f, 1.881e-3f, 0.085e-3f);

float luminance(const glm::vec3& color) { return glm::dot(color, glm::vec3(0.2126f, 0.7152f, 0.0722f)); }

glm::vec3 arriving(const glm::vec3& direction, const glm::vec3& illuminance) {
    return illuminance * atmosphereTransmittance(direction);
}

} // namespace

glm::vec3 atmosphereTransmittance(const glm::vec3& direction) {
    // The sun is a disk, so it fades over about half a degree instead of vanishing at once.
    const float visible = glm::smoothstep(-0.006f, 0.006f, direction.y);
    if (visible == 0.0f) {
        return glm::vec3(0.0f);
    }
    const float mu = std::max(direction.y, 0.0f);
    const float start = kGroundRadius + kViewHeight;
    // Written as a product of small numbers to keep precision.
    const float c = (kViewHeight - kAtmosphereHeight) * (2.0f * kGroundRadius + kViewHeight + kAtmosphereHeight);
    const float length = -start * mu + std::sqrt(start * start * mu * mu - c);

    constexpr int kSteps = 48;
    glm::vec3 depth(0.0f);
    float previous = 0.0f;
    for (int i = 1; i <= kSteps; ++i) {
        // Shorter steps near the ground, where the air is dense.
        const float fraction = static_cast<float>(i) / kSteps;
        const float next = length * fraction * fraction;
        const float t = (previous + next) * 0.5f;
        const float radius = std::sqrt(start * start + t * t + 2.0f * start * mu * t);
        const float height = std::max(radius - kGroundRadius, 0.0f);
        const glm::vec3 extinction = kRayleigh * std::exp(-height / kRayleighHeight) +
                                     kMieExtinction * std::exp(-height / kMieHeight) +
                                     kOzone * std::max(0.0f, 1.0f - std::abs(height - 25.0f) / 15.0f);
        depth += extinction * (next - previous);
        previous = next;
    }
    return glm::exp(-depth) * visible;
}

DirectLight dominantLight(const Lighting& lighting) {
    const glm::vec3 sun = arriving(lighting.directionToSun, lighting.sunIlluminance);
    const glm::vec3 moon = arriving(lighting.directionToMoon, lighting.moonIlluminance);
    if (luminance(sun) >= luminance(moon)) {
        return {lighting.directionToSun, sun};
    }
    return {lighting.directionToMoon, moon};
}

float automaticExposure(const Lighting& lighting) {
    const DirectLight direct = dominantLight(lighting);
    const float sunHeight = lighting.directionToSun.y;
    // Rough brightness of the sky, which lingers after sunset.
    const float daylight = glm::smoothstep(-0.18f, 0.3f, sunHeight);
    const float sky = luminance(lighting.sunIlluminance) * 0.16f * std::pow(daylight, 1.5f) +
                      luminance(lighting.moonIlluminance) * 0.16f;
    const float ground = luminance(direct.illuminance) * std::max(direct.direction.y, 0.15f) + sky;
    constexpr float kReference = 3.6f; // Brightness that needs no correction.
    constexpr float kAdaptation = 0.72f; // 1 would make night as bright as day.
    return 0.6f * std::pow(kReference / std::max(ground, 1e-4f), kAdaptation);
}

} // namespace engine
