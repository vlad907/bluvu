#include "core/celebration.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <future>
#include <map>
#include <mutex>
#include <thread>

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
constexpr Color kLamp{0.80f, 0.90f, 1.f};
constexpr float kPi = 3.14159265f;

// The script, in seconds of a celebration of kScript seconds (another length is stretched to it).
// The floodlights strike from one end of the room to the other; the word goes by in letters as tall
// as the canvas; the ball flies through, and as it passes a screen the word lands there.
constexpr float kScript = 7.5f;
constexpr float kStrike = 0.35f;
constexpr float kLettersFrom = 0.85f, kLettersFor = 1.95f;
constexpr float kBallFrom = 2.3f, kBallFor = 1.45f;
constexpr float kSecondFire = 4.75f;
constexpr float kLightsOff = 6.65f, kPictureBack = 6.9f;
constexpr float kSparksFor = 2.f;  // one fountain, as drawn

float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
float ramp(float t, float from, float length) { return clamp01((t - from) / length); }

// The team's colour as light: a navy or black one would be lost in the night.
Color asLight(const Color& c) {
    const float top = std::max({c[0], c[1], c[2]});
    if (top >= 0.65f) return c;
    if (top < 0.08f) return {0.55f, 0.57f, 0.6f};
    return {c[0] * 0.65f / top, c[1] * 0.65f / top, c[2] * 0.65f / top};
}
float easeOut(float v) { return 1.f - (1.f - v) * (1.f - v) * (1.f - v); }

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

// A line of text, centred at `mid`, with a dark edge; `fill` gives the colour at a height (0 top of
// the capitals, 1 their foot).
template <class F>
void drawText(Drawing& d, const std::string& s, float capHeight, float top, float outline, F fill) {
    const TextShape t = shapeText(s, capHeight);
    const int above = static_cast<int>(capHeight * 0.32f) + TextShape::kReach;
    const int left = static_cast<int>((d.p.w - t.w) / 2.f);
    for (int y = 0; y < d.p.h; ++y) {
        const int row = static_cast<int>(std::lround(y - top)) + above;
        if (row < 0 || row >= t.h) continue;
        const Color c = fill(clamp01((y - top) / capHeight));
        for (int x = std::max(0, left); x < std::min(d.p.w, left + t.w); ++x) {
            const float in = t.at(x - left, row);
            d.over(x, y, kInk, clamp01(in + outline + 0.5f) * 0.9f);
            d.over(x, y, c, clamp01(in + 0.5f));
        }
    }
}

float capsOf(const std::string& s) {  // the width of a line for capitals one pixel high
    int x0 = 0, y0 = 0, x1 = 0, cap = 0;
    stbtt_GetCodepointBox(&font(), 'H', &x0, &y0, &x1, &cap);
    return std::max(0.3f, textWidth(s, 1.f / std::max(1, cap)));
}

// A word that isn't among the pictures drawn beforehand: plain steel letters.
Picture drawWord(const std::string& word) {
    constexpr int W = 2400;
    const float cap = std::min(720.f, (W - 2.f * TextShape::kReach) / capsOf(word));
    Drawing d(W, static_cast<int>(cap * 1.12f) + 48);
    drawText(d, word, cap, 20.f, 15.f, [](float v) {
        const float l = 0.8f + 0.18f * std::cos(v * 5.2f);
        return Color{l * 0.96f, l * 0.98f, l};
    });
    return std::move(d.p);
}

// The team's name between two lines of its colour.
Picture drawName(const std::string& name, const Color& color) {
    constexpr int W = 1400, H = 170;
    const float cap = std::min(112.f, W * 0.74f / capsOf(name));
    Drawing d(W, H);
    const float half = capsOf(name) * cap / 2 + 46.f, line = std::min(300.f, W / 2.f - half - 4.f);
    for (int y = H / 2 - 7; y < H / 2 + 7; ++y)
        for (int x = 0; x < W; ++x) {
            const float out = std::fabs(x + 0.5f - W / 2.f);
            if (out < half || out > half + line) continue;
            const bool rim = y < H / 2 - 5 || y >= H / 2 + 5;
            d.over(x, y, rim ? kInk : color, rim ? 0.5f : 1.f);
        }
    drawText(d, name, cap, H / 2.f - cap / 2, 5.f, [](float) { return Color{0.96f, 0.97f, 0.98f}; });
    return std::move(d.p);
}

