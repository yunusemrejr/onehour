// Real orders and simulation ticks, with time jumps only for long deadlines.
#include "sim.h"
#include "testutil.h"
#include <cstdio>

namespace {
#define REQUIRE_T(x) do { if (!(x)) { std::fprintf(stderr, "tempesttest:%d: %s\n", __LINE__, #x); return false; } } while (0)
Sim& s = g_sim;

void start(u64 seed, Faction faction = F_CYBER) {
    const Faction factions[] = {faction, F_CLANKER, F_CYBER};
    const int teams[] = {0, 1, 0}, levels[] = {1, 1, 1};
    const bool ai[] = {false, true, true};
    s.init(3, factions, ai, levels, teams, seed);
    std::fill(s.players[0].explored.begin(), s.players[0].explored.end(), 1);
}

void advance(int ticks) {
    for (int i = 0; i < ticks; ++i) { s.step(); s.events.clear(); }
}

Ref findRole(int owner, BuildRole role) {
    for (auto& e : s.ents) if (e.alive && e.owner == owner && e.isBuilding() && e.bt().role == role) return s.refOf(e);
    return NOREF;
}

bool automationTest(u64 seed) {
    start(seed);
    Vec2 home = s.players[0].basePos;
    Ref attackers[10];
    Vec2 at = g_map.nearestFree(home + Vec2(8 * TILE, 0), 8);
    for (Ref& r : attackers) r = s.spawnUnit(U_C_TANK, 0, at);
    Ref a = s.spawnUnit(U_K_TANK, 1, g_map.nearestFree(at + Vec2(4 * TILE, TILE), 5));
    Ref b = s.spawnUnit(U_K_TANK, 1, g_map.nearestFree(at + Vec2(4 * TILE, -TILE), 5));
    s.cmdFindDestroy(0, true);
    advance(SIM_HZ);
    int first = 0, second = 0;
    for (Ref r : attackers) if (Entity* u = s.get(r)) {
        first += u->huntRef == a;
        second += u->huntRef == b;
    }
    REQUIRE_T(first && second);
    // Real damage to a building should not open or inflate a unit matchup.
    start(seed);
    Ref bot = s.spawnUnit(U_K_TANK, 1, at);
    s.applyDamagePublic(*s.get(findRole(0, BR_HQ)), 500, 1, bot);
    REQUIRE_T(!s.get(bot)->combatSeen && s.get(bot)->combatValue == 0);
    Ref rival = s.spawnUnit(U_C_TANK, 0, at);
    s.applyDamagePublic(*s.get(rival), 100, 1, bot);
    REQUIRE_T(s.get(bot)->combatSeen && s.get(bot)->combatValue > 0 && s.get(bot)->combatMix[1] > 0);
    s.destroy(*s.get(bot), true);
    REQUIRE_T(s.players[1].unitOutcomes.size() == 1);
    printf("tempesttest: hunters split %d/%d, allied restraint, automatic launch, stand down and combat evidence passed\n", first, second);
    return true;
}

bool diplomacyAndQuakes(u64 seed) {
    start(seed);
    Sim::Nuke n{};
    n.owner = 0; n.pos = s.players[2].basePos;
    for (int i = 0; i < 3; ++i) {
        advance(6 * SIM_HZ);
        s.nukeBlastPublic(n);
        REQUIRE_T(s.enemies(0, 2) == (i == 2));
        if (!i) { s.nukeBlastPublic(n); REQUIRE_T(s.players[2].friendlyStrikes == 1); }
    }
    REQUIRE_T(s.enemies(2, 1) && s.enemies(1, 0));
    start(seed);
    REQUIRE_T(!s.enemies(0, 2) && !s.players[2].friendlyStrikes);
    s.time = s.quake.next;
    advance(1);
    REQUIRE_T(s.quake.phase == 1);
    const Vec2 center = s.quake.center;
    Ref site;
    for (auto& e : s.ents) if (e.alive && e.isBuilding() && dist(e.pos, center) < 1) site = s.refOf(e);
    REQUIRE_T(s.get(site));
    int owner = s.get(site)->owner;
    Ref tank = s.spawnUnit(U_C_TANK, owner, center + Vec2(5 * TILE, 0));
    Ref heli = s.spawnUnit(U_C_HELI, owner, center);
    advance(9 * SIM_HZ);
    REQUIRE_T(s.quake.phase == 2 && s.get(site)->hp < s.get(site)->maxHp && s.get(tank)->hp < s.get(tank)->maxHp);
    float before = s.get(tank)->hp;
    advance(6 * SIM_HZ);
    REQUIRE_T(s.get(tank)->hp < before && s.get(heli)->hp == s.get(heli)->maxHp);
    REQUIRE_T(!s.quake.phase && s.quake.next > s.time + 290);
    std::puts("tempesttest: three distinct incidents, team split, natural earthquake, damage, aftershock and reset passed");
    return true;
}
}

bool tempestTest(u64 seed) {
    return diplomacyAndQuakes(seed) && automationTest(seed);
}

// A single startup exercises the live command card, targeting, and chart.
#include "ui.h"
bool tempestGallery(const char* path) {
    auto frame = [&](const char* suffix) {
        g_game.render();
        const std::string file = std::string(path) + "." + suffix + ".bmp";
        return g_game.screenshot(file.c_str());
    };
    auto key = [](SDL_Keycode code) {
        SDL_Event event{};
        event.type = SDL_KEYDOWN;
        event.key.keysym.sym = code;
        g_game.handleEvent(event);
    };
    const int p = s.humanPlayer;
    Ref dozer;
    for (auto& e : s.ents) if (e.alive && e.owner == p && e.isUnit() && e.ut().role == UR_DOZER) { dozer = s.refOf(e); break; }
    REQUIRE_T(s.get(dozer));
    g_game.selection = {dozer};
    bool onScreen, wall, way;
    g_game.commandBarCheck(onScreen, wall, way);
    REQUIRE_T(onScreen && wall && way && frame("dozer"));
    s.players[p].revealUntil = s.time + 10;
    REQUIRE_T(frame("ready"));
    s.quake = {s.get(dozer)->pos, s.time + 7, 11 * TILE, 1};
    REQUIRE_T(frame("quake"));
    key(SDLK_F3);
    REQUIRE_T(g_game.atlasOpen && frame("chart"));
    key(SDLK_i);
    const Vec2 center = s.get(s.stormCore)->pos;
    REQUIRE_T(!g_game.atlasOpen && dist(g_game.cam + Vec2(SCREEN_W / 2, VIEW_H / 2), center) < TILE);
    g_game.selection = {s.stormCore};
    REQUIRE_T(frame("storm"));
    g_game.wallTime += 3;
    g_game.lightningStrike();
    g_game.weather.boltT = g_game.wallTime - 0.05f;
    g_game.weather.bolt = 0.7f;
    REQUIRE_T(frame("bolt"));
    g_game.weather.bolt = 0; g_game.wallTime += 2;
    // The northern shore combines the basalt shelf, patrol boats and surf.
    g_game.cam.y -= (STORM_ISLE_RY - 2) * TILE;
    REQUIRE_T(frame("coast"));
    std::puts("tempest gallery: dozer command grid, field map and Storm Island jump passed");
    return true;
}
