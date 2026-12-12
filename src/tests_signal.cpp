#include "ai.h"

namespace {
bool check(bool ok, const char* reason) {
    if (!ok) fprintf(stderr, "signaltest: %s\n", reason);
    return ok;
}

const Faction factions[MAX_ARMIES] = {F_CYBER, F_CLANKER, F_CYBER, F_CLANKER};
const bool human[MAX_ARMIES] = {};
const bool computer[MAX_ARMIES] = {true, true, true, true};
const int teams[MAX_ARMIES] = {0, 0, 2, 2};
const int levels[MAX_ARMIES] = {1, 1, 1, 1};

void runSteps(int ticks) {
    for (int i = 0; i < ticks; i++) {
        g_sim.step();
        g_sim.events.clear();
    }
}

Ref station(int type, int owner, Vec2 at) {
    const Ref r = g_sim.spawnUnit(type, owner, at);
    Entity& e = *g_sim.get(r);
    // Keep the isolated scoring fixtures from fighting one another.
    e.disabledUntil = g_sim.time + 1000;
    return r;
}

bool signalRules() {
    Sim& s = g_sim;
    Vec2 route[4];
    signalSites(route);
    int seeded = -1;
    for (int i = 0; i < MAP_LAYOUT_COUNT; i++) {
        s.init(MAX_ARMIES, factions, human, levels, teams, 315, MapLayout(i), 0);
        const u64 rngBefore = s.rng.s;
        s.startSignal();
        if (!check(s.rng.s == rngBefore, "starting the mode consumed the combat random stream")) return false;
        const auto& signal = s.signal;
        if (seeded < 0) seeded = signal.active;
        if (!check(signal.enabled && signal.warming && signal.remaining == SIGNAL_WARMUP &&
                   signal.active == seeded && signal.holder == -1, "warmup or seeded opening site changed")) return false;
        for (int j = 0; j < 4; j++) {
            const Vec2 p = signal.sites[j];
            const Vec2 q = signal.sites[(j + 1) % 4];
            const int x = tileOf(p.x), y = tileOf(p.y);
            if (!check(dist2(route[j], p) == 0 && WORLD_W - p.y == q.x && p.x == q.y,
                       "the four setup positions must rotate a quarter turn")) return false;
            if (!check(g_map.passable(x, y) && g_map.tile(x, y) == T_ROAD && mainIslandInland(x, y) > 0,
                       "a relay is no longer a dry mainland road")) return false;
            for (int k = 0; k < s.numPlayers; k++) {
                const Vec2 from = g_map.nearestFree(s.players[k].basePos, 8);
                if (!check(g_map.sameGround(from, p), "a starting base has no route to a relay")) return false;
            }
        }
    }

    auto& signal = s.signal;
    const Vec2 site = signal.sites[signal.active];
    s.tick = SIGNAL_WARMUP * SIM_HZ - 1;
    s.time = s.tick * SIM_DT;
    const Ref first = station(U_C_INF1, 0, site);
    const Ref ally = station(U_K_INF1, 1, site + Vec2(TILE, 0));
    station(U_C_SNIPER, 2, site - Vec2(TILE, 0));
    station(U_C_JET, 2, site);
    station(U_C_DOZER, 2, site + Vec2(0, TILE));
    const Ref carrier = station(U_C_CARGO, 2, site);
    const Ref carried = station(U_C_INF1, 2, site);
    s.get(carried)->carrier = carrier;
    const Ref dropping = station(U_C_INF1, 2, site);
    s.get(dropping)->fall = 10;
    s.get(dropping)->dropFrom = s.get(dropping)->dropTo = site;
    runSteps(1);
    if (!check(signal.warming && signal.score[0] == 0 && signal.holder == -1, "warmup awarded time")) return false;
    runSteps(SIM_HZ - 1);
    if (!check(!signal.warming && signal.holder == 0 && signal.score[0] == 0,
               "an ineligible unit contested or allied fighters accelerated the clock")) return false;
    runSteps(1);
    if (!check(signal.score[0] == 1 && signal.score[2] == 0, "one second of shared control awarded the wrong score")) return false;

    const Ref enemy = station(U_C_TANK, 2, site);
    runSteps(SIM_HZ);
    if (!check(signal.holder == -2 && signal.score[0] == 1 && signal.score[2] == 0,
               "a disputed relay awarded time")) return false;
    s.destroy(*s.get(enemy), false);
    runSteps(SIM_HZ / 2);
    const Ref interruption = station(U_C_INF1, 2, site);
    runSteps(1);
    s.destroy(*s.get(interruption), false);
    runSteps(SIM_HZ / 2);
    if (!check(signal.score[0] == 2, "fractional control was lost when a contest interrupted it")) return false;

    s.tick = (SIGNAL_WARMUP + SIGNAL_PERIOD) * SIM_HZ;
    s.time = s.tick * SIM_DT;
    runSteps(1);
    if (!check(signal.active == (seeded + 1) % 4 && signal.holder == -1 &&
               signal.remaining == SIGNAL_PERIOD && signal.score[0] == 2, "rotation kept scoring at the old relay")) return false;
    const Vec2 newSite = signal.sites[signal.active];
    s.get(first)->pos = s.get(ally)->pos = newSite;
    signal.score[0] = SIGNAL_GOAL - 1;
    s.fx.clear();
    s.fx.push_back({FX_SMOKE, newSite, {}, 0, 2});
    runSteps(SIM_HZ);
    if (!check(s.gameOver && s.winnerTeam == 0 && signal.score[0] == SIGNAL_GOAL, "target score did not end the match")) return false;
    if (!check(!s.fx.empty() && std::abs(s.fx.front().t - 1.f) < 0.0001f,
               "winning tick froze the world before completing the step")) return false;
    runSteps(SIM_HZ);
    if (!check(signal.score[0] == SIGNAL_GOAL, "the score kept running after the match ended")) return false;

    int foes[MAX_ARMIES] = {0, 1};
    s.init(2, factions, human, levels, foes, 315);
    if (!check(!s.signal.enabled && s.signal.score[0] == 0, "a classic match inherited Signal Run data")) return false;
    s.startSignal();
    for (auto& e : s.ents) if (e.alive && e.owner == 1) s.destroy(e, false);
    runSteps(SIM_HZ);
    return check(s.gameOver && s.winnerTeam == 0, "army elimination did not still end the match");
}

bool signalSquadRecovery() {
    Sim& s = g_sim;
    const int sides[MAX_ARMIES] = {0, 1};
    s.init(2, factions, computer, levels, sides, 523);
    s.startSignal();
    g_ai.init(523);
    const auto& run = s.signal;
    const Vec2 post = run.sites[run.active];
    const Vec2 island = g_map.nearestFree(Vec2(SEA_ISLE_X * TILE, WORLD_H * 0.5f), 20);
    if (!check(g_map.passable(tileOf(island.x), tileOf(island.y)) && !g_map.sameGround(island, post),
               "the disconnected-squad fixture needs two separate ground regions")) return false;
    const Ref stranded = s.spawnUnit(U_C_TANK, 0, island);
    const Vec2 home = g_map.nearestFree(s.players[0].basePos, 8);
    const Ref a = s.spawnUnit(U_C_TANK, 0, home);
    const Ref b = s.spawnUnit(U_C_TANK, 0, home);
    const Ref c = s.spawnUnit(U_C_TANK, 0, home);
    AiPlayer& commander = g_ai.ais[0];
    commander.signalSquad = {stranded};
    s.cmdGuardArea({stranded}, post, SIGNAL_RADIUS);
    auto think = [&]() {
        s.time += 4;
        commander.nextThink = 0;
        commander.think();
    };
    think();
    if (!check(!commander.signalSquad.empty() && !commander.onSignalDuty(stranded) && s.get(stranded)->zoneR == 0,
               "an unreachable squad member blocked a replacement")) return false;

    // A contaminated relay can become unusable across the entire scoring circle.
    s.fallouts.push_back({post, 12 * TILE, 0, 0});
    think();
    if (!check(commander.signalSquad.empty(), "the commander kept a reserved squad for a fully irradiated relay")) return false;
    s.fallouts.clear();

    s.signal.warming = false;
    s.signal.remaining = 10;
    s.signal.holder = 0;
    commander.signalStageFor = run.active;
    commander.signalSquad = {a, b, c};
    s.cmdGuardArea({a, b, c}, run.sites[(run.active + 1) % 4], SIGNAL_RADIUS);
    think();
    if (!check(commander.signalStageFor == -1 && commander.signalSquad.size() == 1,
               "holding did not clear staging or rebalance the detachment")) return false;
    const Entity* sent = s.get(commander.signalSquad.front());
    return check(sent && dist2(sent->zone, post) < TILE * TILE, "the assigned fighter stayed committed to the next relay");
}

bool signalAi() {
    constexpr int captureWindow = 9 * 60 * SIM_HZ;
    const int sides[MAX_ARMIES] = {0, 1, 0, 1};
    const int settings[MAP_LAYOUT_COUNT][MAX_ARMIES] = {{1, 1}, {1, 2, 2, 1}, {0, 1}};
    for (int i = 0; i < MAP_LAYOUT_COUNT; i++) {
        const int seats = i == MAP_CROSSROADS ? 4 : 2;
        const u64 seed = 7453 + i * 117;
        g_sim.init(seats, factions, computer, settings[i], sides, seed, MapLayout(i));
        g_sim.startSignal();
        g_ai.init(seed);
        int visits = 0;
        int pointSites = 0;
        int lastTotal = 0;
        for (int k = 0; k < captureWindow && !g_sim.gameOver; k++) {
            g_sim.step();
            g_ai.update();
            g_sim.events.clear();
            const SignalRun& signal = g_sim.signal;
            const int total = signal.score[0] + signal.score[1];
            if (total > lastTotal) pointSites |= 1 << signal.active;
            lastTotal = total;
            if (k % SIM_HZ != 0 || signal.warming) continue;
            for (int p = 0; p < seats; p++) for (Ref r : g_ai.ais[p].signalSquad) {
                const Entity* u = g_sim.get(r);
                if (u && g_sim.signalFighter(*u) && dist2(u->pos, signal.sites[signal.active]) <= SIGNAL_RADIUS * SIGNAL_RADIUS)
                    visits |= 1 << g_sim.players[p].team;
            }
        }
        const auto& signal = g_sim.signal;
        printf("signaltest layout %d: %d–%d at %.0fs, teams visiting %x, scoring sites %x\n",
               i, signal.score[0], signal.score[1], g_sim.time, visits, pointSites);
        if (!check((pointSites & (pointSites - 1)) != 0, "the AI failed to score on a second relay")) return false;
        if (!check(visits == 3, "one side never brought an assigned fighter to a live relay")) return false;
    }
    return true;
}

bool signalLearning() {
    const int sides[MAX_ARMIES] = {0, 1};
    g_sim.init(2, factions, computer, levels, sides, 314);
    g_sim.startSignal();
    g_ai.init(314);
    unsigned char before[sizeof(Brain)];
    std::memcpy(before, &g_brain, sizeof before);
    AiPlayer& commander = g_ai.ais[0];
    Player& pl = g_sim.players[0];
    pl.unitOutcomes.push_back({U_C_INF1, 500, {1, 0, 0}});
    commander.learnOutcomes();
    pl.waveCredit = 1500;
    commander.waveValue = 1200;
    commander.waveHasSample = true;
    commander.endWave(1000);
    commander.obsN = 1;
    commander.obsFirstHit = 100;
    g_sim.time = 420;
    g_ai.left();
    g_ai.finish(0);
    return check(std::memcmp(before, &g_brain, sizeof before) == 0,
                 "Signal Run changed learned data used by classic skirmish");
}
}

bool signalTest() {
    if (!signalRules() || !signalLearning() || !signalSquadRecovery() || !signalAi()) return false;
    puts("signaltest: pass");
    return true;
}
