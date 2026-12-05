// The Command Center compound (BR_HQ): its emplacements and snipers, Emergency mode, healing and stipend, and the orders it answers
// (Trident, ballistic salvo, satellite pass). The numbers and the plan layout are in hq.h.
#include "sim.h"
#include <algorithm>
#include <cmath>

// A point of the compound's plan (pixels from the footprint's north-west corner, 'lift' above the ground) in world pixels.
static Vec2 hqPoint(const Entity& b, float px, float py, float lift = 0) {
    const float half = HQ_TILES * TILE * 0.5f;
    return b.pos + Vec2(px - half, py - half - lift);
}
// An infiltrator or The Chosen: the snipers' business (a man at the wall is under the emplacements' arcs).
static bool hqIntruder(const Entity& t) { return t.isUnit() && (t.ut().role == UR_SPY || chosenType(t.type)); }
static bool inWorld(Vec2 p) { return std::isfinite(p.x) && std::isfinite(p.y) && p.x >= 0 && p.y >= 0 && p.x < WORLD_W && p.y < WORLD_H; }
static Vec2 keepInWorld(Vec2 p) { return Vec2(clampf(p.x, 0.0f, WORLD_W - 1.0f), clampf(p.y, 0.0f, WORLD_H - 1.0f)); }

// A finished (or newly taken) Command Center starts its clocks; one taken over never gets them sooner than a new one would.
void Sim::hqArm(Entity& b) {
    b.hqScanAt = std::max(b.hqScanAt, time + HQ_SCAN_FIRST);
    b.hqTridentAt = std::max(b.hqTridentAt, time + HQ_TRIDENT_FIRST);
    b.hqMissileAt = std::max(b.hqMissileAt, time + HQ_MISSILE_FIRST);
    b.hqPayAt = time + HQ_INCOME_INTERVAL;
    for (int i = 0; i < HQ_SNIPER_POSTS; i++) b.hqSniperCd[i] = std::max(b.hqSniperCd[i], i * HQ_SNIPER_COOLDOWN / HQ_SNIPER_POSTS);
    for (int i = 0; i < HQS_COUNT; i++) { b.hqCd[i] = std::max(b.hqCd[i], i * 0.07f); b.hqTgt[i] = NOREF; }
}

int Sim::hqSnipers(const Entity& hq) const {
    if (!isHq(hq) || !hq.constructed) return 0;
    const float f = hq.hp / std::max(1.0f, hq.maxHp);
    return f > 0.75f ? 4 : f > 0.5f ? 3 : f > 0.25f ? 2 : 1;
}

// -1: this emplacement may not shoot t; otherwise the lower rank is taken first.
int Sim::hqStationRank(const Entity& b, const Entity& t, int station, int wpn) const {
    if (!t.alive || !enemies(b.owner, t.owner) || !canTarget(b, t, wpn)) return -1;
    if (station == HQS_AT && t.isBuilding()) return 1;
    if (!t.isUnit()) return -1;
    switch (station) {
    case HQS_AA_W: case HQS_AA_E: return t.isAir() ? 0 : -1;
    case HQS_AT: return !t.isAir() && t.ut().kind == UK_VEH && !t.ut().naval ? 0 : -1;
    case HQS_AI: return !t.isAir() && t.ut().kind == UK_INF && !hqIntruder(t) ? 0 : -1;
    default: return t.ut().naval ? 0 : -1;
    }
}

void Sim::updateHqGuns(Entity& b) {
    static const int KIND[HQS_COUNT] = { 0, 0, 1, 2, 3 };   // anti-air twice, anti-tank, anti-infantry, anti-ship
    const int base = W_HQ_BASE + (b.bt().faction == F_CYBER ? 0 : 4);
    for (int i = 0; i < HQS_COUNT; i++) {
        if (b.hqCd[i] > 0) { b.hqCd[i] -= SIM_DT; continue; }
        const int wi = base + KIND[i];
        const Weapon& w = WEAPONS[wi];
        const Vec2 muzzle = hqPoint(b, HQ_STATION_X[i], HQ_STATION_Y[i], HQ_STATION_Z);
        const float reach = w.range * TILE;
        // it stays on its target while that is a first-choice one; a structure is dropped as soon as a vehicle shows
        Entity* best = get(b.hqTgt[i]);
        if (best && (hqStationRank(b, *best, i, wi) != 0 || distToEntity(muzzle, *best) > reach)) best = nullptr;
        if (!best) {
            int bestRank = 9; float bestD = reach;
            forEachNearMask(muzzle, reach, enemyMask(b.owner), [&](Entity& t) {
                const int rank = hqStationRank(b, t, i, wi);
                if (rank < 0) return;
                const float d = distToEntity(muzzle, t);
                if (d <= reach && (rank < bestRank || (rank == bestRank && d < bestD))) { bestRank = rank; bestD = d; best = &t; }
            });
        }
        if (!best) { b.hqTgt[i] = NOREF; b.hqCd[i] = 0.25f + 0.03f * i; continue; }   // nothing in reach: look again shortly
        b.hqTgt[i] = refOf(*best);
        b.hqAng[i] = std::atan2(best->pos.y - muzzle.y, best->pos.x - muzzle.x);
        b.hqCd[i] = w.cooldown;
        fireWeapon(b, *best, w, &muzzle);
    }
}

