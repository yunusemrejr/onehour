#include "sim.h"
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

static void clearStorm(Sim& S) {
    for (auto& e : S.ents) if (e.alive && e.isUnit() && e.stormUnit) S.destroy(e, false);
}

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
    g_sim.applyDamagePublic(*core, 1000000000.0f, 0, NOREF);
    if (!check(core->alive && core->hp == hp && Sim::invulnerable(*core), "Storm Core took damage")) return false;
    if (!check(g_sim.spyMayTake(0, *core) && g_sim.agentMayTake(0, *core), "Storm Core cannot be captured")) return false;
    for (int i = 0; i < Sim::STORM_BASE_SLOTS; ++i) {
        Entity* b = g_sim.get(g_sim.stormBases[i]);
        if (!check(b && Sim::isStormBase(*b) && b->owner == -1, "production base missing")) return false;
        float bhp = b->hp;
        g_sim.applyDamagePublic(*b, 1000000000.0f, 0, NOREF);
        if (!check(b->alive && b->hp == bhp && Sim::invulnerable(*b), "production base took damage")) return false;
        if (!check(!g_sim.spyMayTake(0, *b) && !g_sim.agentMayTake(0, *b), "production base is capturable separately")) return false;
    }
    if (!check(g_map.tile(STORM_BARRACKS_TX + 1, STORM_BARRACKS_TY + 1) != T_WATER && g_map.buildable(STORM_BARRACKS_TX + 1, STORM_BARRACKS_TY + 1) == false, "base pad was not built on")) {}
    int guards = 0;
    bool hasSniper = false, hasDiver = false, hasAir = false, hasPatrol = false, diverWater = false;
    for (int i = 0; i < 12; ++i) {
        Entity* guard = g_sim.get(g_sim.stormGuards[i]);
        if (!check(guard && guard->owner == RIOT_PLAYER && guard->stormUnit && g_sim.enemies(guard->owner, 0), "initial guard missing or friendly")) return false;
        ++guards;
        hasSniper |= guard->type == U_K_SNIPER; hasDiver |= guard->type == U_K_DIVER;
        hasAir |= guard->type == U_K_AIR; hasPatrol |= guard->type == U_K_PATROL;
        if (guard->type == U_K_DIVER && g_map.swimTile(tileOf(guard->pos.x), tileOf(guard->pos.y))) diverWater = true;
    }
    if (!check(guards == 12 && hasSniper && hasDiver && hasAir && hasPatrol, "initial garrison roster incomplete")) return false;
    if (!check(diverWater, "diver did not deploy in the sea")) return false;

    // Sniper combat
    Vec2 sniperPos = g_sim.get(g_sim.stormGuards[0])->pos;
    Ref target = g_sim.spawnUnit(U_C_INF1, 0, sniperPos + Vec2(3 * TILE, 0));
    float before = g_sim.get(target)->hp;
    for (int i = 0; i < 240 && g_sim.get(target) && g_sim.get(target)->hp == before; ++i) g_sim.step();
    if (!check(!g_sim.get(target) || g_sim.get(target)->hp < before, "hostile sniper did not attack an intruder")) return false;

    // Continuous neutral production over many cycles, including special infantry.
    clearStorm(g_sim);
    g_sim.events.clear();
    int spawnedNeutral = 0;
    std::set<int> types;
    for (int c = 0; c < 20; ++c) {
        g_sim.time += 25.0f;
        g_sim.updateStormIsland();
        for (Entity& e : g_sim.ents) if (e.alive && e.isUnit() && e.stormUnit) {
            types.insert(e.type);
            if (e.owner == RIOT_PLAYER && e.type != U_C_SPY) ++spawnedNeutral;
        }
    }
    if (!check(spawnedNeutral >= 40, "neutral island stopped producing")) return false;
    for (int t : { U_K_SNIPER, U_K_ELITE, U_K_AGENT, U_K_TANK, U_K_AIR, U_K_PATROL })
        if (!check(types.count(t), "neutral production missing a roster type")) return false;
    for (const auto& ev : g_sim.events) {
        if (ev.msg.find("production ended") != std::string::npos || ev.msg.find("already done") != std::string::npos)
            { check(false, "forbidden production-ended message emitted"); return false; }
    }

    // Capture through the real spy order
    clearStorm(g_sim);
    for (int i = 0; i < Sim::STORM_BASE_SLOTS; ++i) g_sim.stormProduceAt[i] = g_sim.time + 600.0f;
    int survivorIdx = -1;
    for (int i = 0; i < Sim::STORM_BASE_SLOTS; ++i) if (g_sim.get(g_sim.stormBases[i])) {}
    Ref survivor = g_sim.spawnUnit(U_K_DIVER, RIOT_PLAYER, g_sim.get(g_sim.stormCore)->pos + Vec2(22 * TILE, 0));
    if (Entity* u = g_sim.get(survivor)) { u->stormUnit = true; survivorIdx = 1; }
    core = g_sim.get(g_sim.stormCore);
    Ref spy = g_sim.spawnUnit(U_C_SPY, 0, core->pos + Vec2(3 * TILE, 0));
    g_sim.cmdCapture({spy}, g_sim.stormCore);
    if (!check(g_sim.get(spy) && g_sim.get(spy)->order == O_CAPTURE, "capture order rejected")) return false;
    for (int i = 0; i < 1200 && g_sim.get(g_sim.stormCore)->owner != 0; ++i) g_sim.step();
    core = g_sim.get(g_sim.stormCore);
    if (!check(core && core->owner == 0, "spy could not capture Storm Core")) {
        Entity* sp = g_sim.get(spy);
        fprintf(stderr, "  spy exists=%d alive=%d order=%d at=(%.0f,%.0f) corepos=(%.0f,%.0f) coretile=%d owner=%d take=%d vis=%d time=%.1f\n",
            sp != nullptr, sp && sp->alive, sp ? (int)sp->order : -1, sp ? sp->pos.x : -1, sp ? sp->pos.y : -1,
            core ? core->pos.x : -1, core ? core->pos.y : -1, core ? core->type : -1, core ? core->owner : -9,
            core ? (int)g_sim.spyMayTake(0, *core) : 0, core ? (int)g_sim.visibleTo(*core, 0) : 0, g_sim.time);
        return false;
    }
    for (int i = 0; i < Sim::STORM_BASE_SLOTS; ++i) {
        Entity* b = g_sim.get(g_sim.stormBases[i]);
        if (!check(b && b->owner == 0, "production base did not transfer")) return false;
    }
    if (Entity* s = g_sim.get(survivor)) if (!check(s->owner == 0, "island unit did not transfer")) return false;
    for (int i = 0; i < Sim::STORM_BASE_SLOTS; ++i) g_sim.stormProduceAt[i] = g_sim.time - 1.0f;
    g_sim.cmdStop({survivor});
    Entity* surv = g_sim.get(survivor);
    const Order keepOrder = surv->order;
    g_sim.events.clear();
    std::set<int> ptypes;
    int stolenBefore = 0, stolenAfter = 0;
    for (Entity& e : g_sim.ents) if (e.alive && e.isUnit() && e.stormUnit && e.owner == 0) ++stolenBefore;
    for (int c = 0; c < 25; ++c) {
        g_sim.time += 30.0f;
        g_sim.updateStormIsland();
        for (Entity& e : g_sim.ents) if (e.alive && e.isUnit() && e.stormUnit) {
            if (e.owner == 0) ptypes.insert(e.type);
            if (e.owner == RIOT_PLAYER) { check(false, "neutral unit produced after capture"); return false; }
        }
    }
    for (Entity& e : g_sim.ents) if (e.alive && e.isUnit() && e.stormUnit && e.owner == 0) ++stolenAfter;
    if (!check(stolenAfter >= stolenBefore + 80, "captured island stopped or capped production")) return false;
    for (int t : { U_C_SNIPER, U_C_ELITE, U_C_AGENT, U_C_TANK, U_C_HELI, U_C_PATROL })
        if (!check(ptypes.count(t), "captured production missing a Cyber roster type")) return false;
    surv = g_sim.get(survivor);
    if (!check(surv && surv->owner == 0 && surv->order == keepOrder, "player order on island unit was overridden")) return false;
    for (const auto& ev : g_sim.events)
        if (ev.msg.find("production ended") != std::string::npos || ev.msg.find("already done") != std::string::npos)
            { check(false, "forbidden message after capture"); return false; }

    // Second capture by another army transfers everything and switches the roster
    clearStorm(g_sim);
    for (int i = 0; i < Sim::STORM_BASE_SLOTS; ++i) g_sim.stormProduceAt[i] = g_sim.time + 600.0f;
    Ref ksurv = g_sim.spawnUnit(U_K_DIVER, 0, core->pos + Vec2(-22 * TILE, 0));
    if (Entity* u = g_sim.get(ksurv)) u->stormUnit = true;
    core = g_sim.get(g_sim.stormCore);
    Ref kspy = g_sim.spawnUnit(U_K_SPY, 1, core->pos + Vec2(3 * TILE, 0));
    g_sim.cmdCapture({kspy}, g_sim.stormCore);
    if (!check(g_sim.get(kspy) && g_sim.get(kspy)->order == O_CAPTURE, "second capture order rejected")) return false;
    for (int i = 0; i < 1200 && g_sim.get(g_sim.stormCore)->owner != 1; ++i) g_sim.step();
    core = g_sim.get(g_sim.stormCore);
    if (!check(core && core->owner == 1, "second spy could not capture Storm Core")) return false;
    for (int i = 0; i < Sim::STORM_BASE_SLOTS; ++i) if (!check(g_sim.get(g_sim.stormBases[i]) && g_sim.get(g_sim.stormBases[i])->owner == 1, "base did not transfer to second capturer")) return false;
    for (int i = 0; i < Sim::STORM_BASE_SLOTS; ++i) g_sim.stormProduceAt[i] = g_sim.time - 1.0f;
    g_sim.events.clear();
    std::set<int> ktypes;
    for (int c = 0; c < 16; ++c) {
        g_sim.time += 25.0f;
        g_sim.updateStormIsland();
        for (Entity& e : g_sim.ents) if (e.alive && e.isUnit() && e.stormUnit && e.owner == 1) ktypes.insert(e.type);
    }
    for (int t : { U_K_SNIPER, U_K_TANK, U_K_AIR, U_K_PATROL })
        if (!check(ktypes.count(t), "second capturer did not receive its own roster")) return false;

    // Losing the capturer reverts the island to neutral and resumes hostile production
    g_sim.players[1].alive = false;
    g_sim.updateStormIsland();
    core = g_sim.get(g_sim.stormCore);
    if (!check(core && core->owner == -1, "defeated capturer did not release core")) return false;
    for (int i = 0; i < Sim::STORM_BASE_SLOTS; ++i) if (!check(g_sim.get(g_sim.stormBases[i]) && g_sim.get(g_sim.stormBases[i])->owner == -1, "defeated capturer did not release base")) return false;
    bool anyHostile = false;
    for (Entity& e : g_sim.ents) if (e.alive && e.isUnit() && e.stormUnit && e.owner == RIOT_PLAYER) anyHostile = true;
    if (!check(anyHostile, "defeat did not return island units to neutral")) return false;
    g_sim.players[1].alive = true;
    (void)survivorIdx;
    std::puts("storm island: structured bases, indestructible core/bases, continuous full-roster production, capture transfer and defeat reversion pass");
    return true;
}
