// Storm Island: an indestructible Storm Core, four production bases and their garrison.
// Capturing the core transfers every island structure and island-spawned unit to the capturer;
// the four bases then produce continuously for that army (and its faction's full roster, including
// snipers and special infantry) until someone else captures the core or the army is defeated.
#include "sim.h"
#include <cmath>

namespace {
constexpr int GUARD_COUNT = 12;

int guardType(int slot) {
    if (slot < 5) return U_K_SNIPER;
    if (slot < 7) return U_K_DIVER;
    if (slot < 9) return U_K_AIR;
    return U_K_PATROL;
}

int baseTypeForSlot(int slot) {
    switch (slot) {
    case 0: return B_STORM_BARRACKS;
    case 1: return B_STORM_FACTORY;
    case 2: return B_STORM_AIRBASE;
    default: return B_STORM_HARBOR;
    }
}

int stormUnitForSlot(int slot, Faction fac, int cycle) {
    const bool cy = fac == F_CYBER;
    // Infantry: snipers and the army's special infantry (elites and Special Agent Q), plus heavy troops/medics.
    static const int infC[] = { U_C_SNIPER, U_C_ELITE, U_C_AGENT, U_C_INF3, U_C_MEDIC };
    static const int infK[] = { U_K_SNIPER, U_K_ELITE, U_K_AGENT, U_K_INF3, U_K_MEDIC };
    // Vehicles: main tanks, support vehicles and super-heavy walkers.
    static const int vehC[] = { U_C_TANK, U_C_VOLT, U_C_TITAN, U_C_JEEP, U_C_RAIL };
    static const int vehK[] = { U_K_TANK, U_K_GATLING, U_K_TITAN, U_K_JEEP, U_K_MLRS };
    // Aircraft: helicopters and gunships first, then fixed-wing fighters and jets.
    static const int airC[] = { U_C_HELI, U_C_AIR, U_C_JET, U_C_FIGHTER };
    static const int airK[] = { U_K_AIR, U_K_JET, U_K_FIGHTER };
    // Ships: patrol boats, destroyers and cruisers.
    static const int seaC[] = { U_C_PATROL, U_C_DESTROYER, U_C_CRUISER };
    static const int seaK[] = { U_K_PATROL, U_K_DESTROYER, U_K_CRUISER };
    auto pick = [&](const int* a, int n) { return a[(cycle % n + n) % n]; };
    switch (slot) {
    case 0: return cy ? pick(infC, (int)(sizeof(infC) / sizeof(infC[0]))) : pick(infK, (int)(sizeof(infK) / sizeof(infK[0])));
    case 1: return cy ? pick(vehC, (int)(sizeof(vehC) / sizeof(vehC[0]))) : pick(vehK, (int)(sizeof(vehK) / sizeof(vehK[0])));
    case 2: return cy ? pick(airC, (int)(sizeof(airC) / sizeof(airC[0]))) : pick(airK, (int)(sizeof(airK) / sizeof(airK[0])));
    default: return cy ? pick(seaC, (int)(sizeof(seaC) / sizeof(seaC[0]))) : pick(seaK, (int)(sizeof(seaK) / sizeof(seaK[0])));
    }
}

constexpr float stormInterval(int slot) {
    switch (slot) {
    case 0: return 12.0f;   // infantry base
    case 1: return 16.0f;   // vehicle factory
    case 2: return 18.0f;   // airbase
    default: return 18.0f;  // harbor
    }
}

void islandGuardOrder(Sim& S, Entity& u, Vec2 center, bool naval) {
    u.order = O_GUARDAREA; u.postOrder = O_IDLE;
    u.targetEnt = NOREF; u.engaged = NOREF; u.engaged2 = NOREF; u.forceTarget = NOREF;
    u.attacker = NOREF; u.unloading = false; if (u.isAir()) u.alt = 1.0f;
    u.path.clear(); u.pathIdx = 0; u.repathTimer = 0; u.stuckTimer = 0; u.actionTimer = 0;
    u.guardPos = u.pos;
    u.zone = naval ? u.pos : center;
    u.zoneR = 18.0f * TILE;
    for (float& d : u.detUntil) d = 0;
}
}

