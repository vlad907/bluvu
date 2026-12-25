// `mosaic_engine --direct-self-test`: which screens a receiving PC can fill straight from the NDI
// streams, and where each stream goes on them (core/direct_view.hpp).
#include <cmath>
#include <iostream>

#include "core/direct_view.hpp"

namespace mosaic {

int directViewSelfTest() {
    int failed = 0;
    auto check = [&](bool ok, const std::string& what) {
        std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
        if (!ok) ++failed;
    };
    auto near = [](double a, double b) { return std::fabs(a - b) < 1e-6; };
    auto box = [&](const DirectLayer& d, double x, double y, double w, double h, double cx, double cy, double cw, double ch) {
        return near(d.x, x) && near(d.y, y) && near(d.w, w) && near(d.h, h) && near(d.cx, cx) && near(d.cy, cy) && near(d.cw, cw) && near(d.ch, ch);
    };
    auto stream = [](const std::string& name, Rect r) {
        SourceConfig s;
        s.id = s.name = name;
        s.type = SourceType::Ndi;
        s.ndiName = "BOX (" + name + ")";
        s.rect = r;
        return s;
    };
    auto hd = [](const std::string&) { return std::pair<int, int>{1920, 1080}; };
    auto unknown = [](const std::string&) { return std::pair<int, int>{0, 0}; };

    // As at the bar: a video under everything, and a 2 x 2 at (2000, 500) that one stream fills.
    Layout l;
    l.canvas.width = 7260;
    l.canvas.height = 3192;
    SourceConfig video;
    video.id = video.name = "Earth";
    video.type = SourceType::Video;
    video.rect = {0, 0, 7260, 3192};
    OutputConfig o;
    o.id = "out-1";
    o.width = 3840, o.height = 2160;
    o.crop = {2000, 500, 1920, 1080};
    l.sources = {video, stream("APPLE1", {2000, 500, 1920, 1080})};
    l.outputs = {o};
    auto cell = [&](int i, const std::function<std::pair<int, int>(const std::string&)>& size) { return directView(l, o, (i % 2) * 0.5, (i / 2) * 0.5, 0.5, 0.5, size); };
    bool quarters = true;
    for (int i = 0; i < 4; ++i) {
        auto v = cell(i, unknown);
        quarters = quarters && v.layers.size() == 1 && box(v.layers[0], 0, 0, 1, 1, (i % 2) * 0.5, (i / 2) * 0.5, 0.5, 0.5);
    }
    check(quarters, "one stream across a 2 x 2: each screen takes its quarter, the video hidden under it doesn't matter");

    l.sources[1].rect.w = 1900;
    check(cell(0, hd).layers.size() == 1 && cell(1, hd).layers.empty() && cell(1, hd).why.find("Earth") != std::string::npos,
          "where the video shows beside the stream, the server's picture is needed: " + cell(1, hd).why);
    l.sources[1].rect = {2000, 500, 1919, 1080};
    check(cell(1, hd).layers.size() == 1, "a gap of one pixel isn't a reason");

    // Four streams, one per screen, and with a bezel gap between the cells.
    l.sources = {video, stream("A", {2000, 500, 960, 540}), stream("B", {2960, 500, 960, 540}), stream("C", {2000, 1040, 960, 540}), stream("D", {2960, 1040, 960, 540})};
    auto d = cell(3, unknown);
    check(d.layers.size() == 1 && d.layers[0].ndiName == "BOX (D)" && box(d.layers[0], 0, 0, 1, 1, 0, 0, 1, 1), "four streams: each screen takes only its own, whole");
    d = directView(l, o, 0, 0, 0.45, 0.45, unknown);
    check(d.layers.size() == 1 && box(d.layers[0], 0, 0, 1, 1, 0, 0, 0.9, 0.9), "with a bezel gap, the part behind the bezel is left out");
    d = directView(l, o, 0, 0, 1, 1, unknown);
    check(d.layers.size() == 4 && d.layers[0].ndiName == "BOX (A)" && box(d.layers[3], 0.5, 0.5, 0.5, 0.5, 0, 0, 1, 1), "one screen showing all four gets four layers");

    // A small picture over a big one: in drawing order, the big one uncut.
    l.sources = {stream("BIG", {2000, 500, 1920, 1080}), stream("SMALL", {2100, 600, 480, 270})};
    d = cell(0, unknown);
    check(d.layers.size() == 2 && d.layers[0].ndiName == "BOX (BIG)" && d.layers[1].ndiName == "BOX (SMALL)" && near(d.layers[1].x, 100.0 / 960) && near(d.layers[1].w, 0.5),
          "a picture in a picture keeps its order and place");
    l.sources = {stream("LEFT", {1000, 500, 1920, 1080}), stream("RIGHT", {2920, 500, 1920, 1080})};
    d = directView(l, o, 0, 0, 1, 1, unknown);
    check(d.layers.size() == 2 && box(d.layers[1], 920.0 / 1920, 0, 1000.0 / 1920, 1, 0, 0, 1000.0 / 1920, 1) && box(d.layers[0], 0, 0, 920.0 / 1920, 1, 1000.0 / 1920, 0, 920.0 / 1920, 1),
          "streams running off the screen are cut where it ends");

    // Shapes: a portrait stream fitted (bars) and filled (cut), and a crop in the stream's pixels.
    auto portrait = [](const std::string&) { return std::pair<int, int>{1080, 1920}; };
    l.sources = {video, stream("TALL", {2000, 500, 1920, 1080})};
    l.sources[1].fit = ScaleMode::Fit;
    check(directView(l, o, 0, 0, 1, 1, unknown).why.find("size") != std::string::npos, "fitting a stream needs its size: waits until it's known");
    d = directView(l, o, 0, 0, 1, 1, portrait);
    check(d.layers.size() == 1 && near(d.layers[0].w, 607.5 / 1920) && near(d.layers[0].x, (1 - 607.5 / 1920) / 2) && near(d.layers[0].h, 1), "fitted: all of it, bars left and right");
    l.sources[1].fit = ScaleMode::Fill;
    d = directView(l, o, 0, 0, 1, 1, portrait);
    check(d.layers.size() == 1 && box(d.layers[0], 0, 0, 1, 1, 0, (1 - 607.5 / 1920) / 2, 1, 607.5 / 1920), "filled: the middle of it, edge to edge");
    l.sources[1].fit = ScaleMode::Stretch;
    l.sources[1].crop = {480, 270, 960, 540};
    d = directView(l, o, 0, 0, 0.5, 1, hd);
    check(d.layers.size() == 1 && box(d.layers[0], 0, 0, 1, 1, 0.25, 0.25, 0.25, 0.5), "a cropped stream");
    l.sources = {stream("UNDER", {2000, 500, 1920, 1080}), stream("TALL", {2000, 500, 1000, 1080})};
    l.sources[1].fit = ScaleMode::Fit;
    check(directView(l, o, 0, 0, 1, 1, portrait).layers.empty(), "bars over another stream: the server's picture");

    // Everything the receiver can't draw as the engine does.
    l.sources = {stream("A", {2000, 500, 1920, 1080})};
    auto why = [&](auto change) {
        Layout m = l;
        OutputConfig p = o;
        change(m, p);
        auto v = directView(m, p, 0, 0, 1, 1, hd);
        return v.layers.empty() && !v.why.empty();
    };
    check(!why([](Layout&, OutputConfig&) {}) && why([](Layout&, OutputConfig& p) { p.rotation = 90; }) && why([](Layout&, OutputConfig& p) { p.angle = 3; }) &&
              why([](Layout&, OutputConfig& p) { p.color.gamma = 1.2f; }) && why([](Layout&, OutputConfig& p) { p.enabled = false; }) &&
              why([](Layout& m, OutputConfig&) { m.sources[0].opacity = 0.5f; }) && why([](Layout& m, OutputConfig&) { m.sources[0].title = true; }) &&
              why([](Layout& m, OutputConfig&) { m.sources[0].enabled = false; }) &&
              why([](Layout& m, OutputConfig&) { m.sources[0].rect.w = 1000, m.canvas.background = {0.2f, 0, 0, 1}; }),
          "turned, tilted, colour corrected, see-through, tagged, off, on a coloured background: all left to the server");

    // A tilted screen that is a group of its own takes its stream upright from the server, so it can here too.
    OutputConfig tilted = o;
    tilted.angle = 12;
    tilted.group = "tilted";
    WallConfig g;
    g.id = "tilted", g.output = o.id, g.arrangement = "full", g.x = 2000, g.y = 500, g.areaWidth = 1920, g.areaHeight = 1080, g.fit = ScaleMode::Stretch;
    l.outputs = {tilted};
    l.walls = {g};
    l.sources[0].group = "tilted", l.sources[0].slot = 1;
    d = directView(l, tilted, 0, 0, 1, 1, unknown);
    check(d.layers.size() == 1 && box(d.layers[0], 0, 0, 1, 1, 0, 0, 1, 1), "a tilted screen with one stream of its own: that stream, upright");

    std::cout << (failed ? "FAILED" : "all passed") << "\n";
    return failed ? 1 : 0;
}

}  // namespace mosaic
