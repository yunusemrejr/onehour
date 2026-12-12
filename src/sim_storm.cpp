// Storm Island's permanent command post and independently replenished patrol.
#include "sim.h"
#include <cmath>

namespace {
constexpr int GUARD_COUNT = 12;
constexpr float REPLACEMENT_DELAY = 45.0f;
int guardType(int slot) {
    if (slot < 5) return U_K_SNIPER;
    if (slot < 7) return U_K_DIVER;
    if (slot < 9) return U_K_AIR;
    return U_K_PATROL;
}
}

void Sim::initStormIsland() {
    stormCore = NOREF;
    stormGuardOwner = -1;
    stormCaptured = false;
    stormPatrolAt = 0;
    for (int i = 0; i < GUARD_COUNT; ++i) {
        stormGuards[i] = NOREF;
        stormReplacementAt[i] = 0;
    }
    stormCore = placeBuilding(B_STORM_CORE, -1, (int)STORM_ISLE_X - 1, (int)STORM_ISLE_Y - 1, true);
    if (Entity* core = get(stormCore)) {
        core->constructed = true;
        core->progress = 1.0f;
        core->hp = core->maxHp;
    }
    updateStormIsland();
}

void Sim::updateStormIsland() {
    Entity* core = get(stormCore);
    if (!core || !core->alive || stormCaptured) return;
    const int owner = core->owner >= 0 && core->owner < numPlayers ? core->owner : RIOT_PLAYER;
    if (owner != RIOT_PLAYER) stormCaptured = true;
    if (owner != stormGuardOwner) {
        // Taking the command post transfers any surviving garrison. Its
        // autonomous replacement system stops permanently on first capture.
        for (Ref ref : stormGuards) if (Entity* u = get(ref)) {
            if (u->owner != stormGuardOwner) continue; // converted guards no longer belong to the post
            u->owner = owner;
            cmdStop({ref});
            u->attacker = u->engaged = u->targetEnt = NOREF;
            for (float& detection : u->detUntil) detection = 0;
        }
        stormGuardOwner = owner;
    }
    if (stormCaptured) return;
    const Vec2 center(STORM_ISLE_X * TILE, STORM_ISLE_Y * TILE);
    for (int i = 0; i < GUARD_COUNT; ++i) {
        Entity* existing = get(stormGuards[i]);
        if (existing && existing->owner == owner) continue;
        if (existing) { stormGuards[i] = NOREF; stormReplacementAt[i] = time + REPLACEMENT_DELAY; }
        if (stormGuards[i].valid()) { stormGuards[i] = NOREF; stormReplacementAt[i] = time + REPLACEMENT_DELAY; }
        if (time < stormReplacementAt[i]) continue;
        const float angle = i * 6.2831853f / GUARD_COUNT;
        const float radius = (i >= 9 ? 24.0f : (i >= 7 ? 11.0f : (i >= 5 ? 25.0f : 10.0f))) * TILE;
        Vec2 at = center + Vec2(std::cos(angle), std::sin(angle)) * radius;
        Ref guard = spawnUnit(guardType(i), owner, at);
        stormGuards[i] = guard;
        if (Entity* u = get(guard)) {
            u->guardPos = u->pos;
            u->zone = (i >= 5 && i < 7) || i >= 9 ? u->pos : center;
            u->zoneR = 14.0f * TILE;
            u->order = O_GUARDAREA;
        }
    }
    // The divers sweep the water off the western coast and only redirect
    // while idle, leaving an engagement alone until it has finished.
    if (time >= stormPatrolAt) {
        stormPatrolAt = time + 8.0f;
        for (int i = 5; i < 7; ++i) if (Entity* u = get(stormGuards[i])) {
            if (u->owner != owner) continue;
            if (u->order != O_IDLE && u->order != O_GUARDAREA && u->order != O_GUARDPOS) continue;
            const float phase = time * 0.12f + i * 3.14159f;
            Vec2 point((STORM_ISLE_X - 25.0f) * TILE,
                       (STORM_ISLE_Y + 7.0f * std::sin(phase)) * TILE);
            point = g_map.nearestWater(point, 8, true, g_map.oceanComp);
            cmdMove({stormGuards[i]}, point, false);
        }
    }
}
