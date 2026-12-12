// Public, shared objective. All rings and bearings use the simulation's
// site and radius, never terrain or contacts from under the fog.
#include "ui.h"

namespace {
const Color paper = rgb(248, 241, 216), ink = rgb(12, 29, 46), gold = rgb(255, 210, 83);
const char* const direction[] = {"North", "East", "South", "West"};

Color signalColor(const SignalRun& s) {
    if (s.warming) return rgb(190, 215, 227);
    if (s.holder == -2) return rgb(255, 137, 113);
    for (int p = 0; p < g_sim.numPlayers; ++p)
        if (g_sim.players[p].team == s.holder) return mix(playerColor(p), paper, .25f);
    return gold;
}

void diamond(int x, int y, int r, Color c) {
    for (int i : {-1, 1})
        for (int j : {-1, 1})
            g_gfx.line(x + i * r, y, x, y + j * r, c);
}

constexpr int PANEL_W = 264, PANEL_H = 70;
} // namespace

void Game::updateSignal() {
    const auto& s = g_sim.signal;
    if (s.warming) return;
    if (lastSite != s.active) {
        lastSite = s.active;
        char msg[80];
        snprintf(msg, sizeof msg, "%s zone active. Press F7 to jump there.", direction[s.active]);
        addMessage(msg, gold);
        g_audio.signalCue(0);
    } else if (lastHolder != s.holder) {
        const int us = g_sim.players[g_sim.humanPlayer].team;
        if (s.holder == us)
            g_audio.signalCue(1);
        else if (s.holder >= 0)
            g_audio.signalCue(3);
        else if (lastHolder == us || s.holder == -2)
            g_audio.signalCue(2);
    }
    lastHolder = s.holder;
}

bool Game::signalEvent(const SDL_Event& e) {
    const bool shortcut = e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F7 && !e.key.repeat;
    if (showHelp) return false;
    const int x = SCREEN_W - PANEL_W - 12;
    const bool click = !atlasOpen && e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && e.button.x >= x &&
                       e.button.x < x + PANEL_W && e.button.y >= 40 && e.button.y < 40 + PANEL_H;
    if (!shortcut && !click) return false;
    const bool next = shortcut ? (e.key.keysym.mod & KMOD_SHIFT) : (e.button.x >= x + 167 && e.button.y < 69);
    const auto& s = g_sim.signal;
    dragging = midDrag = bulkDrag = areaDrag = atlasOpen = false;
    jumpTo(s.sites[(s.active + int(next)) % 4]);
    g_audio.play(SND_CLICK, {}, true);
    return true;
}

void Game::drawSignalPanel(int x, int y) {
    auto& g = g_gfx;
    const auto& s = g_sim.signal;
    const Color c = signalColor(s);
    g.fill(x, y, PANEL_W, PANEL_H, rgb(13, 31, 49, 239));
    char buf[80];
    snprintf(buf, sizeof buf, "F7  %s", direction[s.active]);
    g.text(x+9,y+6,buf,paper,1,false);
    snprintf(buf, sizeof buf, "Next  %s", direction[(s.active+1)%4]);
    g.text(x+PANEL_W-9-g.textW(buf),y+6,buf,paper,1,false);
    const char* state = s.warming                                           ? "Opens"
                        : s.holder == -2                                    ? "Contested"
                        : s.holder < 0                                      ? "Open"
                        : s.holder == g_sim.players[g_sim.humanPlayer].team ? "Holding"
                                                                            : "Enemy held";
    snprintf(buf, sizeof buf, "%s  %d:%02d", state, s.remaining / 60, s.remaining % 60);
    g.text(x+9,y+19,buf,c,2,false);
    snprintf(buf, sizeof buf, "Goal  %d", SIGNAL_GOAL);
    g.text(x+PANEL_W-9-g.textW(buf),y+23,buf,paper,1,false);
    // One counter per alliance, even with the full four-seat roster.
    int reps[MAX_ARMIES], n = 0;
    for (int i = 0; i < g_sim.numPlayers; ++i) {
        int j = 0;
        while (j < n && g_sim.players[reps[j]].team != g_sim.players[i].team)
            ++j;
        if (j == n) reps[n++] = i;
    }
    int w = (PANEL_W - 12) / std::max(n, 1);
    for (int i = 0; i < n; ++i) {
        int p = reps[i], team = g_sim.players[p].team, left = x + 9 + i * w;
        int pts = s.score[team];
        snprintf(buf,sizeof buf,"T%d",team+1);
        Color tint = mix(playerColor(p),paper,.38f);
        g.text(left,y+45,buf,tint,1,false);
        snprintf(buf,sizeof buf,"%d",pts);
        g.text(left+18,y+41,buf,tint,2,false);
        if (team==s.holder) g.fill(left,y+54,11,2,tint);
        g.fill(left, y + 59, w - 7, 4, rgb(64, 85, 102));
        g.fill(left, y + 59, (w - 7) * pts / SIGNAL_GOAL, 4, tint);
    }
}

