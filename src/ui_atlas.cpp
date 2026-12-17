// The field chart is generated from pristine map geometry. No entity or
// explored state from a previous match may enter a deployment preview.
#include "ui.h"
#include <memory>

// Setup table: your army, an optional ally, up to three enemy armies (each with its own army and difficulty), the enemy
// alliance, start.
enum { MR_YOU = 0, MR_ALLY, MR_E1, MR_E2, MR_E3, MR_TEAMS, MR_START, MR_ROWS };

// the ally and every enemy take one of four seats: an ally leaves three for enemies, so the third enemy needs a free seat
static bool menuRowEnabled(const MenuSettings& m, int row) {
    if (row == MR_E3) return !m.hasAlly();
    if (row == MR_TEAMS) return m.enemyCount() >= 2;
    return true;
}
static bool menuRowHasDiff(const MenuSettings& m, int row) {
    if (row == MR_ALLY) return m.hasAlly();
    if (row >= MR_E1 && row <= MR_E3) return m.enemyFaction[row - MR_E1] != 3 && menuRowEnabled(m, row);
    return false;
}
static void menuChange(MenuSettings& m, int row, int col, int dir) {
    if (col == 1 && menuRowHasDiff(m, row)) {
        int& d = row == MR_ALLY ? m.allyDiff : m.enemyDiff[row - MR_E1];
        d = (d + dir + 4) % 4;
        return;
    }
    switch (row) {
    case MR_YOU:
        m.playerFaction = (Faction)((m.playerFaction + 1) % 2);
        break;
    case MR_ALLY:
        m.allyFaction = (m.allyFaction + dir + 4) % 4;
        if (m.hasAlly()) m.enemyFaction[2] = 3; // four armies at most: with an ally there are two enemies at most
        break;
    case MR_E1:
        m.enemyFaction[0] = (m.enemyFaction[0] + dir + 3) % 3;
        break;
    case MR_E2:
        m.enemyFaction[1] = (m.enemyFaction[1] + dir + 4) % 4;
        break;
    case MR_E3:
        if (menuRowEnabled(m, row)) m.enemyFaction[2] = (m.enemyFaction[2] + dir + 4) % 4;
        break;
    case MR_TEAMS:
        m.enemiesAllied = !m.enemiesAllied;
        break;
    }
}

