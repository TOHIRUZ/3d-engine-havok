#include "core/Log.h"

#include <iostream>

namespace engine {

void logInfo(std::string_view message) { std::cout << "[info] " << message << std::endl; }
void logWarning(std::string_view message) { std::cerr << "[warning] " << message << std::endl; }
void logError(std::string_view message) { std::cerr << "[error] " << message << std::endl; }

} // namespace engine