// The guards in the four corner towers: always there, fewer as the compound is battered. They go for infiltrators and The Chosen first,
// and every round that finds an intruder at work on this compound sets his work back.
void Sim::updateHqSnipers(Entity& b) {
    const int wi = b.bt().faction == F_CYBER ? W_NEEDLE : W_SNIPER_RIFLE;
    const Weapon& w = WEAPONS[wi];
    const Ref self = refOf(b);
    const int posts = hqSnipers(b);
    const float reach = HQ_SNIPER_RANGE * TILE;
    for (int i = 0; i < posts; i++) {
        if (b.hqSniperCd[i] > 0) { b.hqSniperCd[i] -= SIM_DT; continue; }
        const Vec2 muzzle = hqPoint(b, HQ_SNIPER_X[i], HQ_SNIPER_Y[i], HQ_SNIPER_Z);
        Entity* best = nullptr; int bestRank = 9; float bestD = reach;
        forEachNearMask(muzzle, reach, enemyMask(b.owner), [&](Entity& t) {
            if (!t.alive || !t.isUnit() || t.isAir() || !enemies(b.owner, t.owner) || !canTarget(b, t, wi)) return;
            const int rank = hqIntruder(t) ? 0 : t.ut().kind == UK_INF ? 1 : -1;
            if (rank < 0) return;
            const float d = distToEntity(muzzle, t);
            if (d <= reach && (rank < bestRank || (rank == bestRank && d < bestD))) { bestRank = rank; bestD = d; best = &t; }
        });
        if (!best) { b.hqSniperCd[i] = 0.3f + 0.05f * i; continue; }
        b.hqSniperCd[i] = HQ_SNIPER_COOLDOWN;
        const Ref target = refOf(*best);
        if (best->ut().role == UR_SPY) {   // a set share of an infiltrator's health, whatever his armour
            fx.push_back({FX_FLASH, muzzle, muzzle, 0, 0.08f, w.color, 5});
            fx.push_back({FX_BEAM, muzzle, best->pos, 0, 0.12f, w.color, 1.5f});
            emit(EV_SOUND, b.owner, w.sound, muzzle);
            applyDamage(*best, best->maxHp * HQ_SNIPER_SPY_HIT, b.owner, self, nullptr);
        } else fireWeapon(b, *best, w, &muzzle);
        Entity* t = get(target);
        if (t && t->order == O_CAPTURE && t->targetEnt == self) t->actionTimer *= BUNKER_SNIPER_SETBACK;
    }
}

void Sim::updateHq(Entity& b) {
    const float swing = SIM_DT / HQ_DOME_TIME;
    b.hqDome = clampf(b.hqDome + (b.hqEmergency ? swing : -swing), 0.0f, 1.0f);
    const float full = HQ_RESERVE * b.maxHp;
    if (b.hqReserve < 0) b.hqReserve = full;
    if (b.hqDome >= 1.0f) {   // shut: it mends under fire, out of the reserve
        const float heal = std::max(0.0f, std::min({HQ_DOME_REGEN * b.maxHp * SIM_DT, b.hqReserve, b.maxHp - b.hp}));
        b.hp += heal; b.hqReserve -= heal;
    } else if (!hqSealed(b)) {
        if (time - b.lastDamaged >= HQ_REGEN_DELAY) b.hp = std::min(b.maxHp, b.hp + HQ_REGEN * b.maxHp * SIM_DT);
        b.hqReserve = std::min(full, b.hqReserve + HQ_RESERVE_REFILL * b.maxHp * SIM_DT);
    }
    if (time >= b.hqPayAt) {
        Player& pl = players[b.owner];
        const int amt = (int)(HQ_INCOME * pl.econMul());
        pl.money += amt; pl.mined += amt;
        b.hqPayAt = time + HQ_INCOME_INTERVAL;
    }
    updateHqGuns(b);
    updateHqSnipers(b);
}

