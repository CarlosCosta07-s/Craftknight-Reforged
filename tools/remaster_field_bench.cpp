// Draws a baked scene from a saved capture with the game's renderer and times
// it. Usage: remaster_field_bench SCENE CAPTURE_PREFIX OUT.ppm [yaw] [scale]
#include "field_runtime.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

using namespace craftknight::field;

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    const std::string prefix = argv[2];
    const auto read = [&](const char* name) {
        std::ifstream in(prefix + "." + name + ".bin", std::ios::binary);
        return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {});
    };
    const auto io = read("io"), vram = read("vram"), palette = read("pal"), oam = read("oam"),
               ewram = read("ewram"), iwram = read("iwram");
    Scene scene;
    std::string error;
    if (!scene.load(argv[1], &error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    Location where;
    if (!read_location(io.data(), ewram.data(), iwram.data(), where) || !scene.matches(where)) {
        std::fprintf(stderr, "capture is not this scene's area\n");
        return 1;
    }
    View view;
    view.yaw = argc > 4 ? std::strtof(argv[4], nullptr) : 0.0f;
    view.scale = argc > 5 ? std::atoi(argv[5]) : 3;
    const Hardware hardware{io.data(), vram.data(), palette.data(), oam.data()};
    std::vector<std::uint32_t> frame;
    constexpr int kFrames = 300;
    const auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < kFrames; ++i) scene.render(hardware, where, view, frame);
    const double ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - begin).count() / kFrames;
    std::printf("%dx%d, %zu triangles: %.2f ms per frame on one core\n",
                view.width * view.scale, 160 * view.scale, scene.triangle_count(), ms);
    std::ofstream out(argv[3], std::ios::binary);
    out << "P6\n" << view.width * view.scale << ' ' << 160 * view.scale << "\n255\n";
    for (std::uint32_t p : frame) { out.put(char(p >> 16)); out.put(char(p >> 8)); out.put(char(p)); }
    return 0;
}
