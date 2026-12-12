// One Hour - audio follows the camera, weather and visible fighting.
#include "ui.h"

namespace {

// Effects with an explicit sound event should not trigger a second sample.
// Delayed visual fragments have no such event when their timer reaches zero.
bool queuedBlast(const Fx& f) {
    const float matchRadius = f.t <= SIM_DT + 0.001f ? 14.0f : 7.0f;
    for (const Event& event : g_sim.events) {
        if (event.type != EV_SOUND) continue;
        if (event.sound != SND_EXPLODE_S && event.sound != SND_EXPLODE_M &&
            event.sound != SND_EXPLODE_L && event.sound != SND_SHELL_IMPACT) continue;
        if (dist2(f.a, event.pos) <= matchRadius * matchRadius) return true;
    }
    if (f.size >= 150) {
        for (const Fx& plume : g_sim.fx) {
            if (plume.type == FX_MUSHROOM && std::abs(plume.t - f.t) <= SIM_DT &&
                dist2(f.a, plume.a) <= matchRadius * matchRadius) return true;
        }
    }
    return false;
}

} // namespace

void Game::updateAmbience() {
    if (!g_audio.ok) return;
    if (state != GS_PLAYING || g_sim.gameOver) {
        g_audio.setAmbience(0, 0, 0, 0, 0, state == GS_MENU ? 0.85f : 0.28f);
        if (state != GS_PLAYING) return;
    }

    int wet = 0;
    constexpr int cols = 8, rows = 6;
    for (int gy = 0; gy < rows; gy++) {
        for (int gx = 0; gx < cols; gx++) {
            int tx = tileOf(cam.x + (gx + 0.5f) * SCREEN_W / cols);
            int ty = tileOf(cam.y + (gy + 0.5f) * VIEW_H / rows);
            if (g_map.bigWater(tx, ty)) wet++;
        }
    }
    float sea = std::min(1.0f, wet * (1.4f / (cols * rows)));
    float rain = clampf(weather.rain, 0, 1);
    float storm = clampf((rain - 0.75f) * 4, 0, 1);

    float fight = 0;
    int sonicEvents = 0;
    constexpr int maxSonicEvents = 6;
    for (Fx& f : g_sim.fx) {
        if (f.t < 0) continue;

        // Score and ambience follow the battle the player can actually see.
        // Gunfire has some weight, explosions have more. Hidden action never
        // raises the score.
        if (fight < 8 && f.t < 0.6f &&
            (f.type == FX_EXPLODE || f.type == FX_FLASH || f.type == FX_BEAM || f.type == FX_RAIL) &&
            f.a.x >= cam.x - 120 && f.a.x <= cam.x + SCREEN_W + 120 &&
            f.a.y >= cam.y - 120 && f.a.y <= cam.y + VIEW_H + 120) {
            int x = tileOf(f.a.x), y = tileOf(f.a.y);
            if (inMap(x, y) && g_sim.seenNow(x, y)) {
                fight += f.type == FX_EXPLODE ? std::min(f.size * 0.035f, 2.0f) : 0.28f;
            }
        }

        if (f.heard) continue;
        f.heard = true;
        if (f.t > 0.45f) continue;
        switch (f.type) {
        case FX_EXPLODE:
            if (f.vel.y >= 0 && sonicEvents < maxSonicEvents &&
                f.a.x >= cam.x - 700 && f.a.x <= cam.x + SCREEN_W + 700 &&
                f.a.y >= cam.y - 700 && f.a.y <= cam.y + VIEW_H + 700 && !queuedBlast(f)) {
                g_audio.explosion(f.a, f.size);
                ++sonicEvents;
            }
            break;
        case FX_MUSHROOM:
            g_audio.nuke(f.a);
            break;
        case FX_RUBBLE:
            g_audio.play(SND_COLLAPSE, f.a, false, 0.9f);
            break;
        case FX_WRECK:
            if (f.vel.y > 1.5f) {
                g_audio.play(SND_SPLASH, f.a, false, 0.9f);
                g_audio.play(SND_COLLAPSE, f.a, false, 0.6f);
            }
            break;
        default: break;
        }
    }
    if (g_sim.gameOver) return;
    float battle = clampf(fight / 7.0f, 0, 1);
    float pressure = paused || menuOpen || scienceOpen ? 0 : battle;
    // A base under attack keeps some tension while the player looks elsewhere.
    // Pings come from the player's own under-attack notifications.
    if (!paused && !menuOpen && !scienceOpen && !pings.empty())
        pressure = std::max(pressure, 0.45f * clampf(1 - (wallTime - pings.back().time) / 4.0f, 0, 1));
    g_audio.setAmbience(sea, rain, storm, battle * 0.7f, pressure, paused || menuOpen || scienceOpen ? 0.44f : 1.0f);
}
