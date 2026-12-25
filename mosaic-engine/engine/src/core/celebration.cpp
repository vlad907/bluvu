#include "core/celebration.hpp"

#include <algorithm>
#include <cmath>

#include "celebration_assets.hpp"  // made by CMake from engine/assets
#include "util/image.hpp"

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace mosaic {

namespace {

using Color = std::array<float, 3>;
constexpr Color kInk{0.07f, 0.047f, 0.078f};
constexpr Color kWhite{1.f, 1.f, 1.f};
constexpr Color kGold{1.f, 0.82f, 0.12f};
constexpr float kPi = 3.14159265f;

// The sweep: how long its front takes to cross the canvas, how long the slashes are (canvas
// widths), and how long after the front the word lands: once the slashes have passed.
constexpr float kCross = 0.75f;
constexpr float kSlash = 0.7f;
constexpr float kLand = 0.42f;
constexpr float kClear = 1.35f;  // the closing sweep starts this long before the end

float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
float ramp(float t, float from, float length) { return clamp01((t - from) / length); }

Color inkOn(const Color& c) { return c[0] * 0.3f + c[1] * 0.59f + c[2] * 0.11f > 0.59f ? kInk : kWhite; }

// ---- drawing the card on the CPU ----

struct Drawing {
    Picture p;
    Drawing(int w, int h) {
        p.w = w, p.h = h;
        p.bgra.assign(static_cast<size_t>(w) * h * 4, 0);
    }
    // One pixel of `c` over what is there (straight alpha).
    void over(int x, int y, const Color& c, float a) {
        if (a <= 0.f || x < 0 || y < 0 || x >= p.w || y >= p.h) return;
        uint8_t* d = &p.bgra[(static_cast<size_t>(y) * p.w + x) * 4];
        a = std::min(a, 1.f);
        const float da = d[3] / 255.f, oa = a + da * (1.f - a);
        for (int k = 0; k < 3; ++k) {
            const float dst = d[k] / 255.f;
            d[k] = static_cast<uint8_t>(std::lround(255.f * clamp01((c[2 - k] * a + dst * da * (1.f - a)) / oa)));
        }
        d[3] = static_cast<uint8_t>(std::lround(255.f * oa));
    }
};

// A line of text as distances: 0 at the letters' edge, positive inside (pixels), kReach at most outside.
struct TextShape {
    static constexpr int kReach = 40;
    int w = 0, h = 0;
    std::vector<float> dist;
    float at(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? -float(kReach) : dist[static_cast<size_t>(y) * w + x]; }
};

uint32_t nextChar(const std::string& s, size_t& i) {
    const auto c = static_cast<unsigned char>(s[i++]);
    if (c < 0x80) return c;
    const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    uint32_t v = more == 3 ? c & 7 : more == 2 ? c & 15 : c & 31;
    for (int k = 0; k < more && i < s.size(); ++k) v = (v << 6) | (static_cast<unsigned char>(s[i++]) & 0x3F);
    return v;
}

const stbtt_fontinfo& font() {
    static const stbtt_fontinfo f = [] {
        stbtt_fontinfo x{};
        stbtt_InitFont(&x, assets::kFont, 0);
        return x;
    }();
    return f;
}

float textWidth(const std::string& s, float scale) {
    float x = 0;
    for (size_t i = 0; i < s.size();) {
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&font(), static_cast<int>(nextChar(s, i)), &adv, &lsb);
        x += adv * scale;
    }
    return x;
}

// `capHeight`: the height of the capitals, in pixels.
TextShape shapeText(const std::string& s, float capHeight) {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetCodepointBox(&font(), 'H', &x0, &y0, &x1, &y1);
    const float scale = capHeight / std::max(1, y1);
    constexpr int pad = TextShape::kReach;
    constexpr int edge = 160;
    constexpr float perPixel = float(edge) / pad;
    TextShape t;
    // Room above the capitals for accents, below for tails and commas.
    const int above = static_cast<int>(capHeight * 0.32f), below = static_cast<int>(capHeight * 0.26f);
    t.w = static_cast<int>(std::ceil(textWidth(s, scale))) + 2 * pad;
    t.h = static_cast<int>(capHeight) + above + below + 2 * pad;
    t.dist.assign(static_cast<size_t>(t.w) * t.h, -float(pad));
    float x = float(pad);
    for (size_t i = 0; i < s.size();) {
        const int cp = static_cast<int>(nextChar(s, i));
        int adv = 0, lsb = 0, gw = 0, gh = 0, ox = 0, oy = 0;
        stbtt_GetCodepointHMetrics(&font(), cp, &adv, &lsb);
        unsigned char* sdf = stbtt_GetCodepointSDF(&font(), scale, cp, pad, edge, perPixel, &gw, &gh, &ox, &oy);
        if (sdf) {
            const int left = static_cast<int>(std::lround(x)) + ox, top = pad + above + static_cast<int>(capHeight) + oy;
            for (int gy = 0; gy < gh; ++gy)
                for (int gx = 0; gx < gw; ++gx) {
                    const int px = left + gx, py = top + gy;
                    if (px < 0 || py < 0 || px >= t.w || py >= t.h) continue;
                    float& d = t.dist[static_cast<size_t>(py) * t.w + px];
                    d = std::max(d, (sdf[gy * gw + gx] - edge) / perPixel);
                }
            stbtt_FreeSDF(sdf, nullptr);
        }
        x += adv * scale;
    }
    return t;
}

Picture half(const Picture& p) {
    Picture o;
    o.w = std::max(1, p.w / 2), o.h = std::max(1, p.h / 2);
    o.bgra.resize(static_cast<size_t>(o.w) * o.h * 4);
    for (int y = 0; y < o.h; ++y)
        for (int x = 0; x < o.w; ++x) {
            int sum[3] = {0, 0, 0}, a = 0;
            for (int k = 0; k < 4; ++k) {
                const uint8_t* s = &p.bgra[(static_cast<size_t>(std::min(p.h - 1, y * 2 + k / 2)) * p.w + std::min(p.w - 1, x * 2 + k % 2)) * 4];
                a += s[3];
                for (int c = 0; c < 3; ++c) sum[c] += s[c] * s[3];
            }
            uint8_t* d = &o.bgra[(static_cast<size_t>(y) * o.w + x) * 4];
            for (int c = 0; c < 3; ++c) d[c] = a ? static_cast<uint8_t>(sum[c] / a) : 0;
            d[3] = static_cast<uint8_t>(a / 4);
        }
    return o;
}

// The logo's pixel at a position given in 0..1, blended between its four neighbours.
void sampleLogo(const Picture& l, float u, float v, Color& c, float& a) {
    const float fx = std::clamp(u * l.w - 0.5f, 0.f, float(l.w - 1)), fy = std::clamp(v * l.h - 0.5f, 0.f, float(l.h - 1));
    const int x = std::min(int(fx), std::max(0, l.w - 2)), y = std::min(int(fy), std::max(0, l.h - 2));
    const float tx = fx - x, ty = fy - y;
    c = {0.f, 0.f, 0.f}, a = 0.f;
    for (int k = 0; k < 4; ++k) {
        const uint8_t* s = &l.bgra[(static_cast<size_t>(std::min(l.h - 1, y + k / 2)) * l.w + std::min(l.w - 1, x + k % 2)) * 4];
        const float w = (k % 2 ? tx : 1 - tx) * (k / 2 ? ty : 1 - ty) * s[3] / 255.f;
        a += w;
        for (int i = 0; i < 3; ++i) c[i] += w * s[2 - i] / 255.f;
    }
    if (a > 0)
        for (float& i : c) i /= a;
}

// The card: the logo on a white disc, the word in white with a heavy dark edge, the team's name on
// a plate of its colour.
Picture drawCard(const CelebrationRequest& q, Picture logo, float& wordAt) {
    constexpr int W = 1600;
    constexpr float kLean = 0.14f;  // the letters lean forward
    const float edge = 20.f, drop = 16.f;
    int bx0 = 0, by0 = 0, bx1 = 0, cap = 0;
    stbtt_GetCodepointBox(&font(), 'H', &bx0, &by0, &bx1, &cap);
    const float widthPerCap = std::max(0.3f, textWidth(q.word, 1.f / std::max(1, cap)));
    const float wordCap = std::min(560.f, (W - 2 * TextShape::kReach) / (widthPerCap + kLean));
    while (logo.w > 640 || logo.h > 640) logo = half(logo);  // shown at about 400 pixels

    const float disc = logo.bgra.empty() ? 0.f : 480.f;
    const float nameCap = q.name.empty() ? 0.f : 118.f, plate = q.name.empty() ? 0.f : nameCap * 1.75f;
    const float wordTop = disc > 0 ? disc + 22.f : edge + 6.f;
    const float plateTop = wordTop + wordCap + edge + drop + 26.f;
    Drawing d(W, static_cast<int>(std::ceil(q.name.empty() ? plateTop - 14.f : plateTop + plate + 10.f)));

    if (disc > 0) {
        const float r = disc / 2, cx = W / 2.f, cy = r + 2;
        const float inner = r * 1.34f;  // the logo's box
        const float lw = logo.w >= logo.h ? inner : inner * logo.w / logo.h, lh = logo.w >= logo.h ? inner * logo.h / logo.w : inner;
        for (int y = 0; y < int(disc) + 4; ++y)
            for (int x = int(cx - r) - 2; x < int(cx + r) + 3; ++x) {
                const float dist = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
                d.over(x, y, kInk, clamp01(r - dist));
                d.over(x, y, q.color, clamp01(r - 9 - dist));
                d.over(x, y, kWhite, clamp01(r - 26 - dist));
                const float u = (x + 0.5f - (cx - lw / 2)) / lw, v = (y + 0.5f - (cy - lh / 2)) / lh;
                if (u < 0 || v < 0 || u > 1 || v > 1) continue;
                Color c;
                float a = 0;
                sampleLogo(logo, u, v, c, a);
                d.over(x, y, c, a * clamp01(r - 26 - dist));
            }
    }

    auto text = [&](const std::string& s, float capH, float top, const Color& fill, float outline, float shadow) {
        const TextShape t = shapeText(s, capH);
        const int above = static_cast<int>(capH * 0.32f) + TextShape::kReach;
        const float left = (d.p.w - t.w) / 2.f;
        // Leaning: a row above the middle of the letters moves right, one below moves left.
        auto column = [&](int x, int row) { return static_cast<int>(std::lround(x - left - (above + capH / 2 - row) * kLean)); };
        for (int y = 0; y < d.p.h; ++y) {
            const int row = static_cast<int>(std::lround(y - top)) + above, under = row - static_cast<int>(shadow);
            if (under >= t.h || row < 0) continue;
            for (int x = 0; x < d.p.w; ++x) {
                if (outline > 0) {
                    d.over(x, y, kInk, clamp01(t.at(column(x, row), under) + outline + 0.5f));
                    d.over(x, y, kInk, clamp01(t.at(column(x, row), row) + outline + 0.5f));
                }
                d.over(x, y, fill, clamp01(t.at(column(x, row), row) + 0.5f));
            }
        }
    };

    if (!q.name.empty()) {
        // Wide enough for the name; a long one is set smaller.
        const float perCap = textWidth(q.name, 1.f / std::max(1, cap));
        const float size = std::min(nameCap, (W * 0.84f) / std::max(0.1f, perCap));
        const float halfW = std::max(230.f, perCap * size / 2 + 70.f), mid = plateTop + plate / 2;
        for (int y = int(plateTop); y < d.p.h; ++y)
            for (int x = 0; x < W; ++x) {
                const float lean = (mid - (y + 0.5f)) * 0.3f;
                const float in = std::min(halfW - std::fabs(x + 0.5f - W / 2.f - lean), plate / 2 - std::fabs(y + 0.5f - mid));
                d.over(x, y, kInk, clamp01(in));
                d.over(x, y, q.color, clamp01(in - 11));
            }
        text(q.name, size, mid - size / 2, inkOn(q.color), 0, 0);
    }
    text(q.word, wordCap, wordTop, kWhite, edge, drop);
    wordAt = disc > 0 ? (wordTop - edge - 4) / d.p.h : 0.f;
    return std::move(d.p);
}

// White wherever `inside` (pixels from the shape's edge, at a pixel's centre) is positive.
template <class F>
Picture whiteShape(int w, int h, F inside) {
    Picture p{w, h, std::vector<uint8_t>(static_cast<size_t>(w) * h * 4, 255)};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            p.bgra[(static_cast<size_t>(y) * w + x) * 4 + 3] = static_cast<uint8_t>(std::lround(255.f * clamp01(inside(x + 0.5f, y + 0.5f))));
    return p;
}

// A number from 0 to 1 that is always the same for the same piece of confetti.
float chance(uint32_t i, uint32_t salt) {
    uint32_t h = i * 0x9E3779B1u ^ salt * 0x85EBCA77u;
    h ^= h >> 15, h *= 0x2C1B3C6Du, h ^= h >> 12, h *= 0x297A2D39u, h ^= h >> 15;
    return float(h >> 8) / float(1u << 24);
}

}  // namespace

