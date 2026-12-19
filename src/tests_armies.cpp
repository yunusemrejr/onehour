// Island colonies must use a dropped builder while the original base survives.
#include "ai.h"
#include <cstdio>
#include <fstream>
#include <string>
#include <unistd.h>

static bool oldBrainTest() {
    const std::string path = std::string("/tmp/onehour-brain-migrate-") + std::to_string((long)getpid());
    Brain old;
    float mix[UNIT_F]; Brain::unitFeatures(0, 1, 0, mix);
    for (int i = 0; i < 20; ++i) old.learnUnit(U_C_TANK, mix, 2.0f);
    if (!old.save(path.c_str())) return false;
    auto readLines = [&]() {
        std::ifstream in(path); std::vector<std::string> v; std::string line;
        while (std::getline(in, line)) v.push_back(line);
        return v;
    };
    auto writeLines = [&](const std::vector<std::string>& v) {
        std::ofstream out(path.c_str(), std::ios::trunc); for (const auto& s : v) out << s << '\n';
    };
    std::string zeroRow = "0"; for (int k = 0; k < UNIT_F; ++k) zeroRow += " 0";
    std::vector<std::string> v = readLines();
    // Reconstruct the v25 layout: it predates the Divers and the removed Haimasu rows, so every
    // unit row from U_C_DIVER on is absent from both the weight table and the evidence table.
    if (v.size() < (size_t)(3 + U_COUNT) || v[2 + U_COUNT] != "unit-evidence") { std::remove(path.c_str()); return false; }
    v.erase(v.begin() + 2 + U_C_DIVER, v.begin() + 2 + U_COUNT);
    size_t marker = 2 + U_C_DIVER;
    v.erase(v.begin() + marker + 1 + U_C_DIVER, v.begin() + marker + 1 + U_COUNT);
    v[0].replace(v[0].find("27"), 2, "25");
    writeLines(v);
    Brain migrated;
    bool ok = migrated.load(path.c_str()) && migrated.unitSamples[U_C_TANK] == 20 &&
              migrated.unitSamples[U_C_DIVER] == 0 &&
              std::abs(migrated.unitEff(U_C_TANK, mix) - old.unitEff(U_C_TANK, mix)) < 0.001f;
    // A v26 file carried two extra Haimasu rows right before the Divers (which it still had);
    // they are skipped and the Divers land on their current ids.
    if (!old.save(path.c_str())) { std::remove(path.c_str()); return false; }
    v = readLines();
    marker = 2 + U_C_DIVER;
    v.insert(v.begin() + 2 + U_C_DIVER, { zeroRow, zeroRow });
    marker = 2 + U_COUNT + 2;
    std::string evRow = v[marker + 1 + U_C_TANK];
    v.insert(v.begin() + marker + 1 + U_C_DIVER, { evRow, evRow });
    v[0].replace(v[0].find("27"), 2, "26");
    writeLines(v);
    Brain m26;
    ok = ok && m26.load(path.c_str()) && m26.unitSamples[U_C_TANK] == 20 &&
         m26.unitSamples[U_C_DIVER] == 0 &&
         std::abs(m26.unitEff(U_C_TANK, mix) - old.unitEff(U_C_TANK, mix)) < 0.001f;
    std::remove(path.c_str());
    if (!ok) fprintf(stderr, "armyislandtest: old unit evidence did not migrate\n");
    return ok;
}

static Ref armyPlaceNear(int owner, int type, Vec2 near);

