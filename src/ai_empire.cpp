// F2_EMPIRE: Command Centers and use of a surplus treasury. Fortification, clearing, colonies and raids live with their existing AI subsystems.
#include "ai.h"
#include "hq.h"
#include <cstdio>
#include <cstdlib>

namespace {
bool knownEnemy(const Entity& e, int player) {
    return g_sim.enemies(player, e.owner) && g_sim.visibleTo(e, player) &&
           g_sim.explored(player, tileOf(e.pos.x), tileOf(e.pos.y));
}
}

void AiPlayer::empireTrace(const char* event, Vec2 at, int value) const {
    static const bool debug = std::getenv("ONEHOUR_DEBUG") != nullptr;
    if (debug) std::fprintf(stderr, "[ai%d t=%.0f] EMPIRE %s at %d,%d value=%d\n", player, g_sim.time, event, tileOf(at.x), tileOf(at.y), value);
}

int AiPlayer::empireHqLimit() const {
    const int d = g_sim.players[player].difficulty;
    return d >= 3 ? HQ_MAX : d + 1;
}

bool AiPlayer::empireBuildAt(Ref dozer, int type, Vec2 near, int maxRing, bool clearHq) {
    Sim& S = g_sim;
    Player& pl = S.players[player];
    Entity* d = S.get(dozer);
    if (!d || d->owner != player || !S.buildAvailable(player, type) || !S.canAfford(player, BUILDS[type].cost)) return false;
    if (BUILDS[type].role == BR_BUNKER) return fortTry(type, near, maxRing, dozer) == 1;
    const Vec2 saved = pl.basePos;
    pl.basePos = near;
    groundCheck = true; groundFrom = d->pos;
    int x, y;
    const bool found = findSpot(type, near, maxRing, x, y);
    groundCheck = false; pl.basePos = saved;
    if (!found) {
        if (clearHq) trimForHq(dozer, type, near, maxRing);
        return false;
    }
    const Vec2 at = S.buildingCenter(type, x, y);
    if (BUILDS[type].role == BR_HQ) {
        for (const auto& e : S.ents) if (e.alive && e.owner == player && Sim::isHq(e) && dist(e.pos, at) < 21 * TILE) return false;
    }
    if (!S.cmdBuild(dozer, type, x, y)) return false;
    if (BUILDS[type].role == BR_HQ) empireTrace("HQ FOUNDED", at, S.countRole(player, BR_HQ, false));
    return true;
}

