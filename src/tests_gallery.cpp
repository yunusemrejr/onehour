// Developer contact sheets. Use one SDL initialization for all these states,
// and keep the real player's brain and interactive match entirely out of it.
#include "ui.h"
#include <filesystem>

bool Game::captureGallery(const char* dir) {
    bool ok = true;
    auto snap = [&](const char* name, bool briefing = false) {
        std::string path = (std::filesystem::path(dir) / (std::string(name) + ".bmp")).string();
        if (briefing)
            renderBriefing();
        else
            render();
        if (!screenshot(path.c_str())) {
            fprintf(stderr, "Cannot capture %s: %s\n", path.c_str(), SDL_GetError());
            ok = false;
        }
    };
    MenuSettings save = menu;
    snap("setup");
    menu.signalRun = !save.signalRun;
    snap("alternate");
    menu.signalRun = true;
    for (int i = 0; i < MAP_LAYOUT_COUNT; i++) {
        menu.layout = MapLayout(i);
        menu.home = i;
        menu.playerFaction = F_CLANKER;
        menu.allyFaction = 0;
        menu.allyDiff = 2;
        menu.enemyDiff[0] = 3;
        menu.cursor = 2;
        menu.col = 1;
        snap(i == 0 ? "ally" : i == 1 ? "crossroads" : "timberline");
    }
    menu = save;
    startGame();
    for (int i = 0; i < 20; ++i) {
        g_sim.step();
        g_ai.update();
        g_sim.events.clear();
    }
    Ref builder, base;
    for (auto& e : g_sim.ents)
        if (e.alive && e.owner == 0) {
            if (e.isUnit() && e.ut().role == UR_DOZER) builder = g_sim.refOf(e);
            if (e.isBuilding() && Sim::isHq(e)) base = g_sim.refOf(e);
        }
    if (!builder.valid() || !base.valid()) return false;
    selection.clear();
    snap("empty");
    // The overview shortcuts use the same real selection paths as F5/F6.
    SDL_Event click{};
    click.type = SDL_MOUSEBUTTONDOWN;
    click.button.button = SDL_BUTTON_LEFT;
    click.button.x = 164;
    click.button.y = VIEW_H + 88;
    handleEvent(click);
    if (selection.size() != 1 || selection.front() != builder) return false;
    snap("builder");
    if (buttons.empty()) return false;
    mouseX = buttons.front().x + 5;
    mouseY = buttons.front().y + 5;
    snap("tooltip");
    mouseX = SCREEN_W / 2;
    mouseY = SCREEN_H / 2;
    selection = {base};
    snap("command");
    hotkey(SDLK_r, 0);
    snap("recruit");
    hotkey(SDLK_r, 0);
    for (int i = 0; i < 9; i++)
        hotkey(SDLK_d, 0);
    if (g_sim.get(base)->queue.size() != 9) return false;
    auto last = queueSlot(8);
    mouseX = last.x + 6;
    mouseY = last.y + 6;
    snap("queue");
    mouseX = SCREEN_W / 2;
    mouseY = SCREEN_H / 2;
    atlasOpen = true;
    hasBookmark = true;
    bookmark = g_sim.players[0].basePos;
    atlasCursor = {WORLD_W * 0.5f, WORLD_H * 0.5f};
    snap("atlas");
    atlasOpen = false;
    showHelp = true;
    snap("help");
    showHelp = false;
    openPauseMenu();
    snap("pause");
    menuCursor = menuConfirm = 5;
    snap("confirm");
    closePauseMenu();
    openScience(0);
    snap("lesson");
    scienceClicks = 3;
    wallTime += SCIENCE_LOCK;
    snap("promise");
    scienceOpen = paused = false;
    state = GS_GAMEOVER;
    g_sim.winnerTeam = 0;
    snap("victory");
    g_sim.winnerTeam = 1;
    snap("defeat");
    // Switch layouts in the same process. This also exercises the chunk cache
    // and checks that a new game cannot inherit a bookmark, selection or fog.
    state = GS_MENU;
    menu.layout = MapLayout((save.layout + 1) % MAP_LAYOUT_COUNT);
    menu.home = 3;
    menu.signalRun = true;
    menu.enemiesAllied = false;
    menu.enemyFaction[2] = 0;
    snap("briefing", true);
    startGame();
    if (g_map.layout != menu.layout || g_gfx.bakedLayout != menu.layout || hasBookmark || atlasOpen || !selection.empty() ||
        g_gfx.miniFog || g_sim.players[0].startIdx != 3)
        return false;
    snap("restart");
    // A developer-only charted view of the routes, after all normal fog shots.
    g_sim.players[0].revealUntil = g_sim.time + 30;
    jumpTo(menu.layout == MAP_TIMBERLINE ? tileCenter(121, 162) : tileCenter(136, 136));
    snap("routes");
    atlasOpen = true;
    atlasCursor = cam + Vec2(SCREEN_W / 2, VIEW_H / 2);
    snap("survey");
    // Exercise keyboard and pointer travel in both directions, including
    // the real paused field-order path and a switch of ownership.
    auto key = [&](SDL_Keycode code, u16 mod = 0) {
        SDL_Event k{};
        k.type = SDL_KEYDOWN;
        k.key.keysym.sym = code;
        k.key.keysym.mod = mod;
        handleEvent(k);
    };
    const auto& run = g_sim.signal;
    if (!run.enabled || !run.warming) return false;
    Vec2 site = run.sites[run.active], next = run.sites[(run.active + 1) % 4];
    auto center = [&]() { return cam + Vec2(SCREEN_W / 2, VIEW_H / 2); };
    key(SDLK_F7, KMOD_SHIFT);
    if (atlasOpen || dist(center(), next) > 1) return false;
    snap("next");
    click.button.x = SCREEN_W - 220;
    click.button.y = 50;
    handleEvent(click);
    if (dist(center(), site) > 1) return false;
    snap("warmup");
    // Move the clock to the first scoring interval in this fixture.
    g_sim.tick = SIGNAL_WARMUP * SIM_HZ;
    g_sim.time = SIGNAL_WARMUP;
    g_sim.players[0].revealUntil = g_sim.time + 60;
    selection.clear();
    for (int i = 0; i < 9; i++) {
        Vec2 at = site + Vec2(((i % 3) - 1) * 54, ((i / 3) - 1) * 51);
        selection.push_back(g_sim.spawnUnit(i % 2 ? U_C_INF1 : U_C_TANK, 0, g_map.nearestFree(at)));
    }
    for (int i = 0; i < SIM_HZ * 3; ++i)
        g_sim.step();
    if (run.holder != 0 || run.score[0] != 3) return false;
    messages.clear();
    renderAlpha = 1;
    snap("holding");
    // The satellite scan brightens the terrain. Capture normal night vision
    // separately, with just the troops' own sight and the town lights.
    const auto sky = weather;
    const float scan = g_sim.players[0].revealUntil;
    g_sim.players[0].revealUntil = 0;
    weather.forced = true;
    weather.phase0 = 576; // 80% through the twelve-minute day
    // These captures have no frame loop. Advance the presentation clock too,
    // so the rate-limited fog masks catch up with the new unit positions.
    wallTime += 3;
    int tile = tileOf(site.y) * MAP_W + tileOf(site.x);
    if (!g_sim.inSight[tile] || !g_sim.players[0].explored[tile] || nightLevel() < .9f) return false;
    snap("night");
    weather = sky;
    g_sim.players[0].revealUntil = scan;
    key(SDLK_SPACE);
    key(SDLK_F3);
    atlasCursor = next;
    key(SDLK_m);
    const Entity* lead = g_sim.get(selection.front());
    if (!lead || lead->order != O_MOVE || !atlasOpen || !paused || lead->path.empty()) return false;
    snap("orders");
    key(SDLK_a);
    if (lead->order != O_ATTACKMOVE || !atlasOpen || !paused) return false;
    key(SDLK_F7);
    if (atlasOpen || dist(center(), site) > 1) return false;
    key(SDLK_SPACE);
    g_sim.spawnUnit(U_K_TANK, 1, g_map.nearestFree(site + Vec2(105, 0)));
    g_sim.step();
    if (run.holder != -2) return false;
    snap("contested");
    state = GS_GAMEOVER;
    g_sim.winnerTeam = 0;
    g_sim.signal.score[0] = SIGNAL_GOAL;
    snap("score-win");
    return ok;
}
