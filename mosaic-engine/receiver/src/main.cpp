// Mosaic Receiver: plays engine NDI outputs full screen on a receiving PC's displays, showing
// the same engine frame on all of them each refresh. Normally started and configured by the
// video-wall dashboard (endpoint player "mosaic"); see docs/RECEIVER.md.
//
//   mosaic_receiver [--port 8095] [--host 127.0.0.1] [--config FILE] [--headless] [--software-gpu]
//   mosaic_receiver --self-test [SECONDS]     # synthetic streams, headless; exits non-zero on failure
#include <httplib.h>

#include <csignal>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <timeapi.h>
#endif

#include "receiver.hpp"
#include "stream_check.hpp"
#include "identify_input.hpp"
#include "synthetic_input.hpp"

using nlohmann::json;
using namespace mosaic::rx;

namespace {

std::atomic<bool> g_quit{false};
void onSignal(int) { g_quit = true; }

// The inputs taken straight from the network (docs/RECEIVER.md, "Straight from the inputs"). Several
// receivers at once, each on made-up streams. The engine's picture is plain blue here, so what the
// screens show says where it came from.
bool directSelfTest() {
    std::vector<std::pair<bool, std::string>> results;
    std::mutex m;
    auto check = [&](bool cond, const std::string& what) {
        std::lock_guard lock(m);
        results.push_back({cond, what});
    };
    const uint32_t kEngine = 0x1040C0;
    const json engine = {{"width", 64}, {"height", 36}, {"fps", 30}, {"colour", 0xFF000000u | kEngine}, {"delayMs", 40}};
    auto input = [](json extra) {
        json j = {{"width", 64}, {"height", 36}, {"fps", 59.94}, {"jitterMs", 6}};
        if (!extra.is_null()) j.update(extra);
        return j;
    };
    // A 2 x 2. `layers(i)`: what screen i takes itself (null: nothing).
    auto wall = [&](const std::function<json(int)>& layers, double fps = 30) {
        json cfg = {{"probe", true}, {"displays", json::array()}};
        for (int i = 0; i < 4; ++i) {
            json d = {{"index", i + 1}, {"stream", "synthetic"}, {"synthetic", engine}, {"window", {{"x", i * 1920}, {"y", 0}, {"w", 1920}, {"h", 1080}}}};
            if (json l = layers(i); !l.is_null()) d["direct"] = {{"fps", fps}, {"delayMs", 130}, {"layers", l}};
            cfg["displays"].push_back(d);
        }
        return cfg;
    };
    auto quarter = [](int i) { return json{{"x", (i % 2) * 0.5}, {"y", (i / 2) * 0.5}, {"w", 0.5}, {"h", 0.5}}; };
    auto set = [](Receiver& r, const json& cfg) {
        ReceiverConfig c;
        from_json(cfg, c);
        r.setConfig(c);
    };
    using Colours = std::vector<uint32_t>;
    auto colours = [](const json& s) { return s.value("probe", Colours{}); };
    auto sleep = [](double s) { std::this_thread::sleep_for(std::chrono::duration<double>(s)); };
    // Looks for `s` seconds and counts screens seen black (which must never happen once it plays).
    auto watch = [&](Receiver& r, double s) {
        int black = 0;
        for (auto end = Clock::now() + std::chrono::duration<double>(s); Clock::now() < end; sleep(0.02))
            for (uint32_t c : colours(r.status())) black += c == 0;
        return black;
    };
    // Each screen's colour, in most of three looks: the white bar that runs through every made-up
    // stream is at the centre now and then.
    auto shows = [&](Receiver& r, const Colours& want) {
        Colours hits(want.size(), 0);
        for (int k = 0; k < 3; ++k, sleep(0.1)) {
            const Colours now = colours(r.status());
            for (size_t i = 0; i < want.size() && i < now.size(); ++i) hits[i] += now[i] == want[i];
        }
        return std::all_of(hits.begin(), hits.end(), [](uint32_t n) { return n >= 2; });
    };
    auto from = [](const json& s, size_t i) { return s["displays"][i].value("source", ""); };

    std::vector<std::thread> tests;
    // One input across the 2 x 2, on a wall like the bar's: the top two a refresh late, the bottom
    // two held back by hand.
    tests.emplace_back([&] {
        Receiver r([](std::string&) { return createHeadlessPresenter(60.0, {1, 1, 0, 0}); });
        json cfg = wall([&](int i) { return json::array({{{"stream", "synthetic"}, {"synthetic", input({{"quadrants", true}})}, {"crop", quarter(i)}}}); });
        cfg["displays"][2]["hold"] = cfg["displays"][3]["hold"] = 1;
        set(r, cfg);
        sleep(0.8);
        json s = r.status();
        check(from(s, 0) == "server" && shows(r, Colours(4, kEngine)), "2x2: starts on the engine's picture");
        int black = watch(r, 3);
        json a = r.status();
        sleep(4);
        s = r.status();
        const double fps = (s["displays"][0].value("framesShown", 0) - a["displays"][0].value("framesShown", 0)) / 4.0;
        check(from(s, 0) == "direct" && from(s, 3) == "direct" && shows(r, Colours{0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF}), "then each screen shows its quarter of the input itself");
        check(black == 0, "and none was black on the way");
        check(s["displays"][0].value("heldRefreshes", -1) == 0 && s["displays"][2].value("heldRefreshes", -1) == 1 && s.value("screenSpreadNowMs", 99.0) < 4,
              "the hold-back set by hand still applies: all four together (" + std::to_string(s.value("screenSpreadNowMs", 99.0)) + " ms apart)");
        check(std::fabs(fps - 30) < 1.1, "a 59.94 input on a 30 fps canvas is shown at 30 (" + std::to_string(fps) + ")");
        check(s.value("windowPresentsPerS", 999.0) < 125, "and the screens are redrawn no more often than with the engine's picture (" + std::to_string(s.value("windowPresentsPerS", 0.0)) + "/s)");
        check(s.value("windowRebuilds", 0) == 1, "without making the windows again");
        set(r, wall([](int) { return json(); }));
        black = watch(r, 1.5);
        s = r.status();
        check(!s["displays"][0].contains("source") && shows(r, Colours(4, kEngine)) && black == 0, "switched off: back on the engine's picture, none black");
    });
    // Four inputs, one a screen, measured hold-back, at 60; a small one over the first.
    tests.emplace_back([&] {
        Receiver r([](std::string&) { return createHeadlessPresenter(60.0, {1, 1, 0, 0}); });
        const Colours want = {0xAA0011, 0x00AA22, 0x1133AA, 0xAAAA33};
        auto four = [&](const Colours& c) {
            return wall([&, c](int i) {
                json l = json::array({{{"stream", "synthetic"}, {"synthetic", input({{"width", 640}, {"height", 360}, {"colour", 0xFF000000u | c[static_cast<size_t>(i)]}})}}});
                return l;
            }, 60);
        };
        set(r, four(want));
        sleep(7);
        json a = r.status();
        sleep(4);
        json s = r.status();
        bool even = true, fast = true;
        for (size_t i = 0; i < 4; ++i) {
            fast = fast && s["displays"][i].value("framesShown", 0) - a["displays"][i].value("framesShown", 0) >= 4 * 58;
            even = even && from(s, i) == "direct" && s["displays"][i]["layers"][0].value("late", 99) - a["displays"][i]["layers"][0].value("late", 0) <= 2;
        }
        check(fast && even, "four inputs with 6 ms of jitter, at 60: every screen gets its own, evenly");
        check(s["displays"][2].value("heldRefreshes", -1) == 1 && s.value("screenSpreadNowMs", 99.0) < 8, "different inputs, and the screens are still lined up by measuring");
        // Back to the engine's picture, which takes 6 s to arrive.
        json back = wall([](int) { return json(); });
        const double soon = std::chrono::duration<double>(Clock::now() - SyntheticInput::epoch()).count();
        for (auto& d : back["displays"]) d["synthetic"].update({{"stallAtS", soon - 1}, {"stallForS", 7.0}});
        set(r, back);
        int dark = watch(r, 5);
        const bool stayed = colours(r.status()) != Colours(4, kEngine);
        dark += watch(r, 2.5);
        check(stayed && dark == 0 && shows(r, Colours(4, kEngine)), "the engine's picture is slow to come back: the inputs stay on until it does");
        // Other inputs: what was there stays until they are.
        const Colours next = {0x770011, 0x007722, 0x113377, 0x777733};
        set(r, four(next));
        int black = watch(r, 2);
        s = r.status();
        check(from(s, 0) == "direct" && shows(r, next) && black == 0, "other inputs chosen: straight over to them, no screen black");
    });
    // An input that stops for 4 s: the engine's picture (which would show the fallback image) takes
    // over, and the input comes back on its own.
    tests.emplace_back([&] {
        Receiver r([](std::string&) { return createHeadlessPresenter(60.0); });
        const double soon = std::chrono::duration<double>(Clock::now() - SyntheticInput::epoch()).count();
        set(r, wall([&](int i) {
            json l = {{"colour", 0xFFAA0000u + static_cast<unsigned>(i)}};
            if (i == 3) l.update({{"stallAtS", soon + 4}, {"stallForS", 4.0}});
            return json::array({{{"stream", "synthetic"}, {"synthetic", input(l)}}});
        }));
        sleep(3.5);
        const bool before = from(r.status(), 3) == "direct";
        int black = watch(r, 4);
        json s = r.status();
        check(before && from(s, 0) == "server" && from(s, 3) == "server" && shows(r, Colours(4, kEngine)) && black == 0,
              "one input stops: all four screens go to the engine's picture together, none black (" + std::string(before ? "direct" : "not direct") + " before, " + from(s, 0) + " after, black " + std::to_string(black) + ")");
        check(s.value("directFallbacks", 0) == 1 && !s["displays"][3].value("sourceNote", "").empty(), "and it says why: " + s["displays"][3].value("sourceNote", ""));
        black = watch(r, 13);
        s = r.status();
        check(from(s, 0) == "direct" && from(s, 3) == "direct" && s.value("directFallbacks", 0) == 1 && black == 0, "the input is back: the screens take it again by themselves");
    });
    // An input this PC can't reach, and a PC with one screen that only the engine can fill.
    tests.emplace_back([&] {
        Receiver r([](std::string&) { return createHeadlessPresenter(60.0); });
        json cfg = wall([&](int i) {
            return json::array({{{"stream", "synthetic"}, {"synthetic", i == 3 ? input({{"stallAtS", 0.0}, {"stallForS", 1e6}}) : input({})}}});
        });
        set(r, cfg);
        int black = (sleep(1), watch(r, 3));
        json s = r.status();
        check(from(s, 0) == "server" && shows(r, Colours(4, kEngine)) && black == 0 && s["displays"][0].value("framesShown", 0) > 80, "an input that never arrives: the engine's picture stays, moving");
        cfg = wall([&](int i) { return i == 3 ? json() : json::array({{{"stream", "synthetic"}, {"synthetic", input({{"colour", 0xFF208020u}})}}}); });
        set(r, cfg);
        sleep(3);
        s = r.status();
        check(from(s, 0) == "direct" && !s["displays"][3].contains("source") && shows(r, {0x208020, 0x208020, 0x208020, kEngine}) && s["displays"][3].value("fps", 0.0) > 25,
              "three screens on their inputs, the fourth on the engine's stream, all moving");
    });
    for (auto& t : tests) t.join();

    // A 60 fps source whose frames come up to 90 ms late, then all at once: due evenly all the same.
    SourceClock clock;
    int64_t worst = 0, before = 0;
    for (int i = 1; i <= 1200; ++i) {
        const int64_t stamp = 5000000 + i * 16667, late = i % 60 < 6 ? (6 - i % 60) * 15000 : 0;
        const int64_t at = clock.onTimeUs(stamp + 700000000 + 3000 + late, stamp * 10);
        if (i > 60) worst = std::max(worst, static_cast<int64_t>(std::llabs(at - before - 16667)));
        before = at;
    }
    check(worst < 100, "a source that pauses and catches up is taken as due evenly");
    SourceClock none;
    check(none.onTimeUs(1000, 0) == 1000 && none.onTimeUs(18000, 0) == 18000 && none.onTimeUs(40000, 0) == 40000, "one that stamps nothing is taken as it arrives");

    bool ok = true;
    for (auto& [good, what] : results) {
        std::cout << (good ? "  ok   " : "  FAIL ") << what << "\n";
        ok = ok && good;
    }
    return ok;
}

// Four synthetic streams arriving differently: on time, late with jitter, dropping frames,
// and one that stalls for half a second. The in-step displays must show the same frame.
int selfTest(double seconds) {
    json cfg = {{"lagFrames", 2}, {"lostAfterMs", 300}, {"displays", json::array()}};
    auto add = [&](int i, json synth) {
        synth["width"] = 64;
        synth["height"] = 36;
        synth["colour"] = 0xFF000000u | (0x404040u * static_cast<unsigned>(i));
        cfg["displays"].push_back({{"index", i}, {"stream", "synthetic"}, {"synthetic", synth},
                                   {"window", {{"x", (i - 1) * 1920}, {"y", 0}, {"w", 1920}, {"h", 1080}}}});
    };
    add(1, json::object());
    add(2, {{"delayMs", 6}, {"jitterMs", 5}});
    add(3, {{"delayMs", 3}, {"dropEvery", 37}});
    add(4, {{"delayMs", 2}, {"stallAtS", seconds * 0.4}, {"stallForS", 0.5}});

    ReceiverConfig c;
    from_json(cfg, c);
    Receiver rx([](std::string&) { return createHeadlessPresenter(60.0); });
    rx.setConfig(c);
    std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
    json s = rx.status();
    std::cout << s.dump(2) << "\n";

    bool ok = true;
    auto check = [&](bool cond, const std::string& what) {
        std::cout << (cond ? "  ok   " : "  FAIL ") << what << "\n";
        ok = ok && cond;
    };
    double aligned = s.value("alignedRatio", 0.0);
    check(s.value("presents", 0) > seconds * 50, "presented at ~60 Hz (" + std::to_string(s.value("presents", 0)) + ")");
    // Frames dropped at the sender (display 3) and the stall (display 4) are the only mismatches.
    check(aligned > 0.95, "in-step displays showed the same frame in " + std::to_string(aligned * 100) + "% of refreshes");
    auto& d = s["displays"];
    check(d[0].value("framesShown", 0) > seconds * 50, "the on-time stream kept moving");
    check(d[3].value("late", 0) > 0, "the stalled stream was counted late, not waited for");
    check(d[0].value("shownFrameId", 0) > 0 && d[0].value("shownFrameId", 0) == d[1].value("shownFrameId", 0), "displays 1 and 2 end on the same frame");
    check(s.value("timing", "") == "measured", "on-screen timing is measured");
    check(s.value("spreadMax10s", 99) <= 1, "in-step displays were never more than 1 frame apart (" + std::to_string(s.value("spreadMax10s", 99)) + ")");
    bool stallLogged = false;
    for (auto& f : s.value("freezes", json::array()))
        if (f.value("cause", "") == "network" && f.value("ms", 0.0) > 400 && f.value("ms", 0.0) < 700) stallLogged = true;
    check(stallLogged, "the half-second stall was logged as a network freeze");

    // Sync compensation: like the venue's wall, Windows shows the top two displays one refresh
    // late. The bottom two must be held back one refresh, and then all four show frames together.
    {
        json cfg2 = {{"displays", json::array()}};
        for (int i = 1; i <= 4; ++i)
            cfg2["displays"].push_back({{"index", i}, {"stream", "synthetic"}, {"synthetic", {{"width", 64}, {"height", 36}, {"fps", 30}}},
                                        {"window", {{"x", (i - 1) * 1920}, {"y", 0}, {"w", 1920}, {"h", 1080}}}});
        ReceiverConfig c2;
        from_json(cfg2, c2);
        Receiver rx2([](std::string&) { return createHeadlessPresenter(60.0, {1, 1, 0, 0}); });
        rx2.setConfig(c2);
        std::this_thread::sleep_for(std::chrono::duration<double>(std::max(seconds, 7.0)));
        json s2 = rx2.status();
        auto& d2 = s2["displays"];
        std::cout << "compensation: held " << d2[0].value("heldRefreshes", -1) << " " << d2[1].value("heldRefreshes", -1) << " "
                  << d2[2].value("heldRefreshes", -1) << " " << d2[3].value("heldRefreshes", -1) << ", apart now "
                  << s2.value("screenSpreadNowMs", -1.0) << " ms\n";
        check(d2[0].value("windowsLateMs", 0.0) > 12 && d2[2].value("windowsLateMs", 99.0) < 4, "measured which displays Windows shows a refresh late");
        check(d2[0].value("heldRefreshes", -1) == 0 && d2[1].value("heldRefreshes", -1) == 0 && d2[2].value("heldRefreshes", -1) == 1 &&
                  d2[3].value("heldRefreshes", -1) == 1,
              "held the other displays back one refresh");
        check(s2.value("screenSpreadNowMs", 99.0) < 8, "with compensation all displays show each frame together (under half a refresh apart)");
        // The same wall, with the on-time displays measuring a hair early (as real ones do): their
        // lateness is a little under zero, and it must still be measured and evened out. (It
        // wasn't: under zero was taken for "not measured", nothing was held back, and the two
        // rows of the venue's 2x2 ran a refresh apart.)
        {
            Receiver rxe([](std::string&) { return createHeadlessPresenter(60.0, {1, 1, 0, 0}, 0, 60); });
            rxe.setConfig(c2);
            std::this_thread::sleep_for(std::chrono::duration<double>(std::max(seconds, 7.0)));
            json se = rxe.status();
            auto& de = se["displays"];
            std::cout << "on-time displays measuring early: held " << de[0].value("heldRefreshes", -1) << " " << de[1].value("heldRefreshes", -1) << " "
                      << de[2].value("heldRefreshes", -1) << " " << de[3].value("heldRefreshes", -1) << ", late " << de[0].value("windowsLateMs", -1.0) << " "
                      << de[2].value("windowsLateMs", -1.0) << " ms, apart now " << se.value("screenSpreadNowMs", -1.0) << " ms\n";
            check(de[0].value("windowsLateMs", 0.0) > 12 && de[0].value("windowsLateMs", 0.0) < 21 && std::fabs(de[2].value("windowsLateMs", 99.0)) < 4,
                  "a lateness just under zero is still a measurement");
            check(de[0].value("heldRefreshes", -1) == 0 && de[1].value("heldRefreshes", -1) == 0 && de[2].value("heldRefreshes", -1) == 1 &&
                      de[3].value("heldRefreshes", -1) == 1 && se.value("screenSpreadNowMs", 99.0) < 8,
                  "and the displays are held back to match, all showing each frame together");
        }
        // The same wall when Windows never says when the top two displays show a picture (the venue
        // again, December 2026): nothing can be measured, so nothing is held back, and the status
        // must say so instead of giving zeros as if all were in step. A hold-back set by hand on the
        // bottom two then applies at once, without making the windows again, and goes when unset.
        {
            Receiver rxu([](std::string&) { return createHeadlessPresenter(60.0, {-1, -1, 0, 0}); });
            json cfgu = cfg2;
            ReceiverConfig cu;
            from_json(cfgu, cu);
            rxu.setConfig(cu);
            std::this_thread::sleep_for(std::chrono::duration<double>(std::max(seconds, 7.0)));
            json su = rxu.status();
            auto held = [](const json& s, int i) { return s["displays"][static_cast<size_t>(i)].value("heldRefreshes", -1); };
            auto timed = [](const json& s, int i) { return s["displays"][static_cast<size_t>(i)].value("timed", true); };
            check(!timed(su, 0) && !timed(su, 1) && timed(su, 2) && timed(su, 3), "displays Windows gives no timing for are said to be unmeasured");
            check(held(su, 2) == 0 && held(su, 3) == 0, "nothing is held back on a guess");
            cfgu["displays"][2]["hold"] = cfgu["displays"][3]["hold"] = 1;
            from_json(cfgu, cu);
            rxu.setConfig(cu);
            std::this_thread::sleep_for(std::chrono::milliseconds(2500));
            json sm = rxu.status();
            std::cout << "held back by hand: " << held(sm, 0) << " " << held(sm, 1) << " " << held(sm, 2) << " " << held(sm, 3) << ", windows made "
                      << sm.value("windowRebuilds", -1) << " time(s)\n";
            check(held(sm, 0) == 0 && held(sm, 1) == 0 && held(sm, 2) == 1 && held(sm, 3) == 1 && sm.value("windowRebuilds", 0) == 1 &&
                      sm["displays"][2].value("fps", 0.0) > 25,
                  "a hold-back set by hand applies without making the windows again, and the pictures keep moving");
            cfgu["displays"][2].erase("hold");
            cfgu["displays"][3].erase("hold");
            from_json(cfgu, cu);
            rxu.setConfig(cu);
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            json sn = rxu.status();
            check(held(sn, 2) == 0 && held(sn, 3) == 0, "and unset it goes");
        }
        // By hand wins over what is measured: the bottom two are never held back here.
        {
            Receiver rxh([](std::string&) { return createHeadlessPresenter(60.0, {1, 1, 0, 0}); });
            json cfgh = cfg2;
            cfgh["displays"][2]["hold"] = cfgh["displays"][3]["hold"] = 0;
            ReceiverConfig ch;
            from_json(cfgh, ch);
            rxh.setConfig(ch);
            std::this_thread::sleep_for(std::chrono::duration<double>(std::max(seconds, 7.0)));
            json sh = rxh.status();
            check(sh["displays"][2].value("heldRefreshes", -1) == 0 && sh["displays"][3].value("heldRefreshes", -1) == 0, "a display set by hand to no hold-back gets none");
        }
        // Other streams on the same screens (another layout, a preset): the windows stay, and so
        // does the hold-back, so the displays are in step from the first frame instead of after
        // the several seconds it takes to measure again.
        for (auto& d : cfg2["displays"]) d["synthetic"]["colour"] = 0xFF208040u;
        from_json(cfg2, c2);
        rx2.setConfig(c2);
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        json s2b = rx2.status();
        auto& d2b = s2b["displays"];
        std::cout << "after a change of streams: held " << d2b[0].value("heldRefreshes", -1) << " " << d2b[1].value("heldRefreshes", -1) << " "
                  << d2b[2].value("heldRefreshes", -1) << " " << d2b[3].value("heldRefreshes", -1) << ", apart now " << s2b.value("screenSpreadNowMs", -1.0)
                  << " ms, windows made " << s2b.value("windowRebuilds", -1) << " time(s)\n";
        check(s2b.value("windowRebuilds", 0) == 1, "a change of streams doesn't make the windows again");
        check(d2b[0].value("heldRefreshes", -1) == 0 && d2b[1].value("heldRefreshes", -1) == 0 && d2b[2].value("heldRefreshes", -1) == 1 &&
                  d2b[3].value("heldRefreshes", -1) == 1 && s2b.value("compensationChanges", 99) == s2.value("compensationChanges", 0),
              "and the hold-back carries over");
        check(d2b[0].value("framesShown", 0) > 20 && s2b.value("screenSpreadNowMs", 99.0) < 8, "so the displays are in step straight away");

        // Switched off for a PC (the editor's "Line up this PC's screens"): nothing is held back
        // within seconds and without making the windows again, and switched on it comes back.
        cfg2["compensate"] = false;
        from_json(cfg2, c2);
        rx2.setConfig(c2);
        std::this_thread::sleep_for(std::chrono::milliseconds(2500));
        json s2c = rx2.status();
        auto& d2c = s2c["displays"];
        std::cout << "hold-back switched off: held " << d2c[0].value("heldRefreshes", -1) << " " << d2c[1].value("heldRefreshes", -1) << " "
                  << d2c[2].value("heldRefreshes", -1) << " " << d2c[3].value("heldRefreshes", -1) << ", windows made " << s2c.value("windowRebuilds", -1) << " time(s)\n";
        check(!s2c.value("compensate", true) && d2c[0].value("heldRefreshes", -1) == 0 && d2c[1].value("heldRefreshes", -1) == 0 &&
                  d2c[2].value("heldRefreshes", -1) == 0 && d2c[3].value("heldRefreshes", -1) == 0 && s2c.value("windowRebuilds", 0) == 1,
              "switched off, no display is held back, and the windows stay as they are");
        cfg2["compensate"] = true;
        from_json(cfg2, c2);
        rx2.setConfig(c2);
        std::this_thread::sleep_for(std::chrono::duration<double>(std::max(seconds, 7.0)));
        json s2d = rx2.status();
        auto& d2d = s2d["displays"];
        std::cout << "hold-back switched on again: held " << d2d[0].value("heldRefreshes", -1) << " " << d2d[1].value("heldRefreshes", -1) << " "
                  << d2d[2].value("heldRefreshes", -1) << " " << d2d[3].value("heldRefreshes", -1) << "\n";
        check(s2d.value("compensate", false) && d2d[0].value("heldRefreshes", -1) == 0 && d2d[2].value("heldRefreshes", -1) == 1 && d2d[3].value("heldRefreshes", -1) == 1,
              "switched on again, the sooner displays are held back as before");
    }
    // A slow GPU, like the venue's receiving PC: each window's present takes 4.5 ms, so presenting
    // all four every refresh (18 ms) can't keep up. Only displays whose picture changes are
    // presented (the top pair one refresh, the held-back bottom pair the next), so the loop keeps
    // every refresh and the hold-back stays put instead of flipping on and off.
    {
        json cfg4 = {{"displays", json::array()}};
        for (int i = 1; i <= 4; ++i)
            cfg4["displays"].push_back({{"index", i}, {"stream", "synthetic"}, {"synthetic", {{"width", 64}, {"height", 36}, {"fps", 30}}},
                                        {"window", {{"x", (i - 1) * 1920}, {"y", 0}, {"w", 1920}, {"h", 1080}}}});
        ReceiverConfig c4;
        from_json(cfg4, c4);
        Receiver rx4([](std::string&) { return createHeadlessPresenter(60.0, {1, 1, 0, 0}, 4.5); });
        rx4.setConfig(c4);
        // Until the hold-back is measured (~3 s) all four change together and the loop can't keep up: judge after that.
        std::this_thread::sleep_for(std::chrono::seconds(6));
        json before4 = rx4.status();
        std::this_thread::sleep_for(std::chrono::seconds(4));
        json s4 = rx4.status();
        double passes = (s4.value("presents", 0) - before4.value("presents", 0)) / 4.0;
        int freezes4 = s4.value("freezesTotal", 0) - before4.value("freezesTotal", 0);
        auto& d4 = s4["displays"];
        std::cout << "slow GPU: " << passes << " passes/s, " << s4.value("windowPresentsPerS", 0.0) << " window presents/s, held "
                  << d4[0].value("heldRefreshes", -1) << " " << d4[1].value("heldRefreshes", -1) << " " << d4[2].value("heldRefreshes", -1) << " "
                  << d4[3].value("heldRefreshes", -1) << ", changes " << s4.value("compensationChanges", -1) << ", apart now "
                  << s4.value("screenSpreadNowMs", -1.0) << " ms, freezes " << freezes4 << ", deferred " << s4.value("heldDeferred", -1) << "\n";
        check(passes > 55, "the loop kept every refresh though presenting every window would take 18 ms");
        check(s4.value("windowPresentsPerS", 999.0) < 140, "only the displays that changed were presented (about 2 per refresh)");
        check(d4[0].value("heldRefreshes", -1) == 0 && d4[1].value("heldRefreshes", -1) == 0 && d4[2].value("heldRefreshes", -1) == 1 &&
                  d4[3].value("heldRefreshes", -1) == 1,
              "held the bottom displays back one refresh");
        check(s4.value("compensationChanges", 99) <= 2, "the hold-back was set once and stayed (" + std::to_string(s4.value("compensationChanges", 99)) + " changes)");
        check(s4.value("screenSpreadNowMs", 99.0) < 8, "all displays show each frame together on the slow GPU");
        check(freezes4 == 0, "no freezes on the slow GPU once the hold-back is set (" + std::to_string(freezes4) + ")");
    }
    // The stream asked for, or a neighbour's (the media server started again and the streams came
    // back at other ports)? Found from the name in the frames, and connected again.
    {
        auto run = [](const json& synth, int ms) {
            json cfg = {{"displays", json::array({{{"index", 1}, {"stream", "synthetic"}, {"synthetic", synth}, {"window", {{"x", 0}, {"y", 0}, {"w", 1920}, {"h", 1080}}}}})}};
            ReceiverConfig c;
            from_json(cfg, c);
            Receiver r([](std::string&) { return createHeadlessPresenter(60.0); });
            r.setConfig(c);
            std::this_thread::sleep_for(std::chrono::milliseconds(ms));
            return r.status()["displays"][0];
        };
        json base = {{"width", 64}, {"height", 36}, {"as", "PC (Out_07)"}, {"sends", "Out_11"}};
        auto with = [&](int wrong) { json j = base; j["wrongConnects"] = wrong; return j; };
        auto right = std::async(std::launch::async, run, with(0), 1500);
        auto once = std::async(std::launch::async, run, with(1), 1500);
        auto always = std::async(std::launch::async, run, with(99), 8000);
        json d = right.get();
        check(d.value("wrongStream", "?") == "" && d.value("reconnects", -1) == 0, "the right stream: nothing to do");
        d = once.get();
        check(d.value("wrongStream", "?") == "" && d.value("reconnects", -1) == 1 && d.value("status", "") != "wrong stream", "a neighbour's stream: connected again, now the right one");
        d = always.get();
        check(d.value("status", "") == "wrong stream" && d.value("wrongStream", "") == "Out_11" && d.value("reconnects", -1) == 2 && d.value("gaveUp", false),
              "still wrong after two new connections: says so, and leaves it");
        check(d.value("framesShown", 0) > 100, "and goes on showing what arrives");

        using namespace std::chrono;
        StreamCheck old("PC (Out_07)");
        StreamCheck::Time t{hours(1)};
        bool asked = false;
        for (int i = 0; i < 100; ++i) asked |= old.frame("", t += milliseconds(33));
        check(!asked && old.state().wrong.empty(), "frames without a name (an older engine) are never called wrong");
        StreamCheck again("PC (Out_07)");
        auto feed = [&](const char* name, int seconds) { for (int i = 0; i < seconds * 30; ++i) again.frame(name, t += milliseconds(33)); return again.state().reconnects; };
        check(feed("Out_11", 60) == 2, "two new connections and no more, however long it stays wrong");
        t += std::chrono::seconds(20);
        check(feed("Out_11", 60) == 4, "the media server away and back: it tries again");
        check(metadataAttribute("<mosaic frame_id=\"7\" output=\"A &amp; B\"/>", "output") == escapeAttribute("A & B") && metadataAttribute("<mosaic frame_id=\"7\"/>", "output").empty(),
              "an output's name read from the metadata");
    }
    // One stream across a 2 x 2 of screens: each display shows its quarter of the same picture
    // (red, green / blue, white), and all four show the same frame.
    {
        json cfgQ = {{"probe", true}, {"displays", json::array()}};
        json synth = {{"width", 64}, {"height", 36}, {"fps", 30}, {"quadrants", true}};
        for (int i = 1; i <= 4; ++i)
            cfgQ["displays"].push_back({{"index", i}, {"stream", "synthetic"}, {"synthetic", synth},
                                        {"window", {{"x", (i - 1) * 1920}, {"y", 0}, {"w", 1920}, {"h", 1080}}},
                                        {"crop", {{"x", ((i - 1) % 2) * 0.5}, {"y", ((i - 1) / 2) * 0.5}, {"w", 0.5}, {"h", 0.5}}}});
        ReceiverConfig cq;
        from_json(cfgQ, cq);
        Receiver rxq([](std::string&) { return createHeadlessPresenter(60.0); });
        rxq.setConfig(cq);
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        json sq = rxq.status();
        std::vector<uint32_t> got = sq.value("probe", std::vector<uint32_t>{});
        const std::vector<uint32_t> want = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF};
        char buf[96] = "";
        if (got.size() == 4) std::snprintf(buf, sizeof buf, "%06X %06X %06X %06X", got[0], got[1], got[2], got[3]);
        check(got == want, std::string("four displays show the four quarters of one stream (") + buf + ")");
        check(sq.value("spreadMax10s", 99) == 0, "and always the same frame");
    }
    // Buffer: like the venue's congested network, one stream stalls for 150 ms and then its
    // frames arrive all at once. With a 250 ms buffer nobody sees it: every display stays on
    // the same frame and nothing counts as a freeze.
    {
        json cfg3 = {{"bufferMs", 250}, {"displays", json::array()}};
        // Synthetic streams keep one clock from the first one made: the stall is timed on it.
        double soon = std::chrono::duration<double>(Clock::now() - SyntheticInput::epoch()).count();
        for (int i = 1; i <= 4; ++i) {
            json synth = {{"width", 64}, {"height", 36}, {"fps", 30}, {"delayMs", 2}, {"jitterMs", 4}};
            if (i == 4) synth.update({{"stallAtS", soon + 3.0}, {"stallForS", 0.15}, {"stallLate", true}});
            cfg3["displays"].push_back({{"index", i}, {"stream", "synthetic"}, {"synthetic", synth},
                                        {"window", {{"x", (i - 1) * 1920}, {"y", 0}, {"w", 1920}, {"h", 1080}}}});
        }
        ReceiverConfig c3;
        from_json(cfg3, c3);
        Receiver rx3([](std::string&) { return createHeadlessPresenter(60.0); });
        rx3.setConfig(c3);
        // Settle first (the clock estimate and the buffer fill), then count from before the stall.
        std::this_thread::sleep_for(std::chrono::milliseconds(2000));
        json before = rx3.status();
        std::this_thread::sleep_for(std::chrono::milliseconds(3000));
        json s3 = rx3.status();
        auto late = [](const json& s, int d) { return s["displays"][d].value("late", 0); };
        int lateDuring = late(s3, 3) - late(before, 3);
        std::cout << "buffer: held " << s3.value("heldMs", 0.0) << " ms, gaps absorbed " << s3.value("gapsAbsorbed", 0) << ", display 4 late "
                  << lateDuring << ", freezes " << s3.value("freezesTotal", 0) << "\n";
        check(s3.value("bufferReady", false), "the buffer found the engine's clock");
        check(s3.value("heldMs", 0.0) > 180 && s3.value("heldMs", 0.0) < 300, "frames were held about the buffer's length");
        check(s3.value("gapsAbsorbed", 0) >= 1, "the 150 ms stall was absorbed by the buffer");
        check(lateDuring == 0, "the stalled display never fell behind (" + std::to_string(lateDuring) + " late)");
        check(s3.value("freezesTotal", 99) == 0, "no freezes");
        // Cross-PC sync check: each frame's show time on the engine's clock. With a 250 ms buffer
        // it's the frame's timecode + 250 ms, plus up to two refreshes (picked on the refresh after
        // it's due, on screen at the one after that) and the test network's jitter.
        std::vector<double> after;
        for (auto& p : s3.value("shownAtEngine", json::array()))
            after.push_back((p[1].get<int64_t>() - p[0].get<int64_t>() * 1000000 / 30) / 1000.0 - 250.0);
        std::sort(after.begin(), after.end());
        double med = after.empty() ? -99 : after[after.size() / 2];
        std::cout << "engine-clock show times: " << after.size() << " frames, median " << med << " ms after due\n";
        check(after.size() > 20 && med > -2 && med < 42, "frames' show times on the engine's clock are their due time (within two refreshes)");
    }
    std::cout << "inputs taken straight from the network:\n";
    ok = directSelfTest() && ok;
    // Identify: each display shows a still picture with its number instead of a stream.
    {
        IdentifyOptions o;
        o.width = 480, o.height = 270, o.big = "3", o.lines = {"rcv02", "SCREEN DISPLAY3  3840x2160"}, o.colour = 0xFF14532D;
        auto px = renderIdentify(o);
        auto at = [&](int x, int y) { return px[static_cast<size_t>(y) * 480 + x]; };
        size_t white = static_cast<size_t>(std::count(px.begin(), px.end(), 0xFFFFFFFFu));
        check(px.size() == 480u * 270u && at(0, 0) == 0xFFFFFFFF && at(479, 269) == 0xFFFFFFFF && at(240, 0) == 0xFFFFFFFF && at(0, 135) == 0xFFFFFFFF,
              "identify picture has a white frame along its edges");
        check(at(20, 20) == 0xFF14532D && white > px.size() / 20 && white < px.size() / 3, "and white text on its background colour");
        o.big = "8";
        check(renderIdentify(o) != px, "different numbers give different pictures");
        json cfg5 = {{"displays", json::array()}};
        for (int i = 1; i <= 3; ++i)
            cfg5["displays"].push_back({{"index", i}, {"stream", "identify"}, {"identify", {{"big", std::to_string(i)}, {"lines", {"TEST"}}}},
                                        {"window", {{"x", (i - 1) * 1920}, {"y", 0}, {"w", 1920}, {"h", 1080}}}});
        ReceiverConfig c5;
        from_json(cfg5, c5);
        Receiver rx5([](std::string&) { return createHeadlessPresenter(60.0); });
        rx5.setConfig(c5);
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        json s5 = rx5.status();
        auto d5 = s5.value("displays", json::array());
        bool all = d5.size() == 3;
        for (auto& d : d5) all = all && d.value("status", "") == "identify" && d.value("framesShown", 0) == 1 && d.value("width", 0) == 960 && d.value("height", 0) == 540;
        check(all, "identify: three displays each show their own still picture, uploaded once");
        check(s5.value("freezesTotal", 99) == 0, "and a still picture isn't counted as a freeze");
        // Back to streams: the same receiver carries on.
        json cfg6 = {{"displays", json::array({{{"index", 1}, {"stream", "synthetic"}, {"synthetic", {{"width", 64}, {"height", 36}}},
                                                 {"window", {{"x", 0}, {"y", 0}, {"w", 1920}, {"h", 1080}}}}})}};
        ReceiverConfig c6;
        from_json(cfg6, c6);
        rx5.setConfig(c6);
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        json s6 = rx5.status();
        check(s6["displays"].size() == 1 && s6["displays"][0].value("framesShown", 0) > 30, "after identify the display plays its stream again");
        // A screen switched off: black, while the other one keeps playing.
        IdentifyOptions off;
        off.width = off.height = 64;
        off.colour = 0xFF000000;
        off.plain = true;
        auto dark = renderIdentify(off);
        check(std::all_of(dark.begin(), dark.end(), [](uint32_t p) { return p == 0xFF000000; }), "a switched-off screen's picture is all black: no frame, no text");
        json cfg7 = cfg6;
        cfg7["displays"].push_back({{"index", 2}, {"stream", "blank"}, {"window", {{"x", 1920}, {"y", 0}, {"w", 1920}, {"h", 1080}}}});
        ReceiverConfig c7;
        from_json(cfg7, c7);
        rx5.setConfig(c7);
        std::this_thread::sleep_for(std::chrono::milliseconds(2500));
        json s7 = rx5.status();
        bool two = s7["displays"].size() == 2;
        check(two && s7["displays"][1].value("status", "") == "blank" && s7["displays"][1].value("framesShown", 0) == 1, "switching a screen off: it shows black, uploaded once");
        check(two && s7["displays"][0].value("framesShown", 0) > 30, "and the PC's other screen keeps playing");
        check(s7.value("freezesTotal", 99) == 0, "a switched-off screen isn't counted as a freeze");
        rx5.setConfig(c6);
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        check(rx5.status()["displays"].size() == 1, "switched back on, it's a stream again");
    }
    std::cout << (ok ? "SELF-TEST PASSED" : "SELF-TEST FAILED") << "\n";
    return ok ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    // Windows wakes sleeping threads every 15.6 ms by default: too coarse for 60 Hz timing.
    timeBeginPeriod(1);
#endif
    std::string host = "127.0.0.1", configFile;
    int port = 8095;
    bool headless = false, software = std::getenv("MOSAIC_SOFTWARE_GPU") != nullptr;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--port") port = std::stoi(next());
        else if (a == "--host") host = next();
        else if (a == "--config") configFile = next();
        else if (a == "--headless") headless = true;
        else if (a == "--software-gpu") software = true;
        else if (a == "--direct-self-test") return directSelfTest() ? 0 : 1;
        else if (a == "--self-test") return selfTest(i + 1 < argc && argv[i + 1][0] != '-' ? std::stod(next()) : 5.0);
        else {
            std::cout << "usage: mosaic_receiver [--port N] [--host ADDR] [--config FILE] [--headless] [--software-gpu] | --self-test [SECONDS]\n";
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    Receiver rx([headless, software](std::string& error) -> std::unique_ptr<Presenter> {
        if (headless) return createHeadlessPresenter();
        auto p = createD3D11Presenter(software, error);
        if (!p) {
            std::cerr << "[receiver] " << error << "; running headless\n";
            return createHeadlessPresenter();
        }
        return p;
    });
    if (!configFile.empty()) {
        try {
            std::ifstream in(configFile);
            ReceiverConfig c;
            from_json(json::parse(in), c);
            rx.setConfig(c);
        } catch (const std::exception& e) {
            std::cerr << "[receiver] cannot read " << configFile << ": " << e.what() << "\n";
        }
    }

    // Local control: the dashboard puts the displays here and reads the status back.
    httplib::Server http;
    auto sendJson = [](httplib::Response& res, const json& j, int code = 200) {
        res.status = code;
        res.set_content(j.dump(), "application/json");
    };
    http.Get("/health", [&](const httplib::Request&, httplib::Response& res) { sendJson(res, {{"ok", true}}); });
    http.Get("/status", [&](const httplib::Request&, httplib::Response& res) { sendJson(res, rx.status()); });
    http.Get("/config", [&](const httplib::Request&, httplib::Response& res) { sendJson(res, to_json(rx.config())); });
    http.Put("/config", [&](const httplib::Request& req, httplib::Response& res) {
        try {
            ReceiverConfig c;
            from_json(json::parse(req.body), c);
            rx.setConfig(c);
            sendJson(res, to_json(c));
        } catch (const std::exception& e) {
            sendJson(res, {{"error", std::string("bad config: ") + e.what()}}, 400);
        }
    });
    std::thread server([&] {
        if (!http.listen(host, port)) {
            std::cerr << "[receiver] cannot listen on " << host << ":" << port << "\n";
            g_quit = true;
        }
    });
    std::cerr << "[receiver] control on http://" << host << ":" << port << "\n";
    while (!g_quit) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    http.stop();
    server.join();
    return 0;
}