static bool armyCombatEvidenceTest() {
    Brain filtered, old;
    AiPlayer bot; bot.player = 1; bot.useBrain = true; bot.brain = &filtered;
    g_sim.signal.enabled = false;
    auto& events = g_sim.players[1].unitOutcomes;
    events.clear();
    float armour[UNIT_F], unknown[UNIT_F];
    Brain::unitFeatures(0, 1, 0, armour); Brain::unitFeatures(0, 0, 0, unknown);
    for (int i = 0; i < 40; ++i) {
        const float inf = 0.05f + 0.05f * (i % 4);
        float train[UNIT_F]; Brain::unitFeatures(inf, 1 - inf, 0, train);
        events.push_back({U_C_TANK, 2.0f * UNITS[U_C_TANK].cost, {inf, 1 - inf, 0}});
        events.push_back({U_C_VOLT, 1.5f * UNITS[U_C_VOLT].cost, {inf, 1 - inf, 0}});
        old.learnUnit(U_C_TANK, train, 2.0f);
        old.learnUnit(U_C_VOLT, train, 1.5f);
    }
    for (int i = 0; i < 120; ++i) {
        events.push_back({U_C_TANK, 0.1f * UNITS[U_C_TANK].cost, {0, 0, 0}});
        old.learnUnit(U_C_TANK, unknown, 0.1f);
    }
    bot.learnOutcomes();
    const float filteredError = std::abs(filtered.unitEff(U_C_TANK, armour) - 2.0f);
    const float oldError = std::abs(old.unitEff(U_C_TANK, armour) - 2.0f);
    printf("army model held-out vehicle prediction after structure-only encounters: filtered error %.3f, previous %.3f\n", filteredError, oldError);
    int filteredChoices = 0, oldChoices = 0;
    for (int i = 0; i < 20; ++i) {
        // Held-out mixes lie between the observed training mixes. The fixture's
        // known tank return is 2.0 and walker return is 1.5 in every case.
        float x[UNIT_F]; float infantry = 0.012f + 0.009f * i;
        Brain::unitFeatures(infantry, 1 - infantry, 0, x);
        filteredChoices += filtered.unitEff(U_C_TANK, x) > filtered.unitEff(U_C_VOLT, x);
        oldChoices += old.unitEff(U_C_TANK, x) > old.unitEff(U_C_VOLT, x);
    }
    printf("army model synthetic held-out preferred counter: filtered %d/20, previous %d/20\n", filteredChoices, oldChoices);
    if (filtered.unitSamples[U_C_TANK] != 40 || !events.empty() || filteredError >= oldError) {
        fprintf(stderr, "armyislandtest: structure-only combat contaminated unit counters\n"); return false;
    }
    Faction factions[2] = {F_CLANKER, F_CYBER}; bool ai[2] = {false, true};
    int difficulty[2] = {1, 2}, teams[2] = {0, 1};
    g_sim.init(2, factions, ai, difficulty, teams, 8712);
    g_sim.players[1].money = 50000;
    std::fill(g_sim.players[1].explored.begin(), g_sim.players[1].explored.end(), 1);
    Ref factory = armyPlaceNear(1, B_C_FACTORY, g_sim.players[1].basePos);
    if (!factory.valid()) return false;
    g_sim.players[1].powerMade = 1000;
    g_sim.time = 100;
    bot.feat &= ~FEAT_COMP; // Isolate the learned model from the separate force estimator.
    auto decisions = [&](Brain& model) {
        bot.brain = &model; bot.rng = Rng(7751);
        int tanks = 0;
        for (int i = 0; i < 100; ++i) {
            bot.nextEmpireProduction = 0;
            g_sim.players[1].money = 50000;
            bot.empireProduction(3 + i % 3, 5 + i % 4, 0);
            Entity* b = g_sim.get(factory);
            if (!b || b->queue.empty()) return -1;
            tanks += b->queue.front() == U_C_TANK;
            b->queue.clear();
        }
        return tanks;
    };
    const int after = decisions(filtered), before = decisions(old);
    printf("army model production decisions on matched synthetic mixes: tank %d/100 filtered, %d/100 previous\n", after, before);
    return before >= 0 && after > before && filteredChoices > oldChoices;
}

static Ref armyPlaceNear(int owner, int type, Vec2 near) {
    for (int r = 2; r < 30; ++r) for (int y = -r; y <= r; ++y) for (int x = -r; x <= r; ++x) {
        if (std::max(std::abs(x), std::abs(y)) != r) continue;
        const int tx = tileOf(near.x) + x, ty = tileOf(near.y) + y;
        if (g_sim.canPlace(owner, type, tx, ty)) return g_sim.placeBuilding(type, owner, tx, ty, true);
    }
    return NOREF;
}

