// One Hour - --balancematrix: what a credit buys in a straight fight. Every combat unit of one army meets every combat unit of the other
// with the same money behind each side (BM_BUDGET), on open ground, both told to attack-move through each other. The score of a fight is the
// value (cost x health share) the first side has left minus what the second has left, over the budget: +1 a clean win, -1 a clean loss.
// Rows are printed per unit with the average over its opponents, so outliers (a unit that wins everything or nothing for its price) stand out.
// ONEHOUR_BMBUDGET overrides the budget; ONEHOUR_BMROW=i runs only row i (to split the matrix over processes).
#include "sim.h"
#include "testutil.h"
#include <cstdlib>

namespace {
const int ROSTER_C[] = { U_C_INF1, U_C_INF2, U_C_INF3, U_C_TANK, U_C_VOLT, U_C_RAIL, U_C_AIR, U_C_ELITE, U_C_TITAN, U_C_JET, U_C_SNIPER, U_C_HELI, U_C_FIGHTER, U_C_JEEP };
const int ROSTER_K[] = { U_K_INF1, U_K_INF2, U_K_INF3, U_K_TANK, U_K_GATLING, U_K_MLRS, U_K_AIR, U_K_ELITE, U_K_TITAN, U_K_JET, U_K_SNIPER, U_K_AIR, U_K_FIGHTER, U_K_JEEP };
const int ROSTER_N = (int)(sizeof(ROSTER_C) / sizeof(ROSTER_C[0]));

// one fight: 'a' for player 0 (Cyber), 'b' for player 1 (Clanker); returns the score for player 0
float fight(int a, int b, float budget, u64 seed) {
    Faction fac[2] = { F_CYBER, F_CLANKER }; bool ai[2] = { false, false }; int diff[2] = { 1, 1 }, team[2] = { 0, 1 };
    g_sim.init(2, fac, ai, diff, team, seed);
    g_sim.riotsOn = false;
    for (int p = 0; p < 2; p++) std::fill(g_sim.players[p].explored.begin(), g_sim.players[p].explored.end(), 1);
    Vec2 mid = openGroundNear(Vec2(WORLD_W * 0.5f, ISLE_X0 * TILE + 40.0f * TILE), 14);
    flattenArena(mid, 24, 16);
    std::vector<Ref> side[2];
    const int types[2] = { a, b };
    float spent[2] = { 0, 0 };
    for (int s = 0; s < 2; s++) {
        int n = std::max(1, (int)std::lround(budget / UNITS[types[s]].cost));
        n = std::min(n, 40);
        spent[s] = (float)n * UNITS[types[s]].cost;
        for (int k = 0; k < n; k++) {
            Vec2 at = mid + Vec2((s ? 1.0f : -1.0f) * (12.0f * TILE + (k / 8) * 34.0f), ((k % 8) - 3.5f) * 36.0f);
            Ref r = g_sim.spawnUnit(types[s], s, at);
            if (Entity* e = g_sim.get(r)) e->angle = s ? 3.14159f : 0.0f;
            side[s].push_back(r);
        }
    }
    for (int s = 0; s < 2; s++) g_sim.cmdMove(side[s], mid + Vec2((s ? -1.0f : 1.0f) * 9.0f * TILE, 0), true);
    auto value = [&](int s) { double v = 0; for (Ref r : side[s]) if (Entity* e = g_sim.get(r)) v += UNITS[e->type].cost * e->hp / e->maxHp; return v; };
    for (int t = 0; t < 100 * SIM_HZ; t++) {
        g_sim.step(); g_sim.events.clear();
        if (t % 20 == 0 && (value(0) <= 0 || value(1) <= 0)) break;
        if (t % (15 * SIM_HZ) == 0 && t > 0) for (int s = 0; s < 2; s++) {   // whoever stopped goes looking again (aircraft circle back to the fight)
            std::vector<Ref> idle;
            for (Ref r : side[s]) if (Entity* e = g_sim.get(r)) if (e->order == O_IDLE || e->order == O_GUARDPOS) idle.push_back(r);
            if (!idle.empty()) g_sim.cmdMove(idle, mid + Vec2((s ? -1.0f : 1.0f) * 10.0f * TILE, 0), true);
        }
    }
    return (float)((value(0) / spent[0] - value(1) / spent[1]));
}
}

