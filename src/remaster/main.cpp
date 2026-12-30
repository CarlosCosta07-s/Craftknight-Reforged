// Separate experimental-remaster executable entry point.
#include "game_config.h"
#include "game_entry.h"
#include "host/remaster_mode.h"

namespace {

void configure_game(gbarecomp::RunOptions& opts, bool mobile) {
    craftknight::configure_game_options(opts, mobile);
    craftknight::configure_remaster_mode(opts);
}

}  // namespace

namespace gbarecomp {
GameEntry game_entry() { return {configure_game, nullptr}; }
}  // namespace gbarecomp
