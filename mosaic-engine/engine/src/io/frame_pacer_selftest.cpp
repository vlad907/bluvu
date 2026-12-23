// `mosaic_engine --pacer-self-test`: FramePacer (io/frame_pacer.hpp) against simulated streams whose
// frames arrive unevenly, on canvases at the same rate, a multiple and a fraction of it; a stream
// that stops and a canvas that stands still. Ten simulated minutes each; nothing here waits.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "io/frame_pacer.hpp"

namespace mosaic {
namespace {

struct Sim {
    double streamFps = 60, canvasFps = 60;
    double jitterMs = 1.5;      // a frame arrives up to this much early or late
    double tickJitterMs = 0.3;  // and the canvas draws up to this much early or late
    double phase = 0;           // where in a frame's time the canvas draws (0..1)
    double seconds = 600;
    double pauseMs = 0;         // once a second the stream sends nothing for this long, then all of it at once
    bool paced = true;
    double stopFrom = -1, stopTo = -1;    // the stream sends nothing in between
    double stillFrom = -1, stillTo = -1;  // the canvas draws nothing in between
    double offFrom = -1, offTo = -1;      // pacing is switched off in between
};

struct Run {
    std::vector<double> at;          // when each canvas frame was drawn (s)
    std::vector<uint64_t> shown;     // the frame it showed
    std::vector<uint64_t> newest;    // the newest that had arrived
    FramePacer pacer;
};

struct Rng {
    uint64_t s;
    double unit() {  // -1..1
        s = s * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>((s >> 11) & 0xFFFFFFFFFFFFFULL) / static_cast<double>(0xFFFFFFFFFFFFFULL) * 2 - 1;
    }
};

Run run(const Sim& c) {
    Run r;
    Rng frames{0x9E3779B97F4A7C15ULL}, ticks{0xD1B54A32D192ED03ULL};
    const double ts = 1.0 / c.streamFps, tc = 1.0 / c.canvasFps;
    // Arrival times, in order (a late frame holds back the ones behind it, as on a network).
    std::vector<double> arrive;
    double last = -1;
    for (uint64_t n = 1;; ++n) {
        const double due = static_cast<double>(n) * ts;
        if (due > c.seconds + 1) break;
        if (due >= c.stopFrom && due < c.stopTo) continue;
        double at = due + frames.unit() * c.jitterMs / 1000;
        if (const double into = due - std::floor(due); c.pauseMs > 0 && into < c.pauseMs / 1000) at = std::max(at, std::floor(due) + c.pauseMs / 1000);
        last = std::max(last + 1e-5, at);
        arrive.push_back(last);
    }
    // The rate as the engine measures it: counted over each second, 0 after two seconds of nothing.
    size_t arrived = 0, windowCount = 0;
    double windowStart = 0, rate = 0, lastArrival = -10;
    for (uint64_t k = 0;; ++k) {
        const double now = (static_cast<double>(k) + c.phase) * tc + ticks.unit() * c.tickJitterMs / 1000 + 0.5;
        if (now > c.seconds) break;
        if (now >= c.stillFrom && now < c.stillTo) continue;
        while (arrived < arrive.size() && arrive[arrived] <= now) {
            const double t = arrive[arrived++];
            ++windowCount;
            if (t - windowStart >= 1) {
                rate = static_cast<double>(windowCount) / (t - windowStart);
                windowCount = 0;
                windowStart = t;
            }
            lastArrival = t;
        }
        const uint64_t newest = arrived;
        const uint64_t oldest = newest > static_cast<uint64_t>(r.pacer.held()) ? newest - static_cast<uint64_t>(r.pacer.held()) + 1 : (newest ? 1 : 0);
        const bool on = c.paced && !(now >= c.offFrom && now < c.offTo);
        r.at.push_back(now);
        r.newest.push_back(newest);
        r.shown.push_back(r.pacer.pick(oldest, newest, now - lastArrival > 2 ? 0 : rate, on ? c.canvasFps : 0));
    }
    return r;
}

struct Count {
    int again = 0, over = 0, uneven = 0, back = 0, frames = 0, maxSpare = 0;
    double meanSpare = 0;
};

// From `from` seconds to `to`: canvas frames that showed the frame before again, frames passed
// over, and canvas frames whose step from the one before wasn't `step` (for a step below 1: frames
// that weren't on screen for exactly 1/step canvas frames).
Count count(const Run& r, double step, double from, double to = 1e9) {
    Count n;
    double spare = 0;
    int held = 1;
    for (size_t i = 1; i < r.shown.size(); ++i) {
        if (r.at[i] < from || r.at[i] >= to) continue;
        ++n.frames;
        const uint64_t a = r.shown[i - 1], b = r.shown[i];
        if (b < a) ++n.back;
        if (b == a) ++n.again;
        if (b > a + 1) n.over += static_cast<int>(b - a - 1);
        if (step >= 1) {
            if (b != a + static_cast<uint64_t>(step)) ++n.uneven;
        } else if (b == a) {
            ++held;
        } else {
            if (held != static_cast<int>(std::lround(1 / step)) || b != a + 1) ++n.uneven;
            held = 1;
        }
        const int s = static_cast<int>(r.newest[i] - b);
        n.maxSpare = std::max(n.maxSpare, s);
        spare += s;
    }
    if (n.frames) n.meanSpare = spare / n.frames;
    return n;
}

}  // namespace

int pacerSelfTest() {
    int failed = 0;
    auto check = [&](bool ok, const std::string& what) {
        std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
        if (!ok) ++failed;
    };
    auto say = [](const Count& n) {
        return std::to_string(n.frames) + " canvas frames: " + std::to_string(n.again) + " again, " + std::to_string(n.over) + " passed over, delay " +
               std::to_string(n.meanSpare).substr(0, 4) + " frames (most " + std::to_string(n.maxSpare) + ")";
    };

    // The fault: the newest frame every time, a 60 fps stream on a 60 fps canvas, frames arriving
    // within 1.5 ms of when they are due. Wherever in a frame's time the canvas draws.
    {
        int worstNewest = 0, sumNewest = 0, worstPaced = 0, back = 0, frames = 0, maxSpare = 0;
        double meanSpare = 0;
        for (int p = 0; p < 16; ++p) {
            Sim c;
            c.phase = p / 16.0;
            c.paced = false;
            const Count a = count(run(c), 1, 10);
            worstNewest = std::max(worstNewest, a.uneven);
            sumNewest += a.uneven;
            c.paced = true;
            const Count b = count(run(c), 1, 10);
            worstPaced = std::max(worstPaced, b.uneven);
            back += b.back;
            frames = b.frames;
            maxSpare = std::max(maxSpare, b.maxSpare);
            meanSpare = std::max(meanSpare, b.meanSpare);
        }
        check(worstNewest > frames / 10, "the fault is there without it: taking the newest frame, up to " + std::to_string(worstNewest) + " of " + std::to_string(frames) +
                                             " canvas frames are a repeat or a jump (" + std::to_string(sumNewest / 16) + " on average over where the canvas draws)");
        check(worstPaced <= 2 && back == 0, "paced, at most " + std::to_string(worstPaced) + " in ten minutes, wherever the canvas draws, and never a frame back");
        check(meanSpare <= 2.5 && maxSpare <= 4, "and it stays within a frame or two of the newest (" + std::to_string(meanSpare).substr(0, 4) + " at most on average, never over " +
                                                     std::to_string(maxSpare) + ")");
    }
    // Rougher: frames up to 12 ms out (so they come in clumps), the canvas up to 2 ms.
    {
        int worst = 0, late = 0;
        for (int p = 0; p < 8; ++p) {
            Sim c;
            c.phase = p / 8.0;
            c.jitterMs = 12;
            c.tickJitterMs = 2;
            Run r = run(c);
            const Count n = count(r, 1, 20);
            worst = std::max(worst, n.uneven);
            late = std::max(late, static_cast<int>(r.pacer.late()));
        }
        check(worst <= 4, "frames arriving up to 12 ms out, in clumps: at most " + std::to_string(worst) + " repeats or jumps in ten minutes once settled (it fell short " +
                              std::to_string(late) + " times in all)");
    }
    // A stream that pauses once a second and then sends everything at once (a 4K box at the venue):
    // more than the five frames held at first. It asks for more, and then follows it evenly.
    {
        int worst = 0, back = 0, most = 0, least = FramePacer::kMostHeld;
        double meanSpare = 0;
        for (double pause : {60.0, 80.0, 100.0, 130.0})
            for (int p = 0; p < 8; ++p) {
                Sim c;
                c.phase = p / 8.0;
                c.pauseMs = pause;
                Run r = run(c);
                const Count n = count(r, 1, 30);
                worst = std::max(worst, n.uneven);
                back += count(r, 1, 0).back;
                most = std::max(most, r.pacer.held());
                if (pause >= 100) least = std::min(least, r.pacer.held());
                meanSpare = std::max(meanSpare, n.meanSpare);
            }
        check(worst <= 4 && back == 0 && least > FramePacer::kHeld && most <= FramePacer::kMostHeld,
              "a stream that pauses 60 to 130 ms every second and catches up at once: at most " + std::to_string(worst) + " repeats or jumps in ten minutes once settled, " +
                  std::to_string(most) + " frames held at most, " + std::to_string(meanSpare).substr(0, 4) + " behind on average");
        Sim even;
        check(run(even).pacer.held() == FramePacer::kHeld, "a stream without such pauses keeps the five");
        Sim longer;
        longer.pauseMs = 400;
        const Run r = run(longer);
        check(count(r, 1, 0).back == 0 && r.pacer.held() == FramePacer::kMostHeld, "pauses longer than can be covered: never a frame back, and never more than " +
                                                                                       std::to_string(FramePacer::kMostHeld) + " held");
    }
    // Rates that differ a little: one frame in a thousand has to be shown twice, or passed over. No more.
    {
        Sim c;
        c.streamFps = 59.94;
        const Count n = count(run(c), 1, 10);
        c.paced = false;
        const Count was = count(run(c), 1, 10);
        check(n.again >= 30 && n.again <= 40 && n.over == 0, "a 59.94 stream on a 60 canvas: the one frame in a thousand shown twice and nothing else (" + say(n) + "; taking the newest: " +
                                                                 std::to_string(was.again) + " again, " + std::to_string(was.over) + " passed over)");
        Sim d;
        d.canvasFps = 59.94;
        const Count m = count(run(d), 1, 10);
        check(m.over >= 30 && m.over <= 40 && m.again <= 2 && m.maxSpare <= 4, "a 60 stream on a 59.94 canvas: one in a thousand passed over, and it doesn't fall behind (" + say(m) + ")");
    }
    // A stream at a multiple or a fraction of the canvas's rate.
    {
        Sim c;
        c.canvasFps = 30;
        const Count n = count(run(c), 2, 10);
        c.paced = false;
        const Count was = count(run(c), 2, 10);
        check(n.uneven <= 2, "a 60 stream on a 30 canvas: every second frame, " + std::to_string(n.uneven) + " steps that weren't two (taking the newest: " + std::to_string(was.uneven) + ")");
        Sim d;
        d.canvasFps = 20;
        check(count(run(d), 3, 10).uneven <= 2, "on a 20 canvas: every third");
        Sim e;
        e.streamFps = 30;
        const Count h = count(run(e), 0.5, 10);
        e.paced = false;
        const Count hw = count(run(e), 0.5, 10);
        check(h.uneven <= 2, "a 30 stream on a 60 canvas: each frame for two canvas frames, " + std::to_string(h.uneven) + " that weren't (taking the newest: " + std::to_string(hw.uneven) + ")");
    }
    // A rate that is no simple multiple: not paced, the newest frame as before.
    {
        Sim c;
        c.streamFps = 50;
        Run r = run(c);
        size_t same = 0;
        for (size_t i = 0; i < r.shown.size(); ++i) same += r.shown[i] == r.newest[i];
        check(same == r.shown.size() && r.pacer.step() == 0, "a 50 stream on a 60 canvas isn't paced: the newest frame every time");
    }
    // A stream that stops for three seconds and comes back.
    {
        Sim c;
        c.stopFrom = 100;
        c.stopTo = 103;
        Run r = run(c);
        const Count before = count(r, 1, 10, 99.9), after = count(r, 1, 107);
        const Count gap = count(r, 1, 100.2, 102.9);
        check(before.uneven <= 2 && gap.again == gap.frames && after.uneven <= 2 && after.back == 0 && after.maxSpare <= 4,
              "a stream that stops for three seconds: its last frame stays up, and it is followed evenly again afterwards (" + say(after) + ")");
    }
    // A canvas that stands still for 0.4 s (as when another canvas wakes): its frame is gone by then.
    {
        Sim c;
        c.stillFrom = 100;
        c.stillTo = 100.4;
        Run r = run(c);
        const Count after = count(r, 1, 106);
        check(r.pacer.lost() >= 1 && after.uneven <= 2 && after.back == 0 && after.meanSpare <= 2.5,
              "a canvas that stands still for 0.4 s: it starts again behind the newest and doesn't stay further behind (" + say(after) + ")");
    }
    // Switched off and on again while running.
    {
        Sim c;
        c.offFrom = 100;
        c.offTo = 200;
        Run r = run(c);
        size_t newestWhileOff = 0, off = 0;
        for (size_t i = 0; i < r.shown.size(); ++i)
            if (r.at[i] >= 100.1 && r.at[i] < 200) ++off, newestWhileOff += r.shown[i] == r.newest[i];
        const Count all = count(r, 1, 0), after = count(r, 1, 206);
        check(off && newestWhileOff == off && all.back == 0 && after.uneven <= 2, "switched off it takes the newest frame at once; on again it never shows a frame back");
    }
    // Nothing has arrived, then one frame.
    {
        FramePacer p;
        const bool none = p.pick(0, 0, 0, 60) == 0;
        const bool first = p.pick(1, 1, 0, 60) == 1 && p.pick(1, 1, 60, 60) == 1;
        check(none && first, "before any frame it shows none; the first frame is shown as soon as it is there");
    }
    std::cout << (failed ? "PACER SELF-TEST FAILED\n" : "pacer self-test: all passed\n");
    return failed ? 1 : 0;
}

}  // namespace mosaic
