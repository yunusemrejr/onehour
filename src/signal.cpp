#include "sim.h"

void signalSites(Vec2 (&out)[4]) {
    // A quarter turn about the map centre at each step. Use the open
    // shoulders of the ring road so the sites remain dry if a bridge falls.
    constexpr int x[] = {214, 252, 169, 131};
    constexpr int y[] = {131, 214, 252, 169};
    for (int i = 0; i < 4; i++) out[i] = tileCenter(x[i], y[i]);
}

void Sim::startSignal() {
    signal = {};
    signal.enabled = signal.warming = true;
    signalSites(signal.sites);
    // Select the opening site without changing the simulation's random stream.
    Rng rotation(rng.s ^ 0x29D5BBF5D4D7D5CFull);
    signal.active = signal.firstSite = rotation.range(0, 3);
    signal.remaining = SIGNAL_WARMUP;
}

bool Sim::signalFighter(const Entity& e) const {
    if (!e.alive || !e.isUnit() || e.owner < 0 || e.owner >= numPlayers ||
        !players[e.owner].alive || e.carrier.valid() || e.fall > 0) return false;
    const UnitType& u = e.ut();
    return u.role == UR_COMBAT && u.kind != UK_AIR && !u.naval &&
           u.weapon >= 0 && !u.temp && u.stealth == ST_NONE;
}

void Sim::updateSignal() {
    // Tick counts avoid drift in the score and give each site exactly one
    // full period. The grid was rebuilt just before the sample.
    constexpr u32 warm = SIGNAL_WARMUP * SIM_HZ;
    constexpr u32 period = SIGNAL_PERIOD * SIM_HZ;
    if (tick <= warm) {
        signal.remaining = int((warm - tick + SIM_HZ - 1) / SIM_HZ);
        return;
    }
    const u32 elapsed = tick - warm - 1;
    signal.warming = false;
    signal.active = (signal.firstSite + int((elapsed / period) % 4)) % 4;
    signal.remaining = SIGNAL_PERIOD - int((elapsed % period) / SIM_HZ);

    const Vec2 site = signal.sites[signal.active];
    int holder = -1;
    const u8 armies = u8((1u << (numPlayers + 1)) - 2u);
    forEachNearMask(site, SIGNAL_RADIUS, armies, [&](const Entity& e) {
        if (holder == -2 || !signalFighter(e) ||
            dist2(e.pos, site) > SIGNAL_RADIUS * SIGNAL_RADIUS ||
            !g_map.passable(tileOf(e.pos.x), tileOf(e.pos.y))) return;
        const int team = players[e.owner].team;
        if (team < 0 || team >= MAX_PLAYERS) return;
        holder = (holder == -1 || holder == team) ? team : -2;
    });
    signal.holder = holder;
    if (holder < 0 || ++signal.heldTicks[holder] < SIM_HZ) return;
    signal.heldTicks[holder] = 0;
    if (++signal.score[holder] == SIGNAL_GOAL) {
        winnerTeam = holder;
        gameOver = true;
    }
}