void AiPlayer::empireHqOps() {
    Sim& S = g_sim;
    if (S.time < nextHqPower) return;
    nextHqPower = S.time + 2;
    hqWatch.erase(std::remove_if(hqWatch.begin(), hqWatch.end(), [&](const HqWatch& w) {
        const Entity* e = S.get(w.hq); return !e || e->owner != player;
    }), hqWatch.end());
    for (const auto& h : S.ents) {
        if (!h.alive || h.owner != player || !Sim::isHq(h) || !h.constructed) continue;
        const Ref ref = S.refOf(h);
        auto w = std::find_if(hqWatch.begin(), hqWatch.end(), [&](const HqWatch& v) { return v.hq == ref; });
        if (w == hqWatch.end()) { hqWatch.push_back({ref, S.time}); w = hqWatch.end() - 1; }
        const float threat = enemyStrengthNear(h.pos, 13);
        const bool danger = threat >= 3600 || (S.time - h.lastDamaged < 4 && h.hp < h.maxHp * 0.78f);
        if (danger) w->dangerAt = S.time;
        if (danger && !h.hqEmergency && S.cmdHqEmergency(ref, true)) empireTrace("EMERGENCY ON", h.pos, ref.idx);
        if (!danger && h.hqEmergency && S.time - w->dangerAt >= 8 && S.cmdHqEmergency(ref, false)) empireTrace("EMERGENCY OFF", h.pos, ref.idx);
        if (Sim::hqSealed(h) || !h.queue.empty()) continue;
        const bool rich = S.players[player].money >= 7000;
        if (!rich && (threat < 600 || S.players[player].money < 1600)) continue;
        const int jeep = S.players[player].faction == F_CYBER ? U_C_JEEP : U_K_JEEP;
        int t = rich && empireRng.f() < 0.35f ? jeep : chooseUnit(BR_BARRACKS, 2, 0, 0);
        if (t >= 0 && S.trainsHere(h, t) && S.canAfford(player, S.trainCost(h, t))) S.cmdTrain(ref, t);
    }
    if (S.hqScansReady(player)) S.cmdHqScan(player);
    const bool trident = S.hqTridentsReady(player) > 0, missiles = S.hqMissilesReady(player) > 0;
    if (!trident && !missiles) return;
    struct Aim { Vec2 at; float score = 0; };
    Aim nuke, salvo;
    const float tr = (HQ_TRIDENT_SPREAD + NUKE_RADIUS * std::sqrt(HQ_TRIDENT_SCALE)) * TILE;
    const float mr = (HQ_MISSILE_SPREAD + HQ_MISSILE_RADIUS) * TILE;
    // Score concentrations around seen enemies. Use footprint distances so even an ally's edge stays outside the strike.
    for (auto& e : S.ents) {
        if (!e.alive || !knownEnemy(e, player) || e.kind == EK_RESOURCE || e.carrier.valid() || e.isAir()) continue;
        float nv = 0, mv = 0; bool friendlyN = false, friendlyM = false;
        S.forEachNear(e.pos, tr + 8 * TILE, [&](Entity& o) {
            if (o.owner < 0 || o.kind == EK_RESOURCE || o.carrier.valid()) return;
            const float d = S.distToEntity(e.pos, o);
            if (!S.enemies(player, o.owner)) { friendlyN |= d <= tr; friendlyM |= d <= mr; return; }
            if (o.isAir() || !knownEnemy(o, player)) return;
            const float v = o.isBuilding() ? o.bt().cost * 0.7f : o.ut().cost;
            if (d < tr) nv += v * (1.0f - 0.65f * d / tr);
            if (d < mr) mv += v * (1.0f - 0.6f * d / mr);
        });
        if (trident && !friendlyN && nv > nuke.score) nuke = {e.pos, nv};
        if (missiles && !friendlyM) {
            for (const HqWatch& w : hqWatch) if (const Entity* h = S.get(w.hq)) {
                if (dist(h->pos, e.pos) < 20 * TILE && e.isUnit() && e.ut().role == UR_COMBAT) { mv *= 1.7f; break; }
            }
            if (mv > salvo.score) salvo = {e.pos, mv};
        }
    }
    if (nuke.score >= 2400 && S.cmdHqTrident(player, nuke.at)) empireTrace("TRIDENT", nuke.at, (int)nuke.score);
    if (salvo.score >= 450 && S.cmdHqMissiles(player, salvo.at)) empireTrace("MISSILES", salvo.at, (int)salvo.score);
}

