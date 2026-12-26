#pragma once

#include <string>

namespace engine {

// Shows a fatal error where the user will see it: a message box on Windows, where the console
// closes together with the program, and the log everywhere else.
void showFatalError(const std::string& message);

} // namespace engine
