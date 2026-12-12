// The setup illustration is baked once per army, using the very same
// aircraft geometry as the match at a much higher sampling density.
#include "m3d_reg.h"
#include "ui.h"

namespace {
constexpr float heading = -0.34f;

float ridge(int x, int layer) {
    // Overlapping ridgelines. Keep the right-hand saddle low under the sun.
    float u = x + 137.f * layer;
    return 12 * sinf(u * .016f) + 6 * sinf(.043f * u) + 2 * sinf(.15f * u) + sinf(.39f * u);
}

Canvas paintHorizon(bool dawn) {
    Canvas c(492, 220);
    Rng r(12901);
    const Color zenith = dawn ? rgb(57, 46, 63) : rgb(21, 48, 79);
    const Color sky = dawn ? rgb(215, 112, 77) : rgb(94, 166, 192);
    const Color sun = dawn ? rgb(255, 196, 107) : rgb(255, 224, 157);
    const Color low = dawn ? rgb(255, 178, 101) : rgb(245, 199, 148);
    const Color near = rgb(16, 34, 52);
    for (int i = 0; i < c.h; i++) {
        float t = i / 155.f;
        Color tint = t < .68f ? mix(zenith, sky, t / .68f) : mix(sky, low, std::min(1.f, (t - .68f) / .32f));
        c.fillRect(0, i, c.w, 1, tint);
    }
    c.glow(402, 106, 155, rgb(sun.r, sun.g, sun.b, 213));
    c.fillCircle(402, 106, 44, rgb(255, 239, 189));

    // Frayed, backlit cirrus banks, broken into fine horizontal streaks.
    for (int i = 0; i < 22; i++) {
        int x = r.range(10, 510), y = r.range(36, 153);
        int span = r.range(30, 112);
        for (int n = 0; n < 32; ++n) {
            int dx = r.range(-span, span);
            int h = int(7.f * (1.f - std::abs(dx) / float(span)));
            int j = y - dx / 12 - r.range(0, h);
            c.line(x + dx, j, x + dx + r.range(9, 56), j - 2, rgb(255, 232, 196, j >= y - 1 ? 48 : 19));
        }
    }
    for (int l = 0; l < 4; ++l) {
        Color crag = mix(dawn ? rgb(183, 98, 80) : rgb(117, 143, 157), near, l * .29f);
        for (int x = 0; x < c.w; ++x) {
            int y = 129 + 19 * l + int(ridge(x, l) + r.f(-1, 1));
            c.fillRect(x, y, 1, c.h - y, crag);
            if (l < 2) {
                float k = clampf((ridge(x + 3, l) - ridge(x - 3, l)) * .15f, 0, 1);
                c.line(x, y, x - 8, y + r.range(6, 18), mix(crag, low, .19f * k));
            } else if (r.f() < .46f) {
                int h = r.range(3, 7 + 2 * l);
                for (int j = 0; j < h; j++)
                    c.fillRect(x - j / 5, y - h + j, 1 + 2 * (j / 5), 1, crag);
            }
        }
    }
    // Foreground communications station above the tree line.
    for (int x : {59, 108, 131, 459}) {
        int y = x == 108 ? 96 : r.range(132, 162);
        for (int s : {-1, 1}) {
            c.line(x, y, x + s * 11, 216, near, 2);
            c.line(x, y + 14, x + s * 41, 206, near);
            for (int j = 0; j < 9; j++) {
                int a = y + 9 + j * 11;
                c.line(x - s * j, a, x + s * (j + 1), a + 11, near);
                c.line(x - j, a, x + j, a, near);
            }
            c.fillRect(x + 6 * s - 1, y + 9, 3, 9, near);
        }
        c.line(x - 6, y + 14, x + 6, y + 14, near);
        c.line(x, y - 11, x, y + 18, near);
        c.fillCircle(x + .5f, y - 11, 1.6f, rgb(255, 120, 77));
    }
    // Air over the far peaks stays bright. Fall into the dark of the
    // command desk at the left edge, under the title and the army name.
    for (int y = 0; y < c.h; y++)
        for (int x = 0; x < c.w; x++) {
            float left = clampf(1.f - (x - 94.f + .21f * y) / 210.f, 0, 1);
            float bottom = clampf((y - 169.f) / 47.f, 0, 1);
            Color a = Canvas::unpack(c.px[y * c.w + x]);
            a = mix(a, near, std::max(left * .83f, bottom));
            c.set(x, y, shade(a, 1 + r.f(-.032f, .032f)));
        }
    return c;
}

Sprite aircraft(int type) {
    m3d::Model hull, turret;
    m3d::reg().unit[type](hull, turret, 0);
    m3d::RenderOpt opt;
    opt.heading = heading;
    opt.scale = 4.8f;
    opt.ss = 2;
    opt.shadow = 0;
    m3d::Rendered out;
    m3d::render(hull, opt, out);
    Canvas c = m3d::composite(out, PLAYER_COLOR[0]);
    return g_gfx.fromCanvasSmooth(c, out.ox, out.oy);
}
} // namespace

void Game::drawFlightLine(int x, int y, int height) {
    auto& g = g_gfx;
    const bool clanker = menu.playerFaction == F_CLANKER;
    Sprite& scene = horizon[menu.playerFaction];
    Sprite& jet = formation[menu.playerFaction];
    if (!scene.tex) {
        Canvas c = paintHorizon(clanker);
        scene = g.fromCanvasSmooth(c, 0, 0);
    }
    if (!jet.tex) jet = aircraft(clanker ? U_K_JET : U_C_JET);
    if (scene.tex) g.drawRect(scene, x, y, 492, height);
    SDL_Rect clip{x, y, 492, height};
    SDL_RenderSetClipRect(g.ren, &clip);
    for (int i = 2; jet.tex && i >= 0; --i) {
        float flight = wallTime * .57f + i * 1.2f;
        float cx = x + (i == 0 ? 380 : i == 1 ? 251 : 192) + 7 * sinf(flight);
        float cy = y + height * (i == 0 ? .49f : i == 1 ? .74f : .61f) + 3 * cosf(1.4f * flight);
        float scale = (i == 0 ? .60f : i == 1 ? .235f : .14f) * std::min(1.f, height / 188.f);
        float dx = cosf(heading), dy = sinf(heading);
        for (int side : {-1, 1}) {
            float tx = cx - (78 * dx + side * 13 * dy) * scale, ty = cy + (-78 * dy + side * 13 * dx - 14) * scale;
            for (int j = 0; j < 12; j++) {
                float d = j * 14.f * scale;
                g.thickLine(tx - d * dx, ty - d * dy, tx - (d + 14 * scale) * dx, ty - (d + 14 * scale) * dy,
                            rgb(251, 235, 198, (12 - j) * 9), 1 + scale * j * .38f);
            }
        }
        g.draw(jet, cx, cy, 0, scale, i ? rgb(220, 224, 225) : rgb(255, 255, 255), 255 - 32 * i);
    }
    SDL_RenderSetClipRect(g.ren, nullptr);
    g.wordmark(x + 14, y + 17);
    g.text(x + 16, y + 68, FACTION_NAME[menu.playerFaction], rgb(255, 244, 211), 2);
}