void AiPlayer::empireProduction(int enemyInf, int enemyVeh, int enemyAir) {
    Sim& S = g_sim;
    const Player& pl = S.players[player];
    if (pl.difficulty < 2 || pl.money < 7000 || S.time < nextEmpireProduction || pl.lowPower()) return;
    nextEmpireProduction = S.time + 5;
    int bars = 0, factories = 0, fields = 0;
    for (auto& b : S.ents) {
        if (!b.alive || b.owner != player || !b.isBuilding()) continue;
        BuildRole r = b.bt().role;
        bars += r == BR_BARRACKS; factories += r == BR_FACTORY; fields += r == BR_AIRFIELD;
        if (!b.constructed || !b.queue.empty() || pl.money < 4600) continue;
        int t = -1;
        if (r == BR_BARRACKS || r == BR_FACTORY || r == BR_AIRFIELD) t = chooseUnit(r, enemyInf, enemyVeh, enemyAir);
        else if (r == BR_RELICFOUNDRY) t = U_R_JUGGERNAUT;
        else if (r == BR_RELICPAD) t = U_R_THUNDERHAWK;
        if (t >= 0 && pl.money >= S.trainCost(b, t) + 4000) S.cmdTrain(S.refOf(b), t);
    }
    if (pl.money < 7000 || S.time < 180 || !idleDozer()) return;
    const int base = firstBuildOf(pl.faction);
    int cap = pl.difficulty + 1;
    for (auto [r, n] : {std::pair{BR_FACTORY, factories}, std::pair{BR_BARRACKS, bars}, std::pair{BR_AIRFIELD, fields}}) {
        if (n < (r == BR_AIRFIELD ? cap - 1 : cap) && S.buildAvailable(player, base + r) &&
            tryBuild(base + r, pl.basePos - enemyDir * (6 * TILE))) { nextEmpireProduction = S.time + 24; break; }
    }
}

void AiPlayer::empireOps(bool threatened, int enemyInf, int enemyVeh, int enemyAir) {
    if (!empire()) return;
    Sim& S = g_sim;
    const Player& pl = S.players[player];
    empireHqOps();
    if (!recovering || island.active) islandOps();
    if (recovering) return;
    if (threatened) { empireProduction(enemyInf, enemyVeh, enemyAir); return; }   // a rich army under attack spends hardest
    if (S.time >= nextEmpireHq && S.time >= nextHqTry && S.time >= (pl.difficulty >= 3 ? 180 : 240)) {
        int type = firstBuildOf(pl.faction) + BR_HQ;
        int hqs = S.countRole(player, BR_HQ, false);
        if (hqs > 0 && hqs < empireHqLimit() && hqs == S.countRole(player, BR_HQ, true) && pl.money >= BUILDS[type].cost + 500) {
            Entity* d = idleDozer();
            if (!d) {   // every dozer is busy: raise one more for the new Center
                const int dz = firstUnitOf(pl.faction);
                if (S.countUnits(player, dz) < hqs + 3) for (auto& b : S.ents) if (b.alive && b.owner == player && Sim::isHq(b) && b.constructed && b.queue.empty()) { S.cmdTrain(S.refOf(b), dz); break; }
                nextHqTry = S.time + 3;
            } else {
                nextHqTry = S.time + 4;
                const Ref r = S.refOf(*d);
                const Vec2 from = d->pos;
                auto usable = [&](Vec2 p) {
                    if (!g_map.sameGround(from, g_map.nearestFree(p, 5))) return false;
                    for (const auto& b : S.ents) if (b.alive && b.owner == player && Sim::isHq(b) && dist(b.pos, p) < 30 * TILE) return false;
                    return siteRisk(p) < 2600;
                };
                bool built = false;
                for (const Expansion& x : xs) if (x.active && x.finished && usable(x.pos) && empireBuildAt(r, type, x.pos, 8, true)) { built = true; break; }
                if (!built) {
                    const float start = empireRng.f(0, 6.2831853f);
                    for (int i = 0; i < 10; ++i) {
                        const float a = start + i * 2.3999632f;
                        const Vec2 at = pl.basePos + Vec2(std::cos(a), std::sin(a)) * ((i < 5 ? 35 : 52) * TILE);
                        if (at.x < 5*TILE || at.y < 5*TILE || at.x >= WORLD_W-5*TILE || at.y >= WORLD_H-5*TILE || !usable(at)) continue;
                        if (empireBuildAt(r, type, at, 7, true)) { built = true; break; }
                    }
                }
                if (built) nextEmpireHq = S.time + 60;
            }
        }
    }
    empireProduction(enemyInf, enemyVeh, enemyAir);
    empireWalls();
    empireTrim();
}
