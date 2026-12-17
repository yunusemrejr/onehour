// Crown Spire, diplomacy and natural events in skirmish.
#include "sim.h"
#include <algorithm>
#include <cmath>

void Sim::commissionSpire(Entity& b) {
    if (b.owner < 0 || b.owner >= numPlayers) return;
    Player& pl = players[b.owner];
    pl.crownBuilt = true;
    b.siloTimer = crownSpent ? 0 : time + CROWN_CHARGE;
    satellitePass(b.owner, b.pos, 10, "Crown Spire");
}

void Sim::updateSpire(Entity& b) {
    b.disabledUntil = -1;
    if (b.owner < 0) return;
    Player& pl = players[b.owner];
    pl.revealUntil = std::max(pl.revealUntil, time + 10);
    b.actionTimer += SIM_DT;
    if (b.actionTimer >= CIVIC_INTERVAL) {
        b.actionTimer -= CIVIC_INTERVAL;
        const int amount = CROWN_HOUSES * int(CIVICS[CV_HOUSE].income * pl.econMul());
        pl.money += amount;
        pl.mined += amount;
        fx.push_back({FX_SPARK, b.pos, b.pos, 0, 0.6f, rgb(255, 224, 90), 12});
    }
    if (!crownSpent && b.siloTimer > 0 && time >= b.siloTimer) {
        b.siloTimer = 0;
        emit(EV_MSG, b.owner, SND_UNIT_READY, b.pos, "Crown strike ready. One launch this match.");
    }
}

float Sim::crownWait(const Entity& b) const {
    if (!b.alive || !b.isBuilding() || !b.constructed || b.bt().role != BR_SPIRE ||
        b.owner < 0 || b.owner >= numPlayers || !players[b.owner].alive || crownSpent) return -1;
    return std::max(0.0f, b.siloTimer - time);
}

bool Sim::cmdCrown(int player, Ref spire, Vec2 at) {
    const Entity* b = get(spire);
    if (!b || b->owner != player || crownWait(*b) != 0 || gameOver ||
        !(at.x >= 0 && at.x < WORLD_W && at.y >= 0 && at.y < WORLD_H)) return false;
    crownSpent = true;
    Nuke n{};
    n.owner = player; n.from = b->pos; n.pos = at;
    n.scale = crownScale(); n.flight = HELL_NOSTOPME_FLIGHT;
    n.crown = n.uninterceptable = true;
    nukes.push_back(n);
    emit(EV_SOUND, -1, SND_ROCKET, b->pos);
    for (int p = 0; p < numPlayers; ++p)
        emit(EV_MSG, p, SND_ATTACKED, at, p == player ? "Crown strike launched" : "Crown strike incoming! No further launches this match.");
    return true;
}

void Sim::crownHit(Entity& e, int owner) {
    if (isStormCore(e) || (e.isBuilding() && e.constructed && e.bt().role == BR_SPIRE)) return;
    if (e.isBuilding() && (e.bt().role == BR_FWALL || e.bt().role == BR_TECH || e.bt().role == BR_STORM_BASE)) return;   // Bastion Walls and Data Centers / Arms Labs survive the Crown strike untouched
    if (bridgeEnt(e)) { if (e.constructed) breakBridge(e, owner); return; }
    if (districtBlock(e)) { if (e.constructed) collapseBlock(e, owner); else e.progress = 0; return; }
    if (e.isBuilding() && (isHq(e) || hellBunker(e.type))) {
        e.hp = std::max(1.0f, e.hp * 0.10f);
        e.hatch = 0;
        e.lastDamaged = time;
        return;
    }
    // Passengers normally disembark on destruction. Here the whole group is lost.
    while (!e.passengers.empty()) {
        Ref child = e.passengers.back();
        e.passengers.pop_back();
        if (Entity* u = get(child)) { u->carrier = NOREF; u->pos = e.pos; crownHit(*u, owner); }
    }
    if (enemies(owner, e.owner)) {
        if (e.isBuilding()) ++players[owner].structuresKilled;
        else ++players[owner].unitsKilled;
    }
    destroy(e, true);
}