bool balanceMatrix(u64 seed) {
    float budget = getenv("ONEHOUR_BMBUDGET") ? (float)atof(getenv("ONEHOUR_BMBUDGET")) : 6000.0f;
    int onlyRow = getenv("ONEHOUR_BMROW") ? atoi(getenv("ONEHOUR_BMROW")) : -1;
    printf("balancematrix: budget %.0f per side, score = Cyber value left - Clanker value left (shares of what each spent)\n%-16s", budget, "Cyber \\ Clanker");
    for (int j = 0; j < ROSTER_N; j++) printf(" %6.6s", UNITS[ROSTER_K[j]].name);
    printf("   avg\n");
    std::vector<double> col(ROSTER_N, 0.0);
    double maxRowAvg = 0;
    for (int i = 0; i < ROSTER_N; i++) {
        if (onlyRow >= 0 && i != onlyRow) continue;
        printf("%-16.16s", UNITS[ROSTER_C[i]].name);
        double sum = 0;
        for (int j = 0; j < ROSTER_N; j++) {
            float sc = 0.5f * (fight(ROSTER_C[i], ROSTER_K[j], budget, seed + i * 977 + j * 131) + fight(ROSTER_C[i], ROSTER_K[j], budget, seed + i * 977 + j * 131 + 5));
            printf(" %+6.2f", sc); fflush(stdout);
            if (!std::isfinite(sc)) return false;
            sum += sc; col[j] += sc;
        }
        printf("  %+5.2f\n", sum / ROSTER_N);
        if (onlyRow < 0) {
            if (!std::isfinite(sum)) return false;
            maxRowAvg = std::max(maxRowAvg, std::fabs(sum / ROSTER_N));
        }
    }
    if (onlyRow < 0) {
        printf("%-16s", "Clanker avg");
        for (int j = 0; j < ROSTER_N; j++) printf(" %+6.2f", -col[j] / ROSTER_N);
        printf("\n");
        // Guard rails: every matchup finite, no roster column / row dominates the whole matrix, and the overall bias stays small.
        // (Individual +-1 cells are expected counter triangles; averages are what catch a unit or structure that beats its whole class.)
        double maxRow = maxRowAvg, maxCol = 0, sumRows = 0;
        for (double c : col) maxCol = std::max(maxCol, std::fabs(c / ROSTER_N));
        for (int j = 0; j < ROSTER_N; j++) sumRows += -col[j] / ROSTER_N;
        printf("balancematrix guards: max |row avg| %.2f, max |col avg| %.2f, mean bias %+.2f (limits 0.80 / 0.80 / 0.35)\n",
               maxRow, maxCol, sumRows / ROSTER_N);
        if (!std::isfinite(maxRow) || !std::isfinite(maxCol) || maxRow > 0.80 || maxCol > 0.80 || std::fabs(sumRows / ROSTER_N) > 0.35) return false;
    }
    return true;
}

