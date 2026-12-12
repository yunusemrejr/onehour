// F2_EMPIRE: founding Command Centers and spending a surplus treasury. Fortification, clearing, colonies and raids live with their existing AI subsystems.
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
    return d >= 3 ? HQ_MAX : std::max(2, d + 1);
}

// A footprint for 'type' near 'near' that 'dozer' can drive to; a Command Center keeps its distance from the others
bool AiPlayer::empireSite(Ref dozer, int type, Vec2 near, int maxRing, int& x, int& y) {
    Sim& S = g_sim;
    Player& pl = S.players[player];
    const Entity* d = S.get(dozer);
    if (!d) return false;
    const Vec2 saved = pl.basePos;
    pl.basePos = near;
    groundCheck = true; groundFrom = d->pos;
    const bool found = findSpot(type, near, maxRing, x, y);
    groundCheck = false; pl.basePos = saved;
    if (!found || BUILDS[type].role != BR_HQ) return found;
    const Vec2 at = S.buildingCenter(type, x, y);
    for (const auto& e : S.ents) if (e.alive && e.owner == player && Sim::isHq(e) && dist(e.pos, at) < 21 * TILE) return false;
    return true;
}

bool AiPlayer::empireBuildAt(Ref dozer, int type, Vec2 near, int maxRing) {
    Sim& S = g_sim;
    const Entity* d = S.get(dozer);
    if (!d || d->owner != player || !S.buildAvailable(player, type) || !S.canAfford(player, BUILDS[type].cost)) return false;
    if (BUILDS[type].role == BR_BUNKER) return fortTry(type, near, maxRing, dozer) == 1;
    int x, y;
    return empireSite(dozer, type, near, maxRing, x, y) && S.cmdBuild(dozer, type, x, y);
}

// Only the second Command Center is saved for; later ones wait for a surplus, so the army is never starved for them
int AiPlayer::empireHqFund() const {
    if (!hqProject.chosen || hqProject.site.valid() || g_sim.countRole(player, BR_HQ, false) != 1) return 0;
    return BUILDS[firstBuildOf(g_sim.players[player].faction) + BR_HQ].cost;
}