namespace {
const Color ink = rgb(18, 35, 54), chartBlue = rgb(27, 51, 73), rule = rgb(68, 93, 113);
const Color paper = rgb(241, 237, 214), brass = rgb(255, 208, 84), mist = rgb(173, 196, 207);
const char* const names[] = {"Lakeside", "Crossroads", "Timberline"};
const char* const notes[] = {"One canal, eight bridges and four lakeside towns.",
                             "Wide linking roads lead to richer contested supplies.",
                             "Logging tracks cut through dense woods to larger caches."};
const char* const corners[] = {"Random", "Northwest", "Northeast", "Southwest", "Southeast"};
const char* const levels[] = {"Easy", "Normal", "Hard", "Brutal"};
struct Rect {
    int x, y, w, h;
    bool hit(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};
void label(int cx, int cy, const char* s, Color color, int scale = 1) {
    g_gfx.text(cx - g_gfx.textW(s, scale) / 2, cy - 4 * scale, s, color, scale, false);
}
struct Desk {
    int size = std::min({SCREEN_H - 184, SCREEN_W - 568, 720});
    int x = (SCREEN_W - size - 524) / 2, y = (SCREEN_H - size - 184) / 2;
    int rx = x + size + 32, top = y + 92, rh = std::min(52, 38 + (size - 456) / 9);
    int rows = top + size - 6 * rh - 54;
    Rect chart = {x, top, size, size};
    Rect choice(int row, int col) const {
        if (row == MR_START) return {rx + 126, top + size + 14, 366, 48};
        return {rx + (col ? 318 : 108), rows + row * rh, col ? 174 : 202, rh - 4};
    }
    Rect cont = {rx, top + size + 14, 110, 24};
    Rect quit = {rx, top + size + 38, 110, 24};
    Rect variant = {x, top - 46, size, 38};
    Rect mode(int i) const { return {x + i * (size / 2 + 2), y + 6, size / 2 - 2, 34}; }
    Rect home = {x, top + size + 14, size, 48};
};
void arrows(Rect r, Color c) {
    for (int sign : {-1, 1}) {
        int x = sign < 0 ? r.x + 12 : r.x + r.w - 13, y = r.y + r.h / 2;
        for (int i = -5; i <= 5; i++)
            g_gfx.fill(x - sign * std::abs(i), y + i, 3, 1, c);
    }
}
// A cut stencil based on the game's block lettering, with a sloped leading edge.
} // namespace
void Gfx::wordmark(int x, int y) {
    static const u8 rows[][7] = {{30, 51, 51, 51, 51, 51, 30}, {49, 57, 61, 63, 55, 51, 49}, {63, 48, 48, 62, 48, 48, 63},
                                 {51, 51, 51, 63, 51, 51, 51}, {30, 51, 51, 51, 51, 51, 30}, {51, 51, 51, 51, 51, 51, 30},
                                 {62, 51, 51, 62, 60, 54, 51}};
    for (int k = 0; k < 7; k++)
        for (int j = 0; j < 35; j++) {
            int v = rows[k][j / 5], dx = x + 35 * k + (k >= 3 ? 14 : 0) + (34 - j) / 6;
            for (int i = 0; i < 6; ++i)
                if (v & (32 >> i)) g_gfx.fill(dx + i * 5, y + j, 5, 1, k < 3 ? paper : brass);
        }
}
namespace {
void grid(Rect a) {
    Gfx& g = g_gfx;
    for (int i = 1; i < 8; i++) {
        int t = a.w * i / 8;
        Color c = rgb(224, 245, 241, i == 4 ? 48 : 24);
        g.fill(a.x + t, a.y, 1, a.h, c);
        g.fill(a.x, a.y + t, a.w, 1, c);
    }
    for (int i = 0; i < 8; i++) {
        char letter[] = {char('A' + i), 0}, number[] = {char('1' + i), 0};
        int t = a.w * (2 * i + 1) / 16;
        label(a.x + t, a.y + 11, letter, mist);
        label(a.x + 11, a.y + t, number, mist);
    }
    g.box(a.x - 1, a.y - 1, a.w + 2, a.h + 2, rule);
}
Vec2 point(Rect a, float tx, float ty) { return {a.x + (tx + 0.5f) * a.w / MAP_W, a.y + (ty + 0.5f) * a.h / MAP_H}; }
int hoverHome(const Gfx::Chart& chart, Rect a, int x, int y) {
    for (int i = 0; i < 4; i++) {
        auto s = chart.starts[i];
        if (dist2(point(a, s.tx, s.ty), Vec2(x, y)) <= 22 * 22) return i;
    }
    return -1;
}
} // namespace

const Gfx::Chart& Gfx::chart(MapLayout layout) {
    Chart& out = charts[layout];
    if (out.terrain.tex) return out;
    auto map = std::make_unique<Map>();
    map->generate(layout);
    // One pixel per tile. Draw the depth contours from the same distance field
    // as the surf, so even a narrow inlet or a bridge stays in the right place.
    Canvas cv(MAP_W, MAP_H);
    const Color ground[T_COUNT] = {rgb(150, 164, 107), rgb(135, 153, 94), rgb(184, 154, 104), rgb(222, 199, 143),
                                   rgb(244, 215, 158), chartBlue,         rgb(107, 103, 89),  rgb(50, 91, 66)};
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++) {
            int k = y * MAP_W + x;
            u8 t = map->tiles[k];
            Color c = ground[t];
            if (layout == MAP_CROSSROADS && (t == T_GRASS || t == T_GRASS2)) c = mix(c, rgb(218, 181, 97), 0.55f);
            if (layout == MAP_TIMBERLINE && t == T_TREE) c = rgb(31, 72, 67);
            if (t == T_WATER) {
                int d = map->shoreDist[k];
                c = mix(rgb(50, 131, 149), rgb(25, 56, 85), clampf(d / 29.f, 0, 1));
                if (d == 2 || d == 7 || d == 15 || d == 26) c = mix(c, paper, 0.17f);
                if (d <= 1) c = rgb(126, 190, 182);
                if (map->bridge[k]) c = paper;
            } else if (t != T_ROAD) {
                if (x > 0 && y > 0 && map->tile(x - 1, y - 1) == T_TREE)
                    c = shade(c, 0.79f);
                else if (t == T_ROCK && y > 0 && map->tile(x, y - 1) != T_ROCK)
                    c = rgb(213, 206, 168);
            }
            if (t != T_WATER && stormIslandInland(x, y) > 0)
                c = t == T_ROCK ? rgb(75, 77, 85) : rgb(152, 158, 167);
            cv.set(x, y, shade(c, 0.94f + map->variant[k] * 0.00044f));
        }
    for (const auto& d : map->districts)
        for (const auto& b : d.blocks)
            cv.fillRect(b.tx, b.ty, 3, 3, ink);
    out.starts = map->starts;
    out.supplies = map->supplies;
    out.districts = map->districts;
    out.terrain = fromCanvasSolo(cv, 0, 0, true);
    return out;
}