// The logo on a white disc in a steel ring.
Picture drawEmblem(Picture logo, const Color& color) {
    constexpr int W = 560;
    while (logo.w > 640 || logo.h > 640) logo = half(logo);  // shown at about 400 pixels
    Drawing d(W, W);
    const float r = W / 2.f - 2, c = W / 2.f, inner = r * 1.3f;
    const float lw = logo.w >= logo.h ? inner : inner * logo.w / logo.h, lh = logo.w >= logo.h ? inner * logo.h / logo.w : inner;
    for (int y = 0; y < W; ++y)
        for (int x = 0; x < W; ++x) {
            const float dx = x + 0.5f - c, dy = y + 0.5f - c, dist = std::hypot(dx, dy);
            if (dist > r + 1) continue;
            const float turn = std::atan2(dy, dx), shine = 0.5f + 0.32f * std::cos(2 * turn + 1.2f) + 0.16f * std::cos(5 * turn);
            d.over(x, y, {shine * 0.95f, shine * 0.98f, shine}, clamp01(r - dist));
            d.over(x, y, color, clamp01(r - 20 - dist));
            const float l = 0.98f - 0.16f * clamp01((dy / r + 1) / 2) * (dist / r);
            d.over(x, y, {l, l, l}, clamp01(r - 32 - dist));
            const float u = (dx + lw / 2) / lw, v = (dy + lh / 2) / lh;
            if (u < 0 || v < 0 || u > 1 || v > 1) continue;
            Color k;
            float a = 0;
            sampleLogo(logo, u, v, k, a);
            d.over(x, y, k, a * clamp01(r - 32 - dist));
        }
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

// A number from 0 to 1 that is always the same for the same lamp.
float chance(uint32_t i, uint32_t salt) {
    uint32_t h = i * 0x9E3779B1u ^ salt * 0x85EBCA77u;
    h ^= h >> 15, h *= 0x2C1B3C6Du, h ^= h >> 12, h *= 0x297A2D39u, h ^= h >> 15;
    return float(h >> 8) / float(1u << 24);
}

// ---- the pictures drawn beforehand (engine/assets/touchdown.pack, made by tools/touchdown_art) ----

// Each is a JPEG with the colours on its left half and how solid they are on its right half.
bool unpack(const uint8_t* data, size_t size, Picture& p) {
    std::vector<uint8_t> both;
    int w = 0, h = 0;
    std::string error;
    if (!decodeImageBGRA(data, size, 8192, both, w, h, error)) return false;
    p.w = w / 2, p.h = h;
    p.bgra.resize(static_cast<size_t>(p.w) * h * 4);
    for (int y = 0; y < h; ++y) {
        const uint8_t* s = &both[static_cast<size_t>(y) * w * 4];
        uint8_t* d = &p.bgra[static_cast<size_t>(y) * p.w * 4];
        for (int x = 0; x < p.w; ++x, d += 4) {
            std::memcpy(d, s + x * 4, 3);
            const int a = s[(p.w + x) * 4 + 1];
            d[3] = static_cast<uint8_t>(a < 5 ? 0 : a);  // (JPEG leaves a little noise where there is nothing)
        }
    }
    return true;
}

// Every picture whose name starts with one of `starts`, read on a few threads at once.
std::map<std::string, Picture> readPack(const std::vector<std::string>& starts) {
    struct Entry {
        std::string name;
        const uint8_t* data;
        size_t size;
    };
    const auto* pack = reinterpret_cast<const uint8_t*>(assets::kTouchdown);
    auto number = [&](size_t at) {
        uint32_t v = 0;
        std::memcpy(&v, pack + at, 4);
        return v;
    };
    std::vector<Entry> wanted;
    const uint32_t count = number(0);
    size_t at = 4 + size_t(count) * 28;
    for (uint32_t i = 0; i < count; ++i) {
        const char* n = reinterpret_cast<const char*>(pack + 4 + size_t(i) * 28);
        const std::string name(n, strnlen(n, 24));
        const uint32_t size = number(4 + size_t(i) * 28 + 24);
        if (std::any_of(starts.begin(), starts.end(), [&](auto& s) { return name.rfind(s, 0) == 0; })) wanted.push_back({name, pack + at, size});
        at += size;
    }
    std::vector<Picture> pictures(wanted.size());
    std::vector<std::future<void>> jobs;
    const size_t threads = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u);
    for (size_t t = 0; t < threads; ++t)
        jobs.push_back(std::async(std::launch::async, [&, t] {
            for (size_t i = t; i < wanted.size(); i += threads) unpack(wanted[i].data, wanted[i].size, pictures[i]);
        }));
    for (auto& j : jobs) j.get();
    std::map<std::string, Picture> out;
    for (size_t i = 0; i < wanted.size(); ++i) out[wanted[i].name] = std::move(pictures[i]);
    return out;
}

