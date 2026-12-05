// F2_CUNNING: a commander that is hard to read. A temper that changes with the fortunes of the war, approach routes that avoid known guns and
// the lanes it used before, attacks through a door the enemy's army left open, and raids on the haulers that stand unguarded.
#include "ai.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {
bool debugOn() { static const bool d = getenv("ONEHOUR_DEBUG") != nullptr; return d; }
bool known(const Entity& e, int player) {
    return g_sim.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && g_sim.visibleTo(e, player);
}
}

// The temper lasts two to five minutes and is never drawn twice in a row. A beaten army raids or bides its time, a stronger one presses.
void AiPlayer::updateTemper(float armyValue, float enemyArmyValue) {
    if (!cunning() || g_sim.time < temperUntil) return;
    const bool first = temperUntil <= 0;
    temperUntil = g_sim.time + 120.0f + 180.0f * varyRng.f();
    if (first) return;   // (the opening is the doctrine's)
    const bool ahead = armyValue > enemyArmyValue * 1.25f + 500.0f;
    float w[TM_COUNT] = { 1.0f, failStreak ? 0.3f : (ahead ? 1.8f : 0.9f), failStreak ? 1.2f : 0.5f, failStreak ? 1.6f : 1.0f, 0.8f, 0.8f };
    w[temper] = 0;
    float sum = 0; for (float v : w) sum += v;
    float r = varyRng.f() * sum;
    int t = 0;
    for (int k = 0; k < TM_COUNT; k++) if (w[k] > 0) { t = k; r -= w[k]; if (r < 0) break; }
    temper = t;
    static const char* NAME[TM_COUNT] = { "steady", "press", "bide", "raid", "air", "armour" };
    if (debugOn()) fprintf(stderr, "[ai%d t=%.0f] TEMPER %s (army %.0f vs %.0f, %d failed)\n", player, g_sim.time, NAME[temper], armyValue, enemyArmyValue, failStreak);
}

// What the temper and this wave's whim do to the size of the next wave
float AiPlayer::temperThreshold() const {
    if (!cunning()) return 1.0f;
    return whim * (temper == TM_PRESS ? 0.8f : temper == TM_BIDE ? 1.15f : 1.0f);
}

