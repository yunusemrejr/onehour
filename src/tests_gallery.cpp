// Developer contact sheets. Use one SDL initialization for all these states,
// and keep the real player's brain and interactive match entirely out of it.
#include "ui.h"
#include <filesystem>

bool Game::captureGallery(const char* dir) {
    bool ok = true;
    auto snap = [&](const char* name, bool briefing = false) {
        std::string path = (std::filesystem::path(dir) / (std::string(name) + ".bmp")).string();
        if (briefing) renderBriefing();
        else render();
        if (!screenshot(path.c_str())) {
            fprintf(stderr, "Cannot capture %s: %s\n", path.c_str(), SDL_GetError());
            ok = false;
        }
    };
    MenuSettings save = menu;
    snap("setup");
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
    selection = {builder};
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
    snap("briefing", true);
    startGame();
    if (g_map.layout != menu.layout || g_gfx.bakedLayout != menu.layout || hasBookmark || atlasOpen ||
        !selection.empty() || g_gfx.miniFog || g_sim.players[0].startIdx != 3) return false;
    snap("restart");
    // A developer-only charted view of the routes, after all normal fog shots.
    g_sim.players[0].revealUntil = g_sim.time + 30;
    jumpTo(menu.layout == MAP_TIMBERLINE ? tileCenter(121, 162) : tileCenter(136, 136));
    snap("routes");
    atlasOpen = true;
    atlasCursor = cam + Vec2(SCREEN_W / 2, VIEW_H / 2);
    snap("survey");
    return ok;
}
