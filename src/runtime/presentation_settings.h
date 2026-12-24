#pragma once

#include "ini_file.h"

namespace gbarecomp {

// Update only the three presentation choices. Preserve controller bindings,
// save paths and every other launcher's setting in the same INI file.
inline void save_presentation_settings(const std::string& path, bool integer_scale,
                                       bool scanlines, int strength) {
    save_ini_value(path, "Launcher", "integer_scale", integer_scale ? "1" : "0");
    save_ini_value(path, "Launcher", "scanlines", scanlines ? "1" : "0");
    save_ini_value(path, "Launcher", "scanline_strength", std::to_string(strength));
}

} // namespace gbarecomp
