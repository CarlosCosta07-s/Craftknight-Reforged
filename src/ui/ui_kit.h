// Shared drawing and pointer handling for the PC menu screens.
//
// Screens are composed on a 1280x720 canvas. Frames, parchment, ground and the
// hammer cursor are copied from the running game; text uses Jersey 15 (SIL OFL,
// third_party/jersey15), an exception the project owner authorized to the
// "game fonts only" rule.
#pragma once

#include "host_overlay.h"

#include <cstdint>
#include <string>
#include <unordered_set>

namespace ui {

constexpr int kWidth = 1280, kHeight = 720;
constexpr std::uint32_t kInk = 0xFF553000u, kRed = 0xFFA32B12u, kFaint = 0xFFAD8C5Au;
constexpr std::uint32_t kDark = 0xFF6D4A14u, kEdge = 0xFF7A5A18u, kGold = 0xFFCFB078u;
constexpr std::uint32_t kCream = 0xFFF3E3B8u, kLight = 0xFFFFF6D6u, kRim = 0xFFC69C4Au;

// ---- Input -----------------------------------------------------------------
struct Input {
    int mouse_x = 0, mouse_y = 0;  // window coordinates
    bool moved = false, left = false, right = false;
    int wheel = 0;
    int tab = 0;  // Q/E
    // The last key or controller control pressed, for rebinding.
    int key = 0, button = -1, axis = -1, axis_direction = 0;
};
Input& input();
void watch_input();     // installs the SDL event watch once
void clear_input();     // call at the end of every guest frame
bool pointer(int& x, int& y);  // mouse position on the canvas

// ---- Game art --------------------------------------------------------------
// Copies the game picture of this present into native 240x160 pixels.
bool capture_frame(gbarecomp::HostOverlay* overlay);
std::uint32_t game(int x, int y);

// Where the current screen keeps clean art, in native pixels.
struct ArtSpec {
    int ground_x, ground_y, ground_w, ground_h;    // brown ground
    int paper_x, paper_y, paper_w, paper_h;        // text-free parchment
    int left, top, right, bottom;                  // outline of a framed box
    int edge_x, edge_y;                            // clean column / row of it
};
void capture_art(const ArtSpec& spec);
bool has_art();
void find_hammer(int min_x, int max_x);

// ---- Drawing ---------------------------------------------------------------
void background();
void panel(int x, int y, int w, int h);
void fill(int x, int y, int w, int h, std::uint32_t colour);  // alpha blended
void box(int x, int y, int w, int h, int radius, std::uint32_t colour);
void framed(int x, int y, int w, int h, std::uint32_t inside, std::uint32_t outline);
void hammer(int x, int centre_y);
// Copies part of the game picture, scaled; colours in `behind` that touch the
// region's border are left transparent.
void cutout(int sx, int sy, int w, int h, int dx, int dy, int scale,
            const std::unordered_set<std::uint32_t>& behind);
void meter(int x, int y, int w, int h, float value, std::uint32_t colour);
void arrow(int x, int centre_y, int direction, std::uint32_t colour);

enum class Align { Left, Center, Right };
int text_width(const std::string& s, int px);
void text(int x, int centre_y, int px, const std::string& s, std::uint32_t colour,
          Align align = Align::Left, bool shadow = false);
// Wrapped to `width`; returns the number of lines.
int paragraph(int x, int centre_y, int width, int px, int line, const std::string& s,
              std::uint32_t colour);
void title(int x, int centre_y, const std::string& s);
int badge(int x, int centre_y, const std::string& s);  // returns its width
// The keyboard key bound to a KEYINPUT bit (0 = A), as shown to the player.
std::string key_name(int bit);
// "<key> label" hints, right aligned; returns the left edge.
int hint(int right, int centre_y, const std::string& key, const std::string& label);

void present(gbarecomp::HostOverlay* overlay);
void hidden();  // the screen is not up: forget its place in the window

}  // namespace ui