void Game::menuEvent(const SDL_Event& e) {
    Desk d;
    auto focus = [&]() {
        if (!menuRowHasDiff(menu, menu.cursor)) menu.col = 0;
    };
    auto change = [&](int row, int col, int dir) {
        if (row == MR_START) {
            seed = (u64)SDL_GetTicks() * 2654435761ull + 17;
            startGame();
        } else
            menuChange(menu, row, col, dir);
        focus();
        g_audio.play(SND_CLICK, Vec2(), true);
    };
    auto terrain = [&](int step) {
        menu.layout = MapLayout((menu.layout + step + MAP_LAYOUT_COUNT) % MAP_LAYOUT_COUNT);
        g_audio.play(SND_CLICK, Vec2(), true);
    };
    auto home = [&](int step) {
        menu.home = (menu.home + step + 6) % 5 - 1;
        g_audio.play(SND_CLICK, Vec2(), true);
    };
    if (e.type == SDL_KEYDOWN) {
        auto k = e.key.keysym.sym;
        if (k == SDLK_UP || k == SDLK_DOWN) {
            int step = k == SDLK_UP ? -1 : 1;
            do {
                menu.cursor = (menu.cursor + MR_ROWS + step) % MR_ROWS;
            } while (!menuRowEnabled(menu, menu.cursor));
            focus();
        } else if (k == SDLK_TAB && menuRowHasDiff(menu, menu.cursor))
            menu.col = 1 - menu.col;
        else if (k >= SDLK_1 && k <= SDLK_4) {
            menu.home = k - SDLK_1;
            g_audio.play(SND_CLICK, Vec2(), true);
        } else if (k == SDLK_s && !e.key.repeat) {
            menu.signalRun = !menu.signalRun;
            g_audio.play(SND_CLICK, Vec2(), true);
        } else if (k == SDLK_m)
            terrain(e.key.keysym.mod & KMOD_SHIFT ? -1 : 1);
        else if (k == SDLK_h)
            home(e.key.keysym.mod & KMOD_SHIFT ? -1 : 1);
        else if (k == SDLK_c && autosaveExists()) {
            if (loadAutosave()) g_audio.play(SND_CLICK, Vec2(), true);
        }
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER)
            change(MR_START, 0, 1);
        else if (k == SDLK_LEFT || k == SDLK_RIGHT || k == SDLK_SPACE) {
            if (menu.cursor != MR_START || k == SDLK_SPACE) change(menu.cursor, menu.col, k == SDLK_LEFT ? -1 : 1);
        } else if (k == SDLK_ESCAPE)
            quitRequested = true;
    }
    if (e.type != SDL_MOUSEBUTTONDOWN || e.button.button != SDL_BUTTON_LEFT) return;
    int x = e.button.x, y = e.button.y;
    if (d.cont.hit(x, y)) {
        if (autosaveExists() && loadAutosave()) g_audio.play(SND_CLICK, Vec2(), true);
        return;
    }
    if (d.quit.hit(x, y)) {
        quitRequested = true;
        return;
    }
    for (int i = 0; i < 2; i++)
        if (d.mode(i).hit(x, y)) {
            menu.signalRun = i != 0;
            g_audio.play(SND_CLICK, Vec2(), true);
            return;
        }
    if (d.variant.hit(x, y)) {
        terrain(x < d.x + d.size / 2 ? -1 : 1);
        return;
    }
    if (d.home.hit(x, y)) {
        home(x < d.x + d.size / 2 ? -1 : 1);
        return;
    }
    if (d.chart.hit(x, y)) {
        int i = hoverHome(g_gfx.chart(menu.layout), d.chart, x, y);
        if (i >= 0) {
            menu.home = menu.home == i ? -1 : i;
            g_audio.play(SND_CLICK, Vec2(), true);
        }
        return;
    }
    for (int row = 0; row < MR_ROWS; row++)
        if (menuRowEnabled(menu, row)) {
            for (int col = 0; col <= int(menuRowHasDiff(menu, row)); col++) {
                Rect r = d.choice(row, col);
                if (!r.hit(x, y)) continue;
                menu.cursor = row;
                menu.col = col;
                change(row, col, x < r.x + r.w / 2 ? -1 : 1);
                return;
            }
        }
}

