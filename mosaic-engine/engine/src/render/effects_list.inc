// The animated backgrounds, in the order the editor lists them. See effects.hpp.
// {id, name, about, origin, largest size drawn, colours, code}

{"pour", "Fresh pour", "A cold pint up close: bubbles rising into the foam.", "new", kFine,
 {{{0.98f, 0.62f, 0.08f}, {0.55f, 0.20f, 0.02f}, {1.00f, 0.95f, 0.82f}}}, R"SHADER(
float bubbles(float2 p, float t, float size, float z) {
    float2 q = p / size;
    float col = floor(q.x);
    float speed = 0.5 + 0.9 * fxHash2(float2(col, 1.0), z);
    q.y -= t * speed * 0.12 / size + 40.0 * fxHash2(float2(col, 2.0), z);
    float row = floor(q.y);
    float h = fxHash2(float2(col, row), z + 3.0);
    if (h > 0.42) return 0.0;
    float r = 0.10 + 0.55 * h;
    float2 at = float2(0.5 + 0.16 * sin(t * 1.3 + 6.28 * fxHash2(float2(col, row), z + 5.0)), 0.5);
    float2 d = (float2(q.x - col, q.y - row) - at) / r;
    float len = length(d);
    float rim = smoothstep(1.0, 0.86, len) * smoothstep(0.45, 1.0, len);
    float glint = smoothstep(0.30, 0.05, length(d - float2(-0.38, 0.42)));
    return rim * 0.55 + glint * 0.9;
}
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float y = p.y + 0.5;
    float glow = fxNoise3(float2(p.x * 1.1, p.y * 0.7 - t * 0.03), t * 0.08);
    float3 col = lerp(b, a, saturate(y * 0.75 + 0.55 * glow - 0.1));
    col = col * (0.75 + 0.35 * glow);
    float up = smoothstep(-0.1, 0.5, y);
    float bub = bubbles(p, t, 0.022, 1.0) * 0.5 + bubbles(p + 0.31, t * 1.15, 0.040, 9.0) * 0.8 + bubbles(p + 0.77, t * 1.3, 0.085, 17.0);
    col += lerp(a, c, 0.7) * bub * (0.35 + 0.5 * up);
    // The head: a slow, lumpy edge with small cells in it.
    float edge = 0.685 + 0.030 * sin(p.x * 3.0 + t * 0.25) + 0.045 * fxNoise3(float2(p.x * 7.0, 1.0), t * 0.2);
    float foam = smoothstep(edge - 0.012, edge + 0.012, y);
    float cells = fxNoise3(p * 38.0, t * 0.35) * 0.6 + fxNoise3(p * 90.0, t * 0.5 + 4.0) * 0.4;
    float3 head = lerp(c, lerp(c, a, 0.35), 0.75 * (1.0 - cells)) * lerp(0.90, 1.04, smoothstep(edge, edge + 0.12, y));
    col = lerp(col * (1.0 - 0.25 * smoothstep(edge - 0.07, edge, y)), head, foam);
    return col;
}
)SHADER"},

{"stadium", "Stadium night", "Floodlights and drifting haze over a striped field.", "new", kMedium,
 {{{0.80f, 0.90f, 1.00f}, {0.05f, 0.40f, 0.14f}, {0.05f, 0.10f, 0.26f}}}, R"SHADER(
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float wide = res.x / res.y;
    float hor = -0.10;
    float haze = fxFbm(float2(p.x * 1.6 - t * 0.05, p.y * 2.6), t * 0.05);
    float3 col = c * (0.35 + 0.9 * smoothstep(0.65, -0.15, p.y)) * (0.7 + 0.6 * haze);
    if (p.y < hor) {
        float z = 0.16 / (hor - p.y + 0.015);
        float distant = smoothstep(0.02, 0.16, hor - p.y);  // the stripes blur together far away
        float s = p.x * z * 1.3 + 0.5;  // mown stripes running away from us
        float stripe = lerp(0.5, smoothstep(0.02, 0.02 + 0.05 * z, 0.25 - abs(frac(s) - 0.5) + 0.02), distant);
        float blades = 0.85 + 0.3 * fxNoise(float2(p.x * 160.0 * z, p.y * 260.0));
        float mark = smoothstep(0.035 + 0.02 * z, 0.015, abs(frac(z * 1.1) - 0.5)) * 0.55 * distant;
        float lit = 0.40 + 0.75 * smoothstep(0.0, 0.35, hor - p.y);
        col = b * lerp(0.62, 1.0, stripe) * blades * lit + a * mark * lit;
        col = lerp(col, a * 0.35, exp(-(hor - p.y) * 16.0) * 0.6);
    } else {
        // The stand: a dark band of seats with a few phone lights in it.
        float top = 0.02 + 0.05 * p.x * p.x / (wide * wide * 0.25);
        if (p.y < top) {
            float2 cell = floor(p * 150.0);
            float2 off = frac(p * 150.0) - 0.5;
            float h = fxHash2(cell, 4.0);
            float on = step(0.985, h) * (0.5 + 0.5 * sin(t * (0.6 + h) + h * 900.0));
            col = c * 0.30 + a * 0.04 * fxHash2(cell, 2.0) + a * on * 1.1 * smoothstep(0.45, 0.10, length(off));
        }
    }
    // Four towers, each a bank of lamps, a glow and a slow beam.
    for (int i = 0; i < 4; i++) {
        float k = float(i);
        float x = (k - 1.5) * wide * 0.29;
        float2 at = float2(x, 0.215 - 0.02 * abs(k - 1.5));
        float2 d = p - at;
        float bank = 0.0;
        float2 q = float2(d.x / 0.026, d.y / 0.026);
        if (abs(q.x) < 2.5 && abs(q.y) < 1.5) {
            float2 f = frac(q + 0.5) - 0.5;
            bank = smoothstep(0.42, 0.20, length(f));
        }
        float r = length(d);
        float toward = atan2(-x * 0.55 - d.x * 0.0, 1.0) + 0.12 * sin(t * 0.17 + k * 2.1);
        float2 axis = float2(sin(toward), -cos(toward));
        float along = dot(d, axis);
        float side = abs(d.x * axis.y - d.y * axis.x);
        float beam = along > 0.0 ? exp(-side * side / (0.0025 + 0.05 * along * along)) * exp(-along * 1.5) : 0.0;
        col += a * (bank * 1.1 + 0.020 / (r * r * 6.0 + 0.030) + beam * (0.10 + 0.35 * haze));
    }
    return col;
}
)SHADER"},

