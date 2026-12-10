#pragma once

namespace hyko {

// How the OS window fills the screen. Values are stable across the script ABI.
enum class DisplayMode {
    Windowed = 0,
    // Exclusive video mode on the monitor that contains the window.
    Fullscreen = 1,
    // Undecorated window covering that monitor's current desktop mode.
    Borderless = 2,
};

}  // namespace hyko