void Game::renderMenu() {
    Gfx& g = g_gfx;
    Desk d;
    g.beginFrame(ink);
    Rect a = d.chart;
    const auto& chart = g.chart(menu.layout);
    auto hover = [&](Rect r) { return mouseInWindow && r.hit(mouseX, mouseY); };
    auto flat = [&](Rect r, Color c) { g.fill(r.x, r.y, r.w, r.h, c); };
    auto selector = [&](Rect r, const char* value, bool focus) {
        bool hot = hover(r);
        flat(r, focus ? paper : hot ? rule : chartBlue);
        arrows(r, focus ? ink : hot ? paper : mist);
        label(r.x + r.w / 2, r.y + r.h / 2, value, focus ? ink : paper, 2);
    };
    // The western half of the desk is a map, including its own north index,
    // legend and controls. The eastern half stays fixed as the terrain changes.
    char buf[96];
    for (int i = 0; i < 2; i++) {
        Rect r = d.mode(i);
        bool chosen = int(menu.signalRun) == i;
        flat(r, chosen ? paper : hover(r) ? rule : chartBlue);
        label(r.x + r.w / 2, r.y + 17, i ? "Signal Run" : "Skirmish", chosen ? ink : mist, 2);
    }
    selector(d.variant, names[menu.layout], false);
    g.drawRect(chart.terrain, a.x, a.y, a.w, a.h);
    grid(a);
    for (auto s : chart.supplies) {
        Vec2 p = point(a, s.tx, s.ty);
        g.fill(p.x - 4, p.y - 4, 9, 9, ink);
        g.fill(p.x - 2, p.y - 2, 5, 5, brass);
    }
    for (auto& town : chart.districts) {
        Vec2 p = point(a, town.cx, town.cy);
        g.fill(p.x - 5, p.y - 5, 11, 11, ink);
        g.fill(p.x - 3, p.y - 1, 7, 3, paper);
        g.fill(p.x - 1, p.y - 3, 3, 7, paper);
    }
    if (menu.signalRun) drawSignalMarkers(a.x, a.y, a.w, true);
    int over = hoverHome(chart, a, mouseX, mouseY);
    for (int i = 0; i < 4; i++) {
        auto s = chart.starts[i];
        Vec2 p = point(a, s.tx, s.ty);
        bool selected = menu.home == i;
        Color c = selected ? brass : (i == over ? paper : ink);
        for (int dy = -14; dy <= 14; dy++) {
            int reach = int(std::sqrt(float(196 - dy * dy)));
            g.fill(int(p.x) - reach, int(p.y) + dy, 2 * reach + 1, 1, c);
        }
        g.circle(p.x, p.y, 14, selected ? ink : paper, 32);
        if (selected || i == over) g.circle(p.x, p.y, 19, selected ? brass : paper, 36);
        char n[] = {char('1' + i), 0};
        label(p.x, p.y + 1, n, selected || i == over ? ink : paper, 2);
    }
    g.fill(a.x + 8, a.y + a.h - 34, 141, 22, ink);
    g.fill(a.x + a.w - 152, a.y + a.h - 34, 144, 22, ink);
    g.fill(a.x + 16, a.y + a.h - 27, 7, 7, brass);
    g.text(a.x + 30, a.y + a.h - 27, "Supplies", paper, 1, false);
    g.text(a.x + 99, a.y + a.h - 27, "+ Town", paper, 1, false);
    g.text(a.x + a.w - 144, a.y + a.h - 27, "1-4   Choose your base", paper, 1, false);
    snprintf(buf, sizeof buf, "Home   %s", corners[menu.home + 1]);
    selector(d.home, buf, false);

    int x = d.rx, top = d.top, w = 492;
    int available = d.rows - d.y - 40;
    bool roster = available >= 301;
    int sceneH = std::min(243, available - (roster ? 119 : 44));
    drawFlightLine(x, d.y + 6, sceneH);
    int capY = d.rows - (roster ? 144 : 68);
    const bool cyber = menu.playerFaction == F_CYBER;
    g.text(x + 6, capY, cyber ? "Orbital Scan   /   Airlift Drop" : "Recon Flight   /   Paradrop", paper, 1, false);
    g.text(x + 6, capY + 16, cyber ? "Ion Lancers and Specter Jets" : "Grenadiers and Talon Jets", mist, 1, false);
    snprintf(buf, sizeof buf, "F2  Sound %s     F8  Music %s", g_audio.isMuted() ? "off" : "on",
             g_audio.musicEnabled() ? "on" : "off");
    g.text(x + w - 6 - g.textW(buf), capY, buf, mist, 1, false);
    snprintf(buf, sizeof buf, "%zu supplies   %zu towns   %d armies", chart.supplies.size(), chart.districts.size(),
             1 + menu.hasAlly() + menu.enemyCount());
    g.text(x + w - 6 - g.textW(buf), capY + 16, buf, brass, 1, false);
    if (roster) {
        const int types[2][4] = {{U_C_DOZER, U_C_HARV, U_C_TANK, U_C_JET}, {U_K_DOZER, U_K_HARV, U_K_TANK, U_K_JET}};
        int cy = d.rows - 72;
        int hq = firstBuildOf(menu.playerFaction) + BR_HQ;
        const Sprite& model = g.building[hq];
        float scale = 54.f / (std::max(model.w, model.h) * model.dscale);
        Vec2 at(x + 46, cy - 4);
        at += Vec2(model.ox - model.w * .5f, model.oy - model.h * .5f) * (scale * model.dscale);
        g.draw(model, at.x, at.y, 0, scale);
        g.draw(g.buildingTeam[hq], at.x, at.y, 0, scale, PLAYER_COLOR[0]);
        label(x + 46, cy + 29, BUILDS[hq].name, paper);
        for (int i = 0; i < 4; ++i) {
            int t = types[menu.playerFaction][i], cx = x + 146 + i * 99;
            const Sprite& body = g.unitBody[t][0];
            float zoom = std::min(1.9f, 49.f / std::max(1.f, std::max(body.w, body.h) * body.dscale));
            g.draw(body, cx, cy - 6, -0.55f, zoom);
            g.draw(g.unitTurret[t][0], cx, cy - 6, -0.55f, zoom);
            label(cx, cy + 29, UNITS[t].name, paper);
        }
    }
    g.fill(x, d.rows - 31, w, 1, rule);
    g.text(x, d.rows - 19, "SEAT", mist, 1, false);
    g.text(x + 115, d.rows - 19, "ARMY", mist, 1, false);
    g.text(x + 326, d.rows - 19, "DIFFICULTY", mist, 1, false);
    static const char* const seats[] = {"You", "Ally", "Enemy 1", "Enemy 2", "Enemy 3", "Enemies"};
    static const char* const armies[] = {"Cyber Army", "Clanker Army", "Random", "Off"};
    int enemy = 0;
    for (int i = 0; i < MR_START; i++) {
        Rect r = d.choice(i, 0);
        int cy = r.y + r.h / 2;
        bool enabled = menuRowEnabled(menu, i), hasDiff = menuRowHasDiff(menu, i);
        bool seated = i == MR_YOU || hasDiff;
        if (seated) {
            int slot = i == MR_YOU ? 0 : i == MR_ALLY ? 3 : ++enemy;
            g.draw(g.flag[slot], x + 1, cy - 8, 0, 0.9f);
        }
        g.text(x + 32, cy - 4, seats[i], enabled ? paper : mist, 1, false);
        if (!enabled) {
            g.text(r.x + 10, cy - 4, i == MR_TEAMS ? "One enemy" : "Seat taken by ally", mist, 1, false);
            continue;
        }
        const char* value = i == MR_YOU     ? FACTION_NAME[menu.playerFaction]
                            : i == MR_ALLY  ? (menu.hasAlly() ? armies[menu.allyFaction] : "None")
                            : i == MR_TEAMS ? (menu.enemiesAllied ? "Allied" : "Free for all")
                                            : armies[menu.enemyFaction[i - MR_E1]];
        selector(r, value, menu.cursor == i && menu.col == 0);
        if (hasDiff)
            selector(d.choice(i, 1), levels[i == MR_ALLY ? menu.allyDiff : menu.enemyDiff[i - MR_E1]],
                     menu.cursor == i && menu.col == 1);
        else if (i == MR_YOU)
            label(x + 405, cy, "Human", mist);
    }
    g.fill(x, top + d.size - 46, w, 1, rule);
    if (menu.signalRun) {
        g.text(x, top + d.size - 40, "Hold with ground troops. 180 wins.", brass, 2, false);
        g.text(x, top + d.size - 18, "1 point/sec. Zone shifts every 90s.", paper, 2, false);
    } else
        g.text(x, top + d.size - 21, notes[menu.layout], paper, 1, false);
    flat(d.cont, autosaveExists() ? (hover(d.cont) ? brass : paper) : chartBlue);
    label(d.cont.x + 55, d.cont.y + 12, "Continue", autosaveExists() ? ink : mist, 1);
    flat(d.quit, hover(d.quit) ? rule : chartBlue);
    label(d.quit.x + 55, d.quit.y + 12, "Quit", mist, 1);
    Rect start = d.choice(MR_START, 0);
    flat(start, hover(start) || menu.cursor == MR_START ? paper : brass);
    label(start.x + start.w / 2, start.y + 24, menu.signalRun ? "Start Signal Run" : "Start skirmish", ink, 2);
    g.text(d.x, d.home.y + 59, "C  Continue   S  Mode    M  Map    H  Home", mist, 2, false);
    g.text(x, d.home.y + 59, "Arrows  Choose   Tab  Level   Esc  Quit", mist, 2, false);
}