{"flag", "Team flag", "Cloth in three colours rippling in the wind. Set it to a team's colours.", "new", kMedium,
 {{{0.72f, 0.04f, 0.10f}, {0.93f, 0.93f, 0.95f}, {0.03f, 0.12f, 0.36f}}}, R"SHADER(
float cloth(float2 p, float t) {
    float w = fxNoise3(p * float2(0.9, 0.7) - float2(t * 0.25, 0.0), t * 0.15);
    return 0.55 * sin(p.x * 4.2 + p.y * 1.7 - t * 1.25 + 3.0 * w) + 0.28 * sin(p.x * 8.3 - p.y * 3.1 - t * 1.9 + 4.0 * w) + 0.5 * w;
}
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float h = cloth(p, t);
    float e = 0.004;
    float2 slope = float2(cloth(p + float2(e, 0.0), t) - h, cloth(p + float2(0.0, e), t) - h) / e;
    float2 q = p + slope * 0.012 + float2(0.0, 0.035 * h);
    float s = (q.y + q.x * 0.22) * 3.0 + 0.5;  // three broad diagonal bands, repeating
    float k = s - 3.0 * floor(s / 3.0);
    float w = 0.012;
    float3 dye = lerp(a, b, smoothstep(1.0 - w, 1.0 + w, k));
    dye = lerp(dye, c, smoothstep(2.0 - w, 2.0 + w, k));
    dye = lerp(dye, a, smoothstep(3.0 - w, 3.0, k));
    float3 n = normalize(float3(-slope.x * 0.16, -slope.y * 0.16, 1.0));
    float3 l = normalize(float3(-0.55, 0.5, 0.75));
    float lit = saturate(dot(n, l));
    float shine = pow(saturate(dot(n, normalize(l + float3(0.0, 0.0, 1.0)))), 28.0);
    float weave = 0.97 + 0.03 * sin(q.x * 900.0) * sin(q.y * 900.0);
    return dye * (0.22 + 0.95 * lit) * weave + shine * 0.16;
}
)SHADER"},

{"citylights", "City lights", "Out-of-focus street lights drifting past at night.", "new", kSoft,
 {{{1.00f, 0.56f, 0.18f}, {0.95f, 0.18f, 0.30f}, {0.22f, 0.55f, 1.00f}}}, R"SHADER(
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float3 col = lerp(c * 0.05, b * 0.07, smoothstep(0.5, -0.5, p.y));
    for (int layer = 0; layer < 4; layer++) {
        float k = float(layer);
        float size = 0.17 + 0.075 * k;
        float2 q = p / size + float2(t * (0.05 + 0.035 * k), 0.13 * k);
        float2 cell = floor(q);
        for (int j = -1; j <= 1; j++) {
            for (int i = -1; i <= 1; i++) {
                float2 id = cell + float2(float(i), float(j));
                float h = fxHash2(id, k);
                if (h > 0.55) continue;
                float2 at = id + 0.5 + 0.7 * (float2(fxHash2(id, k + 10.0), fxHash2(id, k + 20.0)) - 0.5);
                float r = 0.24 + 0.34 * fxHash2(id, k + 30.0);
                float d = length(q - at) / r;
                float soft = 0.05 + 0.07 * k;
                float disc = smoothstep(1.0, 1.0 - soft, d) * (0.55 + 0.45 * smoothstep(0.55, 1.0, d));
                float glow = 0.6 + 0.4 * sin(t * (0.25 + 0.5 * h) + h * 60.0);
                float pick = fxHash2(id, k + 40.0);
                float3 tint = pick < 0.45 ? a : pick < 0.72 ? b : pick < 0.92 ? c : float3(1.0, 0.95, 0.85);
                float low = smoothstep(0.75, -0.25, p.y);
                col += tint * disc * glow * (0.30 - 0.045 * k) * (0.35 + 0.8 * low);
            }
        }
    }
    return col;
}
)SHADER"},

