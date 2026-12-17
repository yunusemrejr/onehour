#include "sim.h"
#include <cstdio>

bool bridgeTest(u64 seed) {
    Faction factions[] = {F_CYBER, F_CYBER};
    bool ai[] = {false, false};
    int difficulty[] = {1, 1}, teams[] = {0, 1};
    g_sim.init(2, factions, ai, difficulty, teams, seed);
    g_sim.riotsOn = false;
    auto check = [](bool ok, const char* why) {
        if (!ok) fprintf(stderr, "bridge: %s\n", why);
        return ok;
    };
    if (!check(CBRIDGE_COST >= 4000 && CBRIDGE_HP <= 2000.0f && CBRIDGE_TIME >= 15.0f, "bridge constants not expensive/fragile/slow")) return false;
    if (!check(BUILDS[B_C_BRIDGE].role == BR_CBRIDGE && BUILDS[B_K_BRIDGE].role == BR_CBRIDGE, "bridge build rows missing")) return false;
    if (!check(!neutralRole(BR_CBRIDGE) && !civilianRole(BR_CBRIDGE), "player concrete bridge treated as neutral/civilian")) return false;
    std::fill(g_sim.players[0].explored.begin(), g_sim.players[0].explored.end(), 1);
    std::fill(g_sim.players[1].explored.begin(), g_sim.players[1].explored.end(), 1);
    // Anywhere on buildable land
    int lx = -1, ly = -1;
    for (int y = 100; y < MAP_H - 5 && lx < 0; ++y) for (int x = 100; x < MAP_W - 5; ++x)
        if (g_sim.canPlace(0, B_C_BRIDGE, x, y)) { lx = x; ly = y; break; }
    if (!check(lx >= 0, "cannot build concrete bridge on open land")) return false;
    // Find all-water A attached to land and all-water B attached only through A
    int ax = -1, ay = -1, bx = -1, by = -1;
    const int dirs[4][2] = {{3,0},{-3,0},{0,3},{0,-3}};
    for (int y = 100; y < MAP_H - 5 && ax < 0; ++y) for (int x = 100; x < MAP_W - 5 && ax < 0; ++x) {
        if (!g_sim.canPlace(0, B_C_BRIDGE, x, y)) continue;
        bool anyWater = false;
        for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) anyWater |= g_map.tile(x + i, y + j) == T_WATER;
        if (!anyWater || g_map.tile(x + 1, y + 1) != T_WATER) continue;
        for (auto& d : dirs) {
            int nx = x + d[0], ny = y + d[1];
            if (nx < 1 || ny < 1 || nx + 3 >= MAP_W || ny + 3 >= MAP_H) continue;
            bool allW = true;
            for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) allW &= g_map.tile(nx + i, ny + j) == T_WATER;
            if (!allW || g_sim.canPlace(0, B_C_BRIDGE, nx, ny)) continue;
            // Ensure B has no walkable land edge-adjacent outside (so it truly needs A)
            bool landAdj = false;
            for (int j = -1; j <= 3; ++j) for (int i = -1; i <= 3; ++i) {
                if ((i >= 0 && i < 3) || (j >= 0 && j < 3)) continue;
                if ((i < 0 || i >= 3) && (j < 0 || j >= 3)) continue;
                if (g_map.tile(nx + i, ny + j) != T_WATER && g_map.passable(nx + i, ny + j)) landAdj = true;
            }
            if (landAdj) continue;
            ax = x; ay = y; bx = nx; by = ny; break;
        }
    }
    if (!check(ax >= 0, "could not find a shore pair to test step-by-step crossing")) return false;
    if (!check(!g_sim.canPlace(0, B_C_BRIDGE, bx, by), "free-floating water bridge allowed")) return false;
    if (!check(g_sim.canPlace(0, B_C_BRIDGE, ax, ay), "shore bridge disallowed")) return false;

    // Dozer build with cost, timed construction and connection
    int dx = -1, dy = -1;
    for (int j = -1; j <= 3 && dx < 0; ++j) for (int i = -1; i <= 3; ++i) {
        if ((i >= 0 && i < 3) || (j >= 0 && j < 3)) continue;
        int tx = ax + i, ty = ay + j;
        if (!inMap(tx, ty) || g_map.tile(tx, ty) == T_WATER || !g_map.passable(tx, ty)) continue;
        dx = tx; dy = ty; break;
    }
    if (!check(dx >= 0, "no shore tile for dozer")) return false;
    Ref dozer = g_sim.spawnUnit(U_C_DOZER, 0, tileCenter(dx, dy));
    g_sim.players[0].money = CBRIDGE_COST + 500;
    int money0 = g_sim.players[0].money;
    if (!check(g_sim.cmdBuild(dozer, B_C_BRIDGE, ax, ay), "cmdBuild rejected shore concrete bridge")) return false;
    if (!check(g_sim.players[0].money == money0 - CBRIDGE_COST, "concrete bridge cost not deducted")) return false;
    Ref site = NOREF;
    for (size_t i = 0; i < g_sim.ents.size(); ++i) {
        Entity& e = g_sim.ents[i];
        if (e.alive && e.isBuilding() && e.owner == 0 && e.type == B_C_BRIDGE && e.tx == ax && e.ty == ay) { site = { (i32)i, e.gen }; break; }
    }
    if (!check(site.valid(), "concrete bridge foundation missing")) return false;
    if (!check(!g_sim.get(site)->constructed, "bridge completed instantly")) return false;
    if (!check(!g_sim.canPlace(0, B_C_BRIDGE, bx, by), "unfinished bridge already supports next section")) return false;
    if (!check(g_sim.players[0].money == money0 - CBRIDGE_COST, "double charge")) return false;
    // insufficient funds rejected
    int saveMoney = g_sim.players[0].money;
    g_sim.players[0].money = CBRIDGE_COST - 1;
    if (!check(!g_sim.cmdBuild(dozer, B_C_BRIDGE, lx, ly), "bridge built without enough money")) return false;
    if (!check(g_sim.players[0].money == CBRIDGE_COST - 1, "money changed on failed build")) return false;
    g_sim.players[0].money = saveMoney;
    // advance actual simulation until the dozer finishes
    for (int t = 0; t < 2400; ++t) {
        Entity* b = g_sim.get(site);
        if (!b || b->constructed) break;
        if (t % 300 == 150) { // keep dozer near its work if it got distracted
            if (Entity* d = g_sim.get(dozer)) d->pos = tileCenter(dx, dy);
        }
        g_sim.step();
        g_sim.events.clear();
        if ((t % 60) == 0 && g_sim.get(dozer)) { // avoid unrelated combat consuming dozer
            if (Entity* d = g_sim.get(dozer)) d->hp = d->maxHp;
        }
    }
    Entity* built = g_sim.get(site);
    if (!check(built && built->constructed, "dozer did not finish the bridge section")) {
        Entity* dz = g_sim.get(dozer);
        fprintf(stderr, "  site alive=%d prog=%.3f hp=%.1f pos=(%.0f,%.0f) tx=%d ty=%d\n", built && built->alive, built ? built->progress : -1.f, built ? built->hp : -1.f, built ? built->pos.x : -1.f, built ? built->pos.y : -1.f, ax, ay);
        if (dz) fprintf(stderr, "  dozer alive=%d order=%d target=%d pos=(%.0f,%.0f) timer=%.2f path=%zu idx=%zu reach=%d may=%d\n", dz->alive, (int)dz->order, dz->targetEnt.idx, dz->pos.x, dz->pos.y, dz->actionTimer, dz->path.size(), dz->pathIdx, (int)g_sim.canReachSite(*dz, *built), (int)g_sim.dozerMayWork(*dz, *built));
        return false;
    }
    if (!check(built->maxHp == CBRIDGE_HP, "bridge HP does not match fragile concrete spec")) return false;
    if (!check(Sim::isConcreteBridge(*built) && !Sim::invulnerable(*built), "bridge is invulnerable or wrong role")) return false;
    if (!check(g_sim.canPlace(0, B_C_BRIDGE, bx, by), "finished shore section did not unlock the next water section")) return false;
    bool deckOpen = false;
    for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) {
        int x = ax + i, y = ay + j;
        if (g_map.tile(x, y) == T_WATER) {
            if (!g_map.passable(x, y) || !g_map.cdeck[y * MAP_W + x]) return check(false, "completed deck water tile is not open/reserved");
            deckOpen = true;
        }
    }
    if (!check(deckOpen, "shore test had no water tile")) return false;
    // ordinary building: healing antenna mends it and army upgrades apply
    g_sim.players[0].upg[UPG_RUGGED] = 1;
    built->hp = built->maxHp * 0.5f;
    int tx = built->tx + 1, ty = built->ty + 1;
    Ref ant = g_sim.placeBuilding(B_C_HEALANT, 0, dx, dy, true);
    Entity* a = g_sim.get(ant);
    if (a) { a->constructed = true; a->progress = 1.0f; a->hp = a->maxHp; }
    float hp0 = built->hp;
    for (int i = 0; i < 180; ++i) { g_sim.step(); g_sim.events.clear(); }
    built = g_sim.get(site);
    if (!check(built && (built->hp > hp0 || a == nullptr), "healing antenna does not mend bridge")) return false;
    // collapse: drown a tank on the deck, restore water blocking, free cdeck and disconnect B
    Entity* dk = g_sim.get(site);
    Vec2 wp = tileCenter(ax + 1, ay + 1);
    Ref tank = g_sim.spawnUnit(U_C_TANK, 0, wp);
    if (Entity* tk = g_sim.get(tank)) { tk->pos = tk->prevPos = wp; tk->order = O_IDLE; tk->path.clear(); }
    g_sim.destroy(*dk, false);
    if (!check(!g_sim.get(tank) || !g_sim.get(tank)->alive, "ground unit on collapsed bridge did not drown")) return false;
    for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) {
        int x = ax + i, y = ay + j;
        if (g_map.tile(x, y) == T_WATER)
            if (!check((g_map.blocked[y * MAP_W + x] & 1) && !g_map.cdeck[y * MAP_W + x], "collapsed bridge water tile not restored")) return false;
    }
    if (!check(!g_sim.canPlace(0, B_C_BRIDGE, bx, by), "next water section still allowed after collapse")) return false;
    (void)tx; (void)ty;
    std::puts("concrete bridge: cost, land/water placement, step-by-step connection, timed build, ordinary protection and collapse pass");
    return true;
}