static bool flightTest(u64 seed) {
    Faction fac[2] = {F_CYBER, F_CLANKER}; bool ai[2] = {false, true};
    int diff[2] = {1, 3}, team[2] = {0, 1};
    g_sim.init(2, fac, ai, diff, team, seed);
    Player& p = g_sim.players[1]; p.money = 50000;
    std::fill(p.explored.begin(), p.explored.end(), 1);
    Vec2 home = g_map.nearestFree(p.basePos, 8);
    if (!armyPlaceNear(1, B_K_TECH, home).valid() || !armyPlaceNear(1, B_K_AIRFIELD, home).valid()) {
        fprintf(stderr, "armyislandtest: cannot place flight prerequisites\n"); return false;
    }
    g_sim.spawnUnit(U_K_DOZER, 1, g_map.nearestFree(home + Vec2(80, 80), 12));
    g_sim.spawnUnit(U_K_CARGO, 1, home + Vec2(0, 100));
    g_ai.init(seed); g_sim.time = 300;
    bool boarded = false, flown = false, founded = false;
    for (int t = 0; t < int(450 * SIM_HZ) && !founded; ++t) {
        g_sim.step();
        g_ai.ais[1].islandOps();
        const auto& mission = g_ai.ais[1].island;
        if (mission.active && mission.stage == AiPlayer::IslandMission::Fly) boarded = true;
        if (mission.active && mission.stage == AiPlayer::IslandMission::Build) flown = true;
        for (const auto& e : g_sim.ents) if (e.alive && e.owner == 1 && e.isBuilding() && e.constructed &&
            (e.bt().role == BR_HQ || e.bt().role == BR_BUNKER) && dist(e.pos, home) > 35 * TILE &&
            !g_map.sameGround(g_map.nearestFree(e.pos, 6), g_map.nearestFree(home, 8))) founded = true;
        g_sim.events.clear();
    }
    if (!boarded || !flown || !founded) {
        fprintf(stderr, "armyislandtest: cargo mission boarded=%d landed=%d founded=%d\n", boarded, flown, founded); return false;
    }
    return true;
}

// The expedition cap must not strand a free builder on another island.
static bool reliefTest(u64 seed) {
    Faction fac[] = {F_CYBER, F_CLANKER}; bool ai[] = {false, true};
    int diff[] = {1, 0}, team[] = {0, 1};
    g_sim.init(2, fac, ai, diff, team, seed);
    auto& sender = g_sim.players[0];
    std::fill(sender.explored.begin(), sender.explored.end(), 1);
    g_ai.init(seed);
    Vec2 places[2];
    for (int i = 0; i < 2; ++i) {
        const auto& isle = g_map.seaIslands[i];
        places[i] = g_map.nearestFree(Vec2(isle.cx*TILE, isle.cy*TILE), 10);
        if (!armyPlaceNear(0, B_C_TECH, sender.basePos).valid() || !g_sim.cmdAidDrop(0, places[i])) {
            fprintf(stderr, "armyislandtest: cannot send aid flight %d\n", i); return false;
        }
    }
    for (int t = 0; t < 220*SIM_HZ; ++t) {
        g_sim.step(); g_ai.update(); g_sim.events.clear();
        if (t % SIM_HZ) continue;
        // A crowded landing can support a bunker and production line even
        // when there is no clear six-by-six Command Center site.
        int founded = 0;
        for (auto at : places) {
            bool anchor = false, production = false, defense = false;
            for (auto& b : g_sim.ents) {
                if (!b.alive || b.owner != 1 || !b.isBuilding() || !b.constructed || dist(b.pos, at) >= 25*TILE) continue;
                BuildRole role = b.bt().role;
                anchor |= role == BR_HQ || role == BR_BUNKER;
                production |= role == BR_BARRACKS || role == BR_FACTORY;
                defense |= role == BR_TURRET || role == BR_AATURRET;
            }
            founded += anchor && production && defense;
        }
        if (founded == 2 && g_sim.countRole(1, BR_HQ, true) && g_ai.ais[1].colonies.size() >= 2) {
            printf("armyislandtest: Easy founded both jungle bases from concurrent player aid flights in %.1fs\n", g_sim.time);
            return true;
        }
    }
    for (auto& e : g_sim.ents) if (e.alive && e.owner == 1 && (e.isBuilding() || (e.isUnit() && e.ut().role == UR_DOZER)))
        fprintf(stderr, "  %s %.0f %.0f order %d complete %d\n", e.isBuilding()?e.bt().name:e.ut().name, e.pos.x/TILE, e.pos.y/TILE, int(e.order), int(e.constructed));
    fprintf(stderr, "armyislandtest: cash %d colonies %zu\n", g_sim.players[1].money, g_ai.ais[1].colonies.size());
    fprintf(stderr, "armyislandtest: concurrent aid did not turn into two colonies\n");
    return false;
}