double Celebration::at(Clock::time_point now) const {
    const double t = std::chrono::duration<double>(now - start).count();
    return request.holdAt >= 0 && t >= 0 ? request.holdAt : t;
}

bool Celebration::over(Clock::time_point now) const { return at(now) >= request.seconds; }

std::shared_ptr<const Celebration> makeCelebration(CelebrationRequest q, Clock::time_point start, std::string& error) {
    auto c = std::make_shared<Celebration>();
    Picture logo;
    if (!q.logo.empty() && !decodeImageBGRA(reinterpret_cast<const uint8_t*>(q.logo.data()), q.logo.size(), 2048, logo.bgra, logo.w, logo.h, error)) return nullptr;
    q.logo.clear();
    c->card.push_back(drawCard(q, std::move(logo), c->wordTop));
    while (c->card.back().w > 200) c->card.push_back(half(c->card.back()));
    if (q.ball && !decodeImageBGRA(assets::kFootball, sizeof assets::kFootball, 4096, c->ball.bgra, c->ball.w, c->ball.h, error)) return nullptr;
    c->request = std::move(q);
    c->start = start;
    return c;
}

std::vector<CelebrationScreen> celebrationScreens(const Layout& l) {
    std::vector<CelebrationScreen> out;
    for (auto& o : l.outputs) {
        if (!o.enabled || o.source != "canvas" || o.crop.w <= 0 || o.crop.h <= 0) continue;
        int cols = 1, rows = 1;
        for (auto& e : l.endpoints)
            for (auto& d : e.displays)
                if (d.output == o.id && d.part > 0) cols = std::max(cols, d.partCols), rows = std::max(rows, d.partRows);
        // The cut is made in the picture as sent; on the canvas a panel mounted sideways is the other way round.
        if (o.rotation == 90 || o.rotation == 270) std::swap(cols, rows);
        const float w = float(o.crop.w) / cols, h = float(o.crop.h) / rows;
        const float mx = o.crop.x + o.crop.w / 2.f, my = o.crop.y + o.crop.h / 2.f;
        const float a = o.angle * kPi / 180.f, cs = std::cos(a), sn = std::sin(a);
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c) {
                const float dx = (c + 0.5f - cols / 2.f) * w, dy = (r + 0.5f - rows / 2.f) * h;
                CelebrationScreen s{mx + dx * cs - dy * sn - w / 2, my + dx * sn + dy * cs - h / 2, w, h, o.angle};
                // Two outputs of the same patch (one stream for a TV, one for a recorder) are one screen here.
                const bool twice = std::any_of(out.begin(), out.end(), [&](auto& x) {
                    return std::fabs(x.x - s.x) < 2 && std::fabs(x.y - s.y) < 2 && std::fabs(x.w - s.w) < 2 && std::fabs(x.h - s.h) < 2;
                });
                if (!twice) out.push_back(s);
            }
    }
    return out;
}

