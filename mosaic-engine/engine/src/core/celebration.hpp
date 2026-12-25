// The celebration: a touchdown (or a goal, or any word) across every screen at once.
//
// Slashes of the team's colour and a burning football cross the whole canvas; as they pass a
// screen the word lands on it over the live picture, confetti falls, and a second sweep clears it.
//
// It is drawn from a handful of small pictures with the renderer's ordinary textured draw, so it
// needs no shader of its own. The pictures are made once, on the thread that asks for it, and
// shared by every canvas; all canvases start at the same moment.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/layout.hpp"
#include "core/output_channel.hpp"
#include "render/renderer.hpp"

namespace mosaic {

struct Picture {
    int w = 0, h = 0;
    std::vector<uint8_t> bgra;
};

struct CelebrationRequest {
    std::string word = "TOUCHDOWN";
    std::string name;                                // the team, under the word ("" = none)
    std::array<float, 3> color{1.f, 0.69f, 0.f};     // the team's colour
    bool ball = true;                                // a football flies across
    bool toRight = true;                             // which way it crosses
    double seconds = 6.5;                            // how long it lasts
    double holdAt = -1;                              // checks: stands still at this second until cleared
    std::string logo;                                // a PNG or JPEG file's bytes ("" = none)
};

struct Celebration {
    CelebrationRequest request;
    Clock::time_point start;
    std::vector<Picture> card;  // logo, word and name; largest first, each half the one before
    float wordTop = 0;          // where the word begins on the card, as a share of its height (the logo is above)
    Picture ball;

    // Seconds into it (negative: not begun yet), and whether it is over.
    double at(Clock::time_point now) const;
    bool over(Clock::time_point now) const;
};

// Draws the pictures. Null with `error` set if the logo can't be read.
std::shared_ptr<const Celebration> makeCelebration(CelebrationRequest request, Clock::time_point start, std::string& error);

// A screen as it lies on the canvas: what the word is fitted to.
struct CelebrationScreen {
    float x = 0, y = 0, w = 0, h = 0;
    float angle = 0;  // the panel's tilt, degrees clockwise
};
// Every screen the layout's outputs feed (an output cut across several screens counts as each of them).
std::vector<CelebrationScreen> celebrationScreens(const Layout& layout);

// One canvas's part of it, on that canvas's render thread.
class CelebrationPainter {
public:
    explicit CelebrationPainter(Renderer& r) : r_(r) {}
    // Copies the pictures to the GPU (outside a pass). Nothing to do if they are there.
    void prepare(std::shared_ptr<const Celebration> c);
    void release();
    // Inside a pass on a target of targetW x targetH pixels that shows `region` of the canvas.
    void draw(double t, int canvasW, int canvasH, const Rect& region, int targetW, int targetH, const std::vector<CelebrationScreen>& screens);

private:
    // Centre, size and clockwise angle in canvas pixels; `tint` multiplies the picture's colours;
    // `top`: how much of the picture to leave out at its top (a share of its height).
    void sprite(TexId tex, float cx, float cy, float w, float h, float angle, const std::array<float, 3>& tint, float opacity, bool mirrored = false, float top = 0);
    void block(float cx, float cy, float w, float h, const std::array<float, 3>& color, float opacity);

    Renderer& r_;
    std::shared_ptr<const Celebration> c_;
    std::vector<TexId> card_;
    TexId ball_ = 0, plain_ = 0, piece_ = 0, wedge_ = 0;
    float rx_ = 0, ry_ = 0, sx_ = 1, sy_ = 1;  // the region drawn, and target pixels per canvas pixel
    float tw_ = 0, th_ = 0;
};

}  // namespace mosaic
