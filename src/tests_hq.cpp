// One Hour - headless test of the Command Center compound (--hqforttest) and its --shot scenes (ONEHOUR_HQSHOW=open|dome|fight)
//  * limit HQ_MAX; its emplacements kill infantry, a tank, an aircraft and a ship; one infiltrator fails against a healthy one
//  * Emergency mode blocks soldiers and the silo and heals; soldiers cost HQ_PRICE_MUL and refund it; Trident / salvo cooldowns
//  * one warhead takes a far smaller share of it than of a Bunker from Hell
#include "sim.h"
#include "map.h"
#include "testutil.h"
#include <cmath>
#include <cstring>
#include <functional>

#define CHECKQ(c, m) do { if (!(c)) { fprintf(stderr, "hqforttest: %s\n", m); return false; } } while (0)

static void runQ(float sec) { for (int t = 0, n = (int)(sec * SIM_HZ); t < n; t++) { g_sim.step(); g_sim.events.clear(); } }

static int unitWhere(Faction f, const std::function<bool(const UnitType&)>& match) {
    for (int u = 0; u < U_COUNT; u++) if (UNITS[u].faction == f && !UNITS[u].temp && !UNITS[u].relic && match(UNITS[u])) return u;
    return -1;
}

static Ref placeQ(int player, int type, Vec2 at) {
    const int cx = tileOf(at.x), cy = tileOf(at.y);
    for (int r = 0; r < 20; r++) for (int y = cy - r; y <= cy + r; y++) for (int x = cx - r; x <= cx + r; x++)
        if (std::max(std::abs(x - cx), std::abs(y - cy)) == r && g_sim.canPlace(player, type, x, y)) return g_sim.placeBuilding(type, player, x, y, true);
    return NOREF;
}