{"northern", "Northern sky", "Tall curtains of light over a dark tree line.", "new", kMedium,
 {{{0.10f, 0.95f, 0.55f}, {0.15f, 0.45f, 0.95f}, {0.65f, 0.20f, 0.85f}}}, R"SHADER(
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float3 col = lerp(b * 0.10, float3(0.004, 0.006, 0.02), smoothstep(-0.5, 0.35, p.y));
    float2 cell = floor(p * 90.0);
    float star = fxHash2(cell, 1.0);
    if (star > 0.988) {
        float2 f = frac(p * 90.0) - 0.5;
        col += smoothstep(0.32, 0.0, length(f)) * (0.35 + 0.35 * sin(t * (0.5 + 2.0 * fxHash2(cell, 2.0)) + star * 4000.0)) * smoothstep(-0.3, 0.3, p.y);
    }
    for (int i = 0; i < 3; i++) {
        float k = float(i);
        float x = p.x * (0.75 + 0.2 * k) + k * 3.7;
        float foot = -0.20 + 0.12 * k + 0.26 * (fxNoise3(float2(x * 0.9 + t * 0.03, k), t * 0.045) - 0.4) + 0.05 * sin(x * 3.1 + t * 0.16);
        float fold = fxNoise3(float2(x * 5.5 + 2.0 * fxNoise3(float2(x * 1.4, 9.0), t * 0.08), k + 5.0), t * 0.13);
        float ray = fxNoise3(float2(x * 34.0, k + 2.0), t * 0.35) * 0.45 + 0.55;
        float up = p.y - foot;
        float tall = 0.16 + 0.34 * fold;
        float body = smoothstep(-0.015, 0.035, up) * exp(-max(up, 0.0) / tall);
        float3 tint = lerp(a, lerp(b, c, saturate(up * 3.0 - 0.6)), smoothstep(0.02, 0.38, up));
        col += tint * body * ray * (0.25 + 0.95 * fold) * (0.95 - 0.2 * k);
    }
    // Trees: pointed shapes of different heights.
    float g = p.x * 26.0;
    float id = floor(g);
    float land = -0.42 + 0.03 * sin(p.x * 2.3) + 0.03 * fxNoise(float2(p.x * 3.0, 3.0));
    float tree = land;
    for (int j = -1; j <= 1; j++) {
        float n = id + float(j);
        float h = 0.035 + 0.085 * fxHash2(float2(n, 0.0), 8.0);
        float away = abs(g - n - 0.5 - 0.5 * (fxHash2(float2(n, 0.0), 9.0) - 0.5));
        float jag = 0.012 * abs(frac((p.y - land) * 70.0) - 0.5);
        tree = max(tree, land + h * (1.0 - away * 1.35) - jag);
    }
    return col * smoothstep(tree - 0.002, tree + 0.002, p.y);
}
)SHADER"},

{"silk", "Silk", "Slow folds of satin with a soft sheen.", "new", kSoft,
 {{{0.10f, 0.22f, 0.75f}, {0.45f, 0.10f, 0.62f}, {0.80f, 0.85f, 1.00f}}}, R"SHADER(
float drape(float2 p, float t) {
    float2 w = float2(fxNoise3(p * 1.1, t * 0.10), fxNoise3(p * 1.1 + 5.0, t * 0.08));
    float2 q = fxTurn(p, 0.5) + 0.9 * w;
    return sin(q.x * 5.2 + 2.0 * sin(q.y * 1.7 + t * 0.12) + t * 0.18) + 0.40 * sin(q.y * 6.0 - q.x * 3.1 - t * 0.15 + 3.0 * w.x);
}
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float e = 0.006;
    float h = drape(p, t);
    float2 g = float2(drape(p + float2(e, 0.0), t) - h, drape(p + float2(0.0, e), t) - h) / e;
    float3 n = normalize(float3(-g.x * 0.12, -g.y * 0.12, 1.0));
    float3 l = normalize(float3(-0.4, 0.65, 0.65));
    float d = saturate(dot(n, l));
    float s = saturate(dot(n, normalize(l + float3(0.0, 0.0, 1.0))));
    float3 dye = lerp(a, b, smoothstep(-1.0, 1.1, h + 0.5 * sin(p.x * 1.2 + t * 0.07)));
    return dye * (0.30 + 1.15 * d * d) + c * (0.34 * pow(s, 26.0) + 0.08 * pow(s, 5.0) * d);
}
)SHADER"},

