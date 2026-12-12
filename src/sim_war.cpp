// Automatic total war uses the same commands and safety rules as player orders.
#include "sim.h"

void Sim::cmdNuclearWarfare(int player, bool on) {
    if (player < 0 || player >= numPlayers || !players[player].alive || players[player].isAI) return;
    Player& pl = players[player];
    pl.nuclearWar = on;
    if (!on) { cmdFindDestroy(player, false); emit(EV_MSG, player, SND_NONE, pl.basePos, "Nuclear Warfare stood down"); return; }
    pl.protecting = false; pl.hunting = true; pl.huntFresh = true;
    Vec2 at = pl.basePos;
    for (auto& e : ents) {
        if (!e.alive || e.owner != player) continue;
        if (e.isUnit()) { e.huntRef = NOREF; e.huntSkip = NOREF; }
        else if (e.isBuilding() && e.bt().role == BR_HQ) at = e.pos;
    }
    fx.push_back({FX_RING, at, at, 0, 1.4f, rgb(255, 25, 45), 180.0f, Vec2()});
    fx.push_back({FX_EMP, at, at, 0, 1.0f, rgb(220, 20, 40), 140.0f, Vec2()});
    emit(EV_MSG, player, SND_ATTACKED, at, "NUCLEAR WARFARE DECLARED: total war engaged — all units, silos, bunkers, airfields, factories and powers attacking!");
}

