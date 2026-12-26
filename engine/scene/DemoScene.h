#pragma once

#include "scene/Camera.h"
#include "scene/Scene.h"

#include <cstdint>

namespace engine {

// Crates, a ramp with balls, dominoes and falling blocks on a large floor.
Scene makeDemoScene();
// A floor and nothing else.
Scene makeEmptyScene();
// An island with mountains, forests and a beach. The seed gives another island.
Scene makeIslandScene(std::uint32_t seed = 7);
// Overview position: from the beach when there is an island, otherwise next to the origin.
Camera makeStartCamera(const Scene& scene);

} // namespace engine