void CelebrationPainter::prepare(std::shared_ptr<const Celebration> c) {
    if (c_ == c) return;
    release();
    c_ = std::move(c);
    auto upload = [&](const Picture& p) {
        TexId t = r_.createTexture(p.w, p.h, TexUsage::Upload);
        r_.uploadBGRA(t, p.bgra.data(), p.w * 4);
        return t;
    };
    for (auto& p : c_->card) card_.push_back(upload(p));
    if (!c_->ball.bgra.empty()) ball_ = upload(c_->ball);
    plain_ = upload({2, 2, std::vector<uint8_t>(16, 255)});
    // A transparent rim, so that a turned piece of confetti keeps smooth edges.
    piece_ = upload(whiteShape(32, 32, [](float x, float y) { return std::min({x, 32 - x, y, 32 - y}) - 1.5f; }));
    // The slanted left end of a slash; turned half round it is the right end.
    wedge_ = upload(whiteShape(256, 256, [](float x, float y) { return x + y - 255.5f; }));
}

void CelebrationPainter::release() {
    for (TexId t : card_) r_.destroyTexture(t);
    card_.clear();
    for (TexId* t : {&ball_, &plain_, &piece_, &wedge_}) {
        if (*t) r_.destroyTexture(*t);
        *t = 0;
    }
    c_.reset();
}