// The way a wave goes in: straight, or round by the left or the right. A route costs its length, the guns seen along it, the places the army got hurt and
// the lanes the last two waves walked (more after a defeat). Returns where the wave walks first: the objective itself, or the corner of the way round.
Vec2 AiPlayer::approachPoint(const std::vector<Ref>& units, const Entity& tgt) {
    if (!cunning()) return tgt.pos;
    Vec2 cen; int n = 0;
    for (Ref r : units) if (const Entity* e = g_sim.get(r)) if (!e->isAir() && !e->ut().naval) { cen += e->pos; n++; }
    if (n < 4) return tgt.pos;
    cen = cen * (1.0f / n);
    const Entity* lead = nullptr; float ld = 1e18f;   // (the unit nearest the middle: the middle itself can lie in a lake)
    for (Ref r : units) if (const Entity* e = g_sim.get(r)) if (!e->isAir() && !e->ut().naval) { const float d = dist2(e->pos, cen); if (d < ld) { ld = d; lead = e; } }
    const Vec2 from = lead->pos, goal = g_map.nearestFree(tgt.pos + (from - tgt.pos).norm() * (tgt.radius() + TILE), 6);
    const float D = dist(from, goal) / TILE;
    if (D < 26.0f || !g_map.sameGround(from, goal)) return tgt.pos;
    const Vec2 u = (goal - from).norm(), side(-u.y, u.x);
    struct Route { Vec2 way, mid; float cost = 1e18f, len = 0; } best;
    float straightLen = 0; int picked = -1;
    std::vector<Vec2> path, leg;
    for (int k = 0; k < 3; k++) {
        Route c; c.way = tgt.pos;
        path.clear();
        if (k == 0) { if (!g_map.findPath(from, goal, path)) return tgt.pos; }
        else {
            Vec2 p = from + u * (D * 0.55f * TILE) + side * ((k == 1 ? 1.0f : -1.0f) * clampf(D * 0.32f, 11.0f, 26.0f) * TILE);
            if (p.x < 4 * TILE || p.y < 4 * TILE || p.x > WORLD_W - 4 * TILE || p.y > WORLD_H - 4 * TILE) continue;
            p = g_map.nearestFree(p, 8);
            if (!g_map.sameGround(from, p) || !g_map.findPath(from, p, path) || !g_map.findPath(p, goal, leg)) continue;
            path.insert(path.end(), leg.begin(), leg.end());
            c.way = p;
        }
        // walk the route in steps of 7 tiles; what stands round the objective meets the wave on every route alike and is left out
        std::vector<Vec2> steps; Vec2 at = from; float since = 0;
        for (Vec2 q : path) {
            float seg = dist(at, q);
            c.len += seg / TILE;
            while (since + seg >= 7.0f * TILE) { const float s = 7.0f * TILE - since; at += (q - at).norm() * s; seg -= s; since = 0; steps.push_back(at); }
            since += seg; at = q;
        }
        if (k == 0) straightLen = c.len; else if (c.len > straightLen * 1.45f + 6.0f) continue;
        c.mid = steps.empty() ? from : steps[steps.size() / 2];
        c.cost = c.len;
        for (Vec2 s : steps) if (dist(s, goal) > 13.0f * TILE) c.cost += std::min(12.0f, enemyStrengthNear(s, 7.0f) / 350.0f) + std::min(6.0f, scarNear(s, 6.0f) / 900.0f);
        for (int j = 0; j < 2; j++) if (laneT[j] > 0 && g_sim.time - laneT[j] < 600.0f && dist(c.mid, lane[j]) < 10.0f * TILE) c.cost += (j == 0 ? 9.0f : 5.0f) * (1 + failStreak);
        c.cost += varyRng.f() * 12.0f;
        if (c.cost < best.cost) { best = c; picked = k; }
    }
    if (picked < 0) return tgt.pos;
    lane[1] = lane[0]; laneT[1] = laneT[0]; lane[0] = best.mid; laneT[0] = g_sim.time;
    if (picked > 0) {
        detours++;
        if (debugOn()) fprintf(stderr, "[ai%d t=%.0f] APPROACH round by %d,%d (%.0f tiles, straight %.0f)\n", player, g_sim.time, tileOf(best.way.x), tileOf(best.way.y), best.len, straightLen);
    }
    return best.way;
}

// The enemy's army was seen far from something worth taking: an army smaller than a wave goes while the door is open. Only what the commander has seen
// counts, and at least half of the fighters it can see must stand more than 40 tiles off (an army it knows nothing about is not away).
Entity* AiPlayer::openDoor(const std::vector<Ref>& army) {
    Sim& S = g_sim;
    if (!cunning() || S.time < nextDoor) return nullptr;
    nextDoor = S.time + 5.0f + 4.0f * varyRng.f();
    Entity* t = softObjective(army, nullptr);
    if (!t || t->owner < 0 || t->owner >= MAX_PLAYERS || dist(t->pos, rally) > 110.0f * TILE) return nullptr;
    float away = 0, all = 0;
    for (auto& e : S.ents) {
        if (!e.alive || !e.isUnit() || e.ut().role != UR_COMBAT || e.owner < 0 || e.owner >= MAX_PLAYERS) continue;
        if (S.players[e.owner].team != S.players[t->owner].team || !known(e, player)) continue;
        const float v = (float)UNITS[e.type].cost;
        all += v; if (dist(e.pos, t->pos) > 40.0f * TILE) away += v;
    }
    if (away < 1500.0f || away < all * 0.5f || assaultRatio(army, t->pos, 11.0f, true) < 0.6f) return nullptr;
    return t;
}