bool hqCompoundTest(u64 seed) {
    Faction fac[2] = { F_CYBER, F_CLANKER };
    bool ai[2] = { false, false };
    int diff[2] = { 1, 1 }, team[2] = { 0, 1 };
    g_sim.init(2, fac, ai, diff, team, seed);
    for (auto& p : g_sim.players) std::fill(p.explored.begin(), p.explored.end(), 1);
    std::vector<Ref> units;
    for (auto& e : g_sim.ents) if (e.alive && e.isUnit()) units.push_back(g_sim.refOf(e));
    for (Ref r : units) if (Entity* e = g_sim.get(r)) g_sim.destroy(*e, false);

    const int hqType = firstBuildOf(F_CYBER) + BR_HQ;
    const Vec2 mid = openGroundNear(Vec2(WORLD_W * 0.5f, WORLD_H * 0.5f));
    flattenArena(mid, 30, 30);
    const Ref hq = placeQ(0, hqType, mid);
    CHECKQ(g_sim.get(hq), "no room for a Command Center");
    for (auto& e : g_sim.ents) if (e.alive && e.owner == 0 && Sim::isHq(e) && !(g_sim.refOf(e) == hq)) g_sim.destroy(e, false);
    g_sim.players[0].money = g_sim.players[1].money = 900000;
    const Vec2 c = g_sim.get(hq)->pos, out = c + Vec2(7 * TILE, 0);

    const int targets[4] = {
        unitWhere(F_CLANKER, [](const UnitType& t) { return t.kind == UK_INF && t.weapon >= 0 && !t.sniper && t.role == UR_COMBAT; }),
        U_K_TANK,
        unitWhere(F_CLANKER, [](const UnitType& t) { return t.kind == UK_AIR && t.heli && t.weapon >= 0; }),
        unitWhere(F_CLANKER, [](const UnitType& t) { return t.naval && t.weapon >= 0; }) };
    const char* what[4] = { "infantry survived the emplacements", "a tank survived them", "an aircraft survived them", "a ship survived them" };
    for (int i = 0; i < 4; i++) {
        CHECKQ(targets[i] >= 0, "no unit type for an emplacement test");
        const Ref foe = g_sim.spawnUnit(targets[i], 1, out);
        CHECKQ(g_sim.get(foe), "an emplacement target did not spawn");
        g_sim.get(foe)->pos = g_sim.get(foe)->prevPos = out;   // (a ship is spawned on the nearest water: bring it into reach)
        runQ(40);
        CHECKQ(!g_sim.get(foe), what[i]);
    }

    g_sim.get(hq)->hp = g_sim.get(hq)->maxHp;
    const int spyType = unitWhere(F_CLANKER, [](const UnitType& t) { return t.role == UR_SPY; });
    const Ref spy = g_sim.spawnUnit(spyType, 1, out);
    g_sim.cmdCapture({ spy }, hq);
    runQ(60);
    CHECKQ(g_sim.get(hq)->owner == 0, "one infiltrator took a healthy Command Center");
    CHECKQ(!g_sim.get(spy), "the snipers let the infiltrator live");

    runQ(HQ_TRIDENT_FIRST);
    CHECKQ(g_sim.cmdHqEmergency(hq, true), "Emergency mode refused");
    g_sim.get(hq)->hp = g_sim.get(hq)->maxHp * 0.5f;
    runQ(HQ_DOME_TIME + 1);
    g_sim.get(hq)->lastDamaged = g_sim.time;   // Standard healing stays out of it: only the dome's reserve may add health
    const float before = g_sim.get(hq)->hp, reserve = g_sim.get(hq)->hqReserve;
    CHECKQ(g_sim.get(hq)->hqDome >= 1.0f, "the dome never shut");
    CHECKQ(!g_sim.cmdTrain(hq, U_C_INF1), "infantry trained under the dome");
    CHECKQ(!g_sim.cmdHqMissiles(0, out) && !g_sim.cmdHqTrident(0, out) && !g_sim.cmdHqScan(0), "the silo or satellite answered under the dome");
    runQ(4);
    const float gained = g_sim.get(hq)->hp - before;
    CHECKQ(gained > 0, "the dome does not heal");
    CHECKQ(std::fabs(gained - (reserve - g_sim.get(hq)->hqReserve)) < g_sim.get(hq)->maxHp * 0.001f, "the dome healed without paying from its reserve");
    g_sim.get(hq)->hqReserve = 0;
    g_sim.get(hq)->lastDamaged = g_sim.time;
    const float dry = g_sim.get(hq)->hp;
    runQ(4);
    CHECKQ(g_sim.get(hq)->hp <= dry + 1, "the dome heals with an empty reserve");

    g_sim.cmdHqEmergency(hq, false);
    runQ(HQ_DOME_TIME + 1);
    const int money = g_sim.players[0].money, price = (int)std::lround(UNITS[U_C_INF1].cost * HQ_PRICE_MUL);
    CHECKQ(g_sim.cmdTrain(hq, U_C_INF1), "no infantry from the Command Center");
    CHECKQ(money - g_sim.players[0].money == price, "wrong price at the Command Center");
    g_sim.cmdCancelTrain(hq, 0);
    CHECKQ(g_sim.players[0].money == money, "wrong refund");

    const Vec2 far = c + Vec2(0, 24 * TILE);
    CHECKQ(g_sim.cmdHqTrident(0, far) && (int)g_sim.nukes.size() == HQ_TRIDENT_WARHEADS, "no Trident");
    CHECKQ(!g_sim.cmdHqTrident(0, far) && g_sim.hqTridentWait(0) > HQ_TRIDENT_COOLDOWN - 1, "Trident has no cooldown");
    CHECKQ(HQ_MISSILES == 8, "the salvo must contain eight missiles");
    CHECKQ(g_sim.cmdHqMissiles(0, far) && (int)g_sim.hqMissiles.size() == HQ_MISSILES, "no salvo");
    CHECKQ(!g_sim.cmdHqMissiles(0, far) && g_sim.hqMissileWait(0) > HQ_MISSILE_COOLDOWN - 1, "the salvo has no cooldown");
    runQ(40);
    CHECKQ(g_sim.hqMissiles.empty(), "salvo missiles never landed");
    const Ref victim = g_sim.spawnUnit(U_K_TANK, 1, far), friendly = g_sim.spawnUnit(U_C_TANK, 0, far + Vec2(TILE, 0));
    CHECKQ(g_sim.get(victim) && g_sim.get(friendly), "no salvo targets");
    const float victimHp = g_sim.get(victim)->hp;
    runQ(HQ_MISSILE_COOLDOWN);
    const float friendHp = g_sim.get(friendly) ? g_sim.get(friendly)->hp : 0;
    g_sim.cmdHqMissiles(0, far);
    runQ(8);
    CHECKQ(!g_sim.get(victim) || g_sim.get(victim)->hp < victimHp, "the salvo hurt no enemy at its target");
    CHECKQ(g_sim.get(friendly) && g_sim.get(friendly)->hp >= friendHp - 1, "the salvo hurt a friendly");

    int hellType = -1;
    for (int b = 0; b < B_COUNT; b++) if (hellBunker(b) && BUILDS[b].faction == F_CYBER) { hellType = b; break; }
    CHECKQ(hellType >= 0, "no Bunker from Hell type");
    const Ref hell = placeQ(0, hellType, c + Vec2(-24 * TILE, 0));
    CHECKQ(g_sim.get(hell), "no room for a Bunker from Hell");
    auto share = [&](Ref target) {
        g_sim.nukes.clear();
        g_sim.get(target)->hp = g_sim.get(target)->maxHp;
        Sim::Nuke n;
        n.pos = g_sim.get(target)->pos; n.from = n.pos + Vec2(30 * TILE, 0); n.owner = 1; n.t = 0; n.uninterceptable = true;
        g_sim.nukes.push_back(n);
        for (int t = 0; t < 60 * SIM_HZ && !g_sim.nukes.empty(); t++) runQ(1.0f / SIM_HZ);
        const Entity* e = g_sim.get(target);
        return e ? 1.0f - e->hp / e->maxHp : 1.0f;
    };
    const float ofHq = share(hq), ofHell = share(hell);
    printf("hqforttest: one warhead takes %.1f%% of a Command Center, %.1f%% of a Bunker from Hell\n", ofHq * 100, ofHell * 100);
    CHECKQ(ofHq > 0 && ofHq < 0.05f && ofHq < ofHell * 0.5f, "a warhead takes too much of the Command Center");

    runQ(1);
    while (!g_sim.atBuildLimit(0, hqType)) CHECKQ(g_sim.get(placeQ(0, hqType, openGroundNear(c, 5))), "no room for another Command Center");
    CHECKQ(g_sim.countRole(0, BR_HQ, false) == HQ_MAX, "the Command Center limit is wrong");
    printf("hqforttest: ok\n");
    return true;
}

