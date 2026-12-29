#pragma once

#include <string>
#include <vector>

namespace lcd {

/// Starts the program once more with everything of this run closed. Doesn't return where the new one takes
/// this one's place (Linux, macOS); on Windows true once it runs beside. False when it can't.
/// @param arguments as `main` first had them (Qt takes its own out), the program's name first
bool startProgramAgain(std::vector<std::string> arguments);

} // namespace lcd