{"fireworks", "Fireworks", "Slow bursts over a night sky. No flashes.", "new", kMedium,
 {{{1.00f, 0.70f, 0.20f}, {0.95f, 0.20f, 0.35f}, {0.30f, 0.60f, 1.00f}}}, R"SHADER(
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float wide = res.x / res.y;
    float3 col = c * 0.16 * smoothstep(0.6, -0.6, p.y);
    for (int i = 0; i < 9; i++) {
        float k = float(i);
        float life = t / 5.6 + k / 9.0;
        float n = floor(life);
        float u = life - n;
        float3 seed = float3(k, n, 0.0);
        float2 at = float2((fxHash(seed) - 0.5) * wide * 0.86, -0.02 + 0.36 * fxHash(seed + float3(0.0, 0.0, 1.0)));
        float pick = fxHash(seed + float3(0.0, 0.0, 2.0));
        float3 tint = pick < 0.36 ? a : pick < 0.68 ? b : c;
        if (u < 0.22) {
            // The rocket going up.
            float rise = u / 0.22;
            float2 head = float2(at.x + 0.015 * sin(rise * 9.0), lerp(-0.55, at.y, 1.0 - (1.0 - rise) * (1.0 - rise)));
            float2 d = p - head;
            float tail = d.y < 0.0 ? exp(d.y * 16.0) : 0.0;
            col += lerp(tint, float3(1.0, 0.9, 0.7), 0.5) * (tail * smoothstep(0.004, 0.0, abs(d.x)) * 0.6 + smoothstep(0.007, 0.0, length(d))) * (1.0 - 0.6 * rise);
        } else {
            float v = (u - 0.22) / 0.78;
            float spread = 1.0 - exp(-3.6 * v);
            float size = 0.24 + 0.20 * fxHash(seed + float3(0.0, 0.0, 3.0));
            float2 d = p - at;
            d.y += 0.16 * v * v;  // falls
            float r = length(d) / size;
            if (r < 1.25) {
                float fade = smoothstep(0.0, 0.06, v) * (1.0 - v * v) * (1.0 - 0.45 * v);
                float ang = atan2(d.y, d.x) / 6.28318 + 0.5;
                for (int ring = 0; ring < 3; ring++) {
                    float m = float(ring);
                    float count = 34.0 - 9.0 * m;
                    float s = ang * count + 0.37 * m;
                    float spoke = floor(s);
                    spoke = spoke - count * floor(spoke / count);
                    float h = fxHash(float3(spoke, n * 7.0 + k, m + 5.0));
                    float reach = spread * (1.0 - 0.30 * m) * (0.86 + 0.14 * h);
                    float across = abs(frac(s) - 0.5) / count * 6.28318 * r * size;
                    float back = reach - r;
                    float trail = back > 0.0 ? exp(-back * (5.0 + 9.0 * v)) : 0.0;
                    float tip = smoothstep(0.045, 0.0, abs(back));
                    float glit = 0.6 + 0.4 * sin(t * 5.0 + h * 80.0);
                    col += (tint * trail * 0.75 + lerp(tint, float3(1.0, 1.0, 1.0), 0.55) * tip * glit) * smoothstep(0.0065, 0.0010, across) * fade * 1.8;
                }
                col += tint * 0.16 * exp(-r * r * 2.5) * fade;
            }
        }
    }
    return col;
}
)SHADER"},