void AiPlayer::empireHqFounding(bool threatened) {
    Sim& S = g_sim;
    const Player& pl = S.players[player];
    HqProject& job = hqProject;
    const int type = firstBuildOf(pl.faction) + BR_HQ;
    auto usableDozer = [&](Ref r) {
        const Entity* d = S.get(r);
        return d && d->owner == player && d->isUnit() && d->ut().role == UR_DOZER && !d->carrier.valid() && !civicDozerType(d->type);
    };
    // the job's dozer, else an idle one, else one taken off its site (it goes back to it afterwards)
    auto pick = [&]() {
        if (usableDozer(job.dozer)) return job.dozer;
        if (const Entity* d = idleDozer()) return S.refOf(*d);
        for (const auto& e : S.ents) if (e.alive && usableDozer(S.refOf(e)) && !dozerReserved(S.refOf(e))) return S.refOf(e);
        return NOREF;
    };
    auto claim = [&]() { job.dozer = pick(); return job.dozer.valid(); };   // (reserved from here on)
    if (job.site.valid()) {
        const Entity* b = S.get(job.site);
        if (!b || b->owner != player) { empireTrace("HQ LOST", job.want, 0); job = {}; nextHqTry = S.time + 10; return; }
        if (b->constructed) { empireTrace("HQ STANDS", b->pos, S.countRole(player, BR_HQ, true)); job = {}; nextEmpireHq = S.time + 60; return; }
        if (!claim()) return;
        const Entity* d = S.get(job.dozer);
        if (d->order != O_MOVE && !(d->order == O_BUILD && d->targetEnt == job.site)) S.cmdAssist({job.dozer}, job.site);   // (a dozer fleeing under fire is left to it)
        return;
    }
    const int hqs = S.countRole(player, BR_HQ, false);
    for (BuildRole core : { BR_SUPPLY, BR_POWER, BR_BARRACKS, BR_FACTORY })   // (a missing core structure is rebuilt before another Center is thought of)
        if (!S.countRole(player, core, false)) { job = {}; return; }
    if (S.time < nextEmpireHq || S.time < (pl.difficulty >= 3 ? 180 : 240) || hqs == 0 || hqs >= empireHqLimit() || hqs != S.countRole(player, BR_HQ, true)) { job = {}; return; }
    if (hqs > 1 && pl.money < BUILDS[type].cost + 5000) { job = {}; return; }
    if (job.chosen && S.time > job.giveUpAt) { job.chosen = false; nextHqTry = S.time + 5; }
    if (!job.chosen && (S.time < nextHqTry || (threatened && pl.money < BUILDS[type].cost))) return;
    // A site is judged by what this dozer can reach; it is reserved only when the Center can be paid for
    const Ref probe = pick();
    if (!probe.valid()) return;   // (the think trains another dozer)
    int x, y;
    if (job.chosen) {   // the site is kept: Waymakers go on clearing it until the footprint fits
        if (!empireSite(probe, type, job.want, 3, x, y)) { Vec2 site; trimForHq(probe, type, job.want, 0, site); return; }
    } else {
        nextHqTry = S.time + 4;
        const Vec2 from = S.get(probe)->pos;
        auto usable = [&](Vec2 p) {
            if (p.x < 5 * TILE || p.y < 5 * TILE || p.x >= WORLD_W - 5 * TILE || p.y >= WORLD_H - 5 * TILE || !g_map.sameGround(from, g_map.nearestFree(p, 5))) return false;
            for (const auto& b : S.ents) if (b.alive && b.owner == player && Sim::isHq(b) && dist(b.pos, p) < 23 * TILE) return false;
            return siteRisk(p) < 2600;
        };
        std::vector<Vec2> sites;
        for (const Expansion& e : xs) if (e.active && e.finished) sites.push_back(e.pos);
        const float start = empireRng.f(0, 6.2831853f);
        for (int i = 0; i < 18; ++i) {
            const float a = start + i * 2.3999632f;
            sites.push_back(pl.basePos + Vec2(std::cos(a), std::sin(a)) * ((i < 6 ? 36 : i < 12 ? 52 : 28) * TILE));
        }
        for (const Vec2& p : sites) {
            if (!usable(p)) continue;
            if (empireSite(probe, type, p, 7, x, y)) { job.chosen = true; job.want = S.buildingCenter(type, x, y); break; }
        }
        if (!job.chosen) for (const Vec2& p : sites) {   // no open ground anywhere: pick wooded ground and clear it
            Vec2 site;
            if (usable(p) && trimForHq(probe, type, p, 7, site)) { job.chosen = true; job.want = site; job.giveUpAt = S.time + 150; empireTrace("HQ CLEARING", site, hqs); return; }
        }
        if (!job.chosen) return;
        job.giveUpAt = S.time + 150;
        empireTrace("HQ SITE", job.want, hqs);
    }
    job.want = S.buildingCenter(type, x, y);
    if (!S.buildAvailable(player, type) || !S.canAfford(player, BUILDS[type].cost) || !claim()) return;
    if (!S.cmdBuild(job.dozer, type, x, y)) { job.dozer = NOREF; return; }
    if (const Entity* d = S.get(job.dozer)) job.site = d->targetEnt;
    empireTrace("HQ FOUNDED", job.want, S.countRole(player, BR_HQ, false));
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
    if (S.time >= nextEmpireProduction && pl.money >= 1800) for (auto& b : S.ents) {
        if (!b.alive || b.owner != player || !b.isBuilding() || !b.constructed || b.bt().role != BR_SPIRE || b.queue.size() >= 2) continue;
        const int type = pl.faction == F_CYBER ? U_C_HAIMASU : U_K_HAIMASU;
        S.cmdTrain(S.refOf(b), type);
    }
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
    const Player& pl = g_sim.players[player];
    const int spire = pl.faction == F_CYBER ? B_C_SPIRE : B_K_SPIRE;
    if (on2(F2_EMPIRE) && !recovering && !threatened && pl.money >= BUILDS[spire].cost + 15000 && g_sim.buildAvailable(player, spire))
        tryBuild(spire, pl.basePos);
    if (!empire()) {
        // Even an Easy commander can make use of a dozer delivered to an
        // island. The larger empire and fortification routines remain gated.
        if (on2(F2_EMPIRE) && !recovering) {
            islandOps();
            empireProduction(enemyInf, enemyVeh, enemyAir);
        }
        return;
    }
    empireHqOps();
    if (!recovering || island.active) islandOps();
    if (recovering) return;
    if (threatened) { empireProduction(enemyInf, enemyVeh, enemyAir); return; }   // a rich army under attack spends hardest
    empireProduction(enemyInf, enemyVeh, enemyAir);
    empireTrim();
}