// Kept once read: the next press starts at once.
std::shared_ptr<const CelebrationArt> artFor(const std::string& word) {
    static std::mutex m;
    static std::map<std::string, std::shared_ptr<const CelebrationArt>> known;
    std::lock_guard l(m);
    if (auto it = known.find(word); it != known.end()) return it->second;
    auto art = std::make_shared<CelebrationArt>();
    auto p = readPack({word + "/"});
    for (int i = 0; p.count(word + "/" + std::to_string(i)); ++i) {
        art->word.push_back({std::move(p[word + "/" + std::to_string(i)])});
        // Sizes for the smaller screens: a picture shown at a third of its size would shimmer.
        while (art->word.back().back().w > 300) art->word.back().push_back(half(art->word.back().back()));
    }
    if (art->word.empty()) return nullptr;  // not one of ours
    for (const char* n : {"big", "big-edge"}) art->letters.push_back(std::move(p[word + "/" + n]));
    return known[word] = art;
}

std::shared_ptr<const CelebrationScene> scene() {
    static std::once_flag once;
    static std::shared_ptr<const CelebrationScene> kept;
    std::call_once(once, [] {
        auto s = std::make_shared<CelebrationScene>();
        auto p = readPack({"night", "ball/", "sparks/", "smoke/"});
        s->night = std::move(p["night"]);
        for (int i = 0; p.count("ball/" + std::to_string(i)); ++i) s->ball.push_back(std::move(p["ball/" + std::to_string(i)]));
        for (int i = 0; p.count("sparks/" + std::to_string(i)); ++i) s->sparks.push_back(std::move(p["sparks/" + std::to_string(i)]));
        for (int i = 0; p.count("smoke/" + std::to_string(i)); ++i) s->smoke.push_back(std::move(p["smoke/" + std::to_string(i)]));
        // A soft light, and one lamp: a bright middle in a wide glow.
        s->glow = whiteShape(256, 256, [](float x, float y) { return std::pow(clamp01(1 - std::hypot(x - 128, y - 128) / 128), 2.6f); });
        s->lamp = whiteShape(256, 256, [](float x, float y) {
            const float r = std::hypot(x - 128, y - 128) / 128;
            return 1.25f * std::exp(-r * r * 9.f) * (1 - clamp01((r - 0.6f) / 0.4f));
        });
        kept = std::move(s);
    });
    return kept;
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
    if (!logo.bgra.empty()) c->emblem = drawEmblem(std::move(logo), q.color);
    if (!q.name.empty()) c->name = drawName(q.name, asLight(q.color));
    c->scene = scene();
    c->art = artFor(q.word);
    if (!c->art) {
        auto plain = std::make_shared<CelebrationArt>();
        plain->word.push_back({drawWord(q.word)});
        while (plain->word[0].back().w > 300) plain->word[0].push_back(half(plain->word[0].back()));
        c->art = std::move(plain);
    }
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
    auto want = [&](const Picture& p, TexId& to) {
        if (!p.bgra.empty()) waiting_.push_back({&p, &to});
    };
    auto wantAll = [&](const std::vector<Picture>& from, std::vector<TexId>& to) {
        to.assign(from.size(), 0);
        for (size_t i = 0; i < from.size(); ++i) want(from[i], to[i]);
    };
    // In the order they are needed.
    const CelebrationScene& s = *c_->scene;
    want(s.night, night_), want(s.lamp, lamp_), want(s.glow, glow_);
    wantAll(c_->art->letters, letters_);
    word_.resize(c_->art->word.size());
    for (size_t i = 0; i < word_.size(); ++i) wantAll(c_->art->word[i], word_[i]);
    want(c_->name, name_), want(c_->emblem, emblem_);
    if (c_->request.ball) wantAll(s.ball, ball_);
    wantAll(s.smoke, smoke_);
    wantAll(s.sparks, sparks_);
}

void CelebrationPainter::load(size_t most) {
    size_t done = 0;
    for (; next_ < waiting_.size() && done < most; ++next_) {
        const Picture& p = *waiting_[next_].first;
        const TexId t = r_.createTexture(p.w, p.h, TexUsage::Upload);
        r_.uploadBGRA(t, p.bgra.data(), p.w * 4);
        *waiting_[next_].second = t;
        done += p.bgra.size();
    }
}