// ONEHOUR_HQSHOW: sets the scene round player 0's Command Center and returns it (NOREF without one). 'step' advances one tick, effects included.
Ref hqShow(const char* mode, const std::function<void()>& step) {
    Entity* hq = nullptr;
    for (auto& e : g_sim.ents) if (e.alive && e.owner == 0 && Sim::isHq(e)) { hq = &e; break; }
    if (!hq) return NOREF;
    const Ref r = g_sim.refOf(*hq);
    const Vec2 c = hq->pos;
    auto run = [&](float sec) { for (int t = 0, n = (int)(sec * SIM_HZ); t < n; t++) step(); };
    if (!std::strcmp(mode, "dome")) {
        g_sim.cmdHqEmergency(r, true);
        run(HQ_DOME_TIME + 0.5f);
    } else if (!std::strcmp(mode, "flight")) {   // a salvo on its way to a spot 20 tiles to the east
        if (Entity* e = g_sim.get(r)) e->hqMissileAt = g_sim.time;
        run(0.1f);
        g_sim.cmdHqMissiles(0, c + Vec2(20 * TILE, 0), r);
        run(2.1f);
    } else if (!std::strcmp(mode, "fight")) {
        const Faction f = g_sim.players[1].faction;
        const int inf = unitWhere(f, [](const UnitType& t) { return t.kind == UK_INF && t.weapon >= 0 && t.role == UR_COMBAT; });
        const int veh = unitWhere(f, [](const UnitType& t) { return t.kind == UK_VEH && !t.naval && t.weapon >= 0 && t.role == UR_COMBAT; });
        const int air = unitWhere(f, [](const UnitType& t) { return t.kind == UK_AIR && t.heli && t.weapon >= 0; });
        for (int k = 0; k < 18; k++) {
            const float a = k * 6.2831853f / 18;
            const int u = k % 6 == 5 ? air : k % 2 ? veh : inf;
            if (u >= 0) g_sim.spawnUnit(u, 1, c + Vec2(std::cos(a), std::sin(a)) * ((7.0f + k % 3) * TILE));
        }
        if (Entity* e = g_sim.get(r)) e->hqMissileAt = g_sim.time;
        run(0.5f);
        g_sim.cmdHqMissiles(0, c + Vec2(8 * TILE, 3 * TILE), r);
        run(1.4f);
    }
    return r;
}

