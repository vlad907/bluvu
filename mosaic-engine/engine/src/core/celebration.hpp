// The celebration: a touchdown (or a goal, or any word) across every screen at once.
//
// Night falls on every screen and stadium lights strike from one end of the room to the other; the
// word goes by in metal letters as tall as the whole canvas; a football flies through, and as it
// passes a screen the word lands there in sparks and smoke of the team's colour.
//
// It is made of pictures drawn beforehand (engine/assets/touchdown.pack), put together with the
// renderer's ordinary textured draw, so it needs no shader of its own. They are read once, on the
// thread that asks for it, and shared by every canvas; all canvases start at the same moment. The
// night is solid, so while it lasts the canvas's own sources needn't be drawn.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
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
    bool ball = true;                                // a football flies through
    bool toRight = true;                             // which way it crosses
    double seconds = 7.5;                            // how long it lasts
    double holdAt = -1;                              // checks: stands still at this second until cleared
    std::string logo;                                // a PNG or JPEG file's bytes ("" = none)
};

// What depends on the word: "TOUCHDOWN" and "GOAL" are drawn beforehand, others plainly on the spot.
struct CelebrationArt {
    std::vector<std::vector<Picture>> word;  // lit from left to right; of each the largest first, then halves
    std::vector<Picture> letters;            // for the giant letters: their faces, and their edges (white, to be tinted); or none
};
// What is the same every time.
struct CelebrationScene {
    Picture night, lamp, glow;
    std::vector<Picture> ball, sparks, smoke;  // a turn; one fountain; two banks
};

struct Celebration {
    CelebrationRequest request;
    Clock::time_point start;
    std::shared_ptr<const CelebrationArt> art;
    std::shared_ptr<const CelebrationScene> scene;
    Picture name, emblem;  // the team's; empty without one

    // Seconds into it (negative: not begun yet), and whether it is over.
    double at(Clock::time_point now) const;
    bool over(Clock::time_point now) const;
};

// Draws the pictures. Null with `error` set if the logo can't be read.
std::shared_ptr<const Celebration> makeCelebration(CelebrationRequest request, Clock::time_point start, std::string& error);

// A screen as it lies on the canvas.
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
    // Takes up a celebration; load() then copies its pictures to the GPU, about `most` bytes at a
    // time (outside a pass), so that no frame waits for all of them.
    void prepare(std::shared_ptr<const Celebration> c);
    void load(size_t most);
    void release();
    // Whether every screen is hidden from what lies under the celebration.
    bool covers(double t) const;
    // Inside a pass on a target of targetW x targetH pixels that shows `region` of the canvas.
    // `screens`: all of the canvas's, also those outside the region.
    void draw(double t, const Rect& region, int targetW, int targetH, const std::vector<CelebrationScreen>& screens);

private:
    struct Part {  // of a picture, in shares of it; `solid`: it hides what it is drawn on
        float x = 0, y = 0, w = 1, h = 1;
        bool solid = false;
    };
    // Centre, size and clockwise angle in canvas pixels; `tint` multiplies the picture's colours.
    void sprite(TexId tex, float cx, float cy, float w, float h, float angle, const std::array<float, 3>& tint, float opacity, const Part& part);
    void sprite(TexId tex, float cx, float cy, float w, float h, float angle, const std::array<float, 3>& tint, float opacity) { sprite(tex, cx, cy, w, h, angle, tint, opacity, Part{}); }
    void wall(TexId tex, float cx, float cy, float w, float h, const std::array<float, 3>& tint, float opacity, const Part& part);
    void wall(TexId tex, float cx, float cy, float w, float h, const std::array<float, 3>& tint, float opacity) { wall(tex, cx, cy, w, h, tint, opacity, Part{}); }
    void findWindows(const std::vector<CelebrationScreen>& screens);
    float script(double seconds) const;

    Renderer& r_;
    std::shared_ptr<const Celebration> c_;
    std::vector<std::pair<const Picture*, TexId*>> waiting_;  // every picture and where its texture goes
    size_t next_ = 0;                                         // the first not on the GPU yet
    TexId night_ = 0, lamp_ = 0, glow_ = 0, name_ = 0, emblem_ = 0;
    std::vector<TexId> letters_, ball_, smoke_, sparks_;
    std::vector<std::vector<TexId>> word_;
    struct Box {
        float x0, y0, x1, y1;
    };
    std::vector<Box> windows_;
    float rx_ = 0, ry_ = 0, sx_ = 1, sy_ = 1;  // the region drawn, and target pixels per canvas pixel
    float tw_ = 0, th_ = 0;
};

}  // namespace mosaic
