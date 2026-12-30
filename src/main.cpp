// Stable Original Mode entry point. No remaster source is linked here.
#include "game_config.h"
#include "game_entry.h"

namespace {

void configure_game(gbarecomp::RunOptions& opts, bool mobile) {
    craftknight::configure_game_options(opts, mobile);
}

}  // namespace

namespace gbarecomp {
GameEntry game_entry() { return {configure_game, nullptr}; }
}  // namespace gbarecomp