// --assaultmatrix: BM_BUDGET of each combat unit attacks one finished defensive structure of the other army (both armies' turrets). Prints the
// share of the turret's health that is left and the share of the attackers' value left: what a credit of attackers is worth against a defence.
bool assaultMatrix(u64 seed) {
    float budget = getenv("ONEHOUR_BMBUDGET") ? (float)atof(getenv("ONEHOUR_BMBUDGET")) : 4000.0f;
    const int TUR[4] = { B_C_LASER, B_C_PATRIOT, B_K_MG, B_K_ROCKET };
    printf("assaultmatrix: %.0f of attackers vs one turret; turret hp left / attacker value left\n%-16s", budget, "attacker");
    for (int t = 0; t < 4; t++) printf(" %15.15s", BUILDS[TUR[t]].name);
    printf("\n");
    float minHp[4] = { 1e9f, 1e9f, 1e9f, 1e9f };
    int killCount[4] = { 0, 0, 0, 0 };
    bool assaultBad = false;
    for (int fac = 0; fac < 2; fac++) for (int i = 0; i < ROSTER_N; i++) {
        int ut = fac == 0 ? ROSTER_C[i] : ROSTER_K[i];
        if (fac == 1 && i == 11) continue;   // (the Clanker roster lists its gunship twice)
        printf("%-16.16s", UNITS[ut].name);
        for (int t = 0; t < 4; t++) {
            Faction tf = BUILDS[TUR[t]].faction, af = (Faction)fac;
            if (tf == af) { printf(" %15s", "-"); continue; }
            Faction facs[2] = { af, tf }; bool ai[2] = { false, false }; int diff[2] = { 1, 1 }, team[2] = { 0, 1 };
            g_sim.init(2, facs, ai, diff, team, seed + i * 31 + t * 7);
            g_sim.riotsOn = false;
            for (int p = 0; p < 2; p++) { std::fill(g_sim.players[p].explored.begin(), g_sim.players[p].explored.end(), 1); g_sim.players[p].money = 0; }
            Vec2 mid = openGroundNear(Vec2(WORLD_W * 0.5f, ISLE_X0 * TILE + 40.0f * TILE), 14);
            flattenArena(mid, 24, 16);
            // power for the turret (a reactor out of the fight) so it is not blind
            g_sim.placeBuilding(tf == F_CYBER ? B_C_POWER : B_K_POWER, 1, tileOf(mid.x) + 16, tileOf(mid.y) - 12, true);
            g_sim.placeBuilding(tf == F_CYBER ? B_C_POWER : B_K_POWER, 1, tileOf(mid.x) + 16, tileOf(mid.y) + 10, true);
            Ref tr = g_sim.placeBuilding(TUR[t], 1, tileOf(mid.x) + 4, tileOf(mid.y), true);
            std::vector<Ref> side;
            int n = std::min(40, std::max(1, (int)std::lround(budget / UNITS[ut].cost)));
            for (int k = 0; k < n; k++) { Vec2 at = mid + Vec2(-12.0f * TILE - (k / 8) * 34.0f, ((k % 8) - 3.5f) * 36.0f); side.push_back(g_sim.spawnUnit(ut, 0, at)); }
            Entity* T = g_sim.get(tr);
            if (!T) { printf(" %15s", "noplace"); continue; }
            Vec2 tp = T->pos;
            g_sim.cmdAttack(side, tr);
            auto value = [&]() { double v = 0; for (Ref r : side) if (Entity* e = g_sim.get(r)) v += UNITS[e->type].cost * e->hp / e->maxHp; return v; };
            for (int s = 0; s < 120 * SIM_HZ; s++) {
                g_sim.step(); g_sim.events.clear();
                if (s % 20 == 0 && (!g_sim.get(tr) || value() <= 0)) break;
                if (s % (15 * SIM_HZ) == 0 && s > 0) g_sim.cmdAttack(side, tr);
            }
            Entity* T2 = g_sim.get(tr);
            float th = T2 ? T2->hp / T2->maxHp : 0.0f;
            (void)tp;
            printf("      %4.2f/%4.2f", th, (float)(value() / (n * UNITS[ut].cost)));
            fflush(stdout);
            if (!std::isfinite(th) || !std::isfinite(value())) assaultBad = true;
            minHp[t] = std::min(minHp[t], th);
            if (th <= 0.25f) killCount[t]++;
            // A ground attacker worth at least 3x the turret must be able to suppress it (air units are excluded: an AA battery is meant to beat them).
            if (UNITS[ut].kind != UK_AIR && (float)UNITS[ut].cost >= 3.0f * (float)BUILDS[TUR[t]].cost && th > 0.25f) {
                printf(" [GUARD cost>=3x leaves %.2f]", th);
                assaultBad = true;
            }
        }
        printf("\n");
    }
    printf("assaultmatrix guards: turret destruction counts %d/%d/%d/%d (need >=2 each), min hp %.2f/%.2f/%.2f/%.2f\n",
           killCount[0], killCount[1], killCount[2], killCount[3], minHp[0], minHp[1], minHp[2], minHp[3]);
    for (int t = 0; t < 4; t++) if (killCount[t] < 2 || minHp[t] > 0.10f) assaultBad = true;
    return !assaultBad;
}

