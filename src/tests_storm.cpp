#include "sim.h"
#include <cstdio>

bool stormIslandTest(u64 seed) {
    Faction factions[] = {F_CYBER, F_CLANKER};
    bool ai[] = {false, false};
    int difficulty[] = {1, 1}, teams[] = {0, 1};
    g_sim.init(2, factions, ai, difficulty, teams, seed);
    auto check = [](bool ok, const char* why) {
        if (!ok) fprintf(stderr, "storm island: %s\n", why);
        return ok;
    };
    int open = 0, green = 0;
    for (int y = 8; y < 58; ++y) for (int x = 8; x < 58; ++x) {
        if (stormIslandInland(x, y) <= 1) continue;
        const u8 t = g_map.tile(x, y);
        if (g_map.buildable(x, y)) ++open;
        if (t == T_GRASS || t == T_GRASS2 || t == T_TREE) ++green;
    }
    if (!check(open > 1000 && green == 0, "the basalt interior is green or lacks building space")) return false;
    Entity* core = g_sim.get(g_sim.stormCore);
    if (!check(core && Sim::isStormCore(*core) && core->owner == -1, "capture point missing")) return false;
    float hp = core->hp;
    g_sim.applyDamagePublic(*core, 100000000.0f, 0, NOREF);
    if (!check(core->alive && core->hp == hp, "capture point took damage")) return false;
    for (int i = 0; i < 12; ++i) {
        Entity* guard = g_sim.get(g_sim.stormGuards[i]);
        if (!check(guard && guard->owner == RIOT_PLAYER && g_sim.enemies(guard->owner, 0), "neutral guard missing or friendly")) return false;
    }
    Entity* diver = g_sim.get(g_sim.stormGuards[5]);
    if (!check(diver && g_map.swimTile(tileOf(diver->pos.x), tileOf(diver->pos.y)), "diver did not deploy in the sea")) return false;
    // Put a regular infantryman within a sniper's range and let the ordinary
    // combat loop resolve the fight, including target acquisition.
    Vec2 sniperPos = g_sim.get(g_sim.stormGuards[0])->pos;
    Ref target = g_sim.spawnUnit(U_C_INF1, 0, sniperPos + Vec2(3 * TILE, 0));
    float before = g_sim.get(target)->hp;
    for (int i = 0; i < 240 && g_sim.get(target) && g_sim.get(target)->hp == before; ++i) g_sim.step();
    if (!check(!g_sim.get(target) || g_sim.get(target)->hp < before, "hostile sniper did not attack an intruder")) return false;
    Ref first = g_sim.stormGuards[0];
    if (Entity* guard = g_sim.get(first)) g_sim.destroy(*guard, false);
    g_sim.updateStormIsland();
    g_sim.time += 46.0f;
    g_sim.updateStormIsland();
    if (!check(g_sim.get(g_sim.stormGuards[0]) && g_sim.stormGuards[0] != first, "neutral patrol did not replenish")) return false;
    // Remove the garrison and take the command point through the actual spy order.
    const Ref survivor = g_sim.stormGuards[5];
    for (Ref ref : g_sim.stormGuards) if (ref != survivor) if (Entity* u = g_sim.get(ref)) g_sim.destroy(*u, false);
    g_sim.updateStormIsland();
    core = g_sim.get(g_sim.stormCore);
    Ref spy = g_sim.spawnUnit(U_C_SPY, 0, core->pos + Vec2(3 * TILE, 0));
    g_sim.cmdCapture({spy}, g_sim.stormCore);
    for (int i = 0; i < 650 && g_sim.get(g_sim.stormCore)->owner != 0; ++i) g_sim.step();
    core = g_sim.get(g_sim.stormCore);
    if (!check(core && core->owner == 0, "spy could not capture command point")) return false;
    auto* scout = g_sim.get(survivor);
    if (!check(scout && scout->owner == 0, "surviving diver did not transfer with command")) return false;
    g_sim.cmdStop({survivor});
    const auto order = scout->order;
    // Taking the command point permanently ends its automatic production.
    g_sim.time += 50.0f;
    g_sim.updateStormIsland();
    if (!check(scout->order == order, "the old patrol overrode the player's order")) return false;
    for (Ref ref : g_sim.stormGuards) if (ref != survivor)
        if (!check(!g_sim.get(ref), "patrol respawned after capture")) return false;
    std::puts("storm island: buildable basalt, hostile combat, patrol replacement and capture shutdown pass");
    return true;
}
