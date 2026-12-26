#pragma once

#include "scene/Camera.h"
#include "scene/Scene.h"

namespace engine {

// Crates, a ramp with balls, dominoes and falling blocks on a large floor.
Scene makeDemoScene();
// A floor and nothing else.
Scene makeEmptyScene();
// Overview position that suits both.
Camera makeStartCamera();

} // namespace engine