void Sim::updateNuclearWarfare() {
    const int every = std::max(1, (int)(0.6f / SIM_DT));
    if (tick % every) return;
    for (int p = 0; p < numPlayers; ++p) {
        Player& pl = players[p];
        if (!pl.nuclearWar || !pl.alive || pl.isAI) continue;
        bool enemy = false;
        std::vector<Ref> owned;
        for (auto& e : ents) {
            if (!e.alive) continue;
            if (e.owner == p) owned.push_back(refOf(e));
            if (e.owner >= 0 && e.owner < numPlayers && enemies(p, e.owner) && e.kind != EK_RESOURCE && !invulnerable(e) && e.district < 0 && !(e.isBuilding() && prizeType(e.type))) enemy = true;
        }
        if (!enemy) { pl.nuclearWar = false; emit(EV_MSG, p, SND_UNIT_READY, pl.basePos, "Nuclear Warfare: all clear, enemies defeated"); continue; }
        pl.hunting = true; pl.protecting = false;
        if (pl.revealUntil < time + 5.0f && !cmdBunkerScan(p) && !cmdHqScan(p)) cmdScan(p);
        if (pl.money > 12000 && !pl.advTech && !pl.researching) cmdResearch(p);

        // A smaller follow-up must also respect the larger first strike's radius.
        struct Area { Vec2 pos; float radius; };
        std::vector<Area> used;
        for (const auto& n : nukes) if (n.owner == p && !n.broken && n.killT < 0) used.push_back({n.pos, nukeRadius(n)});
        std::vector<Vec2> candidates;
        float selectedRadius = 0;
        auto spot = [&](float radius, Vec2& out) {
            selectedRadius = radius;
            if (candidates.empty()) for (const auto& e : ents) if (e.alive && e.owner >= 0 && e.owner < numPlayers && enemies(p, e.owner) && e.kind != EK_RESOURCE && !e.carrier.valid() && !invulnerable(e) && e.district < 0 && (e.isBuilding() ? !prizeType(e.type) : visibleTo(e, p))) {
                candidates.push_back(e.pos); if (candidates.size() >= 240) break;
            }
            float best = 0;
            for (Vec2 c : candidates) {
                bool duplicate = false;
                for (const Area& old : used) if (dist(c, old.pos) < std::max(radius, old.radius)) { duplicate = true; break; }
                if (duplicate) continue;
                float score = 0; int own = 0; bool safe = true;
                forEachNear(c, radius + 8 * TILE, [&](const Entity& e) {
                    if (!safe || !e.alive || e.owner < 0 || e.kind == EK_RESOURCE || e.carrier.valid() || distToEntity(c, e) > radius) return;
                    if (!enemies(p, e.owner)) { if (e.owner != p || e.isBuilding() || ++own > HUNT_NUKE_OWN) { safe = false; return; } }
                    else if (!invulnerable(e) && e.district < 0 && (!e.isUnit() || visibleTo(e, p))) score += e.isBuilding() ? (e.bt().role == BR_HQ ? 12.0f : 3.0f) : 1.0f;
                });
                if (safe && score >= HUNT_NUKE_MIN && score > best) { best = score; out = c; }
            }
            return best > 0;
        };
        auto reserve = [&](Vec2 at) { used.push_back({at, selectedRadius}); };
        Vec2 at;
        const float crownRadius = NUKE_RADIUS * TILE * std::sqrt(crownScale());
        // Reserve this area first, even if older buildings precede the Spire.
        if (pl.crownBuilt && !crownSpent) for (Ref r : owned) {
            const Entity* e = get(r);
            if (e && crownWait(*e) == 0 && spot(crownRadius, at) && cmdCrown(p, r, at)) {
                reserve(at);
                break;
            }
        }
        for (Ref r : owned) {
            Entity* e = get(r); if (!e || !e->alive || e->owner != p) continue;
            if (e->isUnit() && phantomType(e->type) && e->order == O_IDLE && !e->carrier.valid()) {
                Ref target = NOREF; float best = 1e30f;
                for (const auto& t : ents) if (plantable(p, t)) { float d = dist(e->pos, t.pos); if (d < best) { best = d; target = refOf(t); } }
                if (target.valid()) cmdPlant({r}, target);
            }
            e = get(r); if (!e || !e->isBuilding() || !e->constructed || e->disabledUntil > time) continue;
            BuildRole role = e->bt().role;
            if (e->queue.size() < 2) {
                std::vector<int> choices;
                for (int u = 0; u < U_COUNT; ++u) if (trainsHere(*e, u) && !hqHolds(*e, u) && UNITS[u].role == UR_COMBAT && UNITS[u].weapon >= 0 && !UNITS[u].temp && unitAvailable(p, u) && canAfford(p, trainCost(*e, u))) choices.push_back(u);
                if (!choices.empty()) { size_t start = (tick / every + r.idx) % choices.size(); for (size_t i = 0; i < choices.size(); ++i) if (cmdTrain(r, choices[(start + i) % choices.size()])) break; }
            }
            e = get(r); if (!e) continue;
            if (role == BR_BUNKER) {
                const float hellR = crownRadius;
                if (nostopmeCooldownLeft(*e) == 0 && spot(hellR, at) && cmdNostopme(p, r, at)) reserve(at);
                if (bunkerRainWait(*e) == 0 && spot((RAIN_NUKE_AREA + NUKE_RADIUS * std::sqrt(RAIN_NUKE_SCALE)) * TILE, at) && cmdBunkerRain(r, at)) reserve(at);
                if (time >= e->siloTimer && spot(NUKE_RADIUS * TILE * std::sqrt(MINI_NUKE_SCALE), at) && cmdMiniNuke(p, at, false, r)) reserve(at);
                if ((bunkerParaWait(*e) == 0 || bunkerTankWait(*e) == 0) && spot(NUKE_RADIUS * TILE, at)) { cmdBunkerPara(r, at, true); cmdTankDrop(r, at, true); }
            } else if (role == BR_HQ) {
                if (time >= e->hqTridentAt && spot((HQ_TRIDENT_SPREAD + NUKE_RADIUS * std::sqrt(HQ_TRIDENT_SCALE)) * TILE, at) && cmdHqTrident(p, at, false, r)) reserve(at);
                if (time >= e->hqMissileAt && spot((HQ_MISSILE_SPREAD + HQ_MISSILE_RADIUS) * TILE, at) && cmdHqMissiles(p, at, r)) reserve(at);
            } else if (role == BR_UNUKE) { if (!pl.lowPower() && time >= e->actionTimer && spot(NUKE_RADIUS * TILE * std::sqrt(UNUKE_SCALE), at) && cmdDeepNuke(p, at, false, r)) reserve(at); }
            else if (role == BR_ISLANDNUKE) { if (time >= e->siloTimer && spot(NUKE_RADIUS * TILE * std::sqrt(ISLAND_NUKE_SCALE), at) && cmdIslandNuke(p, at, false, r)) reserve(at); }
            else if (role == BR_RELICSILO) { if (time >= e->siloTimer && spot((RELIC_SILO_SPREAD + NUKE_RADIUS * std::sqrt(RELIC_SILO_SCALE)) * TILE, at) && cmdRelicNuke(p, at, false, r)) reserve(at); }
            else if (role == BR_NUKE) { if (!pl.lowPower() && time >= e->actionTimer && spot(NUKE_RADIUS * TILE, at) && cmdNuke(p, at)) reserve(at); }
        }
        for (Ref r : owned) { Entity* e = get(r); if (e && e->isUnit() && subType(e->type) && time >= e->siloTimer && e->disabledUntil <= time && e->nukeSalvo == 0 && spot(NUKE_RADIUS * TILE * std::sqrt(SUB_NUKE_SCALE), at) && cmdSubNuke(p, at, false, r)) reserve(at); }
        if (get(ghosts[p].sub) && get(ghosts[p].jet) && time >= ghosts[p].strikeReadyAt && spot(NUKE_RADIUS * TILE * std::sqrt(std::max(SUB_NUKE_SCALE * 4.0f, NUKEBOMBER_SCALE * 9.0f)), at) && cmdGhostStrike(p, at)) reserve(at);
        if (((time >= pl.powerReady && hasRole(p, BR_TECH)) || bombersReady(p) || strikesReady(p) || heliCallsReady(p) || dropsReady(p) || fleetsReady(p)) && spot(NUKE_RADIUS * TILE, at)) {
            cmdPower(p, at); cmdNukeBomber(p, at); cmdPhoneStrike(p, at); cmdHeliCall(p, at); cmdParadrop(p, at, true);
            cmdFleetCall(p, g_map.nearestWater(at, 90, true));
        }
    }
}