static bool patrolTest(u64 seed) {
    Faction fac[] = {F_CYBER, F_CLANKER}; bool ai[] = {false, true};
    int diff[] = {1, 2}, team[] = {0, 1};
    g_sim.init(2, fac, ai, diff, team, seed);
    g_ai.init(seed);
    g_sim.time = 485;
    auto& bot = g_ai.ais[1];
    Vec2 home = g_sim.players[1].basePos;
    for (int i = 0; i < 6; ++i) {
        Ref craft = g_sim.spawnUnit(U_K_AIR, 1, home + Vec2(i*TILE, -4*TILE));
        g_sim.cmdGuardArea({craft}, home, 9*TILE);
    }
    for (int i = 0; i < 3 * SIM_HZ; ++i) { g_sim.step(); g_ai.update(); g_sim.events.clear(); }
    if (bot.nextStormRaid < g_sim.time + 150) {
        fprintf(stderr, "armyislandtest: no air detachment left home patrol for Storm Island\n"); return false;
    }
    return true;
}

bool armyIslandTest(u64 seed) {
    if (!oldBrainTest() || !armyCombatEvidenceTest()) return false;
    for (int side = 0; side < 2; ++side) for (int isle = 0; isle < 3; ++isle) {
        Faction factions[3] = {F_CYBER, side ? F_CLANKER : F_CYBER, F_CLANKER};
        bool ai[3] = {false, true, false};
        // Exercise both an ally and an opponent, including Easy's mission gate.
        int difficulty[3] = {1, side ? 0 : 2, 1}, teams[3] = {0, isle ? 0 : 1, 2};
        g_sim.init(3, factions, ai, difficulty, teams, seed + side * 10 + isle);
        g_sim.players[1].money = 50000;
        std::fill(g_sim.players[1].explored.begin(), g_sim.players[1].explored.end(), 1);
        g_ai.init(seed + side * 10 + isle);
        if (g_map.seaIslands.size() < 2) return false;
        Vec2 center = isle == 2 ? Vec2(g_map.islands[0].cx * TILE, g_map.islands[0].cy * TILE)
                                : Vec2(g_map.seaIslands[isle].cx * TILE, g_map.seaIslands[isle].cy * TILE);
        // Land on the island's open northern trail, outside the abandoned relic base's ramparts and gun range.
        Vec2 landing = g_map.nearestFree(isle == 2 ? center : center + Vec2(0, -22 * TILE), 10);
        Ref dozer = g_sim.spawnUnit(firstUnitOf(factions[1]), 1, landing);
        Entity* d = g_sim.get(dozer);
        if (!d || g_map.sameGround(d->pos, g_sim.players[1].basePos)) {
            fprintf(stderr, "armyislandtest: no isolated landing on island %d\n", isle); return false;
        }
        if (isle == 0) {
            auto countTrees = [] {
                return std::count(std::begin(g_map.tiles), std::end(g_map.tiles), T_TREE);
            };
            const auto trees = countTrees();
            Vec2 site;
            auto& commander = g_ai.ais[1];
            if (!commander.trimForHq(dozer, firstBuildOf(factions[1])+BR_HQ, landing, 16, site)) {
                fprintf(stderr, "armyislandtest: bot could not order a wooded clearing\n"); return false;
            }
            for (int t = 0; t < 60*SIM_HZ && countTrees() >= trees; ++t) g_sim.step();
            if (countTrees() >= trees) { fprintf(stderr, "armyislandtest: Waymaker did not remove trees\n"); return false; }
        }
        const int homeHqs = g_sim.countRole(1, BR_HQ, true);
        bool anchor = false, support = false;
        for (int tick = 0; tick < int(360 * SIM_HZ) && !support; ++tick) {
            g_sim.step();
            g_ai.update();
            g_sim.events.clear();
            for (const auto& e : g_sim.ents) {
                if (!e.alive || e.owner != 1 || !e.isBuilding() || !e.constructed || dist(e.pos, center) > 30*TILE) continue;
                if (e.bt().role == BR_HQ || e.bt().role == BR_BUNKER) anchor = true;
                else if (e.bt().role == BR_TURRET || e.bt().role == BR_AATURRET || e.bt().role == BR_INCOME || e.bt().role == BR_BARRACKS) support = true;
            }
        }
        if (!anchor || !support || g_sim.countRole(1, BR_HQ, true) < homeHqs) {
            fprintf(stderr, "armyislandtest: faction %d island %d anchor=%d support=%d home=%d\n", side, isle, anchor, support, g_sim.countRole(1, BR_HQ, true)); return false;
        }
    }
    if (!reliefTest(seed + 101) || !patrolTest(seed + 102) || !flightTest(seed + 100)) return false;
    printf("armyislandtest: bot cleared trees, supported three island sites for both factions, dispatched a Storm Island raid and founded a base by cargo flight\n");
    return true;
}