// Two fleets in the open sea west of the main island, each told to attack-move through the other (shared by --navaltrace and the
// ONEHOUR_NAVAL showcase). Per side: 6 patrol boats, 3 destroyers, 2 cruisers.
Vec2 navalBattleScene(std::vector<Ref> side[2]) {
    Vec2 sea = g_map.nearestWater(Vec2((ISLE_X0 - 30) * TILE, WORLD_H * 0.5f), 12, true, g_map.oceanComp);
    for (int s = 0; s < 2; s++) {
        side[s].clear();
        int f = firstUnitOf(g_sim.players[s].faction) == U_C_DOZER;   // 1: Cyber
        const int types[3] = { f ? U_C_PATROL : U_K_PATROL, f ? U_C_DESTROYER : U_K_DESTROYER, f ? U_C_CRUISER : U_K_CRUISER };
        const int count[3] = { 6, 3, 2 };
        int k = 0;
        for (int t = 0; t < 3; t++) for (int j = 0; j < count[t]; j++, k++) {
            Vec2 at = sea + Vec2(((k % 4) - 1.5f) * 3.5f * TILE, (s ? 1.0f : -1.0f) * (22.0f + (k / 4) * 3.0f) * TILE);
            Ref r = g_sim.spawnUnit(types[t], s, g_map.nearestWater(at, 6, true, g_map.oceanComp));
            if (Entity* e = g_sim.get(r)) e->angle = s ? -1.5708f : 1.5708f;
            side[s].push_back(r);
        }
    }
    for (int s = 0; s < 2; s++) g_sim.cmdMove(side[s], sea + Vec2(0, (s ? -1.0f : 1.0f) * 14.0f * TILE), true);
    return sea;
}

// --navaltrace: how ship-like the fleets move. Per ship and second: mean |turn rate| (rad/s), heading reversals (the turn changes sign hard),
// how close hulls come (closest neighbour distance over the sum of radii: under 1 = overlapping) and how many shots were fired.
bool navalTrace(u64 seed) {
    Faction fac[2] = { F_CYBER, F_CLANKER }; bool ai[2] = { false, false }; int diff[2] = { 1, 1 }, team[2] = { 0, 1 };
    double turnSum = 0, samples = 0, reversals = 0, overlapSamples = 0, nnSum = 0, nnN = 0, speedSum = 0;
    int sunk[2] = { 0, 0 };
    for (int rep = 0; rep < 3; rep++) {
        g_sim.init(2, fac, ai, diff, team, seed + rep * 17);
        g_sim.riotsOn = false;
        for (int p = 0; p < 2; p++) std::fill(g_sim.players[p].explored.begin(), g_sim.players[p].explored.end(), 1);
        std::vector<Ref> side[2];
        navalBattleScene(side);
        std::vector<float> lastAng(64, 0), lastTurn(64, 0);
        for (int t = 0; t < 90 * SIM_HZ; t++) {
            g_sim.step(); g_sim.events.clear();
            if (t % 10) continue;
            int k = 0;
            for (int s = 0; s < 2; s++) for (Ref r : side[s]) {
                Entity* e = g_sim.get(r); int idx = k++;
                if (!e) continue;
                float da = std::fmod(e->angle - lastAng[idx] + 9.42477796f, 6.28318531f); if (da < 0) da += 6.28318531f; float turn = (da - 3.14159265f) / (10 * SIM_DT);
                if (t > 0) {
                    turnSum += std::abs(turn); samples++; speedSum += e->airspeed;
                    if (lastTurn[idx] * turn < 0 && std::abs(turn) > 0.25f && std::abs(lastTurn[idx]) > 0.25f) reversals++;
                }
                lastAng[idx] = e->angle; lastTurn[idx] = turn;
                float best = 1e9f;
                for (int s2 = 0; s2 < 2; s2++) for (Ref r2 : side[s2]) { Entity* o = g_sim.get(r2); if (!o || o == e) continue; best = std::min(best, dist(o->pos, e->pos) / (e->radius() + o->radius())); }
                if (best < 1e8f) { nnSum += best; nnN++; if (best < 1.0f) overlapSamples++; }
            }
        }
        for (int s = 0; s < 2; s++) for (Ref r : side[s]) if (!g_sim.get(r)) sunk[s]++;
    }
    double secs = samples * 10 * SIM_DT;
    printf("navaltrace: mean |turn| %.3f rad/s, reversals %.2f per ship-minute, mean closest hull %.2f radii, overlapping %.1f%% of samples, mean speed %.0f px/s, sunk %d/%d\n",
           turnSum / std::max(1.0, samples), reversals / std::max(1.0, secs / 60.0), nnSum / std::max(1.0, nnN), 100.0 * overlapSamples / std::max(1.0, nnN), speedSum / std::max(1.0, samples), sunk[0], sunk[1]);
    return true;
}