// A crowd of four enemies within ten tiles sets off the compound's own defence: the Cyber Overload Pulse stuns what is near and burns soldiers,
// the Clanker Thunder Barrage lands shells on the densest cluster; either then waits out its cooldown.
bool hqDefenceTest(u64 seed) {
    for (int side = 0; side < 2; side++) {
        const Faction mine = side == 0 ? F_CYBER : F_CLANKER, theirs = side == 0 ? F_CLANKER : F_CYBER;
        Faction fac[2] = { mine, theirs };
        bool ai[2] = { false, false };
        int diff[2] = { 1, 1 }, team[2] = { 0, 1 };
        g_sim.init(2, fac, ai, diff, team, seed + side);
        for (auto& p : g_sim.players) std::fill(p.explored.begin(), p.explored.end(), 1);
        std::vector<Ref> units;
        for (auto& e : g_sim.ents) if (e.alive && e.isUnit()) units.push_back(g_sim.refOf(e));
        for (Ref r : units) if (Entity* e = g_sim.get(r)) g_sim.destroy(*e, false);
        const Vec2 mid = openGroundNear(Vec2(WORLD_W * 0.5f, WORLD_H * 0.5f));
        flattenArena(mid, 30, 30);
        const Ref hq = placeQ(0, firstBuildOf(mine) + BR_HQ, mid);
        CHECKQ(g_sim.get(hq), "no room for a Command Center (defence test)");
        for (auto& e : g_sim.ents) if (e.alive && e.owner == 0 && Sim::isHq(e) && !(g_sim.refOf(e) == hq)) g_sim.destroy(e, false);
        const Vec2 c = g_sim.get(hq)->pos;
        const int tank = side == 0 ? U_K_TANK : U_C_TANK;
        Ref foes[5];
        for (int i = 0; i < 5; i++) {
            foes[i] = g_sim.spawnUnit(tank, 1, c + Vec2(8.0f * TILE + (i % 2) * TILE, (i - 2) * 0.8f * TILE));
            CHECKQ(g_sim.get(foes[i]), "a defence-test tank did not spawn");
            g_sim.get(foes[i])->hp = g_sim.get(foes[i])->maxHp = 20000;   // (the compound's own guns must not clear the field first)
        }
        g_sim.get(hq)->hqDefenseAt = 0;
        const float t0 = g_sim.time;
        bool fired = false;
        for (int t = 0; t < 4 * (int)SIM_HZ && !fired; t++) {
            g_sim.step(); g_sim.events.clear();
            fired = g_sim.get(hq)->hqDefenseAt > t0 + HQ_DEFENSE_COOLDOWN - 1.0f;
        }
        CHECKQ(fired, "four enemies at the gate did not set off the compound's defence");
        if (side == 0) {
            int stunned = 0;
            for (Ref r : foes) if (Entity* e = g_sim.get(r)) stunned += e->disabledUntil > g_sim.time;
            CHECKQ(stunned >= 4, "the Overload Pulse did not stun the tanks near the Command Core");
        } else {
            runQ(0.3f);
            CHECKQ(!g_sim.hqMissiles.empty(), "the Thunder Barrage launched no shells");
            float worst = 1e9f;
            for (Ref r : foes) if (Entity* e = g_sim.get(r)) worst = std::min(worst, e->hp);
            runQ(2.5f);
            float after = 1e9f;
            for (Ref r : foes) if (Entity* e = g_sim.get(r)) after = std::min(after, e->hp);
            CHECKQ(after < worst - 200.0f, "the Thunder Barrage shells hurt nothing");
        }
        const float armed = g_sim.get(hq)->hqDefenseAt;
        runQ(5);
        CHECKQ(g_sim.get(hq)->hqDefenseAt == armed, "the defence fired again inside its cooldown");
        printf("hqdefencetest %s: ok\n", side == 0 ? "Cyber Overload Pulse" : "Clanker Thunder Barrage");
    }
    return true;
}