void Sim::noteFriendlyStrike(int owner, int victim, Vec2 at) {
    if (owner < 0 || owner >= numPlayers || players[owner].isAI || victim < 0 ||
        victim >= numPlayers || victim == owner || enemies(owner, victim)) return;
    Player& ally = players[victim];
    // Several impacts from a single salvo count as one incident.
    if (time - ally.lastFriendlyStrike < 5.0f) return;
    ally.lastFriendlyStrike = time;
    if (++ally.friendlyStrikes < 3) {
        emit(EV_MSG, owner, SND_ATTACKED, at, ally.friendlyStrikes == 1 ?
             "Friendly strike! Your ally demands a ceasefire." : "Final warning. Another strike ends the alliance.");
        return;
    }
    for (int team = 0; team < MAX_PLAYERS; ++team) {
        bool used = false;
        for (int p = 0; p < numPlayers; ++p) if (players[p].team == team) used = true;
        if (!used) { ally.team = team; break; }
    }
    emit(EV_UNDER_ATTACK, owner, SND_ATTACKED, at, "Your ally has declared war on you!");
    emit(EV_MSG, victim, SND_ATTACKED, at, "Alliance broken after repeated friendly strikes.");
}

// A local tremor, a stronger shock and an aftershock. Only units touching
// the ground and structures are exposed. Snapshot references before damage.
void Sim::updateQuakes() {
    if (time < quake.next) return;
    if (!quake.phase) {
        std::vector<Vec2> sites;
        for (const auto& e : ents) if (e.alive && e.isBuilding() && e.owner >= 0 &&
                e.owner < numPlayers && e.constructed && !invulnerable(e) && e.district < 0)
            sites.push_back(e.pos);
        if (sites.empty()) { quake.next = time + 60; return; }
        quake.radius = rng.f(10, 18) * TILE;
        quake.center = sites[rng.next() % sites.size()];
        quake.phase = 1; quake.next = time + 8;
        for (int p = 0; p < numPlayers; ++p) {
            bool local = false;
            forEachNear(quake.center, quake.radius, [&](Entity& e) {
                if (e.owner == p && !e.isAir() && dist(e.pos, quake.center) <= quake.radius) local = true;
            });
            if (local) emit(EV_UNDER_ATTACK, p, SND_THUNDER, quake.center, "Tremors nearby! Earthquake in 8 seconds.");
        }
        fx.push_back({FX_RING, quake.center, quake.center, 0, 8, rgb(245, 198, 108), quake.radius});
        return;
    }
    const bool after = quake.phase == 2;
    const Vec2 center = quake.center;
    std::vector<Ref> exposed;
    forEachNear(center, quake.radius, [&](Entity& e) {
        if (e.alive && e.kind != EK_RESOURCE && !e.isAir() && !e.carrier.valid() &&
            !invulnerable(e) && !(e.isUnit() && (e.ut().naval || e.fall > 0)) &&
            !(bridgeEnt(e) && !e.constructed) && dist(e.pos, center) <= quake.radius)
            exposed.push_back(refOf(e));
    });
    emit(EV_SOUND, -1, SND_COLLAPSE, center);
    fx.push_back({FX_RING, center, center, 0, 1.5f, rgb(218, 186, 132), quake.radius});
    for (Ref r : exposed) if (Entity* e = get(r)) {
        const float k = 1 - 0.7f * dist(e->pos, center) / quake.radius;
        fx.push_back({FX_SMOKE, e->pos, e->pos, 0, 2.4f, rgb(156, 137, 114), 20, Vec2(5, -12)});
        applyDamage(*e, e->maxHp * (after ? 0.045f : 0.14f) * k, -1, NOREF, nullptr);
    }
    quake.phase = after ? 0 : 2;
    quake.next = time + (after ? rng.f(300, 540) : 5);
}