{"fireflies", "Fireflies", "Small warm lights wandering through tall grass at dusk.", "new", kMedium,
 {{{0.95f, 0.85f, 0.25f}, {0.05f, 0.24f, 0.20f}, {0.16f, 0.12f, 0.34f}}}, R"SHADER(
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float3 col = lerp(b * 0.75, c * 0.55, smoothstep(-0.45, 0.45, p.y + 0.12 * (fxNoise3(p * 1.4, t * 0.04) - 0.5)));
    float mist = fxFbm(float2(p.x * 1.3 + t * 0.03, p.y * 2.8), t * 0.04);
    col += b * 0.55 * mist * smoothstep(0.25, -0.35, p.y);
    for (int layer = 0; layer < 3; layer++) {
        float k = float(layer);
        float size = 0.13 + 0.07 * k;
        float2 q = p / size + float2(3.0 * k, 0.0);
        float2 cell = floor(q);
        for (int j = -1; j <= 1; j++) {
            for (int i = -1; i <= 1; i++) {
                float2 id = cell + float2(float(i), float(j));
                float h = fxHash2(id, k);
                if (h > 0.62) continue;
                float s = 6.28318 * fxHash2(id, k + 7.0);
                float2 at = id + 0.5 + 0.42 * float2(sin(t * (0.21 + 0.3 * h) + s), sin(t * (0.17 + 0.25 * h) + 2.3 * s));
                float d = length(q - at) * size;
                float on = smoothstep(-0.2, 0.9, sin(t * (0.35 + 0.5 * h) + 5.0 * s));
                col += a * on * (0.000030 / (d * d + 0.000020) * 0.55 + 0.10 * exp(-d * 26.0)) * smoothstep(size * 0.95, 0.0, d);
            }
        }
    }
    // Grass in front, swaying.
    for (int row = 0; row < 3; row++) {
        float k = float(row);
        float dens = 46.0 - 11.0 * k;
        float up = p.y + 0.5;
        float sway = 0.06 * up * (sin(t * 0.7 + p.x * 2.0 + k) + 0.6 * sin(t * 1.1 + p.x * 5.0));
        float g = (p.x + sway + 0.37 * k) * dens;
        float id = floor(g);
        float blade = 0.0;
        for (int j = -1; j <= 1; j++) {
            float n = id + float(j);
            float h = (0.10 + 0.20 * fxHash2(float2(n, k), 3.0)) * (1.15 - 0.22 * k);
            float lean = (fxHash2(float2(n, k), 5.0) - 0.5) * 1.6 * up / h;
            float half_w = 0.42 * (1.0 - up / h);
            blade = max(blade, smoothstep(half_w, half_w - 0.12, abs(g - n - 0.5 - lean)) * step(up, h));
        }
        col = lerp(col, b * (0.30 - 0.11 * k), blade);
    }
    return col;
}
)SHADER"},

{"liquid", "Liquid colour", "Three colours folding through each other.", "club", kSoft,
 {{{0.05f, 0.75f, 0.95f}, {0.80f, 0.15f, 0.85f}, {1.00f, 0.55f, 0.20f}}}, R"SHADER(
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float2 q = p * 1.7;
    float s = t * 0.18;
    float2 w = float2(fxFbm(q, s), fxFbm(q + 4.3, s + 2.0));
    float2 z = float2(fxFbm(q + 2.2 * w + 1.7, s * 0.8), fxFbm(q + 2.2 * w + 8.3, s * 0.7));
    float n = fxFbm(q + 2.0 * z, s * 0.5);
    float3 col = lerp(a, b, smoothstep(0.3, 0.7, w.x));
    col = lerp(col, c, smoothstep(0.45, 0.75, z.y));
    float edge = smoothstep(0.02, 0.0, abs(n - 0.5)) * 0.3;
    return col * pow(smoothstep(0.22, 0.8, n), 1.6) * 1.3 + edge * col;
}
)SHADER"},

{"smoke", "Smoke flow", "Two colours of smoke curling around each other.", "club", kSoft,
 {{{0.10f, 0.45f, 1.00f}, {1.00f, 0.20f, 0.35f}, {0.02f, 0.02f, 0.05f}}}, R"SHADER(
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    // Follow the swirl backwards a few steps, then see which side the smoke came from.
    float2 q = p;
    float s = t * 0.10;
    for (int i = 0; i < 5; i++) {
        float e = 0.06;
        float2 k = q * 1.5 + float2(s * 0.6, -s * 0.4);
        float h = fxNoise3(k, s);
        float2 g = float2(fxNoise3(k + float2(e, 0.0), s) - h, fxNoise3(k + float2(0.0, e), s) - h) / e;
        q += float2(g.y, -g.x) * 0.17;
    }
    float d = fxFbm(q * float2(1.6, 2.6) + float2(0.0, -s * 1.5), s * 0.8);
    float wisps = fxFbm(q * 4.5 + 3.0, s * 1.4);
    float body = smoothstep(0.34, 0.78, d * 0.72 + wisps * 0.38);
    float side = smoothstep(-0.35, 0.35, q.x * 0.7 + 0.9 * (fxNoise3(q * 1.2 + 9.0, s) - 0.5));
    return c + lerp(a, b, side) * body * (0.55 + 0.75 * wisps);
}
)SHADER"},

