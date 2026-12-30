#pragma once

namespace gbarecomp {
struct RunOptions;
}

namespace craftknight {

// Configures the game identity and all built-in PC features shared by both
// executables. Presentation-specific hooks are deliberately not installed here.
void configure_game_options(gbarecomp::RunOptions& options, bool mobile);

}  // namespace craftknight
