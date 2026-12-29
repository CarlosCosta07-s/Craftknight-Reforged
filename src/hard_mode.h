#pragma once

namespace craftknight {

// Register and initialize the built-in difficulty system for the PC port.
// The hook is linked into the title executable; it is not a Mods feature.
void configure_hard_mode();

}  // namespace craftknight