// ---------------------------------------------------------------- orders
bool Sim::hqUsable(const Entity& e, int player) const {
    return e.alive && isHq(e) && e.constructed && e.owner == player && !hqSealed(e);
}
// The Command Center that answers an order whose clock is 'at': the preferred one if it is ready, else any ready one.
Entity* Sim::hqReadyFor(int player, Ref prefer, float Entity::*at) {
    if (player < 0 || player >= numPlayers || !players[player].alive) return nullptr;
    Entity* b = get(prefer);
    if (b && hqUsable(*b, player) && time >= b->*at) return b;
    for (auto& e : ents) if (hqUsable(e, player) && time >= e.*at) return &e;
    return nullptr;
}
int Sim::hqReadyCount(int player, float Entity::*at) const {
    int n = 0;
    for (const auto& e : ents) if (hqUsable(e, player) && time >= e.*at) n++;
    return n;
}
float Sim::hqWait(int player, float Entity::*at) const {
    float best = -1;
    for (const auto& e : ents) if (hqUsable(e, player)) {
        const float w = std::max(0.0f, e.*at - time);
        if (best < 0 || w < best) best = w;
    }
    return best;
}
int Sim::hqTridentsReady(int player) const { return hqReadyCount(player, &Entity::hqTridentAt); }
float Sim::hqTridentWait(int player) const { return hqWait(player, &Entity::hqTridentAt); }
int Sim::hqMissilesReady(int player) const { return hqReadyCount(player, &Entity::hqMissileAt); }
float Sim::hqMissileWait(int player) const { return hqWait(player, &Entity::hqMissileAt); }
int Sim::hqScansReady(int player) const { return hqReadyCount(player, &Entity::hqScanAt); }
float Sim::hqScanWait(int player) const { return hqWait(player, &Entity::hqScanAt); }

bool Sim::cmdHqEmergency(Ref hq, bool on) {
    Entity* b = get(hq);
    if (!b || !b->alive || !isHq(*b) || !b->constructed || b->owner < 0 || b->owner >= numPlayers) return false;
    if ((b->hqEmergency != 0) == on) return true;
    b->hqEmergency = on ? 1 : 0;
    emit(EV_MSG, b->owner, SND_CLICK, b->pos, on ? "Emergency mode: the dome is closing" : "Standard mode: the dome is opening");
    return true;
}

bool Sim::cmdHqTrident(int player, Vec2 pos, bool force, Ref prefer) {
    if (!inWorld(pos)) return false;
    Entity* b = hqReadyFor(player, prefer, &Entity::hqTridentAt);
    if (!b) return false;
    b->hqTridentAt = time + HQ_TRIDENT_COOLDOWN;
    const Vec2 silo = hqPoint(*b, HQ_SILO_X, HQ_SILO_Y);
    for (int k = 0; k < HQ_TRIDENT_WARHEADS; k++) {
        const float a = k * 6.2831853f / HQ_TRIDENT_WARHEADS - 1.5707963f;
        Nuke n;
        n.from = silo; n.pos = keepInWorld(pos + Vec2(std::cos(a), std::sin(a)) * (HQ_TRIDENT_SPREAD * TILE));
        n.owner = player; n.t = 0; n.scale = HQ_TRIDENT_SCALE;
        n.force = force && !players[player].isAI;
        nukes.push_back(n);
    }
    emit(EV_SOUND, -1, SND_ROCKET, silo);
    for (int p = 0; p < numPlayers; p++) if (enemies(player, p)) {
        emit(EV_MSG, p, SND_ATTACKED, pos, "NUCLEAR LAUNCH DETECTED");
        emit(EV_UNDER_ATTACK, p, SND_ATTACKED, pos, "Nuclear missile incoming!");
    }
    return true;
}

bool Sim::cmdHqMissiles(int player, Vec2 pos, Ref prefer) {
    if (!inWorld(pos)) return false;
    Entity* b = hqReadyFor(player, prefer, &Entity::hqMissileAt);
    if (!b) return false;
    b->hqMissileAt = time + HQ_MISSILE_COOLDOWN;
    const Vec2 silo = hqPoint(*b, HQ_SILO_X, HQ_SILO_Y);
    for (int k = 0; k < HQ_MISSILES; k++) {
        const float a = rng.f(0.0f, 6.2831853f), r = std::sqrt(rng.f(0.0f, 1.0f)) * HQ_MISSILE_SPREAD * TILE;
        HqMissile m;
        m.from = silo; m.pos = keepInWorld(pos + Vec2(std::cos(a), std::sin(a)) * r);
        m.owner = player; m.t = -0.25f * k; m.dur = HQ_MISSILE_FLIGHT;
        hqMissiles.push_back(m);
    }
    return true;
}