void CelebrationPainter::sprite(TexId tex, float cx, float cy, float w, float h, float angle, const Color& tint, float opacity, bool mirrored, float top) {
    if (!tex || opacity <= 0.004f) return;
    cx = (cx - rx_) * sx_, cy = (cy - ry_) * sy_, w *= sx_, h *= sy_;
    if (w < 1.f || h < 1.f) return;
    // Turned: the smallest upright box around it is drawn, looking at the picture through a frame
    // turned the other way (what a tilted output does with the canvas).
    const float a = angle * kPi / 180.f, cs = std::cos(a), sn = std::sin(a);
    const float bw = w * std::fabs(cs) + h * std::fabs(sn), bh = w * std::fabs(sn) + h * std::fabs(cs);
    if (cx + bw / 2 <= 0 || cy + bh / 2 <= 0 || cx - bw / 2 >= tw_ || cy - bh / 2 >= th_) return;
    Uniforms u{};
    u.dstRect[0] = cx - bw / 2, u.dstRect[1] = cy - bh / 2;
    u.dstRect[2] = u.sizes[2] = bw;
    u.dstRect[3] = u.sizes[3] = bh;
    u.sizes[0] = w, u.sizes[1] = h / (1 - top);  // the whole picture's size, as drawn
    u.crop[2] = mirrored ? -bw : bw, u.crop[3] = bh;
    u.crop[0] = w / 2 - u.crop[2] / 2, u.crop[1] = u.sizes[1] - h / 2 - bh / 2;
    u.xform[0] = cs, u.xform[1] = mirrored ? sn : -sn;
    u.fparams[3] = opacity;
    u.iparams[3] = 2u | 4u | 8u;  // its own alpha, tinted, plain filtering
    for (int k = 0; k < 3; ++k) u.grade0[k] = tint[k];
    u.grade1[0] = u.grade1[1] = u.grade1[2] = 1.f;
    r_.drawTextured(tex, u);
}