{"paper", "Paper layers", "Sheets of cut paper stacked into slow hills.", "club", kFine,
 {{{1.00f, 0.62f, 0.38f}, {0.72f, 0.16f, 0.36f}, {0.16f, 0.06f, 0.30f}}}, R"SHADER(
float lift(float2 p, float t) {
    float2 k = p * 1.5 + 3.0;
    float s = t * 0.07;
    float2 w = float2(fxNoise(k * 0.9 + float2(s, 3.1)), fxNoise(k * 0.9 + float2(7.3, -s)));
    float f = fxNoise(k * 0.75 + 1.6 * w + float2(-s * 0.6, s * 0.4)) * 0.78 + fxNoise(k * 1.9 + w + s) * 0.22;
    return clamp((f - 0.2) / 0.6, 0.0, 0.999) * 9.0;
}
float3 sheet(float n, float3 a, float3 b, float3 c) {
    float x = saturate(n / 8.0);
    float3 col = lerp(c * 0.5, b * 0.85, smoothstep(0.0, 0.55, x));
    return lerp(col, lerp(a, float3(1.0, 1.0, 1.0), 0.30), smoothstep(0.5, 1.0, x));
}
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float x = lift(p, t);
    float n = floor(x);
    float e = 1.0 / res.y;
    float slope = length(float2(lift(p + float2(e, 0.0), t) - x, lift(p + float2(0.0, e), t) - x));
    float w = clamp(slope * 1.5, 0.004, 1.0);
    float3 col = lerp(sheet(n - 1.0, a, b, c), sheet(n, a, b, c), smoothstep(0.0, w, x - n));
    float2 l = float2(0.447, 0.894);
    float s = 0.5 * smoothstep(0.0, 0.25, lift(p + l * 0.012, t) - n - 1.0) + 0.3 * smoothstep(0.0, 0.25, lift(p + l * 0.030, t) - n - 1.0) +
              0.2 * smoothstep(0.0, 0.25, lift(p + l * 0.060, t) - n - 1.0);
    return col * (1.0 - 0.6 * s) + 0.05 * smoothstep(0.0, 0.3, n - lift(p - l * 0.004, t));
}
)SHADER"},

{"blocks", "Solid blocks", "A floor of square columns rising and falling in waves.", "club", kFine,
 {{{0.20f, 0.45f, 1.00f}, {0.65f, 0.85f, 1.00f}, {0.06f, 0.06f, 0.30f}}}, R"SHADER(
float tallAt(float2 cell, float t) {
    float2 k = (cell + 0.5 + t * 0.35) * 0.09;
    float s = t * 0.7;
    float f = 0.5 + 0.5 * sin(k.x * 2.3 + s * 0.6 + 1.4 * sin(k.y * 1.6 - s * 0.35)) * cos(k.y * 2.0 - s * 0.45 + 0.8 * sin(k.x * 1.1 + s * 0.2));
    f = lerp(f, fxNoise3(k * 1.4, s * 0.12), 0.3);
    return smoothstep(0.14, 0.86, f) * 0.95;
}
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float3 d = normalize(float3(-0.55, -0.62, -0.56));
    float3 r = normalize(cross(d, float3(0.0, 1.0, 0.0)));
    float3 u = cross(r, d);
    float top = 3.0;
    float3 o = (r * p.x + u * p.y) * 12.0 - d * 50.0;
    float3 q = o + d * ((top - o.y) / d.y);
    float2 cell = floor(float2(q.x, q.z));
    float2 inv = float2(1.0 / abs(d.x), 1.0 / abs(d.z));
    float2 side = float2((q.x - cell.x) * inv.x, (q.z - cell.y) * inv.y);  // both go towards lower numbers
    float tc = 0.0;
    float f = 0.0;
    float face = 0.0;  // 0 top, 1 and 2 the sides
    for (int i = 0; i < 26; i++) {
        f = tallAt(cell, t);
        float h = f * top;
        if (q.y + d.y * tc <= h) break;
        if (q.y + d.y * min(side.x, side.y) <= h) {
            tc = (h - q.y) / d.y;
            face = 0.0;
            break;
        }
        if (side.x < side.y) {
            tc = side.x;
            side.x += inv.x;
            cell.x -= 1.0;
            face = 1.0;
        } else {
            tc = side.y;
            side.y += inv.y;
            cell.y -= 1.0;
            face = 2.0;
        }
    }
    float3 hit = q + d * tc;
    float3 col = lerp(c * 0.6, a * 0.9, smoothstep(0.0, 0.5, f));
    col = lerp(col, lerp(b, float3(1.0, 1.0, 1.0), 0.2), smoothstep(0.55, 1.0, f));
    if (face < 0.5) {
        float2 e = abs(frac(float2(hit.x, hit.z)) - 0.5);
        return col * lerp(0.6, 1.0, smoothstep(0.5, 0.46, max(e.x, e.y)));
    }
    return col * (face < 1.5 ? 0.62 : 0.40);
}
)SHADER"},

