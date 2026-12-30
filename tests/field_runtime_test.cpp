// The real-time field renderer must reject what it cannot trust.
#include "field_runtime.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

using namespace craftknight::field;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); ++failures; }
}
}  // namespace

int main() {
    Scene scene;
    std::string error;
    check(!scene.load("does-not-exist.ckscene", &error), "missing file is refused");
    { std::ofstream("broken.ckscene", std::ios::binary) << "CKSC\1\0\0\0\2"; }
    check(!scene.load("broken.ckscene", &error), "truncated file is refused");
    check(scene.triangle_count() == 0, "nothing is kept from a refused file");

    std::vector<std::uint8_t> io(0x60, 0), ewram(0x40000, 0), iwram(0x8000, 0);
    Location where;
    check(!read_location(io.data(), ewram.data(), iwram.data(), where), "blank state is no field");
    check(!scene.matches(where), "an empty scene matches nothing");

    // A tilemap pointer past the end of memory must not be followed.
    io[1] = 0x0E;
    for (int bg = 1; bg <= 2; ++bg) {
        std::uint8_t* record = iwram.data() + 0x2990 + 0x34 * bg;
        const std::uint32_t flags = 0x4000, map = 0x0203FFF0;
        const std::uint16_t size = 512;
        std::memcpy(record, &flags, 4);
        std::memcpy(record + 4, &size, 2);
        std::memcpy(record + 6, &size, 2);
        std::memcpy(record + 0x1C, &map, 4);
    }
    check(!read_location(io.data(), ewram.data(), iwram.data(), where), "out of range map is refused");
    return failures;
}