// One colour, no picture and no blending when it is solid: the cheapest draw there is.
void CelebrationPainter::block(float cx, float cy, float w, float h, const Color& color, float opacity) {
    if (opacity <= 0.004f) return;
    // To whole pixels, so that what is drawn beside it meets it.
    const float x0 = std::round((cx - w / 2 - rx_) * sx_), x1 = std::round((cx + w / 2 - rx_) * sx_);
    const float y0 = std::round((cy - h / 2 - ry_) * sy_), y1 = std::round((cy + h / 2 - ry_) * sy_);
    if (x1 <= x0 || y1 <= y0 || x1 <= 0 || y1 <= 0 || x0 >= tw_ || y0 >= th_) return;
    Uniforms u{};
    u.dstRect[0] = x0, u.dstRect[1] = y0;
    u.dstRect[2] = u.sizes[2] = x1 - x0;
    u.dstRect[3] = u.sizes[3] = y1 - y0;
    u.sizes[0] = u.sizes[1] = u.crop[2] = u.crop[3] = 1;
    u.xform[0] = 1;
    std::copy(color.begin(), color.end(), u.bg);
    u.fparams[3] = opacity;
    u.iparams[3] = 1;  // solid
    r_.drawTextured(plain_, u);
}

void CelebrationPainter::draw(double seconds, int canvasW, int canvasH, const Rect& region, int targetW, int targetH, const std::vector<CelebrationScreen>& screens) {
    if (!c_ || seconds < 0 || region.w <= 0 || region.h <= 0) return;
    rx_ = float(region.x), ry_ = float(region.y);
    tw_ = float(targetW), th_ = float(targetH);
    sx_ = tw_ / region.w, sy_ = th_ / region.h;
    const CelebrationRequest& q = c_->request;
    const float t = float(seconds), W = float(canvasW), H = float(canvasH), dir = q.toRight ? 1.f : -1.f;
    const float clear = float(q.seconds) - kClear;
    // How far along the way a point is, 0..1, and when each sweep's front gets there.
    auto along = [&](float x) { return clamp01(q.toRight ? x / W : 1.f - x / W); };

    // Each screen: its picture dims as the slashes hide it, so the word reads over anything.
    struct Shown {
        const CelebrationScreen* s;
        float cx, cy, at;
    };
    std::vector<Shown> shown;
    std::vector<float> sizes;
    for (auto& s : screens) {
        shown.push_back({&s, s.x + s.w / 2, s.y + s.h / 2, along(s.x + s.w / 2) * kCross});
        sizes.push_back(std::sqrt(s.w * s.h));
    }
    for (auto& s : shown) {
        const float dim = 0.45f * ramp(t, s.at + 0.1f, 0.2f) * (1.f - ramp(t, clear + s.at + 0.1f, 0.2f));
        if (s.s->angle == 0.f) block(s.cx, s.cy, s.s->w, s.s->h, {0.f, 0.f, 0.f}, dim);
        else sprite(plain_, s.cx, s.cy, s.s->w, s.s->h, s.s->angle, {0.f, 0.f, 0.f}, dim);
    }

    // Confetti, all over the canvas; only what falls across a screen is drawn.
    if (!sizes.empty()) {
        std::nth_element(sizes.begin(), sizes.begin() + sizes.size() / 2, sizes.end());
        const float piece = sizes[sizes.size() / 2] * 0.06f;
        const int count = static_cast<int>(std::min(420.f, W * H / (piece * piece * 70.f)));
        const Color colors[] = {q.color, kWhite, kGold, q.color};
        for (int i = 0; i < count; ++i) {
            const float x0 = chance(i, 1) * W, from = along(x0) * kCross + kLand + chance(i, 2) * 0.5f, age = t - from;
            if (age < 0 || t > clear + along(x0) * kCross + 0.1f) continue;
            const float fall = H * (0.28f + 0.3f * chance(i, 3));
            const float y = std::fmod(chance(i, 4) * H * 1.1f + age * fall, H * 1.1f) - H * 0.05f;
            const float x = x0 + std::sin(age * (1.5f + 2 * chance(i, 5)) + 6.f * chance(i, 6)) * piece * 2.2f;
            const float size = piece * (0.7f + 0.8f * chance(i, 7));
            const bool seen = std::any_of(screens.begin(), screens.end(), [&](auto& s) {
                const float reach = s.angle == 0.f ? 0.f : std::fabs(s.w - s.h) / 2;  // tilted: a little too much is fine
                return x > s.x - size && x < s.x + s.w + size && y > s.y - size - reach && y < s.y + s.h + size + reach;
            });
            if (!seen) continue;
            const float flutter = 0.25f + 0.75f * std::fabs(std::cos(age * (3 + 4 * chance(i, 8)) + 6.f * chance(i, 9)));
            sprite(piece_, x, y, size, size * 0.62f * flutter, 360.f * chance(i, 10) + age * 160.f * (chance(i, 11) - 0.5f), colors[i % 4], ramp(age, 0, 0.15f));
        }
    }

    // The ball. Once with the opening sweep, once back again behind the words.
    const float ballW = std::min(W * 0.42f, H * 1.25f), ballH = c_->ball.w ? ballW * c_->ball.h / c_->ball.w : 0.f;
    auto fly = [&](float p, float way) {
        if (p <= 0 || p >= 1) return;
        const float span = W + 2 * ballW, x = way > 0 ? -ballW + p * span : W + ballW - p * span;
        const float y = H * (0.56f - 0.26f * std::sin(p * kPi));
        const float slope = std::atan2(-H * 0.26f * kPi * std::cos(p * kPi), span) * 180.f / kPi;
        sprite(ball_, x, y, ballW, ballH, slope * way, kWhite, 1.f, way < 0);
    };
    if (clear > 4.f) fly((t - 2.3f) / 1.7f, -dir);

    const Picture& card = c_->card.front();
    for (auto& s : shown) {
        const float age = t - s.at - kLand;
        if (age < 0 || t > clear + s.at + 0.2f) continue;
        // As large as fits upright on the screen, tilted ones included.
        const float a = s.s->angle * kPi / 180.f, cs = std::fabs(std::cos(a)), sn = std::fabs(std::sin(a));
        // (There the logo is left off: the word gets larger for it.)
        const float top = sn > 0.2f ? c_->wordTop : 0.f, aspect = card.w / (card.h * (1 - top));
        const float fit = std::min(s.s->w * 0.92f / (cs + sn / aspect), s.s->h * 0.88f / (sn + cs / aspect));
        // It lands: from large, a touch too small, then settles and swells slowly.
        float k = age < 0.2f ? 2.4f + (0.93f - 2.4f) * (age / 0.2f) * (age / 0.2f) : age < 0.32f ? 0.93f + 0.1f * (age - 0.2f) / 0.12f : 1.f + 0.03f * std::exp(-(age - 0.32f) * 9.f);
        k *= 1.f + 0.018f * std::sin(age * 2.6f);
        const float w = fit * k;
        size_t level = 0;
        while (level + 1 < card_.size() && c_->card[level + 1].w >= w * sx_) ++level;
        sprite(card_[level], s.cx, s.cy, w, w / aspect, 0, kWhite, ramp(age, 0, 0.09f), false, top);
    }

    // The sweeps, over everything: four slashes, each a little ahead of or behind the next.
    const Color slashes[] = {kWhite, q.color, kInk, q.color};
    const float lag[] = {0.06f, 0.f, 0.1f, 0.03f};
    for (float begin : {0.f, clear})
        for (int i = 0; i < 4; ++i) {
            const float front = (t - begin - lag[i]) / kCross;  // canvas widths travelled
            if (front <= 0 || front >= 1 + kSlash + 0.1f) continue;
            const float x = (q.toRight ? front - kSlash / 2 : 1 - front + kSlash / 2) * W, y = H * (0.125f + 0.25f * i), high = H * 0.29f;
            const float end = W * kSlash * 0.1f, middle = W * kSlash - 2 * end;
            // The ends reach a pixel under the middle, so no line shows between them.
            for (float side : {-1.f, 1.f}) sprite(wedge_, x + side * ((middle + end) / 2 - 1.f / sx_), y, end, high, (side < 0) == q.toRight ? 0.f : 180.f, slashes[i], 1.f, !q.toRight);
            block(x, y, middle, high, slashes[i], 1.f);
        }
    fly(t / 1.15f, dir);
}

}  // namespace mosaic