namespace {
struct Field {
    int size = std::min({SCREEN_H - 88, SCREEN_W - 376, 920});
    int x = (SCREEN_W - size - 312) / 2, y = (SCREEN_H - size) / 2;
    Rect map = {x, y, size, size};
    int side = x + size + 26;
};
void sector(char* dst, Vec2 p) {
    dst[0] = char('A' + clampi(int(p.x * 8 / WORLD_W), 0, 7));
    dst[1] = char('1' + clampi(int(p.y * 8 / WORLD_H), 0, 7));
    dst[2] = 0;
}
} // namespace
void Game::jumpTo(Vec2 world) {
    cam = {clampf(world.x - SCREEN_W / 2, 0, WORLD_W - SCREEN_W), clampf(world.y - VIEW_H / 2, 0, WORLD_H - VIEW_H)};
}
namespace {
// The active selection can change while the map is open. Only a live,
// player-owned formation can receive a field order.
const Entity* leadUnit(const Game& game) {
    for (Ref r : game.selection) {
        const Entity* e = g_sim.get(r);
        if (e && e->owner == g_sim.humanPlayer && e->isUnit() && !e->carrier.valid() && !e->ut().temp) return e;
    }
    return nullptr;
}
void drawRoute(Rect a, const Entity& e) {
    auto& g = g_gfx;
    auto project = [&](Vec2 v) { return Vec2(a.x + v.x * a.w / WORLD_W, a.y + v.y * a.h / WORLD_H); };
    Vec2 at = project(e.pos);
    g.circle(at.x, at.y, 7, paper);
    if (e.order != O_MOVE && e.order != O_ATTACKMOVE) return;
    const Color c = e.order == O_MOVE ? paper : brass;
    auto leg = [&](Vec2 p) {
        Vec2 b = project(p);
        g.line(at.x, at.y + 1, b.x, b.y + 1, ink);
        g.line(at.x, at.y, b.x, b.y, c);
        at = b;
    };
    if (e.isAir())
        leg(e.target);
    else {
        if (e.pathIdx >= e.path.size()) return;
        for (size_t i = e.pathIdx; i < e.path.size(); ++i)
            leg(e.path[i]);
    }
    g.box(int(at.x) - 4, int(at.y) - 4, 9, 9, c);
}
} // namespace
void Game::atlasEvent(const SDL_Event& e) {
    Field f;
    auto jump = [&](Vec2 p) {
        jumpTo(p);
        atlasOpen = false;
        g_audio.play(SND_CLICK, Vec2(), true);
    };
    auto order = [&](bool advance) {
        if (!leadUnit(*this)) {
            g_audio.play(SND_CANT, {}, true);
            return;
        }
        cancelModes();
        g_sim.cmdMove(selection, atlasCursor, advance);
        g_audio.play(SND_ORDER, {}, true, .65f);
    };
    auto mark = [&]() {
        bookmark = atlasCursor;
        hasBookmark = true;
        g_audio.play(SND_CLICK, Vec2(), true);
    };
    if (e.type == SDL_KEYDOWN) {
        auto k = e.key.keysym.sym;
        if (k == SDLK_F3 && !e.key.repeat) {
            atlasOpen = !atlasOpen;
            if (atlasOpen) {
                dragging = midDrag = areaDrag = bulkDrag = showHelp = false;
                atlasCursor = cam + Vec2(SCREEN_W / 2, VIEW_H / 2);
            }
            g_audio.play(SND_CLICK, Vec2(), true);
        } else if (k == SDLK_F4 && !e.key.repeat) {
            if (hasBookmark)
                jump(bookmark);
            else if (atlasOpen)
                mark();
            else
                addMessage("Open the map with F3 and right-click to set a bookmark.", paper);
        } else if (k == SDLK_ESCAPE)
            atlasOpen = false;
        else if (k == SDLK_i)
            jump(Vec2(STORM_ISLE_X * TILE, STORM_ISLE_Y * TILE));
        else if (k == SDLK_HOME)
            jump(g_sim.players[g_sim.humanPlayer].basePos);
        else if (k == SDLK_SPACE && !e.key.repeat)
            paused = !paused;
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER)
            jump(atlasCursor);
        else if ((k == SDLK_m || k == SDLK_a) && !e.key.repeat)
            order(k == SDLK_a);
        else if (k == SDLK_b && !e.key.repeat)
            mark();
        else if (k == SDLK_DELETE)
            hasBookmark = false;
        else {
            float step = TILE * (e.key.keysym.mod & KMOD_SHIFT ? 1 : 8);
            atlasCursor.x = clampf(atlasCursor.x + step * ((k == SDLK_RIGHT) - (k == SDLK_LEFT)), 0, WORLD_W - 1);
            atlasCursor.y = clampf(atlasCursor.y + step * ((k == SDLK_DOWN) - (k == SDLK_UP)), 0, WORLD_H - 1);
        }
    }
    if (e.type != SDL_MOUSEMOTION && e.type != SDL_MOUSEBUTTONDOWN) return;
    int x = e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x, y = e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y;
    if (!f.map.hit(x, y)) {
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) atlasOpen = false;
        return;
    }
    atlasCursor = {float(x - f.x) * WORLD_W / f.size, float(y - f.y) * WORLD_H / f.size};
    if (e.type == SDL_MOUSEBUTTONDOWN) {
        if (e.button.button == SDL_BUTTON_LEFT) {
            if (SDL_GetModState() & KMOD_SHIFT)
                order(false);
            else
                jump(atlasCursor);
        }
        if (e.button.button == SDL_BUTTON_RIGHT) mark();
    }
}

