#include "core/direct_view.hpp"

#include <algorithm>
#include <cmath>

namespace mosaic {

namespace {

struct Box {
    double x = 0, y = 0, w = 0, h = 0;
    double area() const { return std::max(0.0, w) * std::max(0.0, h); }
};

Box overlap(const Box& a, const Box& b) {
    double x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
    return {x0, y0, std::min(a.x + a.w, b.x + b.w) - x0, std::min(a.y + a.h, b.y + b.h) - y0};
}

// What is left of `open` once `b` covers part of it.
std::vector<Box> without(const std::vector<Box>& open, const Box& b) {
    std::vector<Box> out;
    for (auto& a : open) {
        Box c = overlap(a, b);
        if (c.w <= 0 || c.h <= 0) {
            out.push_back(a);
            continue;
        }
        for (Box piece : {Box{a.x, a.y, a.w, c.y - a.y}, Box{a.x, c.y + c.h, a.w, a.y + a.h - c.y - c.h}, Box{a.x, c.y, c.x - a.x, c.h},
                          Box{c.x + c.w, c.y, a.x + a.w - c.x - c.w, c.h}})
            if (piece.w > 0 && piece.h > 0) out.push_back(piece);
    }
    return out;
}

double areaIn(const std::vector<Box>& open, const Box& b) {
    double sum = 0;
    for (auto& a : open) {
        Box c = overlap(a, b);
        if (c.w > 0 && c.h > 0) sum += c.area();
    }
    return sum;
}

const char* kindOf(SourceType t) {
    switch (t) {
        case SourceType::Video: return "a video";
        case SourceType::Image: return "an image";
        case SourceType::Capture: return "a capture card";
        case SourceType::Solid: return "a colour";
        case SourceType::TestPattern: return "the test pattern";
        case SourceType::Ndi: break;
    }
    return "a stream";
}

}  // namespace

DirectView directView(const Layout& l, const OutputConfig& o, double x, double y, double w, double h,
                      const std::function<std::pair<int, int>(const std::string&)>& sizeOf) {
    auto no = [](std::string why) { return DirectView{{}, std::move(why)}; };
    if (!o.enabled) return no("its output is switched off");
    if (o.source != "canvas") return no("its output sends one source, not the canvas");
    if (o.rotation != 0) return no("its picture is turned by the server");
    if (!o.color.neutral()) return no("its colours are corrected by the server");
    if (o.width <= 0 || o.height <= 0) return no("its output has no size");

    // The area the screen shows, and the sources drawn there from the top down. An output that is a
    // group of its own showing one stream takes that stream whole, upright, whatever its place on
    // the canvas (outputGroupStream): measured in the output's pixels then, else the canvas's.
    std::vector<SourceConfig> top;
    Box view;
    ScaleMode groupFit = ScaleMode::Stretch;
    if (const SourceConfig* one = outputGroupStream(l, o, &groupFit)) {
        view = {x * o.width, y * o.height, w * o.width, h * o.height};
        top.push_back(*one);
        top.back().rect = {0, 0, o.width, o.height};
        top.back().fit = groupFit;
    } else {
        if (std::fabs(o.angle) > 0.001f) return no("its screen is tilted on the canvas");
        if (o.crop.w <= 0 || o.crop.h <= 0) return no("its output shows no part of the canvas");
        const double shape = (double(o.crop.w) / o.crop.h) / (double(o.width) / o.height);
        if (o.scaleMode != ScaleMode::Stretch && std::fabs(shape - 1) > 0.005) return no("its output has another shape than its part of the canvas");
        view = {o.crop.x + x * o.crop.w, o.crop.y + y * o.crop.h, w * o.crop.w, h * o.crop.h};
        top.assign(l.sources.rbegin(), l.sources.rend());
    }
    if (view.area() <= 0) return no("its output shows no part of the canvas");

    // A sliver (two slots that miss each other by a pixel) isn't worth the engine's picture.
    const double sliver = view.area() * 0.002;
    std::vector<Box> open{view};  // not covered yet by anything opaque
    bool bars = false;
    DirectView out;
    for (auto& s : top) {
        if (!s.enabled || s.opacity <= 0.f || s.rect.w <= 0 || s.rect.h <= 0) continue;
        const Box rect{double(s.rect.x), double(s.rect.y), double(s.rect.w), double(s.rect.h)};
        if (areaIn(open, rect) <= sliver) continue;  // hidden, or elsewhere on the canvas
        const std::string name = s.name.empty() ? s.id : s.name;
        if (s.type != SourceType::Ndi) return no(std::string(kindOf(s.type)) + " (" + name + ") shows on it");
        if (s.ndiName.empty()) return no(name + " has no stream chosen");
        if (s.opacity < 1.f) return no(name + " is see-through");
        if (s.title) return no(name + " has a name tag");
        if (bars) return no("black bars lie over " + name);
        // The part of the stream drawn, and where, as Engine::renderCanvas does it.
        const auto [pw, ph] = sizeOf(s.ndiName);
        const bool cropped = s.crop.w > 0 && s.crop.h > 0;
        if ((cropped || s.fit != ScaleMode::Stretch) && (pw <= 0 || ph <= 0)) return no("the size of " + name + " isn't known yet");
        Box part{0, 0, 1, 1}, on = rect;
        if (cropped) part = {double(s.crop.x) / pw, double(s.crop.y) / ph, double(s.crop.w) / pw, double(s.crop.h) / ph};
        if (part.x < -1e-9 || part.y < -1e-9 || part.x + part.w > 1 + 1e-9 || part.y + part.h > 1 + 1e-9) return no(name + " is cropped beyond its picture");
        if (s.fit != ScaleMode::Stretch) {
            const double rectShape = rect.w / rect.h, picShape = (part.w * pw) / (part.h * ph);
            if (s.fit == ScaleMode::Fill) {
                if (picShape > rectShape) {
                    double keep = part.w * rectShape / picShape;
                    part.x += (part.w - keep) / 2, part.w = keep;
                } else {
                    double keep = part.h * picShape / rectShape;
                    part.y += (part.h - keep) / 2, part.h = keep;
                }
            } else if (std::fabs(picShape - rectShape) > 0.001) {
                if (picShape > rectShape) on.h = rect.w / picShape;
                else on.w = rect.h * picShape;
                on.x = rect.x + (rect.w - on.w) / 2;
                on.y = rect.y + (rect.h - on.h) / 2;
                bars = true;
            }
        }
        // Cut to the screen, the stream's part with it. (All bars here: nothing to draw.)
        Box shown = overlap(on, view);
        if (shown.w > 0 && shown.h > 0) {
            DirectLayer d;
            d.ndiName = s.ndiName;
            d.x = (shown.x - view.x) / view.w, d.y = (shown.y - view.y) / view.h;
            d.w = shown.w / view.w, d.h = shown.h / view.h;
            d.cx = part.x + (shown.x - on.x) / on.w * part.w, d.cy = part.y + (shown.y - on.y) / on.h * part.h;
            d.cw = shown.w / on.w * part.w, d.ch = shown.h / on.h * part.h;
            out.layers.insert(out.layers.begin(), d);
        }
        open = without(open, rect);
    }
    if (out.layers.empty()) return no("no stream shows on it");
    const auto& bg = l.canvas.background;
    if (areaIn(open, view) > sliver && (bg[0] > 0.f || bg[1] > 0.f || bg[2] > 0.f)) return no("the canvas's background colour shows on it");
    return out;
}

}  // namespace mosaic
