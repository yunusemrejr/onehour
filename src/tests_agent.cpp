// One Hour - headless test of Special Agent Q (--agenttest)
//  * a Command Center trains them at their plain price, as many as the queue and the money allow; no per-army limit
//  * a sniper next to one rarely finds it (a small chance per second), where it finds an infiltrator at once
//  * right-click: captures a Barracks, never a Command Center / tech structure / wall (it plants TNT there instead), takes an enemy ship
//  * it crosses a wall line; its explosives hurt a tech structure; Bunkers from Hell are capped at 50, a Data Center holds ten times the old health
#include "sim.h"
#include "map.h"
#include "testutil.h"
#include <cmath>
#include <cstring>

#define CHECKA(c, m) do { if (!(c)) { fprintf(stderr, "agenttest: %s\n", m); return false; } } while (0)

static void runA(float sec) { for (int t = 0, n = (int)(sec * SIM_HZ); t < n; t++) { g_sim.step(); g_sim.events.clear(); } }

static Ref placeA(int player, int type, Vec2 at) {
    const int cx = tileOf(at.x), cy = tileOf(at.y);
    for (int r = 0; r < 24; r++) for (int y = cy - r; y <= cy + r; y++) for (int x = cx - r; x <= cx + r; x++)
        if (std::max(std::abs(x - cx), std::abs(y - cy)) == r && g_sim.canPlace(player, type, x, y)) return g_sim.placeBuilding(type, player, x, y, true);
    return NOREF;
}