void Game::drawSignalMarkers(int x, int y, int size, bool preview) {
    const auto& s = g_sim.signal;
    Vec2 sites[4];
    if (preview) signalSites(sites);
    for (int i = 0; i < 4; ++i) {
        bool active = !preview && i == s.active, next = !preview && i == (s.active + 1) % 4;
        if (!preview && !active && !next && size < 300) continue;
        Vec2 p = preview ? sites[i] : s.sites[i];
        int cx = x + int(p.x * size / WORLD_W), cy = y + int(p.y * size / WORLD_H);
        int r = size < 300 ? (active ? 5 : 3) : (active ? 13 : next || preview ? 10 : 6);
        Color col = active ? signalColor(s) : preview ? gold : next ? paper : rgb(141, 169, 183);
        for (int j = -r; j <= r; j++) {
            int d = r - std::abs(j);
            g_gfx.fill(cx - d, cy + j, 2 * d + 1, 1, ink);
        }
        diamond(cx, cy, r + 1, ink);
        diamond(cx, cy, r, col);
        if (size >= 300 && (preview || next || active)) {
            char name[] = {direction[i][0], 0};
            g_gfx.text(cx - 2, cy - 3, name, col, 1, false);
        } else if (active)
            g_gfx.fill(cx - 1, cy - 1, 3, 3, col);
        if (active) diamond(cx, cy, r + 3, col);
    }
}

void Game::drawSignalZone() {
    const auto& s = g_sim.signal;
    auto& g = g_gfx;
    constexpr float radius = SIGNAL_RADIUS;
    for (int ahead = 0; ahead < 2; ++ahead) {
        int idx = (s.active + ahead) % 4;
        Vec2 p = worldToScreen(s.sites[idx]);
        if (p.x < -radius - 28 || p.y < -radius - 28 || p.x > SCREEN_W + radius + 28 || p.y > VIEW_H + radius + 28) continue;
        Color col = ahead ? rgb(210, 224, 233, 172) : signalColor(s);
        g.circle(p.x, p.y, radius + 1, rgb(5, 13, 26, 195), 60);
        if (ahead || s.warming)
            g.dashedCircle(p.x, p.y, radius, col, 0, 16, 8);
        else {
            g.discFill(p.x, p.y, radius, rgb(col.r, col.g, col.b, 17));
            g.circle(p.x, p.y, radius, col, 60);
            if (detail > 0) {
                // A wavefront expands from the transmitter every three seconds.
                float t = (g_sim.tick % (3 * SIM_HZ) + renderAlpha) / (3 * SIM_HZ);
                g.circle(p.x, p.y, 12 + (radius - 12) * t, rgb(col.r, col.g, col.b, int(118 * (1 - t))), 54);
            }
        }
        for (int i = 0; i < 48; i++) {
            float a = i * (6.2831853f / 48);
            Vec2 dir(cosf(a), sinf(a));
            Vec2 q = p + dir * (radius + 3);
            Vec2 tip = q + dir * (i % 6 == 0 ? 12 : i % 3 == 0 ? 6 : 3);
            g.line(q.x, q.y, tip.x, tip.y, col);
            if (i % 6 == 0 && !ahead) {
                g.discFill(q.x, q.y, 5, ink);
                g.discFill(q.x, q.y, 3, col);
                if (!s.warming && detail > 0) g.glowAdd(q.x, q.y, 16, rgb(col.r, col.g, col.b, 125));
            }
        }
        diamond(p.x, p.y, 12, ink);
        diamond(p.x, p.y, 11, col);
        g.fill(p.x - 2, p.y - 2, 5, 5, col);
        char buf[48];
        snprintf(buf, sizeof buf, "%s  /  %s", direction[idx],
                 ahead                                               ? "Next"
                 : s.warming                                         ? "Stand by"
                 : s.holder == -2                                    ? "Contested"
                 : s.holder == -1                                    ? "Open"
                 : s.holder == g_sim.players[g_sim.humanPlayer].team ? "Holding"
                                                                     : "Enemy held");
        int w = g.textW(buf);
        g.fill(p.x - w / 2 - 8, p.y - radius - 28, w + 16, 18, ink);
        g.text(p.x - w / 2, p.y - radius - 23, buf, col, 1, false);
    }
}
