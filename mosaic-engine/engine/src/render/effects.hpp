// Animated backgrounds: pictures the GPU draws from a formula, so they need no file, no decoding
// and no NDI stream.
//
// Every effect is one function written in the syntax HLSL, MSL and (with the prelude below) GLSL
// share, so the engine and the editor's previews run the same code:
//
//   float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c)
//     p    position, (0, 0) in the middle, y up, 1 = the picture's height
//     res  the picture's size in pixels
//     t    seconds, already multiplied by the chosen speed
//     a..c the chosen colours
//
// All of it is Bluvu's own code. "Glyph field", "Solid blocks", "Paper layers" and "Smoke flow"
// follow vlad907/js-effects; those marked (club) follow club mode. Do not add shaders copied from
// elsewhere without a licence that allows shipping them in a product.
//
// Kept out of shaders.hpp on purpose: the effects are compiled one at a time, when first chosen.
#pragma once

#include <array>
#include <string>
#include <vector>

namespace mosaic::effects {

inline constexpr const char* kGlslPrelude = R"SHADER(#version 300 es
precision highp float;
precision highp int;
#define float2 vec2
#define float3 vec3
#define float4 vec4
#define int3 ivec3
#define uint3 uvec3
#define lerp mix
#define frac fract
#define atan2 atan
#define saturate(x) clamp(x, 0.0, 1.0)
)SHADER";

inline constexpr const char* kGlslEntry = R"SHADER(
uniform vec2 uRes;
uniform float uTime, uBrightness, uAlpha;
uniform vec3 uA, uB, uC;
out vec4 outColor;
void main() {
    vec2 px = gl_FragCoord.xy;
    outColor = vec4(fxFinish(effect((px - uRes * 0.5) / uRes.y, uRes, uTime, uA, uB, uC), px, uBrightness), uAlpha);
}
)SHADER";

// How the engine wraps an effect: kCommon + its code + one of these. The settings travel in the
// renderer's Uniforms (renderer.hpp): fparams = time, brightness, -, opacity; bg, grade0, grade1 = colours.
inline constexpr const char* kUniforms = R"SHADER(
struct Uniforms {
    float4 dstRect;
    float4 crop;
    float4 sizes;
    float4 bg;
    float4 fparams;
    uint4 iparams;
    float4 xform;
    float4 grade0;
    float4 grade1;
};
)SHADER";

inline constexpr const char* kHlslEntry = R"SHADER(
cbuffer CB : register(b0) { Uniforms u; };
float4 ps_effect(float4 pos : SV_Position) : SV_Target {
    float2 px = float2(pos.x, u.sizes.w - pos.y);
    float3 c = effect((px - u.sizes.zw * 0.5) / u.sizes.w, u.sizes.zw, u.fparams.x, u.bg.xyz, u.grade0.xyz, u.grade1.xyz);
    return float4(fxFinish(c, px, u.fparams.y), u.fparams.w);
}
)SHADER";

inline constexpr const char* kMetalEntry = R"SHADER(
struct VOut { float4 pos [[position]]; };
vertex VOut vs_main(uint vid [[vertex_id]]) {
    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));
    VOut o;
    o.pos = float4(p * 2.0 - 1.0, 0.0, 1.0);
    return o;
}
fragment float4 ps_effect(VOut in [[stage_in]], constant Uniforms& u [[buffer(0)]]) {
    float2 px = float2(in.pos.x, u.sizes.w - in.pos.y);
    float3 c = effect((px - u.sizes.zw * 0.5) / u.sizes.w, u.sizes.zw, u.fparams.x, u.bg.xyz, u.grade0.xyz, u.grade1.xyz);
    return float4(fxFinish(c, px, u.fparams.y), u.fparams.w);
}
)SHADER";

inline constexpr const char* kCommon = R"SHADER(
// ---- shared by every effect ----
uint fxMix(uint h) {
    h = (h ^ (h >> 16u)) * 0x7feb352du;
    h = (h ^ (h >> 15u)) * 0x846ca68bu;
    return h ^ (h >> 16u);
}
// 0..1 for a whole-numbered position; the same on every GPU (no sin()).
float fxHash(float3 cell) {
    uint3 u = uint3(int3(cell));
    return float(fxMix(u.x * 73856093u ^ u.y * 19349663u ^ u.z * 83492791u) & 0xffffffu) / 16777216.0;
}
float fxHash2(float2 cell, float z) { return fxHash(float3(cell.x, cell.y, z)); }
float fxLayer(float2 i, float2 f, float z) {
    return lerp(lerp(fxHash2(i, z), fxHash2(i + float2(1.0, 0.0), z), f.x),
                lerp(fxHash2(i + float2(0.0, 1.0), z), fxHash2(i + float2(1.0, 1.0), z), f.x), f.y);
}
// Smooth noise, 0..1.
float fxNoise(float2 p) {
    float2 i = floor(p);
    float2 f = p - i;
    return fxLayer(i, f * f * (3.0 - 2.0 * f), 0.0);
}
// The same, changing over z (time).
float fxNoise3(float2 p, float z) {
    float2 i = floor(p);
    float2 f = p - i;
    f = f * f * (3.0 - 2.0 * f);
    float k = floor(z);
    float w = z - k;
    return lerp(fxLayer(i, f, k), fxLayer(i, f, k + 1.0), w * w * (3.0 - 2.0 * w));
}
float fxFbm(float2 p, float z) {
    float s = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; i++) {
        s += a * fxNoise3(p, z);
        p = float2(p.x * 1.62 - p.y * 1.21, p.x * 1.21 + p.y * 1.62) + 7.1;
        z += 11.3;
        a *= 0.5;
    }
    return s / 0.9375;
}
float2 fxTurn(float2 p, float a) {
    float c = cos(a);
    float s = sin(a);
    return float2(p.x * c - p.y * s, p.x * s + p.y * c);
}
// Bright parts roll off instead of clipping; a last touch of noise hides banding in dark fades.
float3 fxFinish(float3 c, float2 px, float brightness) {
    c = max(c, float3(0.0, 0.0, 0.0)) * brightness;
    float3 over = max(c - 0.85, float3(0.0, 0.0, 0.0));
    c = min(c, float3(0.85, 0.85, 0.85)) + 0.15 * over / (over + 0.15);
    return saturate(c + (fxHash2(floor(px), 77.0) - 0.5) / 255.0);
}
)SHADER";

struct Effect {
    const char* id;
    const char* name;
    const char* about;
    const char* origin;                       // "club" (from club mode) or "new"
    int maxPixels;                            // drawn at most this large, then enlarged: soft pictures need little
    std::array<std::array<float, 3>, 3> colors;  // its own colours
    const char* code;
};

constexpr int kSoft = 1000000, kMedium = 2100000, kFine = 3700000;

inline const std::vector<Effect>& all() {
    static const std::vector<Effect> list = {
#include "effects_list.inc"
    };
    return list;
}

inline const Effect* find(const std::string& id) {
    for (auto& e : all())
        if (id == e.id) return &e;
    return nullptr;
}

}  // namespace mosaic::effects
