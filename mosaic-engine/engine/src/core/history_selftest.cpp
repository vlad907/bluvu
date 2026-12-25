// `mosaic_engine --history-self-test`: the events the history derives from successive snapshots
// (core/history.hpp), and that they come back from disk.
#include <filesystem>
#include <iostream>

#include "core/history.hpp"

using nlohmann::json;

namespace mosaic {

int historySelfTest() {
    int failed = 0;
    auto check = [&](bool ok, const char* what) {
        std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
        if (!ok) ++failed;
    };
    auto has = [](const std::vector<json>& events, const char* kind, const char* text) {
        for (auto& e : events)
            if (e.value("kind", "") == kind && e.value("text", "").find(text) != std::string::npos) return true;
        return false;
    };
    auto snap = [](double t) {
        json input = {{"name", "BOX1"}, {"signal", "ok"}, {"w", 1920}, {"h", 1080}, {"fps", 60.0}, {"dropped", 0}};
        json ndiOut = {{"id", "out-1"}, {"name", "Centre"}, {"kind", "ndi"}, {"fps", 30.0}, {"conn", 2}, {"dropped", 0}};
        json screen = {{"id", "out-2"}, {"name", "Ultrawide"}, {"kind", "display"}, {"fps", 60.0}, {"open", true}, {"error", ""}};
        json canvas = {{"id", "canvas-1"}, {"name", "inside bar"}, {"up", 600.0 + t}, {"fps", 30.0}, {"target", 30.0}, {"restarts", 0}, {"error", ""}, {"syncMs", 1.0}};
        canvas["outputs"] = json::array({ndiOut, screen});
        json freeze = {{"at", "2026-11-30 10:00:00.000"}, {"cause", "wait"}, {"detail", "window 3's screen didn't take a new picture for 90 ms"}, {"ms", 90.0}};
        json pc = {{"host", "rcv00"}, {"name", "rcv00"}, {"online", true}, {"version", "aaa"}, {"spreadMs", 0.1}, {"gpuTempC", 50.0}};
        pc["freezes"] = json::array({freeze});
        json s = {{"t", t}};
        s["cpu"] = {{"machine", 40}, {"engine", 30}};
        s["inputs"] = json::array({input});
        s["canvases"] = json::array({canvas});
        s["receivers"] = json::array({pc});
        return s;
    };

    HistoryState st;
    json a = snap(0);
    auto e = deriveEvents(nullptr, a, st);
    check(e.size() == 1 && has(e, "freeze", "window 3"), "the first snapshot records the freezes a receiver already has, and nothing else");
    e = deriveEvents(a, snap(5), st);
    check(e.empty(), "nothing changed: no events");

    json b = snap(10);
    b["inputs"][0]["signal"] = "lost";
    e = deriveEvents(a, b, st);
    check(e.size() == 1 && has(e, "input", "BOX1 lost its signal"), "an input losing its signal");
    json c = snap(15);
    c["inputs"][0]["w"] = 1280, c["inputs"][0]["h"] = 720;
    e = deriveEvents(b, c, st);
    check(has(e, "input", "BOX1 has its signal back") && has(e, "input", "changed from 1920x1080 to 1280x720"), "the signal back, at another resolution");
    json d = snap(20);
    d["inputs"][0]["dropped"] = 7;
    e = deriveEvents(a, d, st);
    check(e.size() == 1 && has(e, "input", "7 frames dropped"), "frames dropped on the way in");

    // An input delivering fewer frames than it says it sends.
    {
        InputRate rate;
        check(rate.add("canvas-1:source-3", 0, 1000) < 0 && rate.add("canvas-1:source-3", 10, 1540) < 0, "an input's delivered rate waits for 20 seconds of counting");
        double got = rate.add("canvas-1:source-3", 30, 2620);
        check(got > 53.9 && got < 54.1, "then it is the frames counted over the time, 54 a second here");
        for (int t = 35; t <= 120; t += 5) got = rate.add("canvas-1:source-3", t, 2620 + (t - 30) * 60);
        check(got > 59.9 && got < 60.1, "and only the last minute counts");
        check(rate.add("canvas-2:source-3", 125, 50) < 0, "the count starts over when it comes from another canvas");
        check(rate.add("canvas-2:source-3", 150, 20) < 0, "or when the count itself starts over");

        HistoryState in;
        auto with = [&](double t, double delivered, const char* signal = "ok") {
            json s = snap(t);
            s["inputs"][0]["sent"] = 59.94, s["inputs"][0]["signal"] = signal;
            if (delivered >= 0) s["inputs"][0]["got"] = delivered;
            return s;
        };
        json i0 = with(0, 59.9);
        deriveEvents(nullptr, i0, in);
        json i1 = with(5, 58.0);
        check(deriveEvents(i0, i1, in).empty(), "an input a little under its rate is not an event");
        json i2 = with(10, 53.9);
        auto ev = deriveEvents(i1, i2, in);
        check(ev.size() == 1 && has(ev, "input", "BOX1 is delivering 53.9 of 60 frames a second"), "an input delivering too few frames is one event");
        json i3 = with(15, 50.8);
        check(deriveEvents(i2, i3, in).empty(), "still short: no more events");
        json i4 = with(20, 58.2);
        check(deriveEvents(i3, i4, in).empty(), "nor while it is only part of the way back");
        json i5 = with(310, 59.8);
        ev = deriveEvents(i4, i5, in);
        check(ev.size() == 1 && has(ev, "input", "BOX1 is back to delivering 59.8 frames a second after 5 min (lowest 50.8)"), "and one when it's over, with how long and how low");
        json i6 = with(320, -1);
        check(deriveEvents(i5, i6, in).empty(), "an input with no count yet says nothing");
        json i7 = with(330, 40.0), i8 = with(335, 0.0, "lost");
        deriveEvents(i6, i7, in);
        ev = deriveEvents(i7, i8, in);
        check(ev.size() == 1 && has(ev, "input", "lost its signal"), "losing its signal is its own event, not a second one about its rate");
        json i9 = with(340, 59.9);
        ev = deriveEvents(i8, i9, in);
        check(ev.size() == 1 && has(ev, "input", "has its signal back"), "and the signal coming back isn't 'back to delivering'");
    }

    {
        DrawWatch w;
        check(w.add(100, 500, 10) == 0 && w.add(105, 800, 15) == 0, "a canvas that draws has been still for no time");
        check(w.add(110, 800, 20) == 5 && w.add(140, 800, 50) == 35, "one whose count stands still: for how long");
        check(w.add(145, 3, 2) == 0, "a canvas that started again starts over");
        check(w.add(150, 3, 7) == 5 && w.add(155, 9, 12) == 0, "and drawing again ends it");
    }

    json slow = snap(30);
    slow["canvases"][0]["fps"] = 21.0;
    e = deriveEvents(a, slow, st);
    check(e.size() == 1 && has(e, "canvas", "rendering 21.0 of 30 fps"), "a canvas falling behind is one event");
    json slower = snap(35);
    slower["canvases"][0]["fps"] = 17.0;
    e = deriveEvents(slow, slower, st);
    check(e.empty(), "still behind: no more events");
    e = deriveEvents(slower, snap(60), st);
    check(e.size() == 1 && has(e, "canvas", "back at 30.0 fps after 30 s (lowest 17.0)"), "and one when it's over, with how long and how low");
    json starting = snap(70);
    starting["canvases"][0]["up"] = 4.0, starting["canvases"][0]["fps"] = 3.0;
    e = deriveEvents(a, starting, st);
    check(e.size() == 1 && has(e, "canvas", "inside bar started again"), "a canvas that started again is said once, and its first seconds aren't 'behind'");

    json out = snap(80);
    out["canvases"][0]["outputs"][0]["dropped"] = 12, out["canvases"][0]["outputs"][0]["conn"] = 1;
    out["canvases"][0]["outputs"][1]["open"] = false, out["canvases"][0]["outputs"][1]["error"] = "its monitor is off";
    e = deriveEvents(a, out, st);
    check(has(e, "output", "12 frames not sent (Centre)") && has(e, "output", "a receiver stopped taking Centre") && has(e, "display", "Ultrawide closed: its monitor is off"),
          "frames not sent, a receiver leaving a stream, a screen closing");

    json pc = snap(90);
    json gap = {{"at", "2026-11-30 10:05:00.000"}, {"cause", "network"}, {"detail", "no frames from MEDIA-SERVER for 400 ms"}, {"ms", 400.0}};
    pc["receivers"][0]["freezes"] = json::array({gap, a["receivers"][0]["freezes"][0]});
    pc["receivers"][0]["spreadMs"] = 15.8, pc["receivers"][0]["gpuTempC"] = 88.0, pc["canvases"][0]["syncMs"] = 20.0, pc["cpu"]["machine"] = 97;
    e = deriveEvents(a, pc, st);
    check(e.size() == 5 && has(e, "freeze", "no frames from MEDIA-SERVER") && has(e, "sync", "rcv00's screens show the same frame 15.8 ms apart") &&
              has(e, "receiver", "GPU is at 88") && has(e, "sync", "receiving PCs show the same frame 20.0 ms apart") && has(e, "server", "CPU is at 97"),
          "a new freeze (not the old one again), screens apart, a hot GPU, PCs apart, a busy CPU");
    e = deriveEvents(pc, pc, st);
    check(e.empty(), "those conditions staying on: no more events");
    e = deriveEvents(pc, snap(100), st);
    check(e.size() == 4 && has(e, "sync", "back within") && has(e, "receiver", "back down") && has(e, "server", "back to 40"), "and one each when they're over");
    json off = snap(110);
    off["receivers"][0]["online"] = false;
    e = deriveEvents(a, off, st);
    check(e.size() == 1 && has(e, "receiver", "rcv00 went offline"), "a receiving PC going offline");
    json updated = snap(120);
    updated["receivers"][0]["version"] = "bbb";
    e = deriveEvents(off, updated, st);
    check(has(e, "receiver", "back online") && has(e, "receiver", "from version aaa to bbb"), "back online, on another version");

    // Every screen on its own stream?
    {
        HistoryState sc;
        auto with = [&](double t, int conn, const char* wrong, int reconnects) {
            json j = snap(t);
            j["receivers"][0].erase("freezes");
            j["canvases"][0]["outputs"][0]["conn"] = conn;
            j["receivers"][0]["shows"] = json::array({{{"index", 4}, {"canvas", "canvas-1"}, {"output", "out-1"}, {"name", "Centre"}, {"wrong", wrong}, {"checked", true}, {"reconnects", reconnects}, {"playing", true}}});
            return j;
        };
        json s0 = with(1000, 2, "", 0), s1 = with(1050, 2, "", 0);
        check(deriveEvents(nullptr, s0, sc).empty(), "screens: nothing said right after the start");
        auto ev = deriveEvents(s0, s1, sc);
        check(ev.size() == 1 && has(ev, "check", "all 1 screens are on their own stream"), "screens: all right is said once the PCs are back");
        json w1 = with(1055, 2, "Inside_Bar_11", 1);
        ev = deriveEvents(s1, w1, sc);
        check(ev.size() == 2 && has(ev, "check", "connected again") && has(ev, "check", "Centre is showing Inside_Bar_11 instead"), "screens: another screen's stream is named, though the connections look right");
        check(deriveEvents(w1, with(1060, 2, "Inside_Bar_11", 1), sc).empty(), "screens: and said once");
        json gone = with(1062, 2, "", 1);
        gone["receivers"][0]["online"] = false;
        gone["receivers"][0].erase("shows");
        ev = deriveEvents(w1, gone, sc);
        check(!has(ev, "check", "no longer"), "screens: a PC going away isn't taken for fixed");
        ev = deriveEvents(w1, with(1065, 2, "", 1), sc);
        check(ev.size() == 1 && has(ev, "check", "no longer showing another"), "screens: and when it's over");
        json n0 = with(1070, 0, "", 1), n1 = with(1080, 0, "", 1), n2 = with(1091, 0, "", 1);
        ev = deriveEvents(n0, n0, sc);
        auto ev1 = deriveEvents(n0, n1, sc), ev2 = deriveEvents(n1, n2, sc), ev3 = deriveEvents(n2, with(1100, 0, "", 1), sc);
        check(!has(ev, "check", "") && ev1.empty() && ev2.size() == 1 && has(ev2, "check", "nothing is connected to Centre, though rcv00") && ev3.empty(),
              "screens: an output nobody is connected to, after 20 s, once");
        json idle = with(1200, 0, "", 1);
        idle["receivers"][0].erase("shows");
        deriveEvents(n2, idle, sc);
        ev = deriveEvents(idle, [&] { json x = idle; x["t"] = 1300; return x; }(), sc);
        check(ev.empty(), "screens: a PC stopped for remote support isn't a warning");
        auto direct = [&](double t, bool on, const char* note) {
            json j = with(t, 0, "", 1);
            j["receivers"][0]["shows"][0]["direct"] = on, j["receivers"][0]["shows"][0]["directNote"] = note;
            return j;
        };
        HistoryState sd;
        deriveEvents(nullptr, with(1395, 2, "", 1), sd);
        ev = deriveEvents(with(1395, 2, "", 1), direct(1400, true, ""), sd);
        check(has(ev, "receiver", "rcv00 takes its inputs straight from the network now"), "screens: a PC taking its inputs itself is said");
        check(deriveEvents(direct(1400, true, ""), direct(1450, true, ""), sd).size() <= 1 && !has(deriveEvents(direct(1450, true, ""), direct(1480, true, ""), sd), "check", "nothing is connected"),
              "screens: and that nothing takes its output then is no warning");
        ev = deriveEvents(direct(1480, true, ""), direct(1485, false, "BOX1 stopped arriving here"), sd);
        check(has(ev, "receiver", "rcv00 shows the media server's picture again: BOX1 stopped"), "screens: going back to the engine's picture, and why");
        HistoryState late;
        json bad = with(2000, 0, "", 0);
        deriveEvents(nullptr, bad, late);
        ev = deriveEvents(bad, with(2121, 0, "", 0), late);
        check(has(ev, "check", "after the start, these screens are not on their own stream: Centre (rcv00)"), "screens: which ones are wrong after the start");
    }

    // The network: a flood of traffic meant for everyone, and an adapter discarding packets, on
    // the media server and on a receiving PC; each said once when it starts and once when it's over.
    {
        HistoryState ns;
        auto quiet = [&](double t) {
            json j = snap(t);
            j["net"] = {{"adapter", "Ethernet"}, {"inMbps", 120.0}, {"outMbps", 1000.0}, {"mcastMbps", 1.5}, {"bcastMbps", 0.2}, {"nonUnicastPps", 300}, {"discards", 0}, {"errors", 0}};
            j["receivers"][0]["net"] = {{"adapter", "Ethernet"}, {"inMbps", 400.0}, {"outMbps", 1.0}, {"mcastMbps", 0.5}, {"bcastMbps", 0.1}, {"nonUnicastPps", 100}, {"discards", 0}, {"errors", 0}};
            return j;
        };
        json q0 = quiet(2000), flood = quiet(2005), still = quiet(2010), over = quiet(2015);
        flood["net"]["mcastMbps"] = 58.0, flood["net"]["bcastMbps"] = 2.0;
        flood["receivers"][0]["net"]["mcastMbps"] = 87.0;
        flood["receivers"][0]["net"]["discards"] = 400;
        still["net"]["mcastMbps"] = 55.0;
        still["receivers"][0]["net"]["mcastMbps"] = 80.0;
        still["receivers"][0]["net"]["discards"] = 350;
        deriveEvents(json(), q0, ns);  // the first snapshot: its freeze is new
        check(deriveEvents(q0, quiet(2001), ns).empty(), "a quiet network is no event");
        auto on = deriveEvents(q0, flood, ns);
        check(has(on, "network", "the media server is being sent 60 Mbit of traffic meant for everyone (multicast 58, broadcast 2)"), "a flood reaching the media server is an event");
        check(has(on, "network", "rcv00 is being sent 87 Mbit") && has(on, "network", "rcv00's network adapter discarded 400 packets"), "and so are a flood and discarded packets on a receiving PC");
        check(deriveEvents(flood, still, ns).empty(), "while it lasts, it isn't said again");
        auto off = deriveEvents(still, over, ns);
        check(has(off, "network", "the media server: traffic meant for everyone is back down to 2 Mbit") && has(off, "network", "rcv00's network adapter is no longer discarding"), "and its end is an event");
        json none = snap(2020);
        check(deriveEvents(over, none, ns).empty(), "a machine that reports no network figures is no event");
    }

    // Graphics cards. One holding its target temperature is nudged now and then: no event. One
    // slowed down much of the time, or by its own hardware, is: said once, and once when over.
    // And "hot" goes by the card's own limit where it gives one.
    {
        HistoryState hs;
        auto cool = [&](double t) {
            json j = snap(t);
            j["gpus"] = json::array({{{"index", 0}, {"name", "Quadro P4000"}, {"tempC", 70.0}, {"throttledPct", 0.0}, {"throttle", json::array()}},
                                     {{"index", 1}, {"name", "Quadro P4000"}, {"tempC", 72.0}, {"throttledPct", 0.0}, {"throttle", json::array()}}});
            j["receivers"][0]["gpuThrottledPct"] = 0.0, j["receivers"][0]["gpuThrottle"] = json::array();
            j["receivers"][0]["gpuTempLimitC"] = 94.0, j["receivers"][0]["gpuTempTargetC"] = 86.0;
            return j;
        };
        json c0 = cool(3000), target = cool(3003), hot = cool(3005), still = cool(3010), over = cool(3015);
        // A card with a 94 °C limit sitting at its 86 °C target, nudged in 0.3 % of the time.
        target["receivers"][0]["gpuTempC"] = 86.0, target["receivers"][0]["gpuThrottledPct"] = 0.3, target["receivers"][0]["gpuThrottle"] = json::array({"thermal (driver)"});
        deriveEvents(json(), c0, hs);
        check(deriveEvents(c0, cool(3001), hs).empty(), "cards that aren't slowed down are no event");
        check(deriveEvents(c0, target, hs).empty(), "a card holding its target temperature, well under its limit, is no event");
        hot["gpus"][1]["tempC"] = 84.0, hot["gpus"][1]["throttledPct"] = 0.2, hot["gpus"][1]["throttle"] = json::array({"thermal (hardware)"});
        hot["receivers"][0]["gpuTempC"] = 87.0, hot["receivers"][0]["gpuThrottledPct"] = 12.5, hot["receivers"][0]["gpuThrottle"] = json::array({"thermal (driver)"});
        auto on = deriveEvents(target, hot, hs);
        check(on.size() == 2 && has(on, "heat", "the media server's Quadro P4000 (card 1) was slowed down for 0.2 % of the last ten minutes (thermal (hardware)), at 84 °C") &&
                  has(on, "heat", "rcv00's graphics card was slowed down for 12.5 % of the last ten minutes (thermal (driver)), at 87 °C (it aims to hold 86 °C)"),
              "a card slowed down much of the time, or by its own hardware, is an event");
        still["gpus"][1] = hot["gpus"][1], still["receivers"][0] = hot["receivers"][0];
        still["receivers"][0]["gpuThrottledPct"] = 3.0;
        still["gpus"][0]["throttledPct"] = 100.0, still["gpus"][0]["throttle"] = json::array({"power cap"});
        auto more = deriveEvents(hot, still, hs);
        check(more.size() == 1 && has(more, "heat", "(card 0) was slowed down for 100.0 % of the last ten minutes (power cap), at 70 °C"), "while it lasts it isn't said again; another card and another reason are");
        over["gpus"][0] = still["gpus"][0];
        auto off = deriveEvents(still, over, hs);
        check(off.size() == 2 && has(off, "heat", "(card 1) is no longer being slowed down") && has(off, "heat", "rcv00's graphics card is no longer being slowed down"), "and its end is an event");
        json old = snap(3020);
        old["gpus"] = over["gpus"];
        check(deriveEvents(over, old, hs).empty(), "a PC whose dashboard doesn't report it is no event");
        json burning = cool(3025);
        burning["gpus"][0] = over["gpus"][0], burning["gpus"][1]["tempC"] = 88.0, burning["receivers"][0]["gpuTempC"] = 88.0;
        auto b1 = deriveEvents(old, burning, hs);
        check(b1.size() == 1 && has(b1, "heat", "the media server's Quadro P4000 (card 1) is at 88 °C"), "with no limit given, 85 °C is hot; a card with a 94 °C limit isn't hot at 88");
        json near = burning;
        near["t"] = 3030, near["receivers"][0]["gpuTempC"] = 92.0;
        check(has(deriveEvents(burning, near, hs), "receiver", "rcv00's GPU is at 92 °C, close to its limit of 94 °C"), "and is hot within 3 °C of its own limit");
    }

    // On disk: written, read back, filtered; and a freeze isn't written again after a restart.
    auto dir = std::filesystem::temp_directory_path() / "mosaic-history-selftest";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    {
        History h(dir);
        h.event("server", "media server", "the engine started", 1796100000);
        h.sample(snap(1796100005));
        json lostNow = snap(1796100010);
        lostNow["inputs"][0]["signal"] = "lost";
        h.sample(lostNow);
        json r = h.read("events", "", 100, "");
        check(r["lines"].size() == 3 && r["lines"][2].value("text", "") == "BOX1 lost its signal" && !r.value("day", "").empty(), "events are written and read back in order");
        check(h.read("events", "", 100, "box1")["lines"].size() == 1, "and can be searched");
        check(h.read("events", "", 1, "")["lines"].size() == 1 && h.read("vitals", "", 100, "")["lines"].size() == 1, "the last lines only; vitals every sixth snapshot");
        check(h.read("events", "../x", 100, "")["lines"].empty(), "a day that isn't one reads nothing");
    }
    {
        History again(dir);
        again.sample(snap(1796100020));
        check(again.read("events", "", 100, "freeze")["lines"].size() == 1, "after a restart, a freeze already written isn't written again");
    }
    std::filesystem::remove_all(dir, ec);

    std::cout << (failed ? "FAILED\n" : "all passed\n");
    return failed ? 1 : 0;
}

}  // namespace mosaic