void Game::renderAtlas() {
    Gfx& g = g_gfx;
    Field f;
    int x = f.side, y = f.y;
    const Player& pl = g_sim.players[g_sim.humanPlayer];
    g.fill(0, 0, SCREEN_W, SCREEN_H, rgb(6, 15, 27, 193));
    g.fill(f.x - 18, y - 18, f.size + 348, f.size + 36, ink);
    drawMinimap(f.x, y, f.size);
    grid(f.map);
    const Entity* lead = leadUnit(*this);
    if (lead) drawRoute(f.map, *lead);
    int px = f.x + int(atlasCursor.x * f.size / WORLD_W), py = y + int(atlasCursor.y * f.size / WORLD_H);
    g.fill(f.x, py, f.size, 1, rgb(255, 228, 155, 110));
    g.fill(px, y, 1, f.size, rgb(255, 228, 155, 110));
    g.box(px - 6, py - 6, 13, 13, brass);
    char cell[3], buf[100];
    sector(cell, atlasCursor);
    g.text(x, y + 6, paused ? "FIELD MAP   /   PAUSED" : "FIELD MAP   /   LIVE", brass, 1, false);
    g.text(x, y + 30, names[g_map.layout], paper, 3, false);
    g.fill(x, y + 74, 284, 1, rule);
    int tx = tileOf(atlasCursor.x), ty = tileOf(atlasCursor.y);
    bool reveal = g_sim.revealed(g_sim.humanPlayer);
    bool known = reveal || pl.explored[ty * MAP_W + tx];
    snprintf(buf, sizeof buf, "%s   %03d, %03d", cell, tx, ty);
    bool visible = reveal || (!g_sim.inSight.empty() && g_sim.inSight[ty * MAP_W + tx]);
    if (g_sim.signal.enabled) {
        g.text(x, y + 167, buf, paper, 1, false);
        g.text(x + 150, y + 167, visible ? "In sight" : known ? "Explored" : "Unexplored", mist, 1, false);
    } else {
        g.text(x, y + 94, buf, paper, 2, false);
        g.text(x, y + 122, visible ? "In sight" : known ? "Explored" : "Unexplored", mist, 1, false);
        g.text(x, y + 164, "HOME", mist, 1, false);
        g.text(x + 100, y + 164, corners[pl.startIdx + 1], paper, 1, false);
    }
    // The field map keeps the permanent crater visible after the flash fades.
    const auto& quake = g_sim.quake;
    const char* hazard = nullptr;
    if (known && stormIslandInland(tx, ty) > 0) {
        const Entity* sc = g_sim.get(g_sim.stormCore);
        hazard = sc && sc->owner >= 0 ? (sc->owner == g_sim.humanPlayer ? "Storm Island   Ours: producing" : "Storm Island   Enemy: producing")
                                      : "Storm Island   Neutral: producing";
    }
    if (quake.phase && known && dist(atlasCursor, quake.center) <= quake.radius)
        hazard = quake.phase == 1 ? "Earthquake imminent" : "Aftershock imminent";
    if (hazard) g.text(x, y + (g_sim.signal.enabled ? 62 : 141), hazard, brass, 1, false);
    int seen = std::count(pl.explored.begin(), pl.explored.end(), u8(1));
    snprintf(buf, sizeof buf, "%.1f%%", 100.f * seen / pl.explored.size());
    g.text(x, y + 188, "EXPLORED", mist, 1, false);
    if (reveal) g.text(x+150, y+188, "Full scan active", brass, 1, false);
    g.text(x + 100, y + 188, buf, paper, 1, false);
    g.fill(x, y + 209, 282, 4, rule);
    g.fill(x, y + 209, int(282.f * seen / pl.explored.size()), 4, brass);
    g.text(x, y + 241, "TOWNS", mist, 1, false);
    int row = y + 266;
    for (const District& d : g_sim.districts) {
        int q = tileOf(d.center.y) * MAP_W + tileOf(d.center.x);
        bool surveyed = reveal || pl.explored[q];
        sector(cell, d.center);
        g.text(x, row, cell, brass, 1, false);
        g.text(x + 32, row, d.name, paper, 1, false);
        const char* state = !surveyed                                ? "Unexplored"
                            : d.owner < 0                            ? "Neutral"
                            : d.owner == g_sim.humanPlayer           ? "Yours"
                            : g_sim.players[d.owner].team == pl.team ? "Ally"
                                                                     : "Enemy";
        g.text(x + 185, row, state, surveyed ? paper : mist, 1, false);
        row += 21;
    }
    int bottom = y + f.size;
    g.fill(x, bottom - 173, 284, 1, rule);
    if (hasBookmark) {
        sector(cell, bookmark);
        snprintf(buf, sizeof buf, "F4  Jump to %s     Del  Clear", cell);
    } else
        snprintf(buf, sizeof buf, "Right-click or B to bookmark");
    g.text(x, bottom - 148, buf, brass, 1, false);
    g.text(x, bottom - 132, "I                  Storm Island", paper, 1, false);
    g.text(x, bottom - 116, "Click or Enter     Jump to sector", paper, 1, false);
    if (lead) {
        g.text(x, bottom - 94, "M or Shift + click     Move selection", brass, 1, false);
        g.text(x, bottom - 72, "A                      Attack-move", brass, 1, false);
    } else {
        g.text(x, bottom - 94, "Arrows             Move cursor", paper, 1, false);
        g.text(x, bottom - 72, "Shift + arrows     Move one tile", paper, 1, false);
    }
    g.text(x, bottom - 50, "Space              Pause / resume", paper, 1, false);
    g.text(x, bottom - 16, "F3 or Esc          Close map", mist, 1, false);
    if (g_sim.signal.enabled) {
        drawSignalPanel(x, y + 88);
        g.text(x, bottom - 32, "F7  Active zone     Shift + F7  Next", brass, 1, false);
    }
}