{"contour", "Contour lines", "Map lines drifting over a dark landscape.", "club", kFine,
 {{{0.10f, 0.85f, 0.80f}, {0.35f, 0.45f, 1.00f}, {1.00f, 0.45f, 0.30f}}}, R"SHADER(
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float2 q = p * 1.5;
    float s = t * 0.09;
    float n = fxFbm(q, s) * 24.0 + t * 0.25;
    float e = 1.5 / 900.0;
    float slope = length(float2(fxFbm(q + float2(e, 0.0), s) - fxFbm(q - float2(e, 0.0), s), fxFbm(q + float2(0.0, e), s) - fxFbm(q - float2(0.0, e), s))) * 24.0 / (2.0 * e);
    float away = (0.5 - abs(frac(n) - 0.5)) / max(slope * 1.5, 0.35);  // picture heights from the nearest line
    float body = smoothstep(0.0030, 0.0012, away) + 0.22 * exp(-away * 150.0);
    float k = floor(n + 0.5);
    k = k - 3.0 * floor(k / 3.0);
    float3 col = k < 0.5 ? a : k < 1.5 ? b : c;
    float k2 = floor(n) - 3.0 * floor(floor(n) / 3.0);
    float3 land = k2 < 0.5 ? a : k2 < 1.5 ? b : c;
    return col * body + land * 0.07;
}
)SHADER"},

{"dots", "Dot pulse", "Rows of dots swelling as slow rings pass through.", "club", kFine,
 {{{1.00f, 0.25f, 0.45f}, {1.00f, 0.60f, 0.15f}, {0.45f, 0.25f, 1.00f}}}, R"SHADER(
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float g = 26.0;
    float2 q = p * g;
    float2 id = floor(q);
    float2 f = q - id - 0.5;
    float2 at = (id + 0.5) / g;
    float r = length(at);
    float v = 0.5 + 0.5 * sin(r * 9.0 - t * 1.1 + 3.0 * fxNoise3(at * 2.2, t * 0.15));
    float size = 0.10 + 0.36 * sqrt(v);
    float aa = 1.5 * g / res.y;
    float disc = smoothstep(size + aa, size - aa, length(f));
    float3 col = lerp(a, b, 0.5 + 0.5 * sin(at.x * 2.5 + t * 0.3));
    col = lerp(col, c, smoothstep(0.35, 1.1, r));
    return col * disc * (0.25 + 0.85 * v);
}
)SHADER"},

{"warp", "Star warp", "Streaks of light rushing outward.", "club", kMedium,
 {{{0.45f, 0.65f, 1.00f}, {0.85f, 0.40f, 1.00f}, {0.30f, 0.95f, 0.95f}}}, R"SHADER(
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float3 col = float3(0.0, 0.0, 0.0);
    float ang = atan2(p.y, p.x) / 6.28318 + 0.5;
    float r = length(p);
    for (int k = 0; k < 4; k++) {
        float f = float(k);
        float n = 70.0 + f * 27.0;
        float s = ang * n;
        float id = floor(s);
        float h = fxHash2(float2(id, f), 1.0);
        float z = frac(h * 9.0 + t * (0.05 + 0.08 * h));
        float at = pow(z, 2.5) * 1.7;
        float len = 0.02 + 0.28 * z;
        float streak = smoothstep(at - len, at, r) * smoothstep(at + 0.004, at, r);
        float w = abs(frac(s) - 0.5) / n * 6.28318 * r;
        float thin = smoothstep(0.0012 + 0.0035 * z, 0.0, w);
        col += (h < 0.33 ? a : h < 0.66 ? b : h < 0.85 ? c : float3(1.0, 1.0, 1.0)) * streak * thin * (0.35 + z);
    }
    return col + lerp(b, a, 0.5) * 0.012 / (r + 0.07) + b * 0.03;
}
)SHADER"},

{"sunset", "Retro sunset", "A striped sun over an endless neon grid.", "club", kFine,
 {{{0.10f, 0.85f, 1.00f}, {1.00f, 0.20f, 0.65f}, {1.00f, 0.75f, 0.20f}}}, R"SHADER(
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float y = -0.06 - p.y;
    if (y > 0.0) {
        float z = 0.28 / (y + 0.012);
        float x = p.x * z * 3.2;
        float wz = 3.0 * z * z / (0.28 * res.y);
        float gz = 0.5 - abs(frac(z * 1.6 + t * 0.35) - 0.5);
        float gx = 0.5 - abs(frac(x) - 0.5);
        float lz = smoothstep(0.020 + 1.6 * wz, 0.0, gz) / (1.0 + 12.0 * wz);
        float wx = 3.2 * z / res.y * 1.5;
        float lx = smoothstep(0.020 + wx, 0.0, gx) / (1.0 + 6.0 * wx);
        float fade = smoothstep(0.0, 0.14, y);
        return lerp(b, a, saturate(y * 2.4)) * max(lz, lx) * fade + b * 0.35 * exp(-y * 11.0) + a * 0.03;
    }
    float2 s = p - float2(0.0, 0.15);
    float r = 0.235;
    float d = length(s);
    float aa = 1.5 / res.y;
    float disc = smoothstep(r + aa, r - aa, d);
    float gap = smoothstep(0.10, -0.24, s.y) * 0.62;  // the cuts widen towards the horizon
    float bars = frac(s.y * 22.0 - t * 0.12);
    float cut = s.y > 0.08 ? 1.0 : smoothstep(gap, gap + 22.0 * aa * 1.5, bars) * smoothstep(1.0, 1.0 - 22.0 * aa * 1.5, bars);
    float3 col = lerp(b * 0.22, float3(0.02, 0.01, 0.07), smoothstep(0.0, 0.5, -y));
    float2 cell = floor(p * 110.0);
    float h = fxHash2(cell, 3.0);
    if (h > 0.992) col += smoothstep(0.35, 0.0, length(frac(p * 110.0) - 0.5)) * (0.45 + 0.3 * sin(t * h * 1.5 + h * 7000.0));
    col += b * 0.32 * exp(-max(0.0, d - r) * 7.0);
    col = lerp(col, lerp(b, c, saturate((s.y + r) / (2.0 * r))), disc * cut);
    float ridge = 0.015 + 0.13 * fxNoise(float2(p.x * 3.2 + 4.0, 1.0)) * smoothstep(0.15, 0.75, abs(p.x)) + 0.03 * fxNoise(float2(p.x * 11.0, 2.0)) * smoothstep(0.2, 0.6, abs(p.x));
    return lerp(col, lerp(float3(0.02, 0.01, 0.06), b * 0.25, smoothstep(0.06, 0.0, -y)), smoothstep(ridge + aa, ridge - aa, -y));
}
)SHADER"},