void Sim::initStormIsland() {
    stormCore = NOREF;
    stormOwner = -2;
    stormPatrolAt = 0;
    for (int i = 0; i < GUARD_COUNT; ++i) stormGuards[i] = NOREF;
    for (int i = 0; i < STORM_BASE_SLOTS; ++i) {
        stormBases[i] = NOREF;
        stormProduceIndex[i] = 0;
        stormProduceAt[i] = time + 2.0f + i * 3.0f;
    }
    stormCore = placeBuilding(B_STORM_CORE, -1, STORM_CORE_TX, STORM_CORE_TY, true);
    if (Entity* core = get(stormCore)) {
        core->constructed = true; core->progress = 1.0f; core->hp = core->maxHp;
    }
    static const int BX[STORM_BASE_SLOTS] = { STORM_BARRACKS_TX, STORM_FACTORY_TX, STORM_AIRBASE_TX, STORM_HARBOR_TX };
    static const int BY[STORM_BASE_SLOTS] = { STORM_BARRACKS_TY, STORM_FACTORY_TY, STORM_AIRBASE_TY, STORM_HARBOR_TY };
    for (int i = 0; i < STORM_BASE_SLOTS; ++i) {
        stormBases[i] = placeBuilding(baseTypeForSlot(i), -1, BX[i], BY[i], true);
        if (Entity* b = get(stormBases[i])) {
            b->constructed = true; b->progress = 1.0f; b->hp = b->maxHp;
        }
    }
    // The initial neutral garrison: snipers and heavy infantry ashore, divers and patrol boats at sea, gunships overhead.
    const Vec2 center(STORM_ISLE_X * TILE, STORM_ISLE_Y * TILE);
    for (int i = 0; i < GUARD_COUNT; ++i) {
        const float angle = i * 6.2831853f / GUARD_COUNT;
        const float radius = (i >= 9 ? 24.0f : (i >= 7 ? 11.0f : (i >= 5 ? 25.0f : 10.0f))) * TILE;
        Ref guard = spawnUnit(guardType(i), RIOT_PLAYER, center + Vec2(std::cos(angle), std::sin(angle)) * radius);
        stormGuards[i] = guard;
        if (Entity* u = get(guard)) {
            u->stormUnit = true;
            islandGuardOrder(*this, *u, center, u->ut().naval);
        }
    }
    updateStormIsland();
}

void Sim::updateStormIsland() {
    Entity* core = get(stormCore);
    if (!core || !core->alive) return;
    int want = core->owner;
    if (want < 0 || want >= numPlayers) want = -1;
    // The capturing army has been defeated (or surrendered): the island reverts to neutral and resumes producing hostile guards.
    if (want >= 0 && (!players[want].alive || gameOver)) {
        core->owner = -1;
        want = -1;
    }
    const Vec2 center = core->pos;
    if (want != stormOwner) {
        stormOwner = want;
        const int unitOwner = want >= 0 ? want : RIOT_PLAYER;
        for (int i = 0; i < STORM_BASE_SLOTS; ++i) {
            Entity* b = get(stormBases[i]);
            if (!b) continue;
            b->owner = want;
            b->attacker = NOREF; b->lastDamaged = -100; b->disabledUntil = -1;
            for (float& d : b->detUntil) d = 0;
        }
        // Every island-spawned unit (initial garrison, reinforcements and all previously produced units) changes hands together.
        for (auto& u : ents) {
            if (!u.alive || !u.isUnit() || !u.stormUnit) continue;
            u.owner = unitOwner;
            islandGuardOrder(*this, u, center, u.ut().naval);
        }
        if (want >= 0) emit(EV_MSG, want, SND_BUILD_DONE, center, "Storm Island captured: all four bases now produce for us");
        else {
            // Tell every army that the island is hostile again (a defeated capturer's core reverted to neutral).
            for (int p = 0; p < numPlayers; ++p) emit(EV_MSG, p, SND_NONE, center, "Storm Island is neutral again: its bases produce hostile guards");
        }
    }
    const int unitOwner = want >= 0 ? want : RIOT_PLAYER;
    const Faction fac = want >= 0 ? players[want].faction : F_CLANKER;
    for (int i = 0; i < STORM_BASE_SLOTS; ++i) {
        Entity* b = get(stormBases[i]);
        if (!b || !b->alive) continue;
        if (time < stormProduceAt[i]) continue;
        const int type = stormUnitForSlot(i, fac, stormProduceIndex[i]);
        Vec2 at = b->pos;
        if (i == 0 || i == 1) at = unitExit(*b);
        else if (i == 2) at = b->pos + Vec2(0, -b->bt().h * TILE * 0.5f - 36.0f);
        Ref r = spawnUnit(type, unitOwner, at);
        if (Entity* u = get(r)) {
            u->stormUnit = true;
            islandGuardOrder(*this, *u, center, u->ut().naval);
        }
        stormProduceIndex[i]++;
        stormProduceAt[i] = time + stormInterval(i);
    }
}
