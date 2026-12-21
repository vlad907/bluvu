// Which frame of a stream a canvas shows on each of its own frames.
//
// A canvas used to take the newest frame of a stream every time it drew. A stream's frames don't
// arrive evenly (a few ms early or late), so whenever a frame is due about when the canvas draws,
// one draw finds nothing new and shows the last frame again, and the next finds two and passes one
// over. Measured at the venue: 18 % of a 60 fps box's frames on a 60 fps canvas, about eleven times
// a second, a stutter in every slow pan, with no frame counted as lost anywhere.
//
// Here the canvas follows the stream in order instead. Each canvas frame shows the frame after the
// one before (every 2nd, 3rd or 4th when the stream runs at that multiple of the canvas's rate; each
// frame for 2, 3 or 4 canvas frames when it runs at that fraction), starting one frame behind the
// newest, so a frame that arrives a little late is still there in time. It costs a frame or two of
// delay. Frames are shown twice or passed over only when they must be:
//   - the frame it wants hasn't arrived: the last one is shown again, which also leaves it one
//     frame further behind, so the same lateness doesn't catch it out again;
//   - it has stayed two or more frames behind the newest for five seconds: one frame is passed
//     over to catch up (a stream slightly faster than the canvas does this now and then);
//   - the canvas stood still so long that its frame is gone: it starts again behind the newest.
// A stream whose rate is no simple multiple of the canvas's (or isn't known yet) isn't paced: the
// newest frame every time, as before.
//
// No clock and no threads in here: `--pacer-self-test` runs it against simulated streams.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mosaic {

class FramePacer {
public:
    // Frames a receiver keeps for it: the newest and the four before.
    static constexpr int kHeld = 5;

    // Once for every canvas frame. `oldest`..`newest` number the frames held, in the order they
    // arrived (newest 0 = none yet); `streamFps` is the rate they arrive at and `canvasFps` the
    // canvas's (0 = don't pace). Returns the frame to show: the number it returned the last time
    // when there is nothing new to show, 0 when there has never been one.
    uint64_t pick(uint64_t oldest, uint64_t newest, double streamFps, double canvasFps) {
        if (!newest) return shown_;
        double step = 0;
        if (canvasFps > 0 && streamFps > 0) {
            const double ratio = streamFps / canvasFps;
            // A step in use is kept while the measured rate (counted second by second, so a few
            // per cent out either way) stays near it.
            step = step_ > 0 && std::abs(ratio / step_ - 1) <= kLeave ? step_ : stepFor(ratio);
        }
        if (step != step_) {
            step_ = step;
            primed_ = false;
        }
        if (step_ == 0) {
            spare_ = 0;
            return shown_ = std::max(shown_, newest);
        }
        if (!primed_ || cursor_ < static_cast<double>(oldest)) {
            // Starting, or so far behind that its frame is gone: from one frame behind the newest
            // (never back to a frame before the one on screen).
            if (primed_) ++lost_;
            cursor_ = static_cast<double>(std::max({oldest, newest > 1 ? newest - 1 : newest, shown_}));
            primed_ = true;
            lateRun_ = false;
            restartWindow();
        }
        const uint64_t want = static_cast<uint64_t>(cursor_);
        if (want > newest) {
            // Not here yet: the newest there is (when that is the one on screen, it is shown again),
            // and from there on.
            if (!lateRun_) ++late_;
            lateRun_ = true;
            spare_ = 0;
            restartWindow();
            if (newest > shown_) {
                cursor_ = static_cast<double>(newest) + step_;
                shown_ = newest;
            }
            return shown_;
        }
        lateRun_ = false;
        spare_ = static_cast<int>(newest - want);
        minSpare_ = std::min(minSpare_, spare_);
        cursor_ += step_;
        if (++windowFrames_ >= std::max(30, static_cast<int>(canvasFps * kWindowSeconds))) {
            if (minSpare_ >= 2) {
                cursor_ += 1;  // further behind than it has needed to be: one frame is passed over
                ++hurried_;
            }
            restartWindow();
        }
        return shown_ = std::max(shown_, want);
    }

    // Stream frames per canvas frame while pacing (1, 2, 0.5, ...), 0 while not.
    double step() const { return step_; }
    // Frames that had arrived beyond the one shown on the last canvas frame (the delay, in frames).
    int spare() const { return spare_; }
    // Times the wanted frame hadn't arrived, a frame was passed over to catch up, and its frame was gone.
    uint64_t late() const { return late_; }
    uint64_t hurried() const { return hurried_; }
    uint64_t lost() const { return lost_; }

private:
    static constexpr double kEnter = 0.05, kLeave = 0.25;
    static constexpr int kWindowSeconds = 5;

    static double stepFor(double ratio) {
        for (int k = 1; k <= 4; ++k) {
            if (std::abs(ratio / k - 1) <= kEnter) return k;
            if (std::abs(ratio * k - 1) <= kEnter) return 1.0 / k;
        }
        return 0;
    }
    void restartWindow() {
        windowFrames_ = 0;
        minSpare_ = kHeld;
    }

    double step_ = 0, cursor_ = 0;
    bool primed_ = false, lateRun_ = false;
    uint64_t shown_ = 0;
    int spare_ = 0, minSpare_ = kHeld, windowFrames_ = 0;
    uint64_t late_ = 0, hurried_ = 0, lost_ = 0;
};

}  // namespace mosaic