bool Sim::cmdHqScan(int player, Ref prefer) {
    Entity* b = hqReadyFor(player, prefer, &Entity::hqScanAt);
    if (!b) return false;
    b->hqScanAt = time + HQ_SCAN_COOLDOWN;
    satellitePass(player, b->pos, SCANS[players[player].faction].duration, "Satellite Scan");
    return true;
}

// The salvo's small missiles: no interception, no radiation, and only enemies are hurt.
void Sim::updateHqMissiles() {
    const float radius = HQ_MISSILE_RADIUS * TILE;
    for (size_t i = 0; i < hqMissiles.size(); i++) {
        HqMissile& m = hqMissiles[i];
        const bool waiting = m.t <= 0;
        m.t += SIM_DT;
        if (m.t <= 0) continue;
        if (waiting) emit(EV_SOUND, -1, SND_ROCKET, m.from);
        if (m.t < m.dur) {
            const Vec2 air = hqMissileAirPos(m, m.t);
            if (tick % 2 == 0) fx.push_back({FX_SMOKE, air, air, 0, 0.8f, rgb(190, 186, 178), 5, Vec2(0, -6)});
            continue;
        }
        std::vector<Ref> hit;
        forEachNearMask(m.pos, radius + HQ_TILES * TILE, enemyMask(m.owner), [&](Entity& e) {
            if (e.alive && e.kind != EK_RESOURCE && enemies(m.owner, e.owner) && distToEntity(m.pos, e) <= radius) hit.push_back(refOf(e));
        });
        for (Ref r : hit) if (Entity* e = get(r)) {
            const float falloff = 1.0f - 0.6f * clampf(distToEntity(m.pos, *e) / radius, 0.0f, 1.0f);
            applyDamage(*e, HQ_MISSILE_DAMAGE * falloff, m.owner, NOREF, nullptr);
        }
        fx.push_back({FX_EXPLODE, m.pos, m.pos, 0, 0.7f, rgb(255, 170, 70), radius * 0.45f});
        fx.push_back({FX_RING, m.pos, m.pos, 0, 0.4f, rgb(255, 224, 160), radius});
        fx.push_back({FX_SMOKE, m.pos, m.pos, 0, 2.2f, rgb(60, 56, 50), 14, Vec2(0, -18)});
        emit(EV_SOUND, -1, SND_EXPLODE_M, m.pos);
    }
    hqMissiles.erase(std::remove_if(hqMissiles.begin(), hqMissiles.end(), [](const HqMissile& m) { return m.t >= m.dur; }), hqMissiles.end());
}

// ---------------------------------------------------------------- production
// Infantry and the army's ordinary Jeep (never the Phantom): what a Command Center turns out beside its own dozers.
static bool hqSideLine(int unitType) {
    if (unitType < 0 || unitType >= U_COUNT) return false;
    return UNITS[unitType].builtBy == BR_BARRACKS || unitType == U_C_JEEP || unitType == U_K_JEEP;
}
bool Sim::trainsHere(const Entity& b, int unitType) const {
    if (!b.isBuilding() || unitType < 0 || unitType >= U_COUNT) return false;
    return UNITS[unitType].builtBy == b.bt().role || (isHq(b) && hqSideLine(unitType));
}
int Sim::trainCost(const Entity& b, int unitType) const {
    if (unitType < 0 || unitType >= U_COUNT) return 0;
    const int cost = UNITS[unitType].cost;
    return b.isBuilding() && isHq(b) && hqSideLine(unitType) ? (int)std::lround(cost * HQ_PRICE_MUL) : cost;
}
bool Sim::hqHolds(const Entity& b, int unitType) const { return hqSealed(b) && hqSideLine(unitType); }

float Sim::trainRate(const Entity& b, int unitType) const {
    if (unitType < 0 || unitType >= U_COUNT) return 0;
    const UnitType& ut = UNITS[unitType];
    const Player& pl = players[b.owner];
    const float power = pl.lowPower() ? 0.5f : 1.0f;
    float rate = power;
    if (b.bt().role == BR_BARRACKS) rate = BARRACKS_SPEED;   // Barracks infantry production is always three times the base speed, even on low power
    else if (isHq(b) && hqSideLine(unitType)) rate = ut.builtBy == BR_BARRACKS ? BARRACKS_SPEED * HQ_SPEED_SHARE : power * HQ_SPEED_SHARE;
    return rate * pl.buildMul() / ut.buildTime;
}