// The hauler a raid goes after: near, guarded by less than guardMax, and not always the same one
Entity* AiPlayer::raidTarget(float guardMax) {
    Entity* best = nullptr; float bs = 1e18f;
    const Vec2 home = g_sim.players[player].basePos;
    for (auto& e : g_sim.ents) {
        if (!e.alive || !e.isUnit() || !g_sim.enemies(player, e.owner) || e.ut().role != UR_HARVESTER || !known(e, player)) continue;
        float s = dist(e.pos, home) / TILE + 18.0f * varyRng.f();
        if (s >= bs) continue;
        const float guard = enemyStrengthNear(e.pos, 8.0f);
        if (guard > guardMax) continue;
        s += guard / 120.0f;
        if (s < bs) { bs = s; best = &e; }
    }
    return best;
}

void AiPlayer::promoteEmpire(int difficulty) {
    Sim& S = g_sim;
    promotedAt = S.time;
    nextThink = std::min(nextThink, S.time);
    nextExpand = nextEmpireHq = nextHqPower = nextEmpireWall = nextWaymaker = nextIsland = nextEmpireProduction = S.time;
    nextEmpireRaid = S.time + 2;
    xLostSites.clear(); rejectedIslands.clear();
    for (Expansion& x : xs) { x.lostAt = -1000; x.nextStep = S.time; }
    doctrine = empireRng.f() < (difficulty >= 3 ? 0.7f : 0.5f) ? DOC_RUSH : DOC_AIR;
    persona = doctrine == DOC_RUSH ? PE_BLITZ : PE_SKYMARSHAL;
    style.first = doctrine == DOC_RUSH ? 0.72f : 0.88f;
    style.thr = doctrine == DOC_RUSH ? 0.82f : 0.95f;
    style.def = 1; style.tech = doctrine == DOC_AIR ? 0.8f : 1;
    style.air = doctrine == DOC_AIR ? 0.55f : 1; style.airCap = doctrine == DOC_AIR ? 10 : 25;
    style.army = 1.15f; style.nuke = 1;
    temper = doctrine == DOC_RUSH ? TM_PRESS : TM_AIR;
    temperUntil = S.time + 90; opening = empireRng.f(0.85f, 1.02f); nextDoor = S.time;
}

