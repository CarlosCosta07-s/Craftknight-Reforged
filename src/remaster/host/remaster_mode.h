// Optional 2.5D remaster view of the field. See remaster_mode.cpp.
#pragma once

#include "runtime.h"

namespace craftknight {
// Call last: it wraps the overlay chain so that menus stay on top.
void configure_remaster_mode(gbarecomp::RunOptions& opts);
}  // namespace craftknight