void CelebrationPainter::release() {
    for (size_t i = 0; i < next_; ++i) r_.destroyTexture(*waiting_[i].second);
    waiting_.clear();
    next_ = 0;
    night_ = lamp_ = glow_ = name_ = emblem_ = 0;
    for (auto* v : {&letters_, &ball_, &smoke_, &sparks_}) v->clear();
    word_.clear();
    c_.reset();
}

float CelebrationPainter::script(double seconds) const { return static_cast<float>(seconds * kScript / c_->request.seconds); }

bool CelebrationPainter::covers(double seconds) const {
    if (!c_ || !night_ || seconds < 0) return false;
    const float t = script(seconds);
    return t > 0.26f && t < kPictureBack;
}

void CelebrationPainter::sprite(TexId tex, float cx, float cy, float w, float h, float angle, const Color& tint, float opacity, const Part& part) {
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
    u.sizes[0] = w / part.w, u.sizes[1] = h / part.h;  // the whole picture's size, as drawn
    u.crop[2] = bw, u.crop[3] = bh;
    u.crop[0] = part.x * u.sizes[0] + (w - bw) / 2, u.crop[1] = part.y * u.sizes[1] + (h - bh) / 2;
    u.xform[0] = cs, u.xform[1] = -sn;
    u.fparams[3] = std::min(1.f, opacity);
    // Plain filtering, its own alpha, tinted: the last two cost something, so only where they show.
    u.iparams[3] = 8u | (part.solid && angle == 0.f ? 0u : 2u) | (tint[0] > 0.995f && tint[1] > 0.995f && tint[2] > 0.995f ? 0u : 4u);
    for (int k = 0; k < 3; ++k) u.grade0[k] = tint[k];
    u.grade1[0] = u.grade1[1] = u.grade1[2] = 1.f;
    r_.drawTextured(tex, u);
}

// Only what the screens show of it is drawn.
void CelebrationPainter::wall(TexId tex, float cx, float cy, float w, float h, const Color& tint, float opacity, const Part& part) {
    const float left = cx - w / 2, top = cy - h / 2;
    for (const Box& b : windows_) {
        const float x0 = std::max(left, b.x0), x1 = std::min(left + w, b.x1), y0 = std::max(top, b.y0), y1 = std::min(top + h, b.y1);
        if (x1 <= x0 || y1 <= y0) continue;
        Part cut = part;
        cut.x += part.w * (x0 - left) / w, cut.y += part.h * (y0 - top) / h;
        cut.w *= (x1 - x0) / w, cut.h *= (y1 - y0) / h;
        sprite(tex, (x0 + x1) / 2, (y0 + y1) / 2, x1 - x0, y1 - y0, 0, tint, opacity, cut);
    }
}

// The upright boxes that hold the screens. Those that overlap become one, so that nothing is drawn twice.
void CelebrationPainter::findWindows(const std::vector<CelebrationScreen>& screens) {
    windows_.clear();
    for (auto& s : screens) {
        const float a = s.angle * kPi / 180.f, cs = std::fabs(std::cos(a)), sn = std::fabs(std::sin(a));
        const float cx = s.x + s.w / 2, cy = s.y + s.h / 2, w = s.w * cs + s.h * sn, h = s.w * sn + s.h * cs;
        Box b{cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2};
        for (size_t i = 0; i < windows_.size();) {
            const Box& o = windows_[i];
            if (o.x0 > b.x1 || o.x1 < b.x0 || o.y0 > b.y1 || o.y1 < b.y0) {
                ++i;
                continue;
            }
            b = {std::min(b.x0, o.x0), std::min(b.y0, o.y0), std::max(b.x1, o.x1), std::max(b.y1, o.y1)};
            windows_.erase(windows_.begin() + i);
            i = 0;  // it has grown: what it missed before it may touch now
        }
        windows_.push_back(b);
    }
}

