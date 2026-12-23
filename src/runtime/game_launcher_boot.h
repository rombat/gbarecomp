#pragma once
#include <string>
#include <vector>
#include "runtime.h"

// 0 to start the game, 1 when the player quit, 2 after an error.
int game_launcher_preboot(std::vector<std::string>& args,
                         const gbarecomp::RunOptions& opts);
