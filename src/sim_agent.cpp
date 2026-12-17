#include "sim.h"

// ------------------------------------------------------------ Special Agent Q
// Trained by a Command Center without limit. Stealth class ST_AGENT: nothing "sees" an agent, every detector merely has a small chance each second
// to notice one that is close (agentNotice, rolled from updateDetection), so a lone agent mostly goes unseen and a find lasts only AGENT_LINGER s.
// It crosses walls, rock and trees and swims (PM_CLIMB, like the Phantom Jeep), captures structures and ships, plants TNT, and shoots with a
// silenced rifle or a heavy machine gun, whichever the target needs. It can never capture a Command Center, a tech structure, a wall or a
// Bunker from Hell: those it can only shoot and blow up.

bool Sim::agentMayTake(int player, const Entity& b) const {
    if (!b.isBuilding()) return false;
    const BuildRole r = b.bt().role;
    if (r == BR_HQ || r == BR_TECH || r == BR_WALL || r == BR_FWALL || r == BR_BUNKER || r == BR_STORM_BASE) return false;   // (BR_BUNKER covers the Bunker from Hell)
    return spyMayTake(player, b);
}

bool Sim::agentMayBoard(const Entity& e, const Entity& t) const {
    if (!agentUnit(e) || !t.alive || !t.isUnit() || !t.ut().naval || t.carrier.valid() || t.fall > 0 || t.ut().temp) return false;
    if (ghostType(t.type) || t.owner < 0 || !enemies(e.owner, t.owner)) return false;
    return !hiddenSub(t, e.owner) && visibleTo(t, e.owner);
}

// The rifle reaches furthest and is for soldiers far off (and for lone soldiers it can drop in one shot); everything else, and anything close, gets the machine gun.
int Sim::agentWeapon(const Entity& e, const Entity& t, float dTiles) const {
    (void)e;
    if (t.isAir() || t.isBuilding() || t.armor() != AR_INF) return W_AGENT_HMG;
    if (dTiles > WEAPONS[W_AGENT_HMG].range - 0.3f) return W_AGENT_RIFLE;
    return (t.hp <= WEAPONS[W_AGENT_RIFLE].dmg + 15.0f && dTiles > AGENT_RIFLE_FROM - 2.5f) ? W_AGENT_RIFLE : W_AGENT_HMG;
}

void Sim::updateAgent(Entity& e) {
    if (e.tntLeft >= AGENT_TNT_MAX) e.tntNext = 0;
    else if (e.tntNext <= 0) e.tntNext = time + AGENT_TNT_RECHARGE;
    else if (time >= e.tntNext) { e.tntLeft++; e.tntNext = e.tntLeft < AGENT_TNT_MAX ? time + AGENT_TNT_RECHARGE : 0; }
}

// O_CAPTURE aimed at a ship: swim up to it, work (longer for a dearer ship), and it changes sides with whoever is aboard.
void Sim::boardRun(Entity& e) {
    Entity* s = get(e.targetEnt);
    if (!s || !agentMayBoard(e, *s)) {
        e.order = O_IDLE; e.targetEnt = NOREF; e.guardPos = e.pos; e.path.clear(); e.pathIdx = 0; e.actionTimer = 0;
        return;
    }
    if (distToEntity(e.pos, *s) <= TILE * 1.3f) {
        e.path.clear(); e.pathIdx = 0;
        e.angle = e.turret = std::atan2(s->pos.y - e.pos.y, s->pos.x - e.pos.x);
        e.actionTimer += SIM_DT;
        if (tick % 6 == 0) fx.push_back({FX_SPARK, s->pos + Vec2(rng.f(-s->radius(), s->radius()), rng.f(-s->radius(), s->radius())) * 0.6f, Vec2(), 0, 0.25f, players[e.owner].faction == F_CYBER ? rgb(120, 236, 255) : rgb(255, 214, 120), 3});
        if (e.actionTimer >= AGENT_BOARD_TIME + AGENT_BOARD_PER_K * (float)s->ut().cost / 1000.0f) {
            convertUnit(*s, e.owner, &e);
            e.order = O_IDLE; e.targetEnt = NOREF; e.actionTimer = 0; e.guardPos = e.pos;
        }
        return;
    }
    e.actionTimer = 0;
    if (e.pathIdx >= e.path.size() || (e.repathTimer <= 0 && dist(e.path.back(), s->pos) > 2.0f * TILE)) requestPath(e, s->pos);
    moveAlong(e, e.ut().speed);
}

// One detector's roll against one agent, once per detection pass (SIM_DT * 2 apart). 'range' is the detector's usual reach in tiles, 'kind' how good
// that kind of detector is at it (a sniper's scope 1, a helicopter 0.75, a wall or a turret a good deal less) with its sweep cadence folded in.
bool Sim::agentNotice(const Entity& d, Entity& a, float range, float kind) {
    const float reach = range * TILE * AGENT_RANGE_SHARE;
    const float dd = dist(d.pos, a.pos);
    if (dd > reach) return false;
    float p = AGENT_NOTICE_RATE * kind * (1.0f - (1.0f - AGENT_EDGE_CHANCE) * dd / reach) * 2.0f * SIM_DT;
    if (time - a.agentShotAt < AGENT_SHOT_WINDOW) p *= AGENT_SHOT_MUL;
    else if (a.order == O_IDLE) p *= AGENT_STILL_MUL;
    if (rng.f(0.0f, 1.0f) >= p) return false;
    for (int q = 0; q < numPlayers; q++)
        if (q == d.owner || players[q].team == players[d.owner].team) a.detUntil[q] = std::max(a.detUntil[q], time + AGENT_LINGER);
    return true;
}

// A satellite pass shows the map, never an agent: each one of an enemy of the army that flies it only has a small chance per second of being picked out.
void Sim::agentSatellite() {
    bool any = false;
    for (int q = 0; q < numPlayers; q++) if (players[q].alive && players[q].revealUntil > time) any = true;
    if (!any) return;
    const float p = AGENT_SAT_RATE * 2.0f * SIM_DT;
    for (Entity& a : ents) {
        if (!a.alive || !agentUnit(a) || a.carrier.valid() || a.owner < 0) continue;
        for (int q = 0; q < numPlayers; q++) {
            if (!players[q].alive || players[q].revealUntil <= time || !enemies(q, a.owner)) continue;
            if (rng.f(0.0f, 1.0f) >= p) continue;
            for (int t = 0; t < numPlayers; t++) if (players[t].team == players[q].team) a.detUntil[t] = std::max(a.detUntil[t], time + AGENT_LINGER);
        }
    }
}