void Game::renderBriefing() {
    Gfx& g = g_gfx;
    g.beginFrame(ink);
    int cx = SCREEN_W / 2, cy = SCREEN_H / 2;
    g.drawRect(g.chart(menu.layout).terrain, cx - 180, cy - 212, 360, 360);
    grid({cx - 180, cy - 212, 360, 360});
    if (menu.signalRun) drawSignalMarkers(cx - 180, cy - 212, 360, true);
    label(cx, cy - 251, menu.signalRun ? "SIGNAL RUN" : "SKIRMISH", brass, 2);
    label(cx, cy + 196, names[menu.layout], paper, 3);
    label(cx, cy + 238, "Preparing terrain...", brass);
    if (menu.signalRun)
        label(cx,cy+266,"Hold the zone alone. It moves clockwise every 90 seconds.",paper);
}

void Game::renderStatus() {
    Gfx& g = g_gfx;
    auto& pl = g_sim.players[g_sim.humanPlayer];
    char buf[120];
    g.fill(0, 0, SCREEN_W, 31, ink);
    g.fill(0, 31, SCREEN_W, 1, rule);
    snprintf(buf, sizeof buf, "$%d", pl.money);
    g.text(10, 8, buf, brass, g.textW(buf, 2) < 127 ? 2 : 1, false);
    g.fill(139, 6, 1, 19, rule);
    int made = pl.powerMade, used = pl.powerUsed;
    Color power = pl.lowPower() ? rgb(255, 134, 114) : paper;
    snprintf(buf, sizeof buf, "%s  %d / %d", pl.lowPower() ? "LOW POWER" : "POWER", used, made);
    g.text(153, 6, buf, power, 1, false);
    g.fill(153, 20, 142, 4, rule);
    int cap = std::max(1, std::max(made, used));
    g.fill(153, 20, 142 * made / cap, 4, pl.lowPower() ? power : rgb(110, 182, 213));
    if (used) g.fill(152 + 142 * used / cap, 18, 2, 8, paper);
    float ctl = clampf(g_sim.control[g_sim.humanPlayer], 0, 1);
    bool unrest = g_sim.time >= RIOT_GRACE && g_sim.unrest[g_sim.humanPlayer] > 0.75f;
    snprintf(buf, sizeof buf, "%s  %.0f%%", unrest ? "UNREST" : "ORDER", ctl * 100);
    Color order = unrest || ctl < 0.4f ? rgb(255, 126, 104) : ctl < 0.66f ? brass : paper;
    g.text(318, 6, buf, order, 1, false);
    g.fill(318, 20, 78, 4, rule);
    g.fill(318, 20, int(78 * ctl), 4, order);
    int cx = SCREEN_W / 2;
    int secs = int(g_sim.time);
    snprintf(buf, sizeof buf, "%02d:%02d", secs / 60, secs % 60);
    label(cx, 16, buf, paper, 2);
    g.text(cx + 51, 12, weatherLabel(), mist, 1, false);
    int ax = SCREEN_W - 324;
    for (int i = 0; i < g_sim.numPlayers; i++) {
        bool alive = g_sim.players[i].alive;
        int x = ax + i * 25;
        g.draw(g.flag[slotOf(i)], x, 9, 0, 0.88f, alive ? paper : rule);
        if (!alive) g.line(x, 9, x + 20, 22, paper);
    }
    snprintf(buf, sizeof buf, "%s%s  %s%.2gx", FACTION_NAME[pl.faction], g_audio.isMuted() ? "  Mute" : "",
             paused ? "Paused  " : "", speed);
    if (SCREEN_W - 99 - g.textW(buf) < ax + 25 * g_sim.numPlayers)
        snprintf(buf, sizeof buf, "%s%s%.2gx", g_audio.isMuted() ? "Mute  " : "", paused ? "Paused  " : "", speed);
    g.text(SCREEN_W - 99 - g.textW(buf), 12, buf, mist, 1, false);
    g.fill(SCREEN_W - 84, 4, 76, 23, mouseX >= SCREEN_W - 84 && mouseY < 31 ? rule : chartBlue);
    label(SCREEN_W - 46, 16, "F3  Map", brass);
    if (g_sim.revealed(g_sim.humanPlayer)) {
        if (pl.crownBuilt) snprintf(buf, sizeof buf, "Crown satellite online");
        else snprintf(buf, sizeof buf, "%s  %ds", SCANS[pl.faction].name, int(std::ceil(pl.revealUntil - g_sim.time)));
        int tw = g.textW(buf);
        int y = g_sim.signal.enabled ? 114 : 36;
        g.fill(SCREEN_W - tw - 23, y, tw + 15, 19, ink);
        g.text(SCREEN_W - tw - 15, y + 6, buf, brass, 1, false);
    }
}