bool agentTest(u64 seed) {
    Faction fac[2] = { F_CYBER, F_CLANKER };
    bool ai[2] = { false, false };
    int diff[2] = { 1, 1 }, team[2] = { 0, 1 };
    g_sim.init(2, fac, ai, diff, team, seed);
    for (auto& p : g_sim.players) std::fill(p.explored.begin(), p.explored.end(), 1);
    std::vector<Ref> units;
    for (auto& e : g_sim.ents) if (e.alive && e.isUnit()) units.push_back(g_sim.refOf(e));
    for (Ref r : units) if (Entity* e = g_sim.get(r)) g_sim.destroy(*e, false);

    // ---- the numbers the owner asked for
    CHECKA(HELL_MAX == 50, "the Bunker from Hell limit is not 50");
    CHECKA(BUILDS[B_C_TECH].hp >= 4000 && BUILDS[B_C_TECH].hp <= 8000 && BUILDS[B_K_TECH].hp >= 4000 && BUILDS[B_K_TECH].hp <= 8000, "the tech structures are outside the rebalanced health band");
    CHECKA(UNITS[U_C_AGENT].stealth == ST_AGENT && UNITS[U_K_AGENT].builtBy == BR_HQ && UNITS[U_C_AGENT].cost < UNITS[U_C_INF1].cost, "Agent Q is not a cheap Command Center unit with its own stealth class");

    const Vec2 mid = openGroundNear(Vec2(WORLD_W * 0.5f, WORLD_H * 0.5f), 12);
    flattenArena(mid, 30, 30);
    g_sim.players[0].money = g_sim.players[1].money = 5000000;
    const Ref hq = placeA(0, B_C_HQ, mid + Vec2(-14 * TILE, 0));
    CHECKA(g_sim.get(hq), "no room for a Command Core");
    for (auto& e : g_sim.ents) if (e.alive && e.owner == 0 && Sim::isHq(e) && !(g_sim.refOf(e) == hq)) g_sim.destroy(e, false);

    // ---- production: no limit
    const int money0 = g_sim.players[0].money;
    CHECKA(g_sim.cmdTrain(hq, U_C_AGENT), "a Command Core would not train an Agent Q");
    CHECKA(money0 - g_sim.players[0].money == UNITS[U_C_AGENT].cost, "Agent Q did not cost its plain price at the Command Core");
    for (int i = 1; i < 9; i++) CHECKA(g_sim.cmdTrain(hq, U_C_AGENT), "the queue refused an Agent Q");
    int agents = 0;
    for (int round = 0; round < 6; round++) {
        runA(40);
        for (int i = 0; i < 9; i++) g_sim.cmdTrain(hq, U_C_AGENT);
    }
    runA(40);
    for (auto& e : g_sim.ents) if (e.alive && e.owner == 0 && agentType(e.type)) agents++;
    CHECKA(agents >= 40, "a Command Core did not turn out Agent Q after Agent Q (no limit)");
    for (auto& e : g_sim.ents) if (e.alive && e.isUnit() && e.owner == 0 && agentType(e.type)) g_sim.destroy(e, false);

    // ---- stealth: a sniper beside it rarely finds it, an infiltrator is found at once
    const Vec2 spot = mid + Vec2(0, -10 * TILE);
    const Ref sniper = g_sim.spawnUnit(U_K_SNIPER, 1, spot);
    const Ref agent = g_sim.spawnUnit(U_C_AGENT, 0, spot + Vec2(3 * TILE, 0));
    const Ref spy = g_sim.spawnUnit(U_C_SPY, 0, spot + Vec2(3 * TILE, 2 * TILE));
    CHECKA(g_sim.get(sniper) && g_sim.get(agent) && g_sim.get(spy), "the stealth scene did not spawn");
    for (Ref r : { sniper, agent, spy }) { Entity* e = g_sim.get(r); e->pos = e->prevPos = e->lastPos = (r == sniper ? spot : (r == agent ? spot + Vec2(3 * TILE, 0) : spot + Vec2(3 * TILE, 2 * TILE))); }
    g_sim.get(sniper)->cooldown = 1.0e6f;   // (it only watches: a find would otherwise end in a shot)
    int seenA = 0, seenS = 0, finds = 0, total = 0;
    bool was = false;
    for (int t = 0; t < 400 * (int)SIM_HZ; t++) {
        g_sim.step(); g_sim.events.clear();
        if (!g_sim.get(agent) || !g_sim.get(spy)) { fprintf(stderr, "agenttest: a watcher's unit died\n"); return false; }
        const bool va = g_sim.visibleTo(*g_sim.get(agent), 1), vs = g_sim.visibleTo(*g_sim.get(spy), 1);
        seenA += va; seenS += vs; total++;
        if (va && !was) finds++;
        was = va;
    }
    const float fa = (float)seenA / total, fs = (float)seenS / total;
    printf("agenttest: a sniper 3 tiles away saw the agent %.1f%% of 400 s (%d finds), the infiltrator %.1f%%\n", fa * 100, finds, fs * 100);
    CHECKA(fs > 0.9f, "the control infiltrator was not found by the sniper");
    CHECKA(fa < 0.25f, "a sniper beside Agent Q saw it too often");
    CHECKA(finds >= 1, "Agent Q was never found in 400 s beside a sniper (it must not be invisible forever)");
    for (Ref r : { sniper, agent, spy }) if (Entity* e = g_sim.get(r)) g_sim.destroy(*e, false);

    // ---- right-click: capture, plant, board
    const Vec2 base = mid + Vec2(10 * TILE, 8 * TILE);
    const Ref bar = placeA(1, B_K_BARRACKS, base);
    const Ref tech = placeA(1, B_K_TECH, base + Vec2(8 * TILE, 0));
    const Ref hq1 = placeA(1, B_K_HQ, base + Vec2(0, 12 * TILE));
    CHECKA(g_sim.get(bar) && g_sim.get(tech) && g_sim.get(hq1), "the enemy structures did not place");
    const Entity* B = g_sim.get(bar); const Entity* T = g_sim.get(tech); const Entity* H = g_sim.get(hq1);
    CHECKA(g_sim.agentMayTake(0, *B) && !g_sim.agentMayTake(0, *T) && !g_sim.agentMayTake(0, *H), "the capture rule is wrong for an agent");
    CHECKA(g_sim.spyMayTake(0, *T) && g_sim.spyMayTake(0, *H), "an ordinary infiltrator lost its right to capture");
    const Ref a1 = g_sim.spawnUnit(U_C_AGENT, 0, B->pos + Vec2(-4 * TILE, 0));
    g_sim.cmdAttack({ a1 }, bar);
    CHECKA(g_sim.get(a1)->order == O_CAPTURE, "a right-click on a Barracks was not a capture order");
    runA(40);
    CHECKA(g_sim.get(bar) && g_sim.get(bar)->owner == 0, "Agent Q did not capture the Barracks");
    const Ref a2 = g_sim.spawnUnit(U_C_AGENT, 0, T->pos + Vec2(-4 * TILE, 0));
    g_sim.cmdAttack({ a2 }, tech);
    CHECKA(g_sim.get(a2)->order == O_PLANT, "a right-click on a tech structure was not a plant order");
    const float hp0 = g_sim.get(tech)->hp;
    runA(25);
    CHECKA(g_sim.get(tech) && g_sim.get(tech)->owner == 1, "the tech structure changed hands");
    CHECKA(g_sim.get(tech)->hp < hp0 - AGENT_TNT_DAMAGE * 0.9f, "the planted charge did not hurt the tech structure");
    const Ref a3 = g_sim.spawnUnit(U_C_AGENT, 0, H->pos + Vec2(-6 * TILE, 0));
    g_sim.cmdAttack({ a3 }, hq1);
    CHECKA(g_sim.get(a3)->order == O_PLANT, "a right-click on a Command Post was not a plant order");
    g_sim.cmdCapture({ a3 }, hq1);
    CHECKA(g_sim.get(a3)->order != O_CAPTURE, "an agent accepted a capture order on a Command Post");

    // ---- over a wall line
    const Vec2 w0 = mid + Vec2(-16 * TILE, 14 * TILE);
    for (int i = -12; i <= 12; i++) { const int x = tileOf(w0.x), y = tileOf(w0.y) + i; if (g_sim.canPlace(0, B_C_WALL, x, y)) g_sim.placeBuilding(B_C_WALL, 0, x, y, true); }
    const Ref a4 = g_sim.spawnUnit(U_C_AGENT, 0, w0 + Vec2(-3 * TILE, 0));
    const Vec2 across = w0 + Vec2(3 * TILE, 0);
    g_sim.cmdMove({ a4 }, across, false);
    runA(8);
    CHECKA(g_sim.get(a4) && dist(g_sim.get(a4)->pos, across) < 1.6f * TILE, "Agent Q did not leap the wall line");
    return true;
}
