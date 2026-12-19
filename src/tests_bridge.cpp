#include "sim.h"
#include "ai.h"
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
    if (!check(CBRIDGE_COST >= 4000 && CBRIDGE_HP >= 6000.0f && CBRIDGE_ARMOR <= 0.6f && CBRIDGE_NUKE_CAP <= 0.25f && CBRIDGE_TIME >= 15.0f, "bridge constants not expensive/robust/slow")) return false;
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
        if (dz) fprintf(stderr, "  dozer alive=%d order=%d target=%d pos=(%.0f,%.0f) timer=%.2f path=%zu idx=%zu reach=%d may=%d\n", dz->alive, (int)dz->order, dz->targetEnt.idx, dz->pos.x, dz->pos.y, dz->actionTimer, dz->path.size(), dz->pathIdx, (int)g_sim.canReachSite(*dz, *built), (int)g_sim.dozerMayWork(*dz, *built));
        return false;
    }
    if (!check(built->maxHp == CBRIDGE_HP, "bridge HP does not match concrete spec")) return false;
    if (!check(Sim::isConcreteBridge(*built) && !Sim::invulnerable(*built), "bridge is invulnerable or wrong role")) return false;
    if (!check(g_sim.roofGun(*built) == W_BRIDGE_LASER, "bridge lacks its built-in sentry laser")) return false;
    if (!check(g_sim.antiNukeWorking(*built) && g_sim.antiNukeShot(*built) > 0.3f && g_sim.antiNukeWarheadShot(*built) > 0.15f, "bridge point defence / anti-nuke laser inactive")) return false;
    // A direct warhead hit is capped: one nuke must never wipe a full-health section.
    float fullHp = built->maxHp;
    Sim::Nuke nuke{}; nuke.pos = built->pos; nuke.scale = 1.0f; nuke.power = 1.0f; nuke.force = true; nuke.t = 0;
    g_sim.nukeBlastPublic(nuke);
    built = g_sim.get(site);
    if (!check(built && built->alive && built->hp >= fullHp * (1.0f - CBRIDGE_NUKE_CAP) - 1.0f, "nuke hard cap failed on concrete bridge")) return false;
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
    // ---- autonomous crossing: AI bridgeOps bridges water to an unreachable enemy and pickAttackTarget then accepts it ----
    Faction f2[] = {F_CYBER, F_CYBER};
    bool ai2[] = {true, false};
    int diff2[] = {2, 1}, teams2[] = {0, 1};
    g_sim.init(2, f2, ai2, diff2, teams2, seed + 7);
    g_sim.riotsOn = false;
    Player& p0 = g_sim.players[0];
    std::fill(p0.explored.begin(), p0.explored.end(), 1);
    const Vec2 home = p0.basePos;
    // teleport enemy HQ to a small synthetic separate island just off our nearest shore (water gap 4+ tiles), remove its dozer
    Entity* enemyHq = nullptr; Entity* enemyDozer = nullptr;
    for (auto& e : g_sim.ents) {
        if (e.alive && e.owner == 1 && e.isBuilding() && Sim::isHq(e)) enemyHq = &e;
        if (e.alive && e.owner == 1 && e.isUnit() && e.ut().role == UR_DOZER) enemyDozer = &e;
    }
    if (enemyDozer) g_sim.destroy(*enemyDozer, false);
    Vec2 shore{}; float bestShore = 1e30f; bool foundShore = false;
    const int htx = tileOf(home.x), hty = tileOf(home.y);
    for (int y = std::max(1, hty - 45); y <= std::min(MAP_H - 2, hty + 45); ++y)
        for (int x = std::max(1, htx - 45); x <= std::min(MAP_W - 2, htx + 45); ++x) {
            if (!g_map.passable(x, y) || dist(home, tileCenter(x, y)) > 45.0f * TILE) continue;
            bool coast = false;
            for (int k = 0; k < 4 && !coast; ++k) coast = g_map.tile(x + (k == 0) - (k == 1), y + (k == 2) - (k == 3)) == T_WATER;
            if (!coast) continue;
            const float d = dist(tileCenter(x, y), home);
            if (d < bestShore) { bestShore = d; shore = tileCenter(x, y); foundShore = true; }
        }
    Vec2 remote{}; bool foundRemote = false;
    const int sdx = tileOf(shore.x), sdy = tileOf(shore.y);
    const int dirs8[8][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}};
    for (int di = 0; di < 8 && !foundRemote; ++di) for (int off = 7; off <= 10 && !foundRemote; ++off) {
        const int bitx = sdx + dirs8[di][0] * off, bity = sdy + dirs8[di][1] * off;   // patch top-left
        if (bitx < 2 || bity < 2 || bitx + 7 >= MAP_W || bity + 7 >= MAP_H) continue;
        bool ok = true;
        for (int y = bity - 1; y <= bity + 5 && ok; ++y) for (int x = bitx - 1; x <= bitx + 5; ++x)
            if (g_map.tile(x, y) != T_WATER) { ok = false; break; }   // 7x7 water: 5x5 new land with a moat
        if (!ok) continue;
        for (int y = bity; y < bity + 5; ++y) for (int x = bitx; x < bitx + 5; ++x) {
            const int i = y * MAP_W + x;
            g_map.tiles[i] = T_SAND; g_map.blocked[i] = 0; g_map.landComp[i] = 32000;
        }
        g_map.touch();
        remote = tileCenter(bitx + 2, bity + 2);
        foundRemote = true;
    }
    if (!check(foundShore && foundRemote && enemyHq, "could not set up a remote AI bridge target")) return false;
    if (enemyHq) {
        enemyHq->pos = enemyHq->prevPos = remote; enemyHq->tx = tileOf(remote.x); enemyHq->ty = tileOf(remote.y);
        // keep the test target's own emplacements from shelling the approaching dozer and fresh bridge sections
        for (int k = 0; k < HQS_COUNT; k++) { enemyHq->hqCd[k] = 1e8f; enemyHq->hqTgt[k] = NOREF; }
        for (int k = 0; k < HQ_SNIPER_POSTS; k++) enemyHq->hqSniperCd[k] = 1e8f;
        enemyHq->hqMissileAt = enemyHq->hqTridentAt = enemyHq->hqDefenseAt = 1e9f;
    }
    AiPlayer commander; commander.init(0, seed + 7);
    if (!check(!commander.pickAttackTargetForTest(), "AI treats an unreachable across-water target as reachable before a bridge")) return false;
    p0.money = 500000;
    const Vec2 homeFree = g_map.nearestFree(home, 8, PM_WALK);
    // keep one idle dozer ready; run bridgeOps and simulation until ground connects
    bool connected = false;
    for (int step = 0; step < 12000 && !connected; ++step) {
        if (step % 30 == 0) commander.bridgeOps();
        g_sim.step();
        g_sim.events.clear();
        if (step % 120 == 0 && g_map.sameGround(homeFree, g_map.nearestFree(remote, 4, PM_WALK))) connected = true;
    }
    if (!check(connected, "AI bridgeOps did not complete a crossing over water")) return false;
    if (!check(commander.bridgeBuilt >= 1, "AI crossing did not build any bridge section")) return false;
    // the ground pathfinder must find a continuous route over the new deck (not merely a same-region flag)
    std::vector<Vec2> route;
    const bool routeOk = g_map.findPath(homeFree, g_map.nearestFree(remote, 4, PM_WALK), route, MAP_W * MAP_H, PM_WALK);
    bool routeOnDeck = false;
    {   // waypoints are string-pulled; sample the segments to prove the route actually steps on a bridge deck tile
        Vec2 prev = homeFree;
        for (const Vec2& w : route) {
            const int steps = std::max(1, (int)(dist(prev, w) / (TILE * 0.5f)));
            for (int k = 1; k <= steps; ++k) {
                const Vec2 p = prev + (w - prev) * ((float)k / steps);
                const int wx = tileOf(p.x), wy = tileOf(p.y);
                if (inMap(wx, wy) && g_map.cdeck[wy * MAP_W + wx]) routeOnDeck = true;
            }
            prev = w;
        }
    }
    if (!check(routeOk && routeOnDeck, "pathfinder has no ground route over the AI-built bridge deck")) return false;
    Entity* picked = commander.pickAttackTargetForTest();
    if (!check(picked && picked->owner == 1 && picked->isBuilding() && Sim::isHq(*picked), "AI still does not target enemy ground across its new bridge")) return false;
    // a ground unit ordered to the far shore (the same order an AI wave issues) must path over the completed deck and arrive
    Vec2 start = g_map.nearestFree(home, 8, PM_WALK);
    Ref crossRef = g_sim.spawnUnit(U_C_TANK, 0, start);
    Entity* crossTank = g_sim.get(crossRef);
    if (!check(crossTank != nullptr, "could not spawn crossing tank")) return false;
    crossTank->pos = crossTank->prevPos = start; crossTank->order = O_IDLE; crossTank->path.clear();
    g_sim.cmdMove({crossRef}, remote, false);
    bool arrived = false, onDeck = false;
    for (int step = 0; step < 2400 && !arrived; ++step) {
        g_sim.step(); g_sim.events.clear();
        Entity* t = g_sim.get(crossRef);
        if (!t || !t->alive) break;
        if (dist(t->pos, remote) < 2.5f * TILE) arrived = true;
        const int ttx = tileOf(t->pos.x), tty = tileOf(t->pos.y);
        if (inMap(ttx, tty) && g_map.cdeck[tty * MAP_W + ttx]) onDeck = true;
    }
    if (!check(arrived && onDeck, "ground unit did not cross the AI-built bridge to the far shore")) return false;
    // Nuclear Warfare / Find and Destroy must see ground prey across the open concrete bridge and send a human-player hunter over the deck.
    if (Entity* old = g_sim.get(crossRef)) g_sim.destroy(*old, false);
    p0.isAI = false;
    // Find a valid standing tile on the far side (open land, or the far end of the deck if the island is crowded).
    Vec2 bridgeEnd = remote; bool haveBridgeEnd = false; float bestEndD = 1e30f;
    const int rtx = tileOf(remote.x), rty = tileOf(remote.y);
    for (int r = 0; r <= 4; ++r)
        for (int dy = -r; dy <= r; ++dy) for (int dx = -r; dx <= r; ++dx) {
            if (std::abs(dx) != r && std::abs(dy) != r) continue;
            const int x = rtx + dx, y = rty + dy;
            if (!inMap(x, y) || !g_map.cdeck[y * MAP_W + x]) continue;
            const Vec2 c = tileCenter(x, y);
            const float d = dist(c, remote);
            if (d < bestEndD) { bestEndD = d; bridgeEnd = c; haveBridgeEnd = true; }
        }
    // The 5x5 synthetic island is smaller than the hunter's gun reach; extend its far side a few tiles inland so the
    // hunter has to finish crossing the deck and step onto the far landmass before it can engage.
    const Vec2 awayDir = (remote - start).norm();
    std::vector<int> extIdx; std::vector<u8> extTile, extBlocked;
    for (int k = 3; k <= 8; ++k) {
        const Vec2 p = remote + awayDir * ((float)k * TILE);
        const int cx = tileOf(p.x), cy = tileOf(p.y);
        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
            const int x = cx + dx, y = cy + dy;
            if (!inMap(x, y) || g_map.tile(x, y) != T_WATER || g_map.cdeck[y * MAP_W + x]) continue;
            const int i = y * MAP_W + x;
            if (std::find(extIdx.begin(), extIdx.end(), i) != extIdx.end()) continue;
            extIdx.push_back(i); extTile.push_back(g_map.tiles[i]); extBlocked.push_back(g_map.blocked[i]);
            g_map.tiles[i] = T_SAND; g_map.blocked[i] = 0; g_map.landComp[i] = 0;
        }
    }
    g_map.touch();
    Vec2 preyAt{}; bool havePreySpot = false; float bestPreyD = -1.0f;
    for (int r = 0; r <= 10; ++r)
        for (int dy = -r; dy <= r; ++dy) for (int dx = -r; dx <= r; ++dx) {
            if (std::abs(dx) != r && std::abs(dy) != r) continue;
            const int x = rtx + dx, y = rty + dy;
            if (!inMap(x, y) || !g_map.passable(x, y) || g_map.tile(x, y) == T_WATER || g_map.cdeck[y * MAP_W + x]) continue;
            const Vec2 c = tileCenter(x, y);
            if ((c.x - remote.x) * awayDir.x + (c.y - remote.y) * awayDir.y <= 0) continue;
            // farthest far-side land from the bridge end: beyond gun reach from the deck, so it must land
            const float d = dist(c, haveBridgeEnd ? bridgeEnd : start);
            if (d > bestPreyD) { bestPreyD = d; preyAt = c; havePreySpot = true; }
        }
    if (!check(havePreySpot, "no far-side tile to stage the nuclear-warfare prey")) return false;
    Ref preyRef = g_sim.spawnUnit(U_C_INF1, 1, preyAt);
    Entity* preySpawn = g_sim.get(preyRef);
    if (!check(preySpawn != nullptr, "could not spawn nuclear-warfare prey")) return false;
    preySpawn->pos = preySpawn->prevPos = preyAt; preySpawn->order = O_IDLE; preySpawn->path.clear();
    if (enemyHq) g_sim.destroy(*enemyHq, false);   // the far-side prey is now the only huntable enemy (and keeps the enemy army alive)
    Ref hunterRef = g_sim.spawnUnit(U_C_INF1, 0, start);
    if (Entity* h = g_sim.get(hunterRef)) { h->pos = h->prevPos = start; h->order = O_IDLE; h->path.clear(); h->hp = h->maxHp = 5000.0f; }
    // Hold off the other automatic war powers and the home garrison so the test observes the hunter's own bridge crossing.
    for (auto& e : g_sim.ents) if (e.alive && e.owner == 0 && e.isBuilding()) {
        e.actionTimer = e.bomberTimer = e.siloTimer = e.hqTridentAt = e.hqMissileAt = e.hqDefenseAt = 1e9f;
        e.dropTimer = e.strikeTimer = e.fleetTimer = e.heliTimer = e.nostopmeReadyAt = 1e9f;
        e.cooldown = e.cooldown2 = 1e9f;
        for (float& c : e.gunCd) c = 1e9f;
        for (float& c : e.hqCd) c = 1e9f;
        for (float& c : e.hqSniperCd) c = 1e9f;
        for (float& c : e.lzCd) c = 1e9f;
    }
    g_sim.projs.clear();
    const int savedMoney = p0.money;
    p0.powerReady = 1e9f; p0.dropReady = 1e9f; p0.money = 0;
    for (auto& gh : g_sim.ghosts) gh.strikeReadyAt = 1e9f;
    g_sim.cmdNuclearWarfare(0, true);
    bool hunted = false, nuclearDeck = false, nuclearLand = false, engaged = false;
    for (int step = 0; step < 3600; ++step) {
        g_sim.step(); g_sim.events.clear();
        Entity* h = g_sim.get(hunterRef); Entity* t = g_sim.get(preyRef);
        if (h && h->alive) {
            if (h->huntRef.valid() && h->huntRef.idx == preyRef.idx) hunted = true;
            const int hx = tileOf(h->pos.x), hy = tileOf(h->pos.y);
            if (inMap(hx, hy) && g_map.cdeck[hy * MAP_W + hx]) nuclearDeck = true;
            if (inMap(hx, hy) && g_map.tile(hx, hy) != T_WATER && !g_map.cdeck[hy * MAP_W + hx] && (h->pos.x - remote.x) * awayDir.x + (h->pos.y - remote.y) * awayDir.y > 0) nuclearLand = true;
            if (t && t->alive && (t->hp < t->maxHp || h->engaged == preyRef)) engaged = true;
        }
        if (hunted && nuclearDeck && nuclearLand && engaged) break;
    }
    if (!check(hunted && nuclearDeck && nuclearLand && engaged, "Nuclear Warfare hunter did not see, cross and engage prey across the concrete bridge")) {
        Entity* h = g_sim.get(hunterRef); Entity* t = g_sim.get(preyRef);
        fprintf(stderr, "  nuclear: hunted=%d deck=%d land=%d engaged=%d hunter=(%.0f,%.0f) start=(%.0f,%.0f) remote=(%.0f,%.0f) preyAt=(%.0f,%.0f) d=%.1fT order=%d target=(%.0f,%.0f) prey=(%.0f,%.0f)\n", (int)hunted, (int)nuclearDeck, (int)nuclearLand, (int)engaged, h?h->pos.x:-1, h?h->pos.y:-1, start.x, start.y, remote.x, remote.y, preyAt.x, preyAt.y, dist(start, preyAt)/TILE, h?(int)h->order:-1, h?h->target.x:-1, h?h->target.y:-1, t?t->pos.x:-1, t?t->pos.y:-1);
        return false;
    }
    g_sim.cmdNuclearWarfare(0, false);
    // Stop the scripted hunter and leave the enemy dummy alive on its own island, then put the temporary far-side land back.
    if (Entity* h = g_sim.get(hunterRef)) g_sim.destroy(*h, false);
    if (Entity* t = g_sim.get(preyRef)) {
        t->pos = t->prevPos = g_map.nearestFree(remote, 4, PM_WALK);
        t->order = O_IDLE; t->targetEnt = NOREF; t->huntRef = NOREF; t->guardPos = t->pos; t->path.clear();
        t->hp = t->maxHp = 1000000.0f;
    }
    for (size_t i = 0; i < extIdx.size(); ++i) { g_map.tiles[extIdx[i]] = extTile[i]; g_map.blocked[extIdx[i]] = extBlocked[i]; g_map.landComp[extIdx[i]] = 0; }
    g_map.touch();
    p0.money = savedMoney;
    p0.isAI = true;
    // Both dozer types must be able to cross rock, water and an ordinary wall (full-height synthetic barriers force every route over them)
    for (int di = 0; di < 2; ++di) {
        const int uz = di == 0 ? U_C_DOZER : U_C_CIVDOZER;
        const int bt = di == 0 ? B_C_BARRACKS : B_C_HOUSE;
        int tx = -1, ty = -1;
        for (int y = 100; y < MAP_H - 25 && tx < 0; ++y) for (int x = 90; x < MAP_W - 30; ++x) {
            if (!g_sim.canPlace(0, bt, x + 8, y)) continue;
            bool clear = true;
            for (int yy = y; yy < y + 4 && clear; ++yy) for (int xx = x; xx < x + 12; ++xx)
                if (xx >= MAP_W || yy >= MAP_H || !g_map.passable(xx, yy) || g_map.tiles[yy * MAP_W + xx] == T_WATER) { clear = false; break; }
            if (!clear) continue;
            Vec2 mid = tileCenter(x + 5, y + 2);
            for (auto& e : g_sim.ents) if (e.alive && e.isBuilding() && dist(e.pos, mid) < 14.0f * TILE) { clear = false; break; }
            if (clear) for (auto& e : g_sim.ents) if (e.alive && e.isUnit() && dist(e.pos, mid) < 10.0f * TILE) { clear = false; break; }
            if (clear) { tx = x; ty = y; break; }
        }
        if (!check(tx >= 0, "no open land to stage the dozer traversal test")) return false;
        // save the three barrier columns, then paint full-height rock (x+2), water (x+4) and a rock wall with one ordinary wall gap (x+6)
        std::vector<u8> saveT, saveB;
        for (int xx : {tx + 2, tx + 4, tx + 6}) for (int y = 0; y < MAP_H; ++y) {
            saveT.push_back(g_map.tiles[y * MAP_W + xx]); saveB.push_back(g_map.blocked[y * MAP_W + xx]);
        }
        for (int y = 0; y < MAP_H; ++y) {
            int ir = y * MAP_W + tx + 2, iw = y * MAP_W + tx + 4, iwall = y * MAP_W + tx + 6;
            g_map.tiles[ir] = T_ROCK; g_map.blocked[ir] |= 1;
            g_map.tiles[iw] = T_WATER; g_map.blocked[iw] |= 1;
            if (y != ty) { g_map.tiles[iwall] = T_ROCK; g_map.blocked[iwall] |= 1; }
            else { g_map.tiles[iwall] = T_GRASS; g_map.blocked[iwall] &= ~1; }
        }
        g_map.touch();
        Ref wall = g_sim.placeBuilding(B_K_WALL, 0, tx + 6, ty, true);
        if (!check(g_sim.get(wall), "could not place the wall for the dozer traversal test")) return false;
        g_map.touch();
        Ref dz = g_sim.spawnUnit(uz, 0, tileCenter(tx, ty));
        Entity* dze = g_sim.get(dz);
        if (!check(dze && Sim::pathModeOf(*dze) == PM_CLIMB, "dozer type does not use the climbing path mode")) return false;
        g_sim.players[0].money = 100000.0f;
        // pathfinder itself must find a climbing route over all three barriers, while walking must fail
        std::vector<Vec2> climbPath;
        if (!check(g_map.findPath(tileCenter(tx, ty), tileCenter(tx + 8, ty), climbPath, MAP_W * MAP_H, PM_CLIMB), "climbing route not found for dozer")) return false;
        if (!check(g_sim.cmdBuild(dz, bt, tx + 8, ty), "could not order dozer to build across the barriers")) return false;
        bool crossedRock = false, crossedWater = false, crossedWall = false, built = false;
        int sRock = -1, sWater = -1, sWall = -1, sAt = -1;
        for (int step = 0; step < 3600; ++step) {
            g_sim.step(); g_sim.events.clear();
            Entity* d = g_sim.get(dz);
            if (!d || !d->alive) {
                fprintf(stderr, "  death at step %d: ref valid=%d\n", step, d != nullptr);
                for (auto& e : g_sim.ents) if (e.alive && e.isBuilding() && e.owner == 0 && std::hypot(e.pos.x - tileCenter(tx + 8, ty).x, e.pos.y - tileCenter(tx + 8, ty).y) < 12 * TILE)
                    fprintf(stderr, "    nearby own bld type=%d constructed=%d prog=%.2f hp=%.0f pos=(%.0f,%.0f)\n", e.type, (int)e.constructed, e.progress, e.hp, e.pos.x, e.pos.y);
                break;
            }
            const int px = tileOf(d->pos.x);
            if (px == tx + 2) { if (!crossedRock) sRock = step; crossedRock = true; }
            if (px == tx + 4) { if (!crossedWater) sWater = step; crossedWater = true; }
            if (px == tx + 6) { if (!crossedWall) sWall = step; crossedWall = true; }
            bool found = false;
            for (auto& e : g_sim.ents) if (e.alive && e.isBuilding() && e.owner == 0 && e.type == bt && e.constructed &&
                tileOf(e.pos.x) >= tx + 7 && tileOf(e.pos.x) <= tx + 11 && tileOf(e.pos.y) >= ty - 1 && tileOf(e.pos.y) <= ty + 4) found = true;
            if (found) { built = true; break; }
        }
        if (!check(crossedRock && crossedWater && crossedWall && built, "dozer did not swim/climb rock, water and wall and finish its building")) {
            Entity* d = g_sim.get(dz);
            fprintf(stderr, "  dozer di=%d rock=%d water=%d wall=%d built=%d alive=%d order=%d pos=(%.0f,%.0f) tile=(%d,%d) path=%zu idx=%zu target=%d\n", di, (int)crossedRock, (int)crossedWater, (int)crossedWall, (int)built, d?d->alive:0, d?(int)d->order:-1, d?d->pos.x:-1.f, d?d->pos.y:-1.f, d?tileOf(d->pos.x):-1, d?tileOf(d->pos.y):-1, d?d->path.size():0, d?d->pathIdx:0, d?d->targetEnt.idx:-1);
            return false;
        }
        if (Entity* d = g_sim.get(dz)) g_sim.destroy(*d, false);
        if (Entity* w = g_sim.get(wall)) g_sim.destroy(*w, false);
        {   int k = 0; for (int xx : {tx + 2, tx + 4, tx + 6}) for (int y = 0; y < MAP_H; ++y) {
                g_map.tiles[y * MAP_W + xx] = saveT[k]; g_map.blocked[y * MAP_W + xx] = saveB[k]; ++k;
            } }
        g_map.touch();
    }
    std::puts("concrete bridge: cost, land/water placement, step-by-step connection, timed build, built-in laser/anti-nuke/nuke cap, collapse, autonomous AI crossing and Nuclear Warfare hunter crossing pass");
    std::puts("dozer traversal: both military and civilian dozers swim, climb rock, climb an ordinary wall and complete a building across them");
    return true;
}