void AiPlayer::empireRaidOps(const std::vector<Ref>& idleArmy, bool threatened) {
    Sim& S = g_sim;
    const Player& pl = S.players[player];
    if (pl.difficulty < 2) return;
    if (!empireRaid.empty()) {
        const Entity* goal = S.get(empireRaidGoal);
        if (!goal || !S.enemies(player, goal->owner) || S.time >= empireRaidUntil || threatened || recovering) {
            for (Ref r : empireRaid) if (const Entity* u = S.get(r)) {
                if (u->owner != player) continue;
                if (u->isAir() || g_map.sameGround(u->pos, rally)) S.cmdMove({r}, rally, false);
                else S.cmdStop({r});
            }
            empireRaid.clear(); empireRaidGoal = NOREF;
        } else {
            empireRaid.erase(std::remove_if(empireRaid.begin(), empireRaid.end(), [&](Ref r) {
                const Entity* u = S.get(r); return !u || u->owner != player;
            }), empireRaid.end());
            if (!empireRaid.empty()) return;
        }
    }
    if (threatened || recovering || S.time < nextEmpireRaid || S.time < 105) return;
    nextEmpireRaid = S.time + 8;
    std::vector<Ref> ground, air;
    auto available = [&](const Entity& u) {
        const Ref r = S.refOf(u);
        return u.order == O_IDLE && !u.carrier.valid() && !u.engaged.valid() && !xGuard(u) && !isTorcher(r) && !inWing(r) &&
               std::find(wave.begin(), wave.end(), r) == wave.end() && std::find(escort.begin(), escort.end(), r) == escort.end();
    };
    for (Ref r : idleArmy) if (const Entity* u = S.get(r)) if (available(*u) && !u->isAir() && !u->ut().naval && u->weapon() >= 0) ground.push_back(r);
    for (const auto& u : S.ents) if (u.alive && u.owner == player && u.isUnit() && u.isAir() && !u.ut().temp && u.ut().role == UR_COMBAT && u.weapon() >= 0 && available(u)) air.push_back(S.refOf(u));
    if (ground.size() < 6 && air.size() < 3) return;
    struct Mark { Ref ref; float score; Vec2 approach; bool overWater; };
    std::vector<Mark> marks;
    const Vec2 home = g_map.nearestFree(pl.basePos, 8);
    for (auto& t : S.ents) {
        if (!t.alive || !S.enemies(player, t.owner) || !known(t, player) || t.carrier.valid()) continue;
        const Ref r = S.refOf(t);
        if (r == attackTarget || r == lastEmpireRaidGoal) continue;
        float worth = 0;
        if (t.isUnit() && t.ut().role == UR_HARVESTER) worth = 1800;
        if (t.isBuilding()) {
            const BuildRole role = t.bt().role;
            if (role == BR_INCOME || role == BR_SUPPLY) worth = 2100;
            else if (role == BR_BARRACKS || role == BR_FACTORY || role == BR_AIRFIELD || role == BR_POWER || role == BR_HQ || role == BR_BUNKER) worth = 1300;
        }
        if (!worth) continue;
        const Vec2 approach = g_map.nearestFree(t.pos + (home - t.pos).norm() * (t.radius() + TILE), 6);
        bool overWater = !g_map.sameGround(home, approach);
        if (overWater && air.size() < 3) continue;
        if (!overWater && ground.size() < 6 && air.size() < 3) continue;
        const float score = worth + (overWater ? 350 : 0) - dist(home, t.pos) / TILE * 8 + empireRng.f(0, 1000) -
                            (lastEmpireRaidGoal.valid() && dist(lastEmpireRaidAt, t.pos) < 14 * TILE ? 850 : 0);
        marks.push_back({r, score, approach, overWater});
    }
    std::stable_sort(marks.begin(), marks.end(), [](const Mark& a, const Mark& b) { return a.score > b.score; });
    for (size_t i = 0; i < marks.size() && i < 18; ++i) {
        const Mark& m = marks[i];
        const Entity* t = S.get(m.ref);
        if (!t) continue;
        const bool useAir = m.overWater || ground.size() < 6 || (air.size() >= 3 && empireRng.f() < 0.32f);
        std::vector<Ref> pick;
        for (Ref r : (useAir ? air : ground)) if (const Entity* u = S.get(r))
            if ((useAir || g_map.sameGround(u->pos, m.approach)) && S.canTarget(*u, *t)) pick.push_back(r);
        if (pick.size() < 3) continue;
        std::stable_sort(pick.begin(), pick.end(), [&](Ref a, Ref b) {
            auto arrival = [&](Ref r) { const Entity& u = *S.get(r); return dist(u.pos, t->pos) / std::max(1.0f, u.ut().speed); };
            return arrival(a) < arrival(b);
        });
        pick.resize(std::min(pick.size(), useAir ? 4uL : (size_t)std::clamp((int)ground.size() / 4, 3, pl.difficulty == 3 ? 8 : 6)));
        float value = 0; for (Ref r : pick) value += S.get(r)->ut().cost;
        if (enemyStrengthNear(t->pos, 9) > value * 0.80f) continue;
        empireRaid = std::move(pick); empireRaidGoal = lastEmpireRaidGoal = m.ref; lastEmpireRaidAt = t->pos;
        empireRaidUntil = S.time + 36; nextEmpireRaid = S.time + empireRng.f(45, 90);
        S.cmdAttack(empireRaid, m.ref);
        empireTrace("RAID", t->pos, (int)empireRaid.size());
        return;
    }
}