// One picture as large as all the screens together. Each screen is a window onto it.
void CelebrationPainter::draw(double seconds, const Rect& region, int targetW, int targetH, const std::vector<CelebrationScreen>& screens) {
    if (!c_ || seconds < 0 || region.w <= 0 || region.h <= 0 || screens.empty()) return;
    rx_ = float(region.x), ry_ = float(region.y);
    tw_ = float(targetW), th_ = float(targetH);
    sx_ = tw_ / region.w, sy_ = th_ / region.h;
    findWindows(screens);
    Box all = windows_[0];
    for (const Box& b : windows_) all = {std::min(all.x0, b.x0), std::min(all.y0, b.y0), std::max(all.x1, b.x1), std::max(all.y1, b.y1)};
    const float X = all.x0, Y = all.y0, W = all.x1 - X, H = all.y1 - Y, mid = X + W / 2;
    const CelebrationRequest& q = c_->request;
    const Color team = asLight(q.color);
    const float t = script(seconds);
    auto from = [&](float x) { return q.toRight ? x : 1 - x; };  // how far along something at x (0 to 1) has its turn

    // Night falls. It is solid: what is under it needn't be drawn.
    const float there = ramp(t, 0, 0.24f) * (1.f - ramp(t, kPictureBack, 0.5f)), leaving = ramp(t, kLightsOff + 0.1f, 0.35f);
    if (there <= 0) return;

    // Banks of floodlights along the top strike one after the other.
    const int banks = std::clamp(int(std::lround(W / H * 2.4f)), 1, 12), cols = 5, rows = 2;
    const float room = W / banks, gap = std::min(H * 0.05f, room * 0.095f), up = Y + H * 0.215f;
    auto lamp = [&](int bank, uint32_t i) {  // it catches, stumbles, then burns, brightest at first
        const float u = from((bank + 0.5f) / banks), age = t - (kStrike + u * 0.7f + chance(uint32_t(bank) * 64 + i, 2) * 0.12f);
        if (age < 0) return 0.f;
        const float caught = age < 0.05f ? 0.5f : age < 0.09f ? 0.15f : 1.f + 0.9f * std::exp(-(age - 0.09f) * 7.f);
        return caught * (1.f - ramp(t, kLightsOff + u * 0.15f, 0.22f));
    };
    float light = 0;
    for (int b = 0; b < banks; ++b) light += std::min(1.35f, lamp(b, 63)) / banks;
    Part sky{0, 0, 1, 1, there >= 1.f};
    if (W / H < 16.f / 9) sky.w = W / H * 9 / 16, sky.x = (1 - sky.w) / 2;
    else sky.h = 16.f / 9 * H / W;
    wall(night_, mid, Y + H / 2, W, H, {light * 0.8f, light * 0.8f, light * 0.86f}, there, sky);
    wall(glow_, mid, Y + H, W * 1.3f, H * 0.9f, team, 0.4f * light * (1 - ramp(t, kBallFrom + 1.2f, 0.8f)));  // (the smoke then hides it)
    for (int b = 0; b < banks; ++b) {
        const float l = std::min(1.35f, lamp(b, 63)), x = X + (b + 0.5f) * room;
        if (l <= 0) continue;
        wall(glow_, x, up, room * 1.5f, gap * 6.5f, kLamp, 0.7f * l);
        for (int k = 0; k < cols * rows; ++k)
            wall(lamp_, x + (k % cols - (cols - 1) / 2.f) * gap * 1.35f, up + (k / cols - 0.5f) * gap * 1.1f, gap * 2.6f, gap * 2.6f, kWhite, lamp(b, uint32_t(k)));
        wall(glow_, x, up, room * 2.2f, gap * 1.1f, kLamp, 0.6f * l);  // the streak they leave in a lens
    }

    // The word in letters taller than the wall rushes by.
    const float p = ramp(t, kLettersFrom, kLettersFor);
    if (letters_.size() == 2 && p > 0 && p < 1) {
        const Picture& big = c_->art->letters[0];
        const float h = H * 1.18f, w = h * big.w / big.h, eased = p + (p * p * (3 - 2 * p) - p) * 0.35f;
        const float x = X + W + w / 2 - eased * (W + w), y = Y + H * 0.52f;
        wall(letters_[0], x, y, w, h, kWhite, 1);
        wall(letters_[1], x, y, w, h, team, 1);
    }

    // The ball crosses, a turn a second, and leaves smoke, sparks and the word behind it.
    const float b = (t - kBallFrom) / kBallFor, ballW = std::min(W * 0.5f, H * 1.12f), span = W + 1.1f * ballW;
    const float ball = b * span / W - 0.55f * ballW / W, here = 1 - leaving;  // its middle, 0 to 1 along the wall
    auto behind = [&](float u) { return t - (kBallFrom + kBallFor * (u * W + 0.55f * ballW) / span); };  // seconds since it passed
    if (b > 0 && here > 0) {
        if (smoke_.size() == 2) {
            const float age = behind(0), rise = easeOut(clamp01(age / 2.8f));
            const Color smoke{0.06f + team[0] * 0.86f, 0.06f + team[1] * 0.86f, 0.06f + team[2] * 0.86f};
            for (int k = 0; k < 2; ++k) {
                const float tall = H * (k ? 0.52f : 0.72f), drift = clamp01(k ? 0.1f - age * 0.012f : age * 0.016f);
                wall(smoke_[k], mid, Y + H - tall * (rise * (k ? 0.42f : 0.5f) - 0.02f), W, tall, smoke, (k ? 0.8f : 0.9f) * here * ramp(age, 0, 1.3f), {drift, 0, 0.9f, 1});
            }
        }
        const Picture& pic = c_->art->word[0][0];
        const float shape = float(pic.w) / pic.h, w = std::min(W * 0.94f, H * 0.44f * shape) * (1 + std::max(0.f, behind(0.5f)) * 0.004f), h = w / shape;
        const float wy = Y + H * (name_ || emblem_ ? 0.515f : 0.56f), left = mid - w / 2;
        // Its edge is hidden by the ball, where that is tallest. Without a ball it fades in whole.
        const float seen = q.ball ? here : here * ramp(behind(0.35f), 0, 0.3f);
        const float shown = b >= 1 || !q.ball ? 1.f : q.toRight ? clamp01((X + ball * W - left) / w) : clamp01((left + w - (X + (1 - ball) * W)) / w);
        if (shown > 0) {
            // The light moves over it: from one picture to the next.
            const float at = word_.size() > 1 ? (word_.size() - 1) * (0.5f - 0.5f * std::cos(std::max(0.f, behind(0)) * 1.3f)) : 0.f;
            const size_t first = std::min(size_t(at), word_.size() - 1);
            for (size_t k = first; k < std::min(first + 2, word_.size()); ++k) {
                size_t level = 0;
                while (level + 1 < word_[k].size() && c_->art->word[k][level + 1].w >= w * sx_) ++level;
                Part part{q.toRight ? 0 : 1 - shown, 0, shown, 1};
                wall(word_[k][level], left + (part.x + shown / 2) * w, wy, w * shown, h, kWhite, seen * (k == first ? 1.f : at - first), part);
            }
        }
        // Fountains of sparks from one end to the other, and once more.
        const int fires = std::clamp(int(std::lround(W / H * 3)), 2, 14);
        for (int k = 0; k < fires; ++k) {
            const float u = (k + 0.5f) / fires, x = X + u * W, tall = H * 0.8f;
            for (float f : {behind(from(u)), t - kSecondFire - from(u) * 0.35f}) {
                const int frame = int(f / kSparksFor * sparks_.size());
                if (f < 0 || frame >= int(sparks_.size())) continue;
                wall(glow_, x, Y + H, W / fires * 1.6f, H * 0.4f, {1.f, 0.9f, 0.75f}, 0.4f * std::min(1.f, f * 12) * (1 - ramp(f, 1.f, 0.4f)) * here);
                wall(sparks_[frame], x, Y + H - tall / 2, tall * 0.42f, tall, kWhite, here);
            }
        }
        // The name, clear of the sparks.
        const float late = behind(1), badge = std::min(H * 0.13f, W * 0.2f);
        const float nameH = std::min(H * 0.11f, W * 0.62f * 170 / 1400), nameW = nameH * 1400 / 170, ny = wy + h / 2 + H * 0.02f + std::max(name_ ? nameH : 0.f, emblem_ ? badge : 0.f) / 2;
        wall(name_, mid, ny, nameW, nameH, kWhite, ramp(late, 0, 0.3f) * here);
        if (emblem_) {
            const float in = ramp(late, 0, 0.12f) * here, e = badge * (1 + 0.5f * (1 - easeOut(clamp01(late / 0.3f))));
            for (int side = name_ ? -1 : 0; side <= (name_ ? 1 : 0); side += 2) wall(emblem_, mid + side * (nameW + badge) / 2, ny, e, e, kWhite, in);
        }
    }
    if (!ball_.empty() && b > 0 && b < 1) {
        const Picture& pic = c_->scene->ball[0];
        const float step = t * ball_.size(), x = q.toRight ? ball : 1 - ball;
        sprite(ball_[size_t(step) % ball_.size()], X + x * W, Y + H * (0.54f - 0.04f * std::sin(b * kPi)), ballW, ballW * pic.h / pic.w, (b * 0.3f - 0.12f) * 57.f * (q.toRight ? 1 : -1), kWhite, 1);
    }
}

}  // namespace mosaic