// --nukematrix: one reproducible table of every nuclear warhead in the game: blast radius (tiles), damage factor relative to a Nuke Ramp's,
// flight time (seconds), cooldown (seconds), share of a defence's usual interception chance, warheads per launch and platform cost.
// Also fails if a warhead breaks the balance guard rails (finite values, blast <= 70 tiles, damage factor <= 5, flight >= 0.5 s,
// strategic cooldown >= 240 s, and a super/deep warhead never easier to intercept than a plain ramp warhead).
bool nukeMatrix(u64 seed) {
    (void)seed;
    struct Row { const char* name; Sim::Nuke n; float cooldown; int count; int cost; const char* note; };
    auto mk = [](float scale, float dmgMul, bool deep, bool sub, bool super, bool swift, bool rain, bool hydra, bool hell, float flight) {
        Sim::Nuke n{}; n.scale = scale; n.dmgMul = dmgMul; n.deep = deep; n.sub = sub; n.super = super; n.swift = swift;
        n.rain = rain; n.hydra = hydra; n.hellLaunch = hell; n.flight = flight; return n;
    };
    std::vector<Row> rows = {
        { "Nuke Ramp",       mk(1.0f, 1.0f, false, false, false, false, false, false, false, 0.0f), NUKE_COOLDOWN, 1, BUILDS[B_C_NUKE].cost, "silo missile" },
        { "Underground Nuke",mk(UNUKE_SCALE, 1.0f, true, false, false, false, false, false, false, 0.0f), NUKE_COOLDOWN, 1, BUILDS[B_C_UNUKE].cost, "silver casing; lasers only" },
        { "Island Super",    mk(ISLAND_NUKE_SCALE, 1.0f, false, false, true, false, false, false, false, ISLAND_NUKE_FLIGHT), ISLAND_NUKE_COOLDOWN, 1, BUILDS[B_C_ISLANDNUKE].cost, "super warhead; lasers only" },
        { "Submarine",       mk(SUB_NUKE_SCALE, 1.0f, true, true, false, false, false, false, false, 0.0f), SUB_NUKE_COOLDOWN, 1, UNITS[U_C_SUB].cost, "sub-launched; lasers only" },
        { "Hydra",           mk(RELIC_SILO_SCALE, 1.0f, false, false, false, false, false, true, false, 0.0f), RELIC_SILO_COOLDOWN, RELIC_SILO_WARHEADS, BUILDS[B_R_SILO].cost, "relic silo; splits in a ring" },
        { "HQ Trident",      mk(HQ_TRIDENT_SCALE, 1.0f, false, false, false, false, false, false, false, 0.0f), HQ_TRIDENT_COOLDOWN, HQ_TRIDENT_WARHEADS, 0, "HQ power; triangle" },
        { "Bunker mini",     mk(MINI_NUKE_SCALE, 1.0f, false, false, false, false, false, false, false, 0.0f), MINI_NUKE_COOLDOWN, 1, BUILDS[B_C_BUNKER].cost, "bunker missile" },
        { "Rain Nukes",      mk(RAIN_NUKE_SCALE, 1.0f, false, false, false, false, true, false, false, 0.0f), RAIN_NUKE_COOLDOWN, RAIN_NUKES, BUILDS[B_C_BUNKER].cost, "bunker upgrade; random ring" },
        { "Ghost Sub",       mk(SUB_NUKE_SCALE * 2.5f, 1.5f, true, true, false, false, false, false, false, 0.0f), GHOST_STRIKE_COOLDOWN, 1, UNITS[U_C_SUB].cost, "Ghost pair; paired with jet" },
        { "Ghost Jet",       mk(NUKEBOMBER_SCALE * 6.0f, 3.0f, false, false, false, false, false, false, false, 0.0f), GHOST_STRIKE_COOLDOWN, 1, UNITS[U_C_SUB].cost, "Ghost pair; paired with sub" },
        { "Nuclear Bomber",  mk(NUKEBOMBER_SCALE, NUKEBOMBER_DAMAGE, false, false, false, false, false, false, false, NUKEBOMBER_FALL), NUKEBOMBER_COOLDOWN, 1, 0, "tech call-in" },
        { "Supersonic Bomber", mk(SBOMBER_BOMB_SCALE, 1.0f, true, false, false, false, false, false, false, SBOMBER_BOMB_FALL), 0.0f, 1, UNITS[U_C_SBOMBER].cost, "aircraft bomb; silver casing" },
        { "no-stop-me / heavy", mk(heavyStrikeScale(), HELL_NOSTOPME_DAMAGE, false, false, false, false, false, false, false, HELL_NOSTOPME_FLIGHT), HELL_NOSTOPME_COOLDOWN, 1, BUILDS[B_C_HELLBUNKER].cost, "uninterceptable; Hell bunker" },
    };
    rows.back().n.uninterceptable = true;
    // Applied damage on two standard targets (an enemy HQ and one heavy tank at two tiles from the aim point), measured through the real blast path.
    struct Applied { float hqPct = 0, tankPct = 0; };
    auto measure = [&](const Sim::Nuke& base) {
        Applied res;
        // Structure witness: the enemy Command Post in a fresh scene; the warhead is aimed at its centre.
        {
            Faction fac[2] = { F_CYBER, F_CLANKER }; bool ai[2] = { false, false }; int diff[2] = { 1, 1 }, team[2] = { 0, 1 };
            g_sim.init(2, fac, ai, diff, team, 0xC0FFEEULL);
            Entity* hq = nullptr;
            for (auto& e : g_sim.ents) if (e.alive && e.isBuilding() && e.owner == 1 && e.bt().role == BR_HQ) { hq = &e; break; }
            if (hq) {
                Vec2 at = hq->pos; float h0 = hq->hp;
                Sim::Nuke n = base; n.from = at; n.pos = at; n.owner = 0; n.t = 0; n.flight = 0;
                g_sim.nukeBlastPublic(n);
                float h1 = 0.0f;
                for (auto& e : g_sim.ents) if (e.alive && e.isBuilding() && e.owner == 1 && e.bt().role == BR_HQ) { h1 = e.hp; break; }
                res.hqPct = 100.0f * (h0 - h1) / std::max(1.0f, h0);
            }
            g_sim.fallouts.clear();
        }
        // Unit witness: the enemy starting dozer in a separate fresh scene; the warhead is aimed at the dozer itself.
        {
            Faction fac[2] = { F_CYBER, F_CLANKER }; bool ai[2] = { false, false }; int diff[2] = { 1, 1 }, team[2] = { 0, 1 };
            g_sim.init(2, fac, ai, diff, team, 0xC0FFEEULL);
            Ref unitRef = NOREF; float u0 = 0.0f; Vec2 up{};
            for (auto& e : g_sim.ents) if (e.alive && e.isUnit() && e.owner == 1 && !e.stormUnit) { unitRef = g_sim.refOf(e); u0 = e.hp; up = e.pos; break; }
            if (unitRef.valid()) {
                Sim::Nuke n = base; n.from = up; n.pos = up; n.owner = 0; n.t = 0; n.flight = 0;
                g_sim.nukeBlastPublic(n);
                float u1 = 0.0f;
                if (Entity* u = g_sim.get(unitRef)) u1 = std::max(0.0f, u->hp);
                res.tankPct = u0 > 0.0f ? 100.0f * (u0 - u1) / u0 : 0.0f;
            }
            g_sim.fallouts.clear();
        }
        return res;
    };
    printf("nukematrix: radius tiles / damage x ramp / flight s / cooldown s / intercept chance share / warheads / platform cost / applied damage to HQ (warhead-capped) and starting unit\n");
    printf("%-20s %8s %8s %8s %9s %8s %5s %8s %7s %7s  %s\n", "warhead", "radius", "damage", "flight", "cooldown", "intercept", "count", "cost", "HQ%", "tank%", "note");
    bool ok = true;
    for (const Row& r : rows) {
        const float radiusTiles = Sim::nukeRadius(r.n) / TILE;
        const float dmg = Sim::nukeDamageFactor(r.n);
        const float flight = Sim::flightOf(r.n);
        const float intercept = r.n.uninterceptable ? 0.0f : Sim::nukeResist(r.n);
        Applied ap = measure(r.n);
        if (ap.hqPct <= 0.0f || ap.tankPct <= 0.0f) { fprintf(stderr, "nukematrix FAIL: %s did no applied damage\n", r.name); ok = false; }
        printf("%-20s %8.2f %8.2f %8.2f %9.1f %8.2f %5d %8d %6.1f%% %6.1f%%  %s\n",
               r.name, radiusTiles, dmg, flight, r.cooldown, intercept, r.count, r.cost, ap.hqPct, ap.tankPct, r.note);
        auto bad = [&](bool cond, const char* why) { if (!cond) { fprintf(stderr, "nukematrix FAIL: %s: %s\n", r.name, why); ok = false; } };
        bad(std::isfinite(radiusTiles) && radiusTiles > 0.5f && radiusTiles <= 70.0f, "radius outside 0.5..70 tiles");
        bad(std::isfinite(dmg) && dmg > 0.0f && dmg <= 5.0f, "damage factor outside 0..5");
        bad(std::isfinite(flight) && flight >= 0.5f && flight <= 10.0f, "flight outside 0.5..10 s");
        bad(r.cooldown >= 0.0f && (r.cooldown == 0.0f || r.cooldown >= 240.0f), "cooldown under 240 s");
        bad(intercept >= 0.0f && intercept <= 1.0f, "intercept share outside 0..1");
        if (r.n.uninterceptable) bad(intercept == 0.0f, "uninterceptable warhead printed an interception chance");
        bad(r.count >= 1 && r.count <= 6, "warhead count outside 1..6");
        bad(r.cost >= 0, "negative cost");
        if (r.n.super) bad(intercept <= ISLAND_NUKE_INTERCEPT_RESIST + 1e-5f, "super warhead too easy to intercept");
        if (r.n.deep) bad(intercept <= UNUKE_INTERCEPT_RESIST + 1e-5f, "deep warhead too easy to intercept");
        if (r.n.hydra) bad(intercept <= RELIC_SILO_RESIST + 1e-5f, "hydra warhead too easy to intercept");
        if (r.n.rain) bad(intercept <= RAIN_NUKE_RESIST + 1e-5f, "rain warhead too easy to intercept");
    }
    if (ok) printf("nukematrix: ok (all %zu warhead classes within balance guard rails)\n", rows.size());
    return ok;
}