{"kaleido", "Kaleidoscope", "A slow mirrored pattern that never repeats.", "club", kMedium,
 {{{0.95f, 0.25f, 0.55f}, {0.20f, 0.35f, 0.95f}, {1.00f, 0.80f, 0.35f}}}, R"SHADER(
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float wedge = 6.28318 / 9.0;
    float r = length(p);
    float ang = atan2(p.y, p.x) + t * 0.05;
    ang = abs(ang - wedge * floor(ang / wedge) - wedge * 0.5);
    float2 q = float2(cos(ang), sin(ang)) * r * 3.0;
    q += 0.5 * float2(sin(t * 0.21), cos(t * 0.16));
    float v = fxFbm(q * 1.6, t * 0.10);
    float w = sin(q.x * 7.0 + v * 8.0 - t * 0.45) * sin(q.y * 8.0 + t * 0.32);
    float3 col = lerp(a, b, smoothstep(-0.4, 0.4, w));
    col = lerp(col, c, smoothstep(0.5, 0.75, v));
    return col * smoothstep(0.02, 0.5, abs(w)) * smoothstep(1.9, 0.2, r);
}
)SHADER"},

{"glyphs", "Glyph field", "Clouds of typed characters, from your js-effects.", "club", kFine,
 {{{0.10f, 0.80f, 1.00f}, {0.65f, 0.30f, 1.00f}, {1.00f, 1.00f, 1.00f}}}, R"SHADER(
// Ten characters from thin to dense, 5 x 6 dots each, one bit a dot (top left first).
uint glyph(uint n) {
    return n == 0u ? 0x00000000u : n == 1u ? 0x00000080u : n == 2u ? 0x00400080u : n == 3u ? 0x00070000u : n == 4u ? 0x00471000u :
           n == 5u ? 0x01575400u : n == 6u ? 0x1D18C62Eu : n == 7u ? 0x15F52BEAu : n == 8u ? 0x1D5BD20Eu : 0x3FBAD77Fu;
}
float3 effect(float2 p, float2 res, float t, float3 a, float3 b, float3 c) {
    float rows = 54.0;
    float2 g = float2(p.x * rows * 1.55, p.y * rows);
    float2 cell = floor(g);
    float2 f = g - cell;
    float2 at = float2((cell.x + 0.5) / (rows * 1.55), (cell.y + 0.5) / rows) * 2.4;
    float s = t * 0.10;
    float2 w = float2(fxFbm(at, s), fxFbm(at + 5.2, s + 1.7));
    float v = smoothstep(0.34, 0.72, fxFbm(at + 1.7 * w, s * 0.6));
    float shade = smoothstep(0.25, 0.75, fxNoise3(at * 0.6 + 11.3, t * 0.06));
    float n = min(floor(v * 10.0), 9.0);
    float2 d = float2(f.x * 6.0, (1.0 - f.y) * 7.0);
    float2 i = floor(d);
    float on = 0.0;
    if (i.x < 5.0 && i.y < 6.0) on = float((glyph(uint(n)) >> uint(29.0 - i.y * 5.0 - i.x)) & 1u);
    float3 dye = lerp(a, b, smoothstep(0.40, 0.60, shade));
    float3 ink = lerp(dye * (0.35 + 1.0 * v), c, smoothstep(0.85, 1.0, v) * 0.6);
    return lerp(dye * v * v * 0.22 + float3(0.008, 0.008, 0.02), ink, on);
}
)SHADER"},