void Game::renderGameOver() {
    Gfx& g = g_gfx;
    const int vp = g_sim.humanPlayer;
    bool won = g_sim.winnerTeam == g_sim.players[vp].team;
    int cx = SCREEN_W / 2, x = cx - 434, y = SCREEN_H / 2 - 211;
    g.fill(0, 0, SCREEN_W, SCREEN_H, rgb(6, 15, 27, 191));
    g.fill(x - 26, y - 22, 920, 466, ink);
    g.text(x, y + 6, won ? "VICTORY" : "DEFEAT", won ? brass : rgb(255, 143, 118), 5, false);
    char buf[120];
    int secs = int(g_sim.time);
    snprintf(buf, sizeof buf, "%s    %02d:%02d", names[g_map.layout], secs / 60, secs % 60);
    g.text(x + 868 - g.textW(buf, 2), y + 22, buf, paper, 2, false);
    if (g_sim.signal.enabled) {
        const int winner = g_sim.winnerTeam;
        bool byScore = winner >= 0 && winner < MAX_PLAYERS && g_sim.signal.score[winner] >= SIGNAL_GOAL;
        snprintf(buf, sizeof buf, "Signal Run    /    %s", byScore ? "Score limit reached" : "Elimination");
        g.text(x, y + 55, buf, paper, 1, false);
        int col = x + 455;
        for (int i = 0; i < g_sim.numPlayers; ++i) {
            int team = g_sim.players[i].team;
            bool first = true;
            for (int j = 0; j < i; ++j)
                if (g_sim.players[j].team == team) first = false;
            if (!first) continue;
            snprintf(buf, sizeof buf, "Team %d  %d", team + 1, g_sim.signal.score[team]);
            g.text(col, y + 55, buf, playerColor(i), 1, false);
            col += 106;
        }
    }
    g.fill(x, y + 70, 868, 1, rule);
    const char* cols[] = {"BUILT", "LOST", "KILLS", "BLDGS RAZED", "INCOME"};
    g.text(x, y + 92, "ARMY   /   OPENING", mist, 1, false);
    for (int j = 0; j < 5; j++)
        label(x + 350 + 110 * j, y + 96, cols[j], mist);
    for (int p = 0; p < g_sim.numPlayers; p++) {
        const auto& pl = g_sim.players[p];
        int top = y + 118 + p * 58;
        if (p == vp) g.fill(x - 9, top, 886, 54, chartBlue);
        g.draw(g.flag[slotOf(p)], x, top + 16, 0, 1.3f);
        g.text(x + 48, top + 9, FACTION_NAME[pl.faction], paper, 2, false);
        const auto& ai = g_ai.ais[p];
        if (pl.isAI)
            snprintf(buf, sizeof buf, "%s   %s   %s", pl.team == g_sim.players[vp].team ? "Ally" : "Enemy",
                     levels[pl.difficulty], DOCTRINE_NAME[ai.doctrine]);
        else
            snprintf(buf, sizeof buf, "You   %s", corners[pl.startIdx + 1]);
        g.text(x + 48, top + 33, buf, mist, 1, false);
        int values[] = {pl.unitsBuilt, pl.unitsLost, pl.unitsKilled, pl.structuresKilled, pl.harvested + pl.mined};
        for (int j = 0; j < 5; j++) {
            snprintf(buf, sizeof buf, j == 4 ? "$%d" : "%d", values[j]);
            label(x + 350 + 110 * j, top + 27, buf, paper, g.textW(buf, 2) > 106 ? 1 : 2);
        }
    }
    g.fill(x, y + 363, 868, 1, rule);
    label(cx, y + 397, "Enter   Return to setup", brass, 2);
}
