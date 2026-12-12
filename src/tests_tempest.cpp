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

bool spireTest(u64 seed, Faction faction) {
    start(seed, faction);
    Player& pl = s.players[0];
    const bool cyber = faction == F_CYBER;
    const int tower = cyber ? B_C_SPIRE : B_K_SPIRE, jeep = cyber ? U_C_HAIMASU : U_K_HAIMASU;
    const int bunker = cyber ? B_C_BUNKER : B_K_BUNKER;
    const auto& u = UNITS[jeep];
    const auto& gun = WEAPONS[u.weapon];
    const auto& standard = WEAPONS[W_JEEP_MG];
    REQUIRE_T(u.cost == 350 && u.hp == BUILDS[bunker].hp && u.stealth == UNITS[cyber ? U_C_SNIPER : U_K_SNIPER].stealth);
    REQUIRE_T(gun.dmg == standard.dmg * 20 && gun.cooldown == standard.cooldown && gun.burst == standard.burst);
    for (int i = 0; i < AR_COUNT; ++i) REQUIRE_T(gun.mult[i] == standard.mult[i]);
    REQUIRE_T(!pl.crownBuilt && !s.crownSpent && !s.buildAvailable(0, tower));
    const int bx = tileOf(pl.basePos.x), by = tileOf(pl.basePos.y);
    s.placeBuilding(cyber ? B_C_TECH : B_K_TECH, 0, bx + 6, by, true);
    s.placeBuilding(cyber ? B_C_POWER : B_K_POWER, 0, bx + 6, by + 5, true);
    REQUIRE_T(s.buildAvailable(0, tower) && BUILDS[tower].cost == 450000);
    Ref worker;
    for (auto& e : s.ents) if (e.alive && e.owner == 0 && e.isUnit() && e.ut().role == UR_DOZER) worker = s.refOf(e);
    REQUIRE_T(s.get(worker));
    int x = 0, y = 0;
    for (int dy = -15; dy <= 15 && !x; ++dy) for (int dx = -15; dx <= 15; ++dx)
        if (s.canPlace(0, tower, bx + dx, by + dy)) { x = bx + dx; y = by + dy; break; }
    REQUIRE_T(x);
    pl.money = 449999;
    REQUIRE_T(!s.cmdBuild(worker, tower, x, y));
    pl.money = 450000;
    REQUIRE_T(s.cmdBuild(worker, tower, x, y) && pl.money == 0 && !s.buildAvailable(0, tower));
    Ref r = findRole(0, BR_SPIRE);
    REQUIRE_T(s.get(r) && !s.get(r)->constructed && !pl.crownBuilt);
    s.finishBuildingPublic(*s.get(r));
    REQUIRE_T(pl.crownBuilt && s.revealed(0) && s.crownWait(*s.get(r)) == 900);
    const Ref hq = findRole(0, BR_HQ);
    REQUIRE_T(s.get(r)->maxHp == s.get(hq)->maxHp && !s.trainsHere(*s.get(hq), jeep));
    s.cmdSell(r);
    REQUIRE_T(s.get(r) && !s.spyMayTake(1, *s.get(r)) && !s.agentMayTake(1, *s.get(r)));
    s.applyDamagePublic(*s.get(r), 1e8f, 1, NOREF);
    REQUIRE_T(s.get(r) && s.get(r)->hp == s.get(r)->maxHp);
    s.get(hq)->hqPayAt = 60;  // isolate the Spire from the Command Center payout
    advance(10 * SIM_HZ + 2);
    REQUIRE_T(pl.money == 20 * CIVICS[CV_HOUSE].income && s.revealed(0));
    pl.money = 10000;
    for (int cycle = 0; cycle < 2; ++cycle) {
        for (int k = 0; k < 5; ++k) REQUIRE_T(s.cmdTrain(r, jeep));
        advance(42 * SIM_HZ);
        REQUIRE_T(s.countUnits(0, jeep) == 5 * (cycle + 1));
    }
    const Vec2 target = s.players[1].basePos;
    s.time = s.get(r)->siloTimer - 1;
    REQUIRE_T(!s.cmdCrown(0, r, target));
    advance(2 * SIM_HZ);
    REQUIRE_T(s.revealed(0) && s.crownWait(*s.get(r)) == 0);
    REQUIRE_T(!s.cmdCrown(1, r, target) && !s.cmdCrown(0, r, Vec2(-1, 0)) && !s.cmdCrown(0, r, Vec2(NAN, 0)));
    const int tx = tileOf(target.x), ty = tileOf(target.y);
    Ref j = s.placeBuilding(B_K_HELLBUNKER, 1, tx + 5, ty, true);
    Ref wall = s.placeBuilding(B_K_FWALL, 1, tx + 9, ty, true);
    Ref ordinary = s.placeBuilding(B_K_BUNKER, 1, tx + 10, ty, true);
    Ref turret = s.placeBuilding(B_K_ANTINUKE, 1, tx - 6, ty, true);
    Ref flyer = s.spawnUnit(U_K_AIR, 1, target);
    Ref rival = findRole(1, BR_HQ);
    Ref other = s.placeBuilding(B_K_SPIRE, 1, tx + 16, ty, true);
    s.get(other)->siloTimer = 0;
    REQUIRE_T(s.crownWait(*s.get(other)) == 0);
    REQUIRE_T(s.cmdCrown(0, r, target) && !s.cmdCrown(0, r, target));
    REQUIRE_T(!s.cmdCrown(1, other, pl.basePos) && s.nukes.size() == 1);
    REQUIRE_T(s.crownWait(*s.get(other)) < 0);
    REQUIRE_T(s.nukes.back().uninterceptable && s.nukes.back().crown);
    REQUIRE_T(s.nukes.back().scale == std::max(SUB_NUKE_SCALE * 4, NUKEBOMBER_SCALE * 9) * 1.35f);
    advance(2 * SIM_HZ);
    REQUIRE_T(!s.get(wall) && !s.get(turret) && !s.get(ordinary) && !s.get(flyer) && s.get(other));
    for (Ref survivor : {j, rival}) REQUIRE_T(s.get(survivor) && s.get(survivor)->hp > 0 && s.get(survivor)->hp < 0.12f * s.get(survivor)->maxHp);
    REQUIRE_T(s.fallouts.size() && s.fallouts[0].permanent);
    float power = s.fallouts[0].power, radius = s.fallouts[0].r;
    s.placeBuilding(B_K_HEALANT, 1, tx + 10, ty, true);
    s.spawnUnit(U_K_RADTRUCK, 1, target);
    advance(12 * SIM_HZ);
    REQUIRE_T(!s.fallouts.empty() && s.fallouts[0].power < power && s.fallouts[0].r == radius);
    s.fallouts[0].t = 24 * 3600;
    s.time += 1200;
    advance(SIM_HZ);
    REQUIRE_T(s.inFallout(target) && s.fallouts[0].power > 0 && !s.cmdCrown(0, r, target));
    Sim::Nuke strike{};
    strike.crown = true; strike.scale = crownScale(); strike.owner = 1;
    strike.pos = s.get(s.stormCore)->pos;
    s.nukeBlastPublic(strike);
    REQUIRE_T(s.get(s.stormCore));
    strike.pos = s.get(r)->pos;
    s.nukeBlastPublic(strike);
    REQUIRE_T(s.get(r) && s.get(hq));
    for (auto& e : s.ents) if (e.alive && e.owner == 0 && e.isBuilding() && e.bt().role != BR_SPIRE) s.destroy(e, false);
    s.spawnUnit(jeep, 0, pl.basePos);
    advance(2 * SIM_HZ);
    REQUIRE_T(!pl.alive && !s.get(r) && s.countUnits(0, jeep) == 0);
    std::printf("tempesttest %s: construction, income, 10 Haimasus, satellite, charge, one strike, survivors, fallout and surrender passed\n", FACTION_NAME[faction]);
    return true;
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
    start(seed);
    auto& pl = s.players[0];
    Ref spire = s.placeBuilding(B_C_SPIRE, 0, tileOf(home.x) + 7, tileOf(home.y), true);
    REQUIRE_T(s.get(spire) && pl.crownBuilt);
    s.get(spire)->siloTimer = 0;
    const Vec2 base = s.players[1].basePos;
    Ref friendly = s.spawnUnit(U_C_TANK, 2, g_map.nearestFree(base, 8));
    advance(2);
    s.cmdNuclearWarfare(0, true);
    advance(SIM_HZ);
    REQUIRE_T(!s.crownSpent && s.get(friendly) && !s.get(spire)->queue.empty());
    s.destroy(*s.get(friendly), false);
    advance(SIM_HZ);
    REQUIRE_T(s.crownSpent);
    s.cmdNuclearWarfare(0, false);
    REQUIRE_T(!pl.nuclearWar && !pl.hunting);
    s.cmdNuclearWarfare(0, true);
    s.cmdProtect(0, true);
    advance(SIM_HZ);
    REQUIRE_T(pl.protecting && !pl.nuclearWar && !pl.hunting);
    s.cmdNuclearWarfare(0, true);
    s.cmdFindDestroy(0, false);
    advance(SIM_HZ);
    REQUIRE_T(!pl.nuclearWar && !pl.hunting);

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
    return spireTest(seed, F_CYBER) && spireTest(seed, F_CLANKER) && diplomacyAndQuakes(seed) && automationTest(seed);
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
    const bool cyber = s.players[p].faction == F_CYBER;
    Ref spire = findRole(p, BR_SPIRE), dozer, jeep;
    for (auto& e : s.ents) if (e.alive && e.owner == p && e.isUnit()) {
        if (e.ut().role == UR_DOZER) dozer = s.refOf(e);
        if (haimasuType(e.type)) jeep = s.refOf(e);
    }
    REQUIRE_T(s.get(spire) && s.get(dozer) && s.get(jeep));
    REQUIRE_T(frame("charge"));
    key(SDLK_n);
    REQUIRE_T(!g_game.nukeMode);
    g_game.selection = {dozer};
    bool onScreen, wall, way;
    g_game.commandBarCheck(onScreen, wall, way);
    REQUIRE_T(onScreen && wall && way && frame("dozer"));
    g_game.selection = {jeep};
    REQUIRE_T(frame("jeep"));
    g_game.selection = {spire};
    s.time = s.get(spire)->siloTimer;
    s.get(spire)->siloTimer = 0;
    s.players[p].revealUntil = s.time + 10;
    REQUIRE_T(frame("ready"));
    key(SDLK_h);
    REQUIRE_T(s.get(spire)->queue.size() == 1 && s.get(spire)->queue.front() == (cyber ? U_C_HAIMASU : U_K_HAIMASU));
    key(SDLK_n);
    REQUIRE_T(g_game.nukeMode && g_game.crownSpire == spire);
    g_game.mouseX = SCREEN_W / 2; g_game.mouseY = VIEW_H / 2;
    REQUIRE_T(frame("target"));
    key(SDLK_ESCAPE);
    REQUIRE_T(!g_game.nukeMode && !g_game.crownSpire.valid());
    key(SDLK_n);
    SDL_Event click{};
    click.type = SDL_MOUSEBUTTONDOWN;
    click.button.button = SDL_BUTTON_LEFT;
    click.button.x = SCREEN_W / 2; click.button.y = VIEW_H / 2;
    g_game.handleEvent(click);
    REQUIRE_T(!g_game.nukeMode && s.crownSpent && frame("spent"));
    s.nukes.clear();
    s.quake = {s.get(spire)->pos, s.time + 7, 11 * TILE, 1};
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
    std::puts("tempest gallery: command grid, Haimasu queue, charge lock, aim, cancel, click, spent, field map and Storm Island jump passed");
    return true;
}
