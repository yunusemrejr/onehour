#include "ai.h"
#include <chrono>
// Evaluation showed the learned wave gate loses to the plain heuristic (17-33 over 64 games) while the learned
// unit-choice model wins (31-21), so wave gating is opt-in: ONEHOUR_WAVEMODEL=1. ONEHOUR_ABLATE=u disables the unit model.
static int ablate() { static int v = -1; if (v < 0) { const char* e = getenv("ONEHOUR_ABLATE"); v = (e && e[0] == 'u') ? 2 : (getenv("ONEHOUR_WAVEMODEL") ? 0 : 1); } return v; }   // 1 = no wave model, 2 = no unit model
static bool aiDebug() { static int v = -1; if (v < 0) v = getenv("ONEHOUR_DEBUG") ? 1 : 0; return v == 1; }

AiManager g_ai;

// ---- combat estimate: the Lanchester square law over armour classes. A side is its total health, how that health splits across the
// armour classes, and the damage per second it deals to each class (weapon table: damage x armour multiplier x burst / cooldown, zero where
// the weapon cannot reach). A beats B by the ratio of (A's damage on B's armour mix x A's health) to (B's damage on A's mix x B's health).
struct Force {
    float hp = 0, hpBy[AR_COUNT] = {}, dps[AR_COUNT] = {};
    void add(const Entity& e, float weight) {
        int wi = e.weapon();
        if (wi < 0) return;
        const Weapon& w = WEAPONS[wi];
        float hp0 = e.hp, dmgMul = g_sim.players[e.owner].damageMul();
        if (e.isBuilding()) {
            if (!e.constructed || (g_sim.players[e.owner].lowPower() && e.bt().power < 0)) return;
            if (g_sim.players[e.owner].upg[UPG_RUGGED]) hp0 *= RUGGED_HP / RUGGED_ARMOR;   // plating halves the damage and adds half again to the health
        } else if (!e.isUnit() || e.ut().role != UR_COMBAT || e.fall > 0) return;
        hp += hp0 * weight; hpBy[e.armor()] += hp0 * weight;
        bool sniper = e.isUnit() && e.ut().sniper;
        for (int c = 0; c < AR_COUNT; c++) {
            if (c == AR_AIR ? !w.air : !w.ground) continue;
            if (sniper && c != AR_INF) continue;
            dps[c] += w.dmg * w.mult[c] * std::max(1, w.burst) / std::max(0.05f, w.cooldown) * (1.0f + 0.25f * w.splash) * dmgMul * weight;
        }
    }
    void addType(int type, float n, int owner) {   // n units of a type that does not exist yet
        const UnitType& u = UNITS[type];
        if (u.weapon < 0) return;
        const Weapon& w = WEAPONS[u.weapon];
        float dmgMul = g_sim.players[owner].damageMul();
        hp += u.hp * n; hpBy[u.armor] += u.hp * n;
        for (int c = 0; c < AR_COUNT; c++) {
            if (c == AR_AIR ? !w.air : !w.ground) continue;
            if (u.sniper && c != AR_INF) continue;
            dps[c] += w.dmg * w.mult[c] * std::max(1, w.burst) / std::max(0.05f, w.cooldown) * (1.0f + 0.25f * w.splash) * dmgMul * n;
        }
    }
    static float ratio(const Force& a, const Force& b) {   // > 1: a beats b
        if (a.hp <= 1.0f) return 0.0f;
        if (b.hp <= 1.0f) return 10.0f;
        float ad = 0, bd = 0;
        for (int c = 0; c < AR_COUNT; c++) { ad += b.hpBy[c] / b.hp * a.dps[c]; bd += a.hpBy[c] / a.hp * b.dps[c]; }
        if (bd <= 1e-3f) return 10.0f;
        if (ad <= 1e-3f) return 0.0f;
        return clampf((ad * a.hp) / (bd * b.hp), 0.02f, 10.0f);
    }
};

static float unitValue(const Entity& e) { return e.isUnit() ? UNITS[e.type].cost * (0.5f + 0.5f * e.hp / e.maxHp) : 0; }

// A move order for a big group goes out a slice at a time (GROUP_SLICE units now, the rest over the next thinks): Sim::cmdMove plans the routes of
// every unit it is given at once, and a whole army spread over the field - a wave sent on to its next objective, a base defended, reserves joining -
// cost up to a hundred milliseconds in one think late in a match (a hitch the player sees). The same work spread over a few thinks; a unit given
// another order in the meantime keeps that one, and a newer group order replaces a waiting one.
static const size_t GROUP_SLICE = 48;
void AiPlayer::groupMove(const std::vector<Ref>& units, Vec2 to, bool attack) {
    for (auto& pm : pendingMoves)   // (a newer order for any of these units replaces the one still waiting)
        pm.units.erase(std::remove_if(pm.units.begin(), pm.units.end(), [&](const Pending& u) { return std::find(units.begin(), units.end(), u.ref) != units.end(); }), pm.units.end());
    static const bool noSlice = getenv("ONEHOUR_NOSLICE") != nullptr;   // (measurements: the whole order at once, as before)
    if (units.size() <= GROUP_SLICE || noSlice) { g_sim.cmdMove(units, to, attack); return; }
    std::vector<Ref> now(units.begin(), units.begin() + GROUP_SLICE);
    g_sim.cmdMove(now, to, attack);
    PendingMove pm; pm.to = to; pm.attack = attack;
    for (size_t i = GROUP_SLICE; i < units.size(); i++) if (const Entity* e = g_sim.get(units[i])) pm.units.push_back({units[i], e->order, e->target, e->targetEnt});
    pendingMoves.push_back(pm);
}
void AiPlayer::flushMoves() {
    size_t budget = GROUP_SLICE;
    while (budget > 0 && !pendingMoves.empty()) {
        PendingMove& pm = pendingMoves.front();
        std::vector<Ref> go;
        size_t i = 0;
        for (; i < pm.units.size() && go.size() < budget; i++) {
            const Pending& u = pm.units[i];
            const Entity* e = g_sim.get(u.ref);
            if (e && e->owner == player && e->order == u.order && e->target.x == u.target.x && e->target.y == u.target.y && e->targetEnt == u.targetEnt) go.push_back(u.ref);   // (else: dead, turned by an enemy's Chosen, or given another order since)
        }
        pm.units.erase(pm.units.begin(), pm.units.begin() + i);
        if (!go.empty()) g_sim.cmdMove(go, pm.to, pm.attack);
        budget -= std::min(budget, go.size());
        if (pm.units.empty()) pendingMoves.erase(pendingMoves.begin());
    }
}

// Everything near p as the commander counts it: Sim::forEachNear leaves out whoever rides inside something (soldiers in a bunker or a jeep,
// vehicles in a cargo ship - they are not on the map), but the commander's estimates always counted them where their carrier stands, so its grid
// queries visit them through their carrier (and the riders of a rider)
template <class F> static void ridersOf(Entity& c, F& fn, int depth) {
    for (Ref r : c.passengers) if (Entity* q = g_sim.get(r)) { fn(*q); if (depth < 2 && !q->passengers.empty()) ridersOf(*q, fn, depth + 1); }
}
template <class F> static void forNear(Vec2 p, float r, F&& fn) {
    g_sim.forEachNear(p, r, [&](Entity& e) { fn(e); if (!e.passengers.empty()) ridersOf(e, fn, 0); });
}

// What chooseUnit weighs its candidates against, worked out once per think instead of once per production building (two scans of the whole
// map each, up to a dozen times a think in a big base): every think has its own number, and a cache made for another think is not used
static u64 g_thinkSeq = 0;
struct CompCache { u64 id = 0; Force A, B; };
static CompCache g_comp[MAX_PLAYERS];

// ONEHOUR_FEATOFF=bits: switch these pro features off for every computer army (headless balance runs: what does a feature do to the games?)
static int featOff() { static const int off = getenv("ONEHOUR_FEATOFF") ? atoi(getenv("ONEHOUR_FEATOFF")) : 0; return off; }
// how long after CHOSEN_OPEN a commander trains its first Chosen (ONEHOUR_CHOSENDELAY=s overrides it for every difficulty: evaluation)
static float chosenDelay(int difficulty) {
    static const float env = getenv("ONEHOUR_CHOSENDELAY") ? (float)atof(getenv("ONEHOUR_CHOSENDELAY")) : -1.0f;
    if (env >= 0) return env;
    return difficulty >= 3 ? 0.0f : (difficulty == 2 ? 120.0f : 300.0f);
}
static int featOff2() { static const int off = getenv("ONEHOUR_FEATOFF2") ? atoi(getenv("ONEHOUR_FEATOFF2")) : 0; return off; }
// F2_PHANTOM: the earliest match time a commander buys its Phantom Jeep (the later the difficulty, the sooner)
static float phantomDelay(int difficulty) {
    return difficulty >= 3 ? 180.0f : (difficulty == 2 ? 240.0f : (difficulty == 1 ? 360.0f : 600.0f));
}

const char* const TUNE_NAME[TU_COUNT] = { "thr", "first", "launch", "cap", "def", "walls", "reassess", "retreat", "reinforce", "guard", "harv", "counter", "punishThr", "punishRa" };
const float TUNE_HAND[TU_COUNT] = { 1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0.8f, 1.9f, 0.6f, 0.0f, 1.0f, 1.2f, 0.5f, 1.15f };
// trained by tools/tune.py cem: 5 generations of 12 candidates x 48 Brutal matches against the hand-set commander (13 numbers; harv kept)
float TUNE_TRAINED[TU_COUNT] = { 1.187f, 0.568f, -0.056f, 0.643f, 1.190f, 0.886f, 0.868f, 1.602f, 0.536f, 0.107f, 1.000f, 1.177f, 0.453f, 1.313f };
// Normal plays a slower economy (the spending engine at half strength), and the Brutal-trained numbers only broke even there: it has a table of its
// own, trained the same way at Normal (4 generations of 12 candidates x 48 matches, starting from the Brutal table)
float TUNE_TRAINED_N[TU_COUNT] = { 1.298f, 0.524f, 0.036f, 0.606f, 1.474f, 0.446f, 0.894f, 1.835f, 0.444f, 0.174f, 1.000f, 1.021f, 0.341f, 1.269f };
// F2_CAND (training only): the side being trained plays TUNE_CAND - today's trained numbers with ONEHOUR_TUNECAND's changes - while the other
// side keeps today's numbers (ONEHOUR_TUNE would change both). (A Hard table of its own was trained this way against the commander before the
// Chosen update: +0.17 on the training seeds, but 39-53 and 42-46 on held-out ones against 50-42 and 49-44 baselines - noise, not shipped)
float TUNE_CAND[TU_COUNT] = {};
// ONEHOUR_TUNE="thr=0.9,cap=1.2": the trainer's candidate replaces those trained numbers (headless runs only; read once)
static void readTuneEnv() {
    static bool done = false;
    if (done) return;
    done = true;
    for (int i = 0; i < TU_COUNT; i++) TUNE_CAND[i] = TUNE_TRAINED[i];
    if (const char* c = getenv("ONEHOUR_TUNECAND")) {
        std::string all(c); size_t at = 0;
        while (at < all.size()) {
            size_t end = all.find(',', at); if (end == std::string::npos) end = all.size();
            std::string kv = all.substr(at, end - at); at = end + 1;
            size_t eq = kv.find('=');
            if (eq == std::string::npos) continue;
            std::string k = kv.substr(0, eq); float v = (float)atof(kv.c_str() + eq + 1);
            for (int i = 0; i < TU_COUNT; i++) if (k == TUNE_NAME[i] && std::isfinite(v)) TUNE_CAND[i] = v;
        }
    }
    const char* e = getenv("ONEHOUR_TUNE");
    if (!e) return;
    std::string all(e);
    size_t at = 0;
    while (at < all.size()) {
        size_t end = all.find(',', at); if (end == std::string::npos) end = all.size();
        std::string kv = all.substr(at, end - at); at = end + 1;
        size_t eq = kv.find('=');
        if (eq == std::string::npos) continue;
        std::string k = kv.substr(0, eq); float v = (float)atof(kv.c_str() + eq + 1);
        for (int i = 0; i < TU_COUNT; i++) if (k == TUNE_NAME[i] && std::isfinite(v)) TUNE_TRAINED[i] = TUNE_TRAINED_N[i] = v;   // (a headless run plays one difficulty: the candidate stands for either table)
    }
}

int g_aiSalt = 0;   // (--variety: the same match replayed with only the commanders' own random choices changed)
void AiManager::init(u64 seed) {
    readTuneEnv();
    seed ^= (u64)g_aiSalt * 0x2545F4914F6CDD1Dull;
    for (int t = 0; t < MAX_PLAYERS; t++) focus[t] = -1;
    focusAt = 0;
    for (int p = 0; p < MAX_PLAYERS; p++) {
        bool ub = ais[p].useBrain;
        ais[p] = AiPlayer();
        ais[p].useBrain = ub;
        if (g_sim.players[p].active && g_sim.players[p].isAI) { ais[p].useBrain = brainEnabled[p]; ais[p].smart = smartEnabled[p]; ais[p].pro = proEnabled[p] && smartEnabled[p]; ais[p].brain = brainOverride[p] ? brainOverride[p] : &g_brain; ais[p].feat = featMask[p] & ~featOff(); ais[p].feat2 = featMask2[p] & ~featOff2(); ais[p].init(p, seed + p * 7919); }
    }
}
// ONEHOUR_AIPROF=ms: report any think() that takes longer than that, section by section (each mark names the section that just ended; a profiling
// aid that costs nothing when unset)
namespace {
// (the thread's own CPU time: on a busy machine the wall clock would also count the moments the OS gives the core to something else; the game
// runs the commanders on its one thread, so on an idle machine the two are the same)
inline u64 profNow() { timespec ts; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts); return (u64)ts.tv_sec * 1000000000ull + (u64)ts.tv_nsec; }
struct ThinkProf {
    static int limit() { static int v = getenv("ONEHOUR_AIPROF") ? atoi(getenv("ONEHOUR_AIPROF")) : -1; return v; }
    u64 t0 = 0, last = 0; const char* names[48]; double ms[48]; int n = 0; int player = 0;
    explicit ThinkProf(int p) : player(p) { if (limit() >= 0 || sum()) t0 = last = profNow(); }
    void mark(const char* name) { if ((limit() < 0 && !sum()) || n >= 48) return; u64 now = profNow(); names[n] = name; ms[n++] = (now - last) * 1e-6; last = now; }
    // ONEHOUR_AISUM=1: the time of every section summed over the whole run, printed at exit (where the commander's CPU goes on average)
    static bool sum() { static int v = getenv("ONEHOUR_AISUM") ? 1 : 0; return v == 1; }
    struct Total { const char* name; double ms; long n; };
    static std::vector<Total>& totals() { static std::vector<Total> t; return t; }
    static double& worst() { static double w = 0; return w; }
    static long& slow() { static long n = 0; return n; }
    static void report() {
        auto t = totals(); double all = 0; for (auto& x : t) all += x.ms;
        std::sort(t.begin(), t.end(), [](const Total& a, const Total& b) { return a.ms > b.ms; });
        fprintf(stderr, "[aisum] commander thinks: %.0f ms in all, worst %.1f ms, %ld over 8 ms\n", all, worst(), slow());
        for (auto& x : t) if (x.ms >= all * 0.005) fprintf(stderr, "[aisum]   %-16s %8.1f ms  (%ld)\n", x.name, x.ms, x.n);
    }
    ~ThinkProf() {
        if (limit() < 0 && !sum()) return;
        mark("rest");
        double tot = (profNow() - t0) * 1e-6;
        if (sum()) {
            static bool registered = false; if (!registered) { registered = true; totals(); atexit(report); }   // (the table exists before the exit hook: it outlives it)
            worst() = std::max(worst(), tot); if (tot > 8.0) slow()++;
            for (int i = 0; i < n; i++) {
                auto& t = totals(); size_t k = 0; while (k < t.size() && t[k].name != names[i]) k++;
                if (k == t.size()) t.push_back({names[i], 0, 0});
                t[k].ms += ms[i]; t[k].n++;
            }
        }
        if (limit() < 0 || tot < limit()) return;
        fprintf(stderr, "[aiprof p%d t=%.1f] %.1f ms:", player, g_sim.time, tot);
        for (int i = 0; i < n; i++) if (ms[i] >= 0.5) fprintf(stderr, " %s %.1f", names[i], ms[i]);
        fprintf(stderr, "\n");
    }
};
}

void AiManager::update() {
    if (g_sim.signal.enabled && g_sim.gameOver) return;
    updateTeamFocus();
    for (int p = 0; p < MAX_PLAYERS; p++) if (ais[p].player >= 0 && g_sim.players[p].alive) { ais[p].dodgeNukes(); ais[p].think(); }
}
// A finished match is the reward signal for the doctrine each commander opened with (a win counts 1, a loss a little for lasting long).
void AiManager::finish(int winnerTeam) {
    // The relay race favors different openings and combat. Preserve the
    // elimination-mode models during a Signal Run.
    if (g_sim.signal.enabled) return;
    for (auto& e : g_sim.ents) if (e.alive) g_sim.finishUnitExperience(e);
    for (auto& a : ais) if (a.player >= 0) {
        a.learnOutcomes();
        float remaining = 0; for (Ref r : a.wave) if (Entity* e = g_sim.get(r)) remaining += unitValue(*e);
        a.endWave(remaining);
    }
    learnProfiles();
    for (int p = 0; p < MAX_PLAYERS; p++) {
        AiPlayer& a = ais[p];
        if (a.player < 0 || !a.smart || !a.useBrain || !a.brain->learning || g_sim.players[p].difficulty < 1) continue;
        bool won = g_sim.players[p].team == winnerTeam;
        float reward = won ? 1.0f : 0.1f * std::min(1.0f, g_sim.time / 900.0f);
        a.brain->learnDoctrine(a.docCtx, a.doctrine, reward);
        if (aiDebug()) fprintf(stderr, "[ai%d] doctrine %s (context %d) %s -> reward %.2f (q now %.2f over %d games)\n", p, DOCTRINE_NAME[a.doctrine], a.docCtx, won ? "won" : "lost", reward, a.brain->ctxQ[a.docCtx][a.doctrine], a.brain->ctxN[a.docCtx][a.doctrine]);
    }
}

void AiManager::left() {
    if (g_sim.gameOver) return;
    learnProfiles();
}
// The opponent models learn what this match showed, once per match and kind of opponent: three commanders that all faced the same person pool
// what they saw (the biggest air force, the whole mix, the earliest attack, nuke and aircraft) into one lesson instead of three, which would
// have made one match count as half the model's memory
void AiManager::learnProfiles() {
    if (g_sim.signal.enabled) return;
    struct Lesson { Brain* brain; int ctx; float airPeak, mix[3], firstHit, nukeAt, airAt; };
    std::vector<Lesson> lessons;
    auto earliest = [](float a, float b) { return a < 0 ? b : (b < 0 ? a : std::min(a, b)); };
    for (auto& a : ais) {
        if (a.player < 0 || a.profiled || !a.on(FEAT_PROFILE) || !a.useBrain || !a.smart || g_sim.players[a.player].difficulty < 1) continue;
        a.profiled = true;
        Lesson* L = nullptr;
        for (auto& l : lessons) if (l.brain == a.brain && l.ctx == a.docCtx) L = &l;
        if (!L) { lessons.push_back({a.brain, a.docCtx, 0, {0, 0, 0}, -1, -1, -1}); L = &lessons.back(); }
        L->airPeak = std::max(L->airPeak, a.obsAirPeak);
        L->mix[0] += a.obsInf; L->mix[1] += a.obsVeh; L->mix[2] += a.obsAir;
        L->firstHit = earliest(L->firstHit, a.obsFirstHit); L->nukeAt = earliest(L->nukeAt, a.obsNukeAt); L->airAt = earliest(L->airAt, a.obsAirAt);
    }
    for (auto& l : lessons) {
        l.brain->learnProfile(l.ctx, l.airPeak, l.mix, l.firstHit, l.nukeAt, l.airAt, g_sim.time);
        if (aiDebug()) { const OppProfile& P = l.brain->prof[l.ctx]; fprintf(stderr, "[ai] opponent model (context %d, %d matches): air peak %.2f mix %.2f/%.2f/%.2f first hit %.0f s nuke %.0f s air %.0f s\n", l.ctx, P.n, P.airPeak, P.mix[0], P.mix[1], P.mix[2], P.firstHit, P.nukeAt, P.airAt); }
    }
}

// FEAT_PROFILE: one look at the opponent per think (what it fields, whether it is at the base in force, its aircraft, its warheads)
void AiPlayer::observe(int enemyInf, int enemyVeh, int enemyAir, float threatValue) {
    const float t = g_sim.time;
    int tot = enemyInf + enemyVeh + enemyAir;
    if (tot >= 6) obsAirPeak = std::max(obsAirPeak, enemyAir / (float)tot);
    obsInf += enemyInf; obsVeh += enemyVeh; obsAir += enemyAir; obsN++;
    if (obsFirstHit < 0 && threatValue >= 1200.0f && t > 30.0f) obsFirstHit = t;
    if (obsAirAt < 0 && enemyAir >= 3) obsAirAt = t;
    if (obsNukeAt < 0 && nukesSeen > 0) obsNukeAt = t;
}
void AiPlayer::init(int p, u64 seed) {
    player = p; rng = Rng(seed);
    empireRng = Rng(seed * 0xD1342543DE82EF95ull + 0x4E4241);
    varyRng = Rng(seed * 0x9E3779B97F4A7C15ull + 0x5EED); waveTaste = (u32)varyRng.next(); pace = 0.92f + 0.16f * (varyRng.next() % 1001) / 1000.0f;
    // F2_GAMBIT: one commander in three-and-a-bit does not lean on anything; the others favour air, armour or (where the map has a shore site for a naval
    // yard near home) navy for the first 12 minutes
    if (on2(F2_GAMBIT) && g_sim.players[p].difficulty >= 1 && varyRng.f() < 0.3f) {
        int tx, ty;
        const bool navy = g_sim.shoreSite(p, g_sim.players[p].faction == F_CYBER ? B_C_NAVAL : B_K_NAVAL, g_sim.players[p].basePos, tx, ty);
        gambit = (int)(varyRng.f() * (navy ? 3 : 2));
        gambits++;
        if (aiDebug()) fprintf(stderr, "[ai%d] GAMBIT: emphasis on %s for the first 12 minutes\n", p, gambit == 0 ? "air" : gambit == 1 ? "armour" : "navy");
    }
    if (cunning()) { opening = 0.82f + 0.3f * varyRng.f(); whim = 0.85f + 0.3f * varyRng.f(); }
    tu = tuneFor(g_sim.players[p].difficulty);
    nextThink = 2.0f + p * 0.37f;
    if (smart) {
        // opening doctrine: learned from earlier matches (easy commanders just play it straight)
        int d = g_sim.players[p].difficulty;
        // who it faces: the nearest army of the other teams (a person or a computer, and its faction)
        int foe = -1; float fd = 1e18f;
        for (int q = 0; q < MAX_PLAYERS; q++) if (q != p && g_sim.players[q].active && g_sim.enemies(p, q)) { float dd = dist2(g_sim.players[q].basePos, g_sim.players[p].basePos); if (dd < fd) { fd = dd; foe = q; } }
        docCtx = foe >= 0 ? doctrineContext(!g_sim.players[foe].isAI, (int)g_sim.players[foe].faction) : 0;
        doctrine = (useBrain && d >= 1) ? brain->pickDoctrine(rng, docCtx) : (int)DOC_BALANCED;
        if (on(FEAT_DOCPICK) && doctrine == DOC_RUSH && !(brain->ctxN[docCtx][DOC_RUSH] >= 10 && brain->ctxQ[docCtx][DOC_RUSH] >= brain->doctrineValue(docCtx, DOC_BALANCED)))
            doctrine = brain->pickDoctrine(rng, docCtx, 1 << DOC_RUSH);   // (measured: rushes lost about three games in four once defenders fought well)
        const bool patient = on(FEAT_DOCPICK) && doctrine == DOC_BALANCED;   // (and the balanced plan waits like the economic one: the patient plans won seven in ten)
        Style& st = style;
        st.incomes = d <= 0 ? 2 : (d == 1 ? 3 : 4);
        st.incomeFrom = d >= 2 ? 1.2f : (d == 1 ? 1.8f : 3.0f);
        switch (doctrine) {
        case DOC_RUSH:   st.first = 0.62f; st.thr = 0.70f; st.def = 0.5f; st.tech = 1.35f; st.nuke = 1.4f; st.army = 1.15f; st.incomes = std::max(2, st.incomes - 1); break;
        case DOC_TURTLE: st.first = 1.30f; st.thr = 1.30f; st.def = 1.8f; st.tech = 0.75f; st.nuke = 0.75f; st.army = 0.9f; break;
        case DOC_AIR:    st.air = 0.55f; st.airCap = 10; st.def = 1.1f; st.tech = 0.8f; break;
        case DOC_BOOM:   st.incomes = std::min(INCOME_MAX, st.incomes + 1); st.incomeFrom -= 0.4f; st.first = 1.15f; st.thr = 1.1f; st.army = 1.1f; break;
        default: if (patient) { st.first = 1.15f; st.thr = 1.15f; } break;
        }
        choosePersona();   // the commander who carries the doctrine out (ai_civil.cpp)
    }
    // The AI knows where the start positions are (like a human reading the map)
    Player& pl = g_sim.players[p];
    for (auto& s : g_map.starts) {
        for (int dy = -9; dy <= 9; dy++) for (int dx = -9; dx <= 9; dx++) {
            int x = s.tx + dx, y = s.ty + dy;
            if (inMap(x, y) && dx * dx + dy * dy <= 81) pl.explored[y * MAP_W + x] = 1;
        }
    }
    // explore own quadrant generously so base building has room
    int qx = pl.basePos.x < WORLD_W / 2 ? 0 : MAP_W / 2, qy = pl.basePos.y < WORLD_H / 2 ? 0 : MAP_H / 2;
    for (int y = qy; y < qy + MAP_H / 2; y++) for (int x = qx; x < qx + MAP_W / 2; x++) pl.explored[y * MAP_W + x] = 1;
}

// A dozer free for a new structure: an idle one first, then one on the move, then one mending a finished structure or helping on a site on its own
// (it goes back to that site afterwards). A dozer aboard a bunker is not free: it cannot drive to a site from there.
static int dozerBuildRank(const Entity& e, int player, bool civic) {
    if (!e.alive || !e.isUnit() || e.owner != player || e.ut().role != UR_DOZER || e.carrier.valid() || civicDozerType(e.type) != civic) return 99;
    const Entity* t = e.order == O_BUILD ? g_sim.get(e.targetEnt) : nullptr;
    return e.order == O_IDLE ? 0 : e.order == O_MOVE ? 1 : (e.order == O_BUILD && t && t->constructed) ? 2 : (e.order == O_BUILD && e.autoTask) ? 3 : 99;
}

Entity* AiPlayer::idleDozer(bool civic) {
    Entity* best = nullptr; int bestRank = 99;
    const Vec2 home = g_map.nearestFree(g_sim.players[player].basePos, 8);
    for (auto& e : g_sim.ents) {
        if (!g_map.sameGround(e.pos, home)) continue;   // (dozers landed on islands stay there for the colony builder)
        int rank = dozerBuildRank(e, player, civic);
        if (rank < bestRank && !dozerReserved(g_sim.refOf(e))) { bestRank = rank; best = &e; if (rank == 0) break; }
    }
    return best;
}

// Recovery: the core of a base is a Command structure (the only source of dozers), a supply hub (income), power, a barracks and a factory. A commander that has
// lost most of it puts every free dozer on the next missing piece it can pay for, in that order of need; a hub comes first while a Command structure is
// out of reach of the treasury, since it is what brings money in.
bool AiPlayer::recoverBase(int dozers, bool hasHq) {
    Sim& S = g_sim;
    Player& pl = S.players[player];
    int base = firstBuildOf(pl.faction);
    bool placed = false;
    for (int k = 0; k < 3; k++) {
        if (!idleDozer()) break;
        int hqs = S.countRole(player, BR_HQ, false), hubs = S.countRole(player, BR_SUPPLY, false), pow = S.countRole(player, BR_POWER, false);
        int bars = S.countRole(player, BR_BARRACKS, false), facs = S.countRole(player, BR_FACTORY, false);
        int pending = 0;
        for (auto& e : S.ents) if (e.alive && e.isBuilding() && e.owner == player && !e.constructed && e.bt().power > 0) pending += e.bt().power;
        bool powerShort = pl.powerMade + pending < pl.powerUsed + 2;
        int want = -1;
        Vec2 at = pl.basePos;
        if (hqs == 0 && S.canAfford(player, BUILDS[base + BR_HQ].cost)) want = BR_HQ;
        else if (hubs == 0 && S.canAfford(player, BUILDS[base + BR_SUPPLY].cost)) {
            want = BR_SUPPLY;
            float bd = 1e18f;
            for (auto& e : S.ents) if (e.alive && e.kind == EK_RESOURCE && e.amount > 0) { float d = dist2(e.pos, pl.basePos); if (d < bd) { bd = d; at = e.pos; } }
        }
        else if (hqs == 0) break;   // bank for the Command structure
        else if (pow == 0 || powerShort) want = BR_POWER;
        else if (bars == 0) want = BR_BARRACKS;
        else if (facs == 0) want = BR_FACTORY;
        if (want < 0 || !S.canAfford(player, BUILDS[base + want].cost)) break;
        if (!tryBuild(base + want, at, want == BR_SUPPLY ? 26 : 22)) break;
        placed = true;
        if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] RECOVER: %s placed (dozers %d, hq %d)\n", player, S.time, BUILDS[base + want].name, dozers, (int)hasHq);
    }
    return placed;
}

// A commander with no Command structure left whose home is lost to it - its surviving dozer cannot drive there (it was dropped on an island, or the
// base lies across the water), or the enemy holds the ground - founds a new base: the spot its dozer can reach that is safest from what it knows of
// the enemy, with supply piles near it, not too far to drive and clear of radiation. Home (basePos) moves there, so every rebuilt structure, the
// garrison and the haulers follow it. True if home moved.
// F2_WARY: the commander also knows where its army was hurt. A home where several structures fell in the last minutes is burned and is never rebuilt on,
// though nobody stands there now (a relief drop would otherwise put the base back under the same guns); the site is scored by risk (siteRisk) as well as by
// the drive and the supply piles, from piles, rings round the dozer and the ground beside its teammates' bases, with a taste of its own among near-equal sites.
bool AiPlayer::relocateBase() {
    Sim& S = g_sim;
    Player& pl = S.players[player];
    if (S.time - relocatedAt < 20.0f || S.countRole(player, BR_HQ, false) > 0) return false;
    const bool wary = on2(F2_WARY);
    const Vec2 homeGround = g_map.nearestFree(pl.basePos, 8);   // (home itself may be rubble or a wreck: the free ground next to it)
    Entity* d = nullptr; float dd = 1e18f;   // the founder: a free dozer, one that can still drive home first
    for (auto& e : S.ents) {
        if (!e.alive || !e.isUnit() || e.owner != player || e.ut().role != UR_DOZER || civicDozerType(e.type) || e.carrier.valid() || e.fall > 0) continue;
        float k = dist(e.pos, pl.basePos) + (g_map.sameGround(e.pos, homeGround) ? 0.0f : 1e9f);
        if (k < dd) { dd = k; d = &e; }
    }
    if (!d) return false;
    auto danger = [&](Vec2 p) { return wary ? siteRisk(p) : enemyStrengthNear(p, 16.0f) + (S.inFallout(p, 4.0f * TILE) ? 6000.0f : 0.0f); };
    const bool reach = g_map.sameGround(d->pos, homeGround);
    const float here = danger(pl.basePos);
    const Vec2 oldHome = pl.basePos;
    const bool burned = wary && scarNear(oldHome, 16.0f) >= 2500.0f;
    if (on2(F2_EXPAND) && promoteExpansion(here, d->pos)) return true;   // an expansion stands: that is home now
    if (reach && here < 2500.0f && !burned) return false;   // the old home will do
    // candidates: supply piles on the dozer's ground, and rings of spots round the dozer (F2_WARY: more of them, and the ground beside the teammates' bases)
    std::vector<Vec2> cand;
    auto addRing = [&](Vec2 c, float r, int n) {
        for (int k = 0; k < n; k++) {
            const float a = k * (6.2831853f / n);
            Vec2 p = c + Vec2(std::cos(a), std::sin(a)) * (r * TILE);
            if (p.x > TILE && p.y > TILE && p.x < WORLD_W - TILE && p.y < WORLD_H - TILE && g_map.sameGround(d->pos, p)) cand.push_back(p);
        }
    };
    for (auto& e : S.ents) if (e.alive && e.kind == EK_RESOURCE && e.amount > 0 && g_map.sameGround(d->pos, e.pos) && (!wary || dist(e.pos, d->pos) < 75.0f * TILE)) cand.push_back(e.pos);
    cand.push_back(d->pos);
    if (wary) {
        for (float r : { 10.0f, 18.0f, 28.0f, 40.0f }) addRing(d->pos, r, 12);
        for (int q = 0; q < S.numPlayers; q++)
            if (q != player && S.players[q].alive && !S.enemies(player, q)) addRing(S.players[q].basePos, 14.0f, 8);   // (shelter beside an ally)
    } else {
        for (float r : { 8.0f, 16.0f, 26.0f }) addRing(d->pos, r, 8);
    }
    struct Site { Vec2 p; float score; };
    std::vector<Site> sites;
    auto richAt = [&](Vec2 p) { float rich = 0; for (auto& e : S.ents) if (e.alive && e.kind == EK_RESOURCE && e.amount > 0 && dist(e.pos, p) < 12.0f * TILE) rich += (float)e.amount; return rich; };
    auto allyNear = [&](Vec2 p) { for (int q = 0; q < S.numPlayers; q++) if (q != player && S.players[q].alive && !S.enemies(player, q) && dist(p, S.players[q].basePos) < 30.0f * TILE) return true; return false; };
    auto foeDist = [&](Vec2 p) { float m = 1e18f; for (int q = 0; q < S.numPlayers; q++) if (S.players[q].alive && S.enemies(player, q)) m = std::min(m, dist(p, S.players[q].basePos)); return m / TILE; };
    const float homeFoe = foeDist(oldHome);
    auto score = [&](Vec2 p, float jitter) {   // (lower is better)
        if (!wary) return danger(p) + dist(p, d->pos) / TILE * 30.0f - std::min(richAt(p), 60000.0f) / 30.0f;
        // (a new home nearer to an enemy home than the old one was is no refuge: 25 per tile of that)
        return danger(p) + dist(p, d->pos) / TILE * 12.0f - std::min(richAt(p), 60000.0f) / 30.0f - (allyNear(p) ? 900.0f : 0.0f) + 25.0f * std::max(0.0f, homeFoe - foeDist(p)) + jitter;
    };
    for (Vec2 p : cand) {
        if (burned && dist(p, oldHome) < 16.0f * TILE) continue;   // (never on the ruins)
        sites.push_back({p, score(p, wary ? rng.f(0.0f, 350.0f) : 0.0f)});
    }
    std::sort(sites.begin(), sites.end(), [](const Site& a, const Site& b) { return a.score < b.score; });
    // an old home that is merely hot (nothing burned there) is left only for a site that is clearly better
    const float homeScore = wary && reach && !burned ? score(oldHome, 0.0f) : 0.0f;
    const bool needBetter = wary && reach && !burned;
    const int hqType = firstBuildOf(pl.faction) + BR_HQ;
    for (size_t i = 0; i < sites.size() && i < (wary ? 6u : 4u); i++) {   // the best few, where a Command structure actually fits
        if (needBetter && !(sites[i].score < homeScore - 0.4f * std::fabs(homeScore))) break;
        int tx, ty;
        groundFrom = d->pos; groundCheck = true;
        Vec2 saved = pl.basePos; pl.basePos = sites[i].p;   // (findSpot searches round home)
        bool fits = findSpot(hqType, sites[i].p, 12, tx, ty);
        groundCheck = false;
        if (!fits || (burned && dist(S.buildingCenter(hqType, tx, ty), oldHome) < 20.0f * TILE)) { pl.basePos = saved; continue; }   // (the structure may stand a few tiles off the site: never beside the ruins)
        pl.basePos = S.buildingCenter(hqType, tx, ty);
        relocatedAt = S.time; relocations++;
        if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] RELOCATE home %d,%d -> %d,%d (dozer %s home, danger there %.0f%s, site score %.0f)\n", player, S.time, tileOf(saved.x), tileOf(saved.y), tileOf(pl.basePos.x), tileOf(pl.basePos.y), reach ? "can reach" : "cannot reach", here, burned ? ", burned" : "", sites[i].score);
        return true;
    }
    relocatedAt = S.time;   // (nowhere fits, or nowhere better: look again later)
    return false;
}

bool AiPlayer::findSpot(int buildType, Vec2 preferNear, int maxRing, int& tx, int& ty) {
    const BuildType& b = BUILDS[buildType];
    if (b.role == BR_BUNKER && !hellBunker(buildType)) return findBunkerSpot(buildType, tx, ty);
    Vec2 base = g_sim.players[player].basePos;
    int cx = tileOf(base.x) - b.w / 2, cy = tileOf(base.y) - b.h / 2;
    float bestScore = 1e18f; int bx = -1, by = -1;
    // (the bunkers and turrets are gathered once: going over every entity for every candidate spot was much of a crowded base's search)
    std::vector<std::pair<Vec2, bool>> bunkersAt; std::vector<Vec2> gunsAt, ownStructs, navalExits;
    // the aprons in front of our production structures (two rows under them, a tile wider each side): their units come out there, so nothing is
    // built on one - a wall or a factory in that gap sealed a War Factory's output in for the rest of a match
    struct Apron { int x0, y0, x1, y1; };
    std::vector<Apron> aprons;
    auto producer = [](BuildRole r) { return r == BR_HQ || r == BR_BARRACKS || r == BR_FACTORY || r == BR_SUPPLY || r == BR_RELICFOUNDRY; };
    for (auto& o : g_sim.ents) {
        if (!o.alive || !o.isBuilding()) continue;
        if (o.bt().role == BR_BUNKER) bunkersAt.push_back({o.pos, o.owner == player});
        else if (o.bt().role == BR_TURRET || o.bt().role == BR_AATURRET) gunsAt.push_back(o.pos);
        if (o.owner == player) {
            if (o.bt().role != BR_WALL && o.bt().role != BR_FWALL) ownStructs.push_back(o.pos);
            if (o.bt().role == BR_NAVAL) navalExits.push_back(g_sim.navalExit(o));
            if (producer(o.bt().role)) aprons.push_back({o.tx - 1, o.ty + o.bt().h, o.tx + o.bt().w, o.ty + o.bt().h + 1});
        }
    }
    const bool iProduce = producer(b.role);
    for (int ring = b.role == BR_HQ ? 0 : 3; ring <= maxRing; ring++) {
        for (int dy = -ring; dy <= ring; dy++) for (int dx = -ring; dx <= ring; dx++) {
            if (std::abs(dx) != ring && std::abs(dy) != ring) continue;
            int x = cx + dx, y = cy + dy;
            Vec2 c = g_sim.buildingCenter(buildType, x, y);
            // All later penalties are nonnegative. A candidate already worse than the best
            // cannot win, so avoid its footprint/connectivity and nearby-structure scans.
            float score = dist(c, preferNear) + ring * 6.0f;
            if (score >= bestScore) continue;
            // keep a one-tile corridor around every structure so units can always get through (the cheap tests first: canPlace may flood-fill)
            bool gapOk = true;
            if (b.role != BR_WALL) for (int j = y - 1; j <= y + b.h && gapOk; j++) for (int i = x - 1; i <= x + b.w; i++) {
                if (!inMap(i, j)) { gapOk = false; break; }
                if (g_map.blocked[j * MAP_W + i] & 2) { gapOk = false; break; }
            }
            if (!gapOk) continue;
            bool onApron = false;
            for (const Apron& a : aprons) if (x <= a.x1 && x + b.w - 1 >= a.x0 && y <= a.y1 && y + b.h - 1 >= a.y0) { onApron = true; break; }
            if (onApron) continue;
            if (iProduce && !groundCheck) {   // (and a new production structure needs its own apron free; an island HQ may use a freshly cleared patch and clear more later)
                bool clear = true;
                for (int j = y + b.h; j <= y + b.h + 1 && clear; j++) for (int i = x - 1; i <= x + b.w; i++) if (!g_map.passable(i, j)) { clear = false; break; }
                if (!clear) continue;
            }
            // never place bot structures or turrets right next to another player's bunker
            bool nearBunker = false;
            for (auto& o : bunkersAt) if (dist(c, o.first) < (o.second ? 8.0f : 16.0f) * TILE) { nearBunker = true; break; }
            if (nearBunker) continue;
            if (groundCheck && !g_map.sameGround(groundFrom, c)) continue;   // across water or a wall from the dozer that would build it
            if (!g_sim.canPlace(player, buildType, x, y)) continue;
            // Human wall orders may seal a base by choice. The commander must
            // preserve an exit for its builders, haulers and reinforcement waves.
            if (b.role == BR_WALL) {
                bool nearExit = false;
                for (const Vec2& ex : navalExits) if (dist(c, ex) < 4.0f * TILE) { nearExit = true; break; }
                if (nearExit) continue;
            }
            if (b.role == BR_WALL && g_map.wouldPlug(x, y, b.w, b.h, true)) continue;   // (strict: a wall closing a one-tile gap between two structures sealed a jeep in for good)
            if (b.role == BR_TURRET || b.role == BR_AATURRET) {
                for (Vec2 g : gunsAt) if (dist(c, g) < 5.5f * TILE) score += 140.0f;
            }
            if (b.role != BR_WALL && b.role != BR_FWALL) {
                // (own structures were collected once above; scanning the spatial grid for every candidate included every nearby unit)
                for (const Vec2& op : ownStructs) {
                    const float d = dist(c, op) / TILE;
                    if (d < 7.0f) score += (7.0f - d) * 14.0f;
                }
            }
            if (score < bestScore) { bestScore = score; bx = x; by = y; }
        }
        if (bx >= 0 && ring >= 6 && bestScore < ring * TILE) break;  // good enough, stop expanding
    }
    if (bx < 0) return false;
    tx = bx; ty = by; return true;
}

// Creative bunker placement for bots: instead of clumping near the player's bunkers or sitting in a predictable ring,
// pick tactical flanking corridors, tree-lined ridges, expansion overlooks or side approaches far from any existing bunker.
bool AiPlayer::findBunkerSpot(int buildType, int& tx, int& ty) {
    const BuildType& b = BUILDS[buildType];
    Vec2 base = g_sim.players[player].basePos;
    Vec2 mid(WORLD_W * 0.5f, WORLD_H * 0.5f);
    Vec2 toMid = (mid - base).norm();
    Vec2 side(-toMid.y, toMid.x);
    std::vector<Vec2> anchors;
    // 1. Flanking corridors left and right of the main axis at varied depths
    for (int s = -1; s <= 1; s += 2) {
        anchors.push_back(base + toMid * (14.0f * TILE) + side * (s * 11.0f * TILE));
        anchors.push_back(base + toMid * (22.0f * TILE) + side * (s * 16.0f * TILE));
        anchors.push_back(base - toMid * (7.0f * TILE) + side * (s * 12.0f * TILE));
    }
    // 2. Unclaimed resource piles / expansion overlooks on our half of the map
    for (auto& e : g_sim.ents) {
        if (e.alive && e.kind == EK_RESOURCE && dist(e.pos, base) > 12.0f * TILE && dist(e.pos, base) < 42.0f * TILE)
            anchors.push_back(e.pos + side * ((rng.range(0, 1) ? 1.0f : -1.0f) * 6.0f * TILE));
    }
    struct Occ { Vec2 p; int owner; bool bunker; };
    std::vector<Occ> occ;
    for (auto& o : g_sim.ents) if (o.alive && o.isBuilding()) occ.push_back({o.pos, o.owner, o.bt().role == BR_BUNKER});
    float bestScore = -1e18f; int bx = -1, by = -1;
    // F2_FORTIFY: on the heaviest lane's flanks first (off its axis, so the bunker never stands in the lane); the old anchors only when none of those fits
    std::vector<Vec2> flank;
    if (on2(F2_FORTIFY)) laneAnchors(flank);
    auto scan = [&](const std::vector<Vec2>& from, bool offAxis) {
        for (size_t ai = 0; ai < from.size(); ai++) {
            int ax = clampi(tileOf(from[ai].x), 4, MAP_W - 6), ay = clampi(tileOf(from[ai].y), 4, MAP_H - 6);
            for (int dy = -7; dy <= 7; dy += 2) for (int dx = -7; dx <= 7; dx += 2) {
                int x = ax + dx, y = ay + dy;
                bool gapOk = true;
                for (int j = y - 1; j <= y + b.h && gapOk; j++) for (int i = x - 1; i <= x + b.w; i++)
                    if (!inMap(i, j) || (g_map.blocked[j * MAP_W + i] & 2)) gapOk = false;
                if (!gapOk) continue;
                Vec2 c = g_sim.buildingCenter(buildType, x, y);
                if (offAxis) { const Lane& L = lanes[0]; if (std::fabs((c.x - L.gate.x) * L.perp.x + (c.y - L.gate.y) * L.perp.y) < 5.0f * TILE) continue; }
                bool clash = false;
                for (const Occ& o : occ) {
                    // Strictly keep far away from any player's or bot's bunkers (22 tiles from other players' bunkers, 15 tiles from own)
                    if (o.bunker && dist(c, o.p) < (o.owner == player ? 15.0f : 22.0f) * TILE) { clash = true; break; }
                    if (o.owner != player && dist(c, o.p) < 14.0f * TILE) { clash = true; break; }
                }
                if (clash) continue;
                if (groundCheck && !g_map.sameGround(groundFrom, c)) continue;
                // Reward natural cover (trees/rocks/ridges nearby), flanking angle diversity, and distance from other bunkers
                int cover = 0;
                for (int j = y - 3; j <= y + b.h + 2; j++) for (int i = x - 3; i <= x + b.w + 2; i++)
                    if (inMap(i, j) && (g_map.tile(i, j) == T_TREE || g_map.tile(i, j) == T_ROCK)) cover++;
                float sc = cover * 18.0f - dist(c, from[ai]) / TILE * 4.0f + rng.f(-25.0f, 25.0f);
                if (sc > bestScore && g_sim.canPlace(player, buildType, x, y)) { bestScore = sc; bx = x; by = y; }
            }
        }
    };
    if (!flank.empty()) scan(flank, true);
    if (bx < 0) scan(anchors, false);
    if (bx < 0) return false;
    tx = bx; ty = by; return true;
}

bool AiPlayer::tryBuild(int buildType, Vec2 preferNear, int maxRing) {
    if (hellBunker(buildType) && !(on2(F2_GHOSTS) && g_sim.players[player].difficulty >= 1)) return false;
    Entity* d = idleDozer();
    if (!d) return false;
    if (!g_sim.buildAvailable(player, buildType)) return false;
    if (!g_sim.canAfford(player, BUILDS[buildType].cost)) return false;
    const bool hell = hellBunker(buildType);
    const BuildRole role = BUILDS[buildType].role;
    if (!hell && (role == BR_FACTORY || role == BR_BARRACKS || role == BR_AIRFIELD || role == BR_POWER || role == BR_NUKE || role == BR_UNUKE || role == BR_BUNKER)
        && dist(preferNear, g_sim.players[player].basePos) < 12.0f * TILE) {
        Vec2 hubs[MAX_X + 1];
        int count = 1;
        hubs[0] = g_sim.players[player].basePos;
        for (const Expansion& x : xs) if (x.active && x.finished) hubs[count++] = x.pos;
        const int selected = ((int)(g_sim.time / 8.0f) + buildType) % count;
        if (selected != 0 && g_map.sameGround(d->pos, hubs[selected]))
            if (buildAt(buildType, hubs[selected], hubs[selected], maxRing)) return true;
    }
    std::vector<Vec2> checkedGround;
    auto place = [&](Entity& builder) {
        groundFrom = builder.pos;
        if (hell) {
            // A dozer by a footprint edge may be on a tile not in the ground regions.
            groundFrom = g_map.nearestFree(groundFrom, 2);
            for (Vec2 p : checkedGround) if (g_map.sameGround(p, groundFrom)) return false;
            checkedGround.push_back(groundFrom);
        }
        int tx, ty;
        groundCheck = true;
        const bool found = findSpot(buildType, preferNear, maxRing, tx, ty);
        groundCheck = false;
        return found && g_sim.cmdBuild(g_sim.refOf(builder), buildType, tx, ty);
    };
    if (place(*d)) return true;
    // Late bases may span disconnected ground. An idle dozer elsewhere must not veto the purchase.
    if (hell) for (auto& other : g_sim.ents)
        if (&other != d && dozerBuildRank(other, player, false) < 99 && place(other)) return true;
    return false;
}

static const float GAMBIT_SPAN = 720.0f;   // F2_GAMBIT: the emphasis lasts the first 12 minutes of the match

int AiPlayer::chooseUnit(BuildRole role, int enemyInf, int enemyVeh, int enemyAir) {
    Player& pl = g_sim.players[player];
    int base = firstUnitOf(pl.faction);
    struct C {
        int type;
        float w;
        UnitEstimate estimate = {};
        bool available = false;
        bool eligible = false;
    };
    std::vector<C> cands;
    float total = std::max(1, enemyInf + enemyVeh + enemyAir);
    float fi = enemyInf / total, fv = enemyVeh / total, fa = enemyAir / total;
    if (oppProf) {   // FEAT_PROFILE: little of the enemy seen yet - its usual army (by the opponent model) stands in for what is not in sight
        float seen = (float)(enemyInf + enemyVeh + enemyAir);
        float confidence = oppProf->n / (oppProf->n + 4.0f);
        float w = 0.6f * confidence * 8.0f / (8.0f + seen);
        fi = fi * (1 - w) + w * oppProf->mix[0]; fv = fv * (1 - w) + w * oppProf->mix[1]; fa = fa * (1 - w) + w * oppProf->mix[2];
    }
    bool early = g_sim.time < 240;
    if (role == BR_BARRACKS) {
        cands.push_back({base + 2, 1.0f + fi * 1.5f});                    // rifle
        cands.push_back({base + 3, 0.9f + fv * 2.0f + fa * 2.5f});        // anti-armor / AA
        cands.push_back({base + 4, 0.7f + fi * 2.0f});                    // tech infantry
        cands.push_back({base + 9, 0.8f + fi * 1.0f + fv * 1.6f});        // elite (needs the Advanced Program)
        cands.push_back({pl.faction == F_CYBER ? (int)U_C_SNIPER : (int)U_K_SNIPER, 0.25f + fi * 2.2f});   // sniper: only worth it against infantry (vehicles and aircraft are the ones that can answer it)
    } else if (role == BR_FACTORY) {
        cands.push_back({base + 5, 1.4f + fv * 1.0f});                    // main tank
        cands.push_back({base + 6, 0.9f + fi * 2.0f + fa * 2.0f});        // anti-inf / AA vehicle
        cands.push_back({base + 7, (early ? 0.3f : 0.9f) + fv * 1.2f});  // artillery / railgun
        cands.push_back({base + 10, 1.0f + fv * 1.5f});                   // super-heavy (needs the Advanced Program)
        if (on(FEAT_NAVY)) { int jt = pl.faction == F_CYBER ? (int)U_C_JEEP : (int)U_K_JEEP; if (unitsOf(jt) < 3 + pl.difficulty * 2) cands.push_back({jt, 0.5f + fi * 0.9f + fa * 0.4f}); }   // a jeep rides soldiers to the fight, and they shoot from it
    } else if (role == BR_AIRFIELD) {
        cands.push_back({base + 8, smart ? 1.4f + (doctrine == DOC_AIR ? 0.9f : 0.0f) : 1.0f});   // bomber drone / gunship (a smart commander knows what they do to structures)
        cands.push_back({base + 11, 0.8f + fa * 2.2f + fv * 0.9f});       // supersonic jet (needs the tech structure): best against aircraft and vehicles
        { int sb = pl.faction == F_CYBER ? (int)U_C_SBOMBER : (int)U_K_SBOMBER; cands.push_back({sb, 0.45f + (doctrine == DOC_AIR ? 0.35f : 0.0f)}); }   // Supersonic Bomber: one nuclear bomb a sortie, and slow prey after the drop
        if (on(FEAT_FRONTIER)) { int ft = pl.faction == F_CYBER ? (int)U_C_FIGHTER : (int)U_K_FIGHTER; cands.push_back({ft, 0.35f + fa * 2.6f + fv * 0.3f}); }   // plain fighter: air superiority first (no tech needed), it also spots infiltrators
        if (pl.faction == F_CYBER) cands.push_back({(int)U_C_HELI, 0.8f + fv * 1.2f + fa * 1.0f});   // attack helicopter: all-round, never rearms
    }
    // Compare predictions among units this producer can actually build. An
    // unavailable aircraft or tank should not shift the weights of its alternatives.
    float x[UNIT_F]; Brain::unitFeatures(fi, fv, fa, x);
    const bool useUnitModel = useBrain && ablate() != 2;
    float avgEff = 0; int nEff = 0;
    for (auto& c : cands) {
        c.available = g_sim.unitAvailable(player, c.type);
        c.eligible = c.available && pl.money >= UNITS[c.type].cost;
        if (useUnitModel) {
            if (!c.eligible) continue;
            c.estimate = brain->estimateUnit(c.type, x);
            avgEff += c.estimate.efficiency;
            nEff++;
        }
        else if (pl.spentOn[c.type] > 0) { avgEff += pl.valueDealt[c.type] / pl.spentOn[c.type]; nEff++; }
    }
    avgEff = nEff ? avgEff / nEff : 0;
    // the estimate picks the counter: what a few thousand credits of each candidate would add to the army's strength against the enemy
    // force actually seen (its armour mix decides whose damage counts, its weapons whose health counts)
    float estGain[16] = {}, estMax = 0;
    if (on(FEAT_COMP) && cands.size() <= 16) {
        CompCache& cc = g_comp[player];
        if (thinkId == 0 || cc.id != thinkId) {
            cc.id = thinkId; cc.A = Force(); cc.B = Force();
            for (auto& e : g_sim.ents) {
                if (!e.alive || e.kind == EK_RESOURCE || e.owner < 0 || (!e.isUnit() && !e.isBuilding())) continue;
                if (e.owner == player) { if (e.isUnit() && e.ut().role == UR_COMBAT) cc.A.add(e, 1.0f); }
                else if (g_sim.enemies(player, e.owner) && (g_sim.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && g_sim.visibleTo(e, player))) {
                    if (e.isBuilding() && (e.weapon() < 0 || e.bt().role == BR_FWALL)) { float h = e.hp * 0.15f; cc.B.hp += h; cc.B.hpBy[AR_STRUCT] += h; }   // the objective: a little of every structure
                    else cc.B.add(e, e.isBuilding() ? 0.6f : 1.0f);
                }
            }
        }
        const Force& A = cc.A; const Force& B = cc.B;
        if (B.hp > 1.0f) {
            float base0 = std::log(std::max(0.02f, Force::ratio(A, B)));
            for (size_t k = 0; k < cands.size(); k++) {
                Force A2 = A; A2.addType(cands[k].type, 3000.0f / UNITS[cands[k].type].cost, player);
                estGain[k] = std::max(0.0f, std::log(std::max(0.02f, Force::ratio(A2, B))) - base0);
                estMax = std::max(estMax, estGain[k]);
            }
        }
    }
    float best = -1; int pick = -1;
    for (size_t k = 0; k < cands.size(); k++) {
        auto& c = cands[k];
        if (!c.available) continue;
        int have = unitsOf(c.type);
        float w = c.w / (1.0f + have * 0.25f) * rng.f(0.85f, 1.15f);
        if (!c.eligible) continue;
        if (estMax > 0.02f) w *= (tu[TU_COUNTER] == 1.2f ? 0.4f : 1.6f - tu[TU_COUNTER]) + tu[TU_COUNTER] * estGain[k] / estMax;
        if (useUnitModel) {
            if (avgEff > 0) {
                float learned = clampf(0.35f + 0.65f * (c.estimate.efficiency / avgEff), 0.5f, 1.6f);
                w *= lerpf(1.0f, learned, c.estimate.confidence);
            }
        } else if (pl.spentOn[c.type] >= 1500 && avgEff > 0) {
            float eff = pl.valueDealt[c.type] / pl.spentOn[c.type];
            w *= clampf(0.7f + 0.6f * (eff / avgEff), 0.5f, 1.8f);
        }
        if (gambit >= 0 && g_sim.time < GAMBIT_SPAN) { const UnitType& ut = UNITS[c.type]; if ((ut.kind == UK_AIR ? 0 : ut.kind == UK_INF ? -1 : ut.naval ? 2 : 1) == gambit) w *= 1.4f; }   // F2_GAMBIT: the emphasised class, 40% up
        if (cunning() && (temper == TM_AIR || temper == TM_ARMOUR)) { const UnitType& ut = UNITS[c.type]; if (!ut.naval && ut.kind == (temper == TM_AIR ? UK_AIR : UK_VEH)) w *= 1.25f; }   // F2_CUNNING: the temper's favourite class
        if (w > best) { best = w; pick = c.type; }
    }
    return pick;
}

// (over the spatial grid: the same centre-distance test as a scan of every entity, at a fraction of the cost - it is asked for every candidate
// objective, fleet target and wounded unit, hundreds of times a think late in a match)
float AiPlayer::enemyStrengthNear(Vec2 p, float radiusTiles) {
    float v = 0;
    const float R = radiusTiles * TILE, R2 = R * R;
    forNear(p, R, [&](Entity& e) {
        if (!g_sim.visibleTo(e, player)) return;
        if (e.kind == EK_RESOURCE || !g_sim.enemies(player, e.owner) || dist2(e.pos, p) > R2) return;
        float hpf = e.hp / e.maxHp;
        if (e.isUnit()) { if (e.ut().role == UR_COMBAT) v += UNITS[e.type].cost * hpf; }
        else if (e.constructed && e.bt().weapon >= 0) v += BUILDS[e.type].cost * (e.bt().role == BR_FWALL ? 0.16f : 1.6f) * hpf;   // (a Bastion Wall's sentry laser is a token gun: a tenth)
    });
    return v;
}
// ---- F2_WARY: where the army got hurt
namespace { const float SCAR_TAU = 360.0f; const size_t SCAR_MAX = 48; }

// One pass per think: what stood in the last pass's list and is gone now (dead, or taken by another army) leaves a scar where it stood, worth what it cost;
// then the list is made again from what stands now - the structures it built (the towns' blocks and what it took from the enemy apart) and the fighters within 20 tiles of home.
void AiPlayer::noteLosses() {
    Sim& S = g_sim;
    for (const Watched& w : watched) {
        const Entity* e = S.get(w.ref);
        if (!e || e->owner != player) addScar(w.pos, w.value);
    }
    watched.clear();
    const Vec2 home = S.players[player].basePos;
    const float near2 = (20.0f * TILE) * (20.0f * TILE);
    for (auto& e : S.ents) {
        if (!e.alive || e.owner != player) continue;
        if (e.isBuilding()) { if (e.district < 0 && (e.takenFrom < 0 || e.takenFrom == player)) watched.push_back({ S.refOf(e), e.pos, (float)BUILDS[e.type].cost }); }
        else if (e.isUnit() && e.ut().role == UR_COMBAT && !e.carrier.valid() && dist2(e.pos, home) < near2) watched.push_back({ S.refOf(e), e.pos, UNITS[e.type].cost * 0.5f });
    }
}

void AiPlayer::addScar(Vec2 p, float value) {
    const float now = g_sim.time;
    for (Scar& c : scars) {
        if (dist(c.pos, p) >= 6.0f * TILE) continue;
        const float old = c.value * std::exp(-(now - c.time) / SCAR_TAU);
        c.pos = (c.pos * old + p * value) * (1.0f / (old + value));
        c.value = old + value; c.time = now;
        return;
    }
    if (scars.size() >= SCAR_MAX) {   // (full: the faintest goes)
        size_t weakest = 0; float wv = 1e18f;
        for (size_t i = 0; i < scars.size(); i++) { const float v = scars[i].value * std::exp(-(now - scars[i].time) / SCAR_TAU); if (v < wv) { wv = v; weakest = i; } }
        scars.erase(scars.begin() + weakest);
    }
    scars.push_back({ p, value, now });
}

float AiPlayer::scarNear(Vec2 p, float rTiles) const {
    float v = 0;
    const float R = rTiles * TILE;
    for (const Scar& c : scars) if (dist(c.pos, p) < R) v += c.value * std::exp(-(g_sim.time - c.time) / SCAR_TAU);
    return v;
}

float AiPlayer::siteRisk(Vec2 p) {
    Sim& S = g_sim;
    float risk = enemyStrengthNear(p, 16.0f) + 1.5f * scarNear(p, 14.0f) + (S.inFallout(p, 4.0f * TILE) ? 6000.0f : 0.0f);
    for (int q = 0; q < S.numPlayers; q++)
        if (S.players[q].alive && S.enemies(player, q)) risk += std::max(0.0f, 48.0f - dist(p, S.players[q].basePos) / TILE) * 90.0f;   // (any enemy home, not only the main one)
    return risk;
}

// Enemy guns (constructed turrets and anti-air batteries of 'owner') whose centre lies within r px of p
static int turretsNear(int owner, Vec2 p, float r) {
    int n = 0; const float r2 = r * r;
    g_sim.forEachNear(p, r, [&](Entity& t) {
        if (t.isBuilding() && t.owner == owner && t.constructed && (t.bt().role == BR_TURRET || t.bt().role == BR_AATURRET) && dist2(t.pos, p) < r2) n++;
    });
    return n;
}

// Some enemy still stands and every living thing of it is a hidden kind (a sniper, a spy drone, a bunker, or a unit aboard a bunker or transport)
static bool enemyOnlyHidden(int player) {
    bool any = false;
    for (auto& e : g_sim.ents) {
        if (!e.alive || e.kind == EK_RESOURCE || e.owner < 0 || !g_sim.enemies(player, e.owner)) continue;
        if (!Sim::stealthOf(e) && !e.carrier.valid()) return false;
        any = true;
    }
    return any;
}

Entity* AiPlayer::pickAttackTarget(const Vec2* from) {
    // Prefer economy and production of the main enemy; fall back to anything known
    Entity* best = nullptr; float bs = 1e18f;
    Entity* lastResort = nullptr; float lastResortScore = 1e18f;
    Vec2 base = g_sim.players[player].basePos;
    const int home = g_map.landNear(base, 2);
    const Vec2 homeGround = g_map.nearestFree(base, 8, PM_WALK);   // (the basePos itself is inside the HQ footprint, not free ground)
    // A target on another landmass is reachable when a standing bridge connects its ground to ours: ground regions include open bridge decks.
    auto groundReach = [&](const Entity& e) {
        const int rad = e.isBuilding() ? std::max(e.bt().w, e.bt().h) / 2 + 1 : 2;
        if (home && g_map.landNear(e.pos, rad) == home) return true;
        return g_map.sameGround(homeGround, g_map.nearestFree(e.pos, rad + 1, PM_WALK));
    };
    const int focus = on(FEAT_TEAM) ? teamFocus() : -1;
    // the guns round a candidate and the strength near it only ever add to its score: they are worked out last, and only for a candidate that the
    // cheaper terms leave in the running (the same choice as scoring every candidate in full, at a fraction of the cost)
    for (auto& e : g_sim.ents) {
        if (!e.alive || e.kind == EK_RESOURCE || !g_sim.enemies(player, e.owner)) continue;
        if (Sim::invulnerable(e)) continue;   // an island launcher or a Bastion Wall is taken by a spy, never by a wave
        if (!groundReach(e)) continue;   // (on another island / across water with no standing bridge: the fleet and the air force can still reach it)
        if (Sim::districtRuin(e) || e.owner == RIOT_PLAYER) continue;   // (a razed town block is rubble; rioters are met on the way, never an objective)
        if (!(g_sim.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && g_sim.visibleTo(e, player))) continue;
        float s = dist(e.pos, from ? *from : (hasFront ? humanFront : base)) / TILE;   // (with a teammate's push under way, near their front rather than near home)
        if (on2(F2_VARY)) { u32 h = (u32)(&e - &g_sim.ents[0]) * 2654435761u ^ waveTaste ^ e.gen * 40503u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; s += (h & 1023) / 1023.0f * (cunning() ? 12.0f : 7.0f); }   // (this wave's taste: up to 7 tiles' worth, 12 for a cunning one)
        // F2_SOFTSPOT: lower scores are better, so an objective far from where the enemy's army was last seen (90 seconds ago at most) is subtracted from: up to
        // 6 tiles' worth for one 35 tiles or more from it. The enemy's army guards what it has, so the wave goes where it is not
        if (on2(F2_SOFTSPOT) && e.isBuilding() && g_sim.time - armyAtT < 90.0f) s -= clampf(dist(e.pos, armyAt) / TILE - 15.0f, 0.0f, 20.0f) * 0.3f;
        if (e.isBuilding()) {
            BuildRole r = e.bt().role;
            if (e.district >= 0) s += on(FEAT_TOWNS) ? -4.0f : -12.0f;   // a town round the lake: worth hitting (its holder stops earning), but an infiltrator takes it back cheaper
            else if (smart && r == BR_NUKE) s -= 18; else if (smart && (r == BR_INCOME || r == BR_CIVIC)) s -= 12;   // (a town keeps paying for its army's rebuilding: raze it like an income structure)
            if (r == BR_SUPPLY) s -= 14; else if (r == BR_POWER) s -= 12; else if (r == BR_FACTORY || r == BR_BARRACKS || r == BR_AIRFIELD) s -= 8;
            else if (r == BR_TURRET || r == BR_AATURRET) s += 4; else if (r == BR_HQ) s += 6;
            if (g_sim.refOf(e) == failedTarget && g_sim.time - failedAt < 240) s += 18;
            if (on2(F2_COMMAND) && g_sim.players[player].difficulty >= 1) {   // not the same wall twice: what stands near where a wave broke waits its turn
                const bool keen = g_sim.players[player].difficulty >= 2;
                for (int k = 0; k < (keen ? 2 : 1); k++) if (g_sim.time - brokeT[k] < (keen ? 360.0f : 240.0f) && dist(e.pos, brokeAt[k]) < 13 * TILE) s += 10;
            }
            if (smart) for (auto& f : g_sim.fallouts) if ((!f.permanent || f.power > 0.3f) && f.t < f.life - 15.0f && dist(e.pos, f.pos) < f.r) s += 30;   // radiation: come back when it has faded
            if (cunning() && temper == TM_RAID && (r == BR_INCOME || r == BR_SUPPLY || r == BR_POWER)) s -= 6;   // F2_CUNNING: a raider's eye for the economy
            if (on(FEAT_TEAM) && e.owner == focus) s -= 8;   // the enemy the whole team is after
            if (on(FEAT_PERSONA) && e.owner >= 0 && e.owner < MAX_PLAYERS) s -= 6.0f * pers().finisher * (1.0f - g_sim.control[e.owner]);   // an army fighting its own people is a softer target than it looks
            if (s >= bs) continue;
            s += 3.0f * turretsNear(e.owner, e.pos, 8 * TILE);   // defended targets cost more: count turrets around it
            if (s >= bs) continue;
            s += enemyStrengthNear(e.pos, 9) / 500.0f;   // prefer the softest worthwhile target
        } else {
            if (e.ut().role == UR_HARVESTER) {
                s -= 10;
                if (on(FEAT_PRESS) && s < bs) {   // a hauler at its depot sits inside the base: the guns round it count as they do round a structure (waves
                                                  // used to march on a truck parked under the enemy's turrets and die there)
                    s += 3.0f * turretsNear(e.owner, e.pos, 8 * TILE);
                    if (s < bs) s += enemyStrengthNear(e.pos, 9) / 500.0f;
                }
            }
            else {   // armies are met on the way, not hunted - unless nothing else of the enemy is left to find (a stranded fleet, a last tank, a last dozer): then they are the objective
                float lr = s + (e.ut().role == UR_COMBAT ? 40.0f : 60.0f);   // (fighting units first)
                if (!e.ut().temp && !civicDozerType(e.type) && (!lastResort || lr < lastResortScore)) { lastResort = &e; lastResortScore = lr; }
                continue;
            }
        }
        if (s < bs) { bs = s; best = &e; }
    }
    return best ? best : lastResort;
}

// F2_PUSH: when the preferred objective is too strong for the army and it has stood idle for long, the softest economic objective in reach that it clearly
// outguns (haulers at their piles, a hub, an income structure, power, production): the six least defended are looked at with the combat estimate
Entity* AiPlayer::softObjective(const std::vector<Ref>& attackers, const Entity* skip) {
    Sim& S = g_sim;
    std::vector<std::pair<float, Entity*>> c;
    for (auto& e : S.ents) {
        if (!e.alive || e.kind == EK_RESOURCE || !S.enemies(player, e.owner) || e.owner == RIOT_PLAYER || &e == skip || e.district >= 0 || Sim::invulnerable(e)) continue;
        if (e.isBuilding()) {
            const BuildRole r = e.bt().role;
            if (!e.constructed || !(r == BR_SUPPLY || r == BR_POWER || r == BR_INCOME || r == BR_FACTORY || r == BR_BARRACKS || r == BR_AIRFIELD || r == BR_TECH)) continue;
        } else if (!(e.isUnit() && e.ut().role == UR_HARVESTER)) continue;
        if (!(S.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && S.visibleTo(e, player))) continue;
        if (!g_map.sameGround(rally, g_map.nearestFree(e.pos, 6))) continue;
        c.push_back({enemyStrengthNear(e.pos, 11.0f), &e});
    }
    std::sort(c.begin(), c.end(), [](const std::pair<float, Entity*>& a, const std::pair<float, Entity*>& b) { return a.first < b.first; });
    for (size_t k = 0; k < c.size() && k < 6; k++) if (assaultRatio(attackers, c[k].second->pos, 11.0f, false) >= 1.3f) return c[k].second;
    return nullptr;
}

// An assault by 'attackers' on the spot 'at': everything that will meet them there. Armed structures count within 'radiusTiles' of the spot;
// the defender's fighters count in full near it and less the farther they stand (they come running), or all of them when the whole
// enemy army is what matters. Defenders also fight at home, repaired and reinforced: they get a small edge.
float AiPlayer::assaultRatio(const std::vector<Ref>& attackers, Vec2 at, float radiusTiles, bool wholeEnemy) {
    Sim& S = g_sim;
    Force A, B;
    for (auto r : attackers) { Entity* e = S.get(r); if (e) A.add(*e, 1.0f); }
    for (auto& e : S.ents) {
        if (!e.alive || e.kind == EK_RESOURCE || !S.enemies(player, e.owner)) continue;
        if (!(S.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && S.visibleTo(e, player))) continue;
        float d = dist(e.pos, at) / TILE;
        if (e.isBuilding()) { if (d <= radiusTiles) B.add(e, 1.0f); }
        else if (e.isUnit()) B.add(e, wholeEnemy ? 1.0f : (d <= radiusTiles ? 1.0f : (d <= radiusTiles * 2.5f ? 0.65f : 0.3f)));
    }
    return Force::ratio(A, B) / 1.08f;
}

// Close only complete unit lives (or survivors of a completed match). Waiting in
// reserve never produces a zero-efficiency label; quiet cleanup is censored.
void AiPlayer::learnOutcomes() {
    auto& outcomes = g_sim.players[player].unitOutcomes;
    if (useBrain && !g_sim.signal.enabled) for (const auto& o : outcomes) if (o.type >= 0 && o.type < U_COUNT && UNITS[o.type].cost > 0) {
        // A unit fighting only structures has no observed enemy army mix. Its
        // building damage cannot teach which units counter infantry, vehicles,
        // or aircraft. Feeding an all-zero mix into the shared intercept made
        // such raids shift every counter prediction and its confidence.
        if (!(o.mix[0] + o.mix[1] + o.mix[2] > 0)) continue;
        float x[UNIT_F]; Brain::unitFeatures(o.mix[0], o.mix[1], o.mix[2], x);
        brain->learnUnit(o.type, x, o.value / UNITS[o.type].cost);
    }
    outcomes.clear();
}

void AiPlayer::beginWaveLearning() {
    Player& pl = g_sim.players[player];
    if (++pl.waveSerial == 0) { ++pl.waveSerial; for (auto& e : g_sim.ents) if (e.owner == player) e.waveSerial = 0; }
    pl.waveCredit = 0;
    for (Ref r : wave) if (Entity* e = g_sim.get(r)) e->waveSerial = pl.waveSerial;
}

void AiPlayer::signalOps(std::vector<Ref>& army, std::vector<Ref>& idleArmy, int& armyCount, float& armyValue, bool defendHome) {
    Sim& S = g_sim;
    const SignalRun& run = S.signal;
    const Player& pl = S.players[player];
    auto removeLost = [&](Ref r) {
        const Entity* e = S.get(r);
        return !e || e->owner != player || e->order == O_ENTER || !S.signalFighter(*e);
    };
    signalSquad.erase(std::remove_if(signalSquad.begin(), signalSquad.end(), removeLost), signalSquad.end());
    auto onGuardOrder = [](const Entity& e) {
        return e.order == O_GUARDAREA || (e.order == O_ATTACK && e.postOrder == O_GUARDAREA);
    };
    auto release = [&](Ref r) {
        if (onGuardOrder(*S.get(r))) S.cmdStop({r});
    };
    if (defendHome) {
        for (Ref r : signalSquad) release(r);
        signalSquad.clear();
        signalStageFor = -1;
        return;
    }
    if (S.time >= nextSignalOrder && !army.empty()) {
        nextSignalOrder = S.time + 3.0f;
        const Vec2 active = run.sites[run.active];
        const bool mustContest = run.holder >= 0 && run.holder != pl.team &&
                                 run.score[run.holder] + run.remaining >= SIGNAL_GOAL;
        if (run.holder == pl.team || mustContest || signalStageFor != run.active) signalStageFor = -1;
        if (!run.warming && !mustContest && run.holder != pl.team && run.remaining <= 24) {
            // A detachment still far from the relay can get a head start on
            // the next leg. A team holding its ground stays to earn the time.
            bool near = false;
            for (Ref r : signalSquad) if (dist2(S.get(r)->pos, active) < 400 * TILE * TILE) near = true;
            if (!near) signalStageFor = run.active;
        }
        const int objective = signalStageFor == run.active ? (run.active + 1) % 4 : run.active;
        const Vec2 center = run.sites[objective];
        Vec2 post = center;
        auto safe = [&](Vec2 p) {
            return g_map.passable(tileOf(p.x), tileOf(p.y)) && !S.inFallout(p, 2 * TILE);
        };
        auto reachable = [&](Vec2 p) {
            return std::any_of(army.begin(), army.end(), [&](Ref r) {
                const Entity* e = S.get(r);
                return e && S.signalFighter(*e) && g_map.sameGround(e->pos, p);
            });
        };
        bool available = safe(post) && reachable(post);
        if (!available) {
            // The road may be blocked or contaminated. Look for a usable
            // part of the capture circle before committing more troops.
            float best = 9 * TILE * TILE + 1;
            const int x = tileOf(center.x), y = tileOf(center.y);
            for (int dy = -3; dy <= 3; dy++) for (int dx = -3; dx <= 3; dx++) {
                const Vec2 p = tileCenter(x + dx, y + dy);
                const float d2 = dist2(p, center);
                if (d2 >= best || !safe(p) || !reachable(p)) continue;
                best = d2;
                post = p;
                available = true;
            }
        }
        const int cap = 4 + pl.difficulty * 3;
        const int share = std::max(1, (int)army.size() / (pl.difficulty >= 2 ? 2 : 3));
        const int want = std::min(cap, share + (mustContest ? 2 : 0));
        auto arrival = [&](const Entity& e) { return dist(e.pos, post) / std::max(1.0f, e.ut().speed); };
        signalSquad.erase(std::remove_if(signalSquad.begin(), signalSquad.end(), [&](Ref r) {
            if (available && g_map.sameGround(S.get(r)->pos, post)) return false;
            release(r);
            return true;
        }), signalSquad.end());
        if ((int)signalSquad.size() > want) {
            std::stable_sort(signalSquad.begin(), signalSquad.end(), [&](Ref a, Ref b) {
                return arrival(*S.get(a)) < arrival(*S.get(b));
            });
            while ((int)signalSquad.size() > want) {
                release(signalSquad.back());
                signalSquad.pop_back();
            }
        }
        if (available) {
            std::vector<Ref> send;
            for (Ref r : signalSquad) {
                const Entity& e = *S.get(r);
                if (!onGuardOrder(e) || dist2(e.zone, post) > 1.0f) send.push_back(r);
            }
            if ((int)signalSquad.size() < want) {
                std::vector<std::pair<float, Ref>> candidates;
                for (Ref r : army) {
                    const Entity* e = S.get(r);
                    if (!e || !S.signalFighter(*e) || e->order == O_ENTER || onSignalDuty(r) || inWing(r) ||
                        (attacking && std::find(wave.begin(), wave.end(), r) != wave.end()) ||
                        std::find(relicSquad.begin(), relicSquad.end(), r) != relicSquad.end() ||
                        !g_map.sameGround(e->pos, post)) continue;
                    candidates.emplace_back(arrival(*e), r);
                }
                const size_t take = std::min(candidates.size(), size_t(want) - signalSquad.size());
                std::partial_sort(candidates.begin(), candidates.begin() + take, candidates.end(), [](const auto& a, const auto& b) {
                    return a.first != b.first ? a.first < b.first : a.second.idx < b.second.idx;
                });
                for (size_t i = 0; i < take; i++) {
                    signalSquad.push_back(candidates[i].second);
                    send.push_back(candidates[i].second);
                }
            }
            if (!send.empty()) {
                const float radius = std::min(SIGNAL_RADIUS * 0.65f, SIGNAL_RADIUS - dist(post, center));
                S.cmdGuardArea(send, post, radius);
                if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] SIGNAL: %zu ordered to site %d\n", player, S.time, send.size(), objective);
            }
        }
    }
    // The normal offensive and defensive orders only see the free army.
    // Production above still counts the detachment against its army cap.
    auto it = std::remove_if(army.begin(), army.end(), [&](Ref r) {
        if (!onSignalDuty(r)) return false;
        if (const Entity* e = S.get(r)) {
            armyCount--;
            armyValue -= unitValue(*e);
        }
        return true;
    });
    army.erase(it, army.end());
    idleArmy.erase(std::remove_if(idleArmy.begin(), idleArmy.end(), [&](Ref r) { return onSignalDuty(r); }), idleArmy.end());
}

// A few reserve infantry secure a nearby, reachable landmark. Do not pull a
// committed wave, medic or boarding passenger away from its job.
void AiPlayer::garrisonStrongholds() {
    Sim& S = g_sim;
    if (!on(FEAT_SPECIAL) || S.players[player].difficulty < 1 || S.time < nextFortOrder) return;
    nextFortOrder = S.time + 12;
    Entity* best = nullptr; float bd = 30 * TILE;
    for (auto& fort : S.ents) {
        if (!fort.alive || !fort.isBuilding() || fort.bt().role != BR_STRONGHOLD) continue;
        // a prize (derrick, lighthouse, depot) is worth a longer walk, and one an enemy left empty is there to be taken; the better commanders
        // know where the prizes stand without having to stumble on them first
        const bool prize = prizeType(fort.type);
        if (prize && haulersNow < 2 && fort.type != B_N_DERRICK) continue;   // no supply line: only a prize that pays is worth its last soldiers
        if (fort.owner >= 0 && fort.owner != player && !(prize && fort.passengers.empty() && S.enemies(player, fort.owner))) continue;
        if ((!S.explored(player, fort.tx, fort.ty) && !(prize && S.players[player].difficulty >= 2)) || S.garrisonInfantry(fort) >= std::min(prize ? 3 : 4, S.garrisonCap(fort))) continue;
        if (fort.owner != player && S.garrisonInfantry(fort) > 0) continue;
        float d = dist(fort.pos, rally) - (prize ? (6.0f + 5.0f * S.players[player].difficulty) * TILE : 0.0f); if (d < bd && !S.inFallout(fort.pos)) { best = &fort; bd = d; }
    }
    if (!best) return;
    std::vector<Ref> pick;
    int incoming = S.garrisonInfantry(*best);
    Ref target = S.refOf(*best);
    for (auto& e : S.ents) if (e.alive && e.owner == player && e.order == O_ENTER && e.targetEnt == target) incoming++;
    int want = std::min(4, S.garrisonCap(*best)) - incoming;
    std::vector<Vec2> path;
    for (auto& e : S.ents) {
        if ((int)pick.size() >= want) break;
        if (!e.alive || e.owner != player || !e.isUnit() || e.ut().kind != UK_INF || e.ut().role != UR_COMBAT || e.carrier.valid() || e.fall > 0 || isHellGuard(S.refOf(e))) continue;
        if (onSignalDuty(S.refOf(e))) continue;
        if (e.order != O_IDLE && e.order != O_GUARDAREA && e.order != O_GUARDPOS) continue;
        if (dist(e.pos, best->pos) > (prizeType(best->type) ? 46 : 25) * TILE || !S.canBoard(e, *best)) continue;
        Vec2 entry = g_map.nearestFree(best->pos + (e.pos - best->pos).norm() * (best->radius() + TILE), 6);
        if (g_map.findPath(e.pos, entry, path)) pick.push_back(S.refOf(e));
    }
    if (!pick.empty()) S.cmdEnter(pick, target);
}

// F2_PRIZE: the paying prizes are objectives. The nearest Oil Derrick that nobody holds (or that we hold with fewer than two soldiers) gets a squad of
// three from whatever infantry stands idle, wherever it stands; the walk may be long, the derrick pays for the squad within a minute of its arrival.
void AiPlayer::prizeRush() {
    Sim& S = g_sim;
    const Player& pl = S.players[player];
    if (!on2(F2_PRIZE) || pl.difficulty < 1 || S.time < nextPrizeOrder || S.time < 60) return;
    nextPrizeOrder = S.time + 9;
    Entity* best = nullptr; float bd = (70.0f + 25.0f * pl.difficulty) * TILE;
    for (auto& d : S.ents) {
        if (!d.alive || d.type != B_N_DERRICK) continue;
        const int in = S.garrisonInfantry(d);
        if (d.owner == player ? in >= 2 : in > 0) continue;   // manned by us, or somebody else is inside
        bool bad = false; for (int k = 0; k < prizeBadN; k++) if (prizeBad[k] == S.refOf(d)) bad = true;
        if (bad || S.inFallout(d.pos) || enemyStrengthNear(d.pos, 8) > 500) continue;
        const float dd = dist(d.pos, pl.basePos); if (dd < bd) { best = &d; bd = dd; }
    }
    if (!best) return;
    const Ref target = S.refOf(*best);
    int incoming = S.garrisonInfantry(*best);
    for (auto& e : S.ents) if (e.alive && e.owner == player && e.order == O_ENTER && e.targetEnt == target) incoming++;
    const int want = std::min(3, S.garrisonCap(*best)) - incoming;
    if (want <= 0) return;
    std::vector<std::pair<float, Entity*>> cand;
    for (auto& e : S.ents) {
        if (!e.alive || e.owner != player || !e.isUnit() || e.ut().kind != UK_INF || e.ut().role != UR_COMBAT || e.carrier.valid() || e.fall > 0 || isHellGuard(S.refOf(e))) continue;
        if (onSignalDuty(S.refOf(e))) continue;
        if ((e.order != O_IDLE && e.order != O_GUARDAREA && e.order != O_GUARDPOS) || !S.canBoard(e, *best)) continue;
        cand.push_back({ dist(e.pos, best->pos), &e });
    }
    if (cand.empty()) return;
    std::sort(cand.begin(), cand.end(), [](const std::pair<float, Entity*>& a, const std::pair<float, Entity*>& b) { return a.first < b.first; });
    std::vector<Vec2> path;
    const Vec2 entry = g_map.nearestFree(best->pos + (cand[0].second->pos - best->pos).norm() * (best->radius() + TILE), 6);
    if (!g_map.findPath(cand[0].second->pos, entry, path)) {   // over water, or walled off: not this one
        if (prizeBadN < 8) prizeBad[prizeBadN++] = target;
        nextPrizeOrder = S.time + 1;
        return;
    }
    std::vector<Ref> pick;
    for (int k = 0; k < (int)cand.size() && (int)pick.size() < want; k++) pick.push_back(S.refOf(*cand[k].second));
    S.cmdEnter(pick, target);
    if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] %d soldiers sent to the derrick at %d,%d\n", player, S.time, (int)pick.size(), best->tx, best->ty);
}

// Feed the outcome of a finished wave back into the model: did it destroy at least as much as it lost?
void AiPlayer::endWave(float remainingValue) {
    flank.clear(); flankPhase = 0;   // (F2_PINCER: the wave's flank is over with it)
    if (!waveHasSample) return;
    waveHasSample = false;
    Player& pl = g_sim.players[player];
    float dealt = pl.waveCredit;
    float lost = std::max(0.0f, waveValue - remainingValue);
    bool success = dealt >= lost * 0.9f && dealt > 300;
    if (useBrain && !g_sim.signal.enabled) brain->learnWave(waveX, success);
    if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] wave result: dealt %.0f lost %.0f -> %s\n", player, g_sim.time, dealt, lost, success ? "success" : "failure");
    // FEAT_ADAPT: an army that lost far more than it took has met defences its plan did not reckon with. An all-in opening (a rush, an air force
    // first) gives up after one such wave, any other plan after two: more defences, one more income structure, and waves only when they are bigger
    if (!success && lost > std::max(1500.0f, dealt * 1.2f)) failStreak = std::min(3, failStreak + 1); else if (success) failStreak = 0;
    if (on(FEAT_ADAPT) && !success && lost > std::max(3000.0f, dealt * 1.5f) && !adapted) {
        failedWaves++;
        if (failedWaves >= ((doctrine == DOC_RUSH || doctrine == DOC_AIR) ? 1 : 2)) {
            adapted = true;
            style.thr = std::max(style.thr, 1.2f); style.def = std::max(style.def, 1.4f); style.army = std::max(style.army, 1.0f);
            style.incomes = std::min(INCOME_MAX, style.incomes + 1); style.incomeFrom = std::max(0.5f, style.incomeFrom - 0.5f);
            if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] ADAPT: %s opening failed (%d waves): defences, economy and bigger waves now\n", player, g_sim.time, DOCTRINE_NAME[doctrine], failedWaves);
        }
    }
}

void AiPlayer::managePower() {
    Player& pl = g_sim.players[player];
    int base = firstBuildOf(pl.faction);
    // count power that is under construction too
    int pending = 0;
    for (auto& e : g_sim.ents) if (e.alive && e.isBuilding() && e.owner == player && !e.constructed && e.bt().power > 0) pending += e.bt().power;
    if (pl.powerMade + pending < pl.powerUsed + 4) tryBuild(base + BR_POWER, pl.basePos);
}

// An enemy nuke takes seven seconds to arrive and its circle is public. A smart commander pulls everything it can out of the circle;
// the difficulty sets how long it takes to notice the launch (easy commanders never do).
void AiPlayer::dodgeNukes() {
    Sim& S = g_sim;
    if (!smart || S.nukes.empty()) return;
    Player& pl = S.players[player];
    if ((pl.difficulty < 1 && !on(FEAT_EASYWIT)) || (S.tick & 3) != (u32)(player & 3)) return;
    float notice = pl.difficulty >= 3 ? 0.3f : (pl.difficulty == 2 ? 2.0f : (pl.difficulty == 1 ? 4.5f : 6.5f));   // (an Easy army notices last)   // seconds after the launch before it reacts
    // every warhead coming down on us that we can still outrun (a Hydra's five land in a ring: a unit has to leave all of their circles, not run
    // from one into the next, and be told so once instead of every few ticks)
    struct Threat { Vec2 at; float safe; };
    Threat th[64]; int nt = 0;
    for (auto& n : S.nukes) {
        bool hurts = S.nukeHurts(n, player);   // (a human ally's nuke hurts us too: get out of the way, never hit back)
        if (!hurts || n.super || n.t < notice || n.t > Sim::flightOf(n) - 0.5f) continue;   // (nothing outruns a Super Nuke)
        if (nt < 64) th[nt++] = { n.pos, Sim::nukeRadius(n) + 2.0f * TILE };
    }
    if (nt == 0) return;
    auto inside = [&](Vec2 p) { for (int k = 0; k < nt; k++) if (dist2(p, th[k].at) <= th[k].safe * th[k].safe) return true; return false; };
    float reach = 0; Vec2 lo(1e30f, 1e30f), hi(-1e30f, -1e30f);
    for (int k = 0; k < nt; k++) { reach = std::max(reach, th[k].safe); lo = Vec2(std::min(lo.x, th[k].at.x), std::min(lo.y, th[k].at.y)); hi = Vec2(std::max(hi.x, th[k].at.x), std::max(hi.y, th[k].at.y)); }
    for (auto& e : S.ents) {
        if (!e.alive || e.owner != player || !e.isUnit() || e.isAir() || e.carrier.valid() || phantomType(e.type)) continue;   // aircraft cannot outrun a warhead (see Sim::dodgeDanger), a soldier aboard goes where its carrier goes, and a Phantom Jeep (ai_phantom.cpp) takes a warhead on the chin
        if (e.pos.x < lo.x - reach || e.pos.y < lo.y - reach || e.pos.x > hi.x + reach || e.pos.y > hi.y + reach || !inside(e.pos)) continue;
        if (e.order == O_MOVE && !inside(e.target)) continue;   // already on its way out of every circle
        Vec2 away;
        for (int k = 0; k < nt; k++) { Vec2 d = e.pos - th[k].at; float l = d.len(); if (l <= th[k].safe) away += (l > 4 ? d * (1.0f / l) : (pl.basePos - th[k].at).norm()) * (th[k].safe - l + TILE); }
        Vec2 dir = away.len2() > 1e-6f ? away.norm() : (pl.basePos - e.pos).norm();
        Vec2 dest = e.pos;
        for (int stp = 0; stp < 30 && inside(dest); stp++) dest = dest + dir * (2.0f * TILE);
        dest = dest + dir * (3.0f * TILE);
        dest = Vec2(clampf(dest.x, TILE, WORLD_W - TILE), clampf(dest.y, TILE, WORLD_H - TILE));
        S.cmdMove({S.refOf(e)}, dest, false);
        dodges++;
    }
}

void AiPlayer::think() {
    Sim& S = g_sim;
    Player& pl = S.players[player];
    if (S.time < nextThink) return;
    ThinkProf prof(player);
    float cadence = pl.difficulty >= 3 ? 0.35f : (pl.difficulty == 2 ? 0.5f : (pl.difficulty == 1 ? 0.8f : 1.3f));
    if (on2(F2_SHARP) && pl.difficulty == 1) cadence = 0.5f;   // (Hard thinking at Brutal's pace lost 43-53 against a 50-42 baseline: Normal only)
    nextThink = S.time + cadence;
    const bool wits = pl.difficulty >= 1 || on(FEAT_EASYWIT);   // sensible play (not economy): Normal and up, and Easy with FEAT_EASYWIT
    tu = tuneFor(pl.difficulty);   // (again here: the human may raise an army's difficulty mid-match)
    {   // units The Chosen turned are the enemy's now: they leave every list of the commander's (it would go on giving them orders)
        auto lost = [&](Ref r) { const Entity* e = S.get(r); return !e || e->owner != player; };
        wave.erase(std::remove_if(wave.begin(), wave.end(), lost), wave.end());
        escort.erase(std::remove_if(escort.begin(), escort.end(), lost), escort.end());
        feint.erase(std::remove_if(feint.begin(), feint.end(), lost), feint.end());
    }
    if (on2(F2_WARY)) noteLosses();
    if (!pendingMoves.empty()) flushMoves();   // the rest of a big group order given in an earlier think
    // The survey below keeps plain pointers into the entity array (hq, yards, factories, ...) and the orders it gives may place construction
    // sites: room for them up front, so a site placed mid-think can never move the array under those pointers.
    if (S.ents.capacity() < S.ents.size() + 256) S.ents.reserve(S.ents.size() + 1024);
    int base = firstBuildOf(pl.faction);
    int ubase = firstUnitOf(pl.faction);
    float minutes = S.time / 60.0f;
    if (on(FEAT_PERSONA) && !introduced && S.time > 3.0f && pl.difficulty >= 1) {   // who the human player is up against (or fighting beside)
        introduced = true;
        const Persona& P = pers();
        for (int q = 0; q < S.numPlayers; q++) {
            if (q == player || S.players[q].isAI) continue;
            char msg[200];
            if (S.enemies(player, q)) snprintf(msg, sizeof msg, "Enemy commander %s (%s, %s): %s", commander, P.title, FACTION_NAME[pl.faction], P.blurb);
            else snprintf(msg, sizeof msg, "Allied commander %s (%s) is with you: %s", commander, P.title, P.blurb);
            S.emit(EV_MSG, q, SND_NONE, pl.basePos, msg);
            // FEAT_PROFILE: an enemy commander that has met this person before says what it remembers (and has readied for): the habit it is surest of
            const OppProfile& M = brain->prof[docCtx];
            if (on(FEAT_PROFILE) && useBrain && S.enemies(player, q) && docCtx >= 2 && M.n >= 2) {
                const char* line = nullptr;
                if (M.firstHit < 330.0f) line = "you like to strike early - I will be waiting";
                else if (M.airPeak > 0.3f) line = "I remember your air force - the flak is up this time";
                else if (M.nukeAt < 900.0f) line = "your warheads come early - my anti-nuke defences will be ready";
                else if (M.mix[0] > 0.55f) line = "your infantry will not surprise me again";
                else if (M.mix[1] > 0.6f) line = "your tanks will not surprise me again";
                else if (M.firstHit > 900.0f) line = "you take your time - I will not give you that time";
                if (line) { snprintf(msg, sizeof msg, "%s: %s.", commander, line); S.emit(EV_MSG, q, SND_NONE, pl.basePos, msg); }
            }
        }
    }
    // a commander with money in the bank does not wait for the clock: the timed gates for tech, airfields, upgrades and nukes run on 'effective' minutes
    float tm = minutes;
    const float ease = (pl.difficulty >= 2 || (on2(F2_SHARP) && pl.difficulty == 1)) ? 1.0f : 0.5f;   // Normal uses the spending engine at half strength: the full engine is Hard and Brutal's
    if (on(FEAT_MACRO) && pl.difficulty >= 1) tm += ease * clampf((pl.money - 4000.0f) / 2500.0f, 0.0f, 6.0f);
    if (on(FEAT_MACRO) && S.time - incomeT >= 10.0f) {   // credits per second coming in (hauled supplies and income structures)
        float inc = (float)(pl.harvested + pl.mined), r = (inc - incomeAt) / (S.time - incomeT);
        incomeRate = incomeRate <= 0 ? r : 0.6f * incomeRate + 0.4f * r;
        incomeAt = inc; incomeT = S.time;
    }

    prof.mark("setup");
    // ---------- survey
    int dozers = 0, civDozers = 0, harvesters = 0, armyCount = 0, shipsOrJeeps = 0; float armyValue = 0, fleetValue = 0;
    std::vector<Ref> army, idleArmy, aircraft, haulers, medics, spies, scouts, fleet, jeeps, decon, shadowNow;
    Ref chosen;   // The Chosen and its Shadow Guard are led apart from the army (ai_chosen.cpp)
    Ref phantomRef;   // the Phantom Jeep is led apart from the army and every defence (ai_phantom.cpp, F2_PHANTOM)
    Entity* hq = nullptr;
    std::vector<Entity*> supplyHubs, barracks, factories, airfields, damaged, yards;
    std::vector<Entity*> xHubs, xBarracks, xFactories;   // F2_EXPAND: the expansions' own (kept out of the home base's lists and counts)
    bool expanding = false;
    if (on2(F2_EXPAND)) for (const Expansion& x : xs) if (x.active) expanding = true;
    if (expanding) for (Expansion& x : xs) { x.nAll = x.nHub = x.nBar = x.nFac = x.nPow = x.nGun = x.nAA = x.nAir = x.nYard = x.nWall = x.nBunker = x.cHub = x.cBar = x.cPow = x.cGun = 0; }
    int turrets = 0, aaTurrets = 0, powerPlants = 0, techs = 0, incomes = 0, ramps = 0, antiNukes = 0, bunkers = 0, civics = 0, silos = 0, walls = 0, masts = 0;
    thinkId = ++g_thinkSeq;
    std::fill(ownByType, ownByType + U_COUNT, 0);
    for (auto& e : S.ents) {
        if (!e.alive || e.owner != player) continue;
        if (e.isUnit()) {
            ownByType[e.type]++;
            const UnitType& ut = e.ut();
            if (ut.role == UR_DOZER) { if (civicDozerType(e.type)) civDozers++; else dozers++; }   // (a civilian dozer raises only the town: it is counted apart)
            else if (ut.role == UR_HARVESTER) { harvesters++; haulers.push_back(S.refOf(e)); }
            else if (ut.role == UR_SPY) spies.push_back(S.refOf(e));         // spies capture structures: never part of a wave
            else if (chosenType(e.type) && on2(F2_CHOSEN)) chosen = S.refOf(e);
            else if (shadowType(e.type) && on2(F2_CHOSEN)) shadowNow.push_back(S.refOf(e));
            else if (ghostType(e.type) || ghost2Type(e.type)) {}   // (the Ghosts keep to themselves; Ghost2 patrols autonomously)
            else if (phantomType(e.type)) { if (on2(F2_PHANTOM)) phantomRef = S.refOf(e); }   // (never in the army, a wave, a group or a defence: ai_phantom.cpp drives it)
            else if (S.time < feintUntil && std::find(feint.begin(), feint.end(), S.refOf(e)) != feint.end()) {}   // (a feint is on its own errand for a while)
            else if (expanding && xGuard(e)) {}   // (an expansion's guards stay at it: no wave, no reserve)
            else if (ut.role == UR_SCOUT) scouts.push_back(S.refOf(e));      // spy drones see what is hidden and coordinate as a swarm
            else if (ut.role == UR_TRANSPORT) {}                             // (the commander has no use for cargo choppers)
            else if (ut.role == UR_DECON) decon.push_back(S.refOf(e));       // anti-radiation trucks scrub fallout off the base: never part of a wave
            else if (ut.kind == UK_AIR) { if (!ut.temp && !inEmpireRaid(S.refOf(e))) aircraft.push_back(S.refOf(e)); }   // (a Hotline Strike fighter is on loan: it flies its own run)
            else if (smart && ut.role == UR_HEALER) medics.push_back(S.refOf(e));   // medics trail the army instead of leading the charge
            else if (subType(e.type)) {}   // (the submarines keep to themselves: subOps)
            else if (ut.naval) { fleet.push_back(S.refOf(e)); fleetValue += unitValue(e); shipsOrJeeps++; }   // (the fleet is handled apart from the land army)
            else {
                if (e.carrier.valid() || e.order == O_ENTER || isTorcher(S.refOf(e)) || isHellGuard(S.refOf(e)) || inEmpireRaid(S.refOf(e))) continue;
                army.push_back(S.refOf(e)); armyCount++; armyValue += unitValue(e);
                if (e.order == O_IDLE && !e.carrier.valid() && !(wingsPosted > 0 && inWing(S.refOf(e)))) idleArmy.push_back(S.refOf(e));   // (F2_TRAP: the ambush wings stay where they hide)
                if (ut.cargoCap > 0 && ut.kind == UK_VEH) { jeeps.push_back(S.refOf(e)); shipsOrJeeps++; }
            }
        } else {
            if (e.district >= 0) continue;   // a town round the lake it holds is not part of its base (see civilAffairs)
            if (e.bt().relic && dist(e.pos, pl.basePos) > 45.0f * TILE) continue;   // (a relic outpost it holds far from home: not the base, nobody is sent to mend it)
            if (expanding) {   // F2_EXPAND: what stands at an expansion is tallied for it alone (and its production still trains)
                const int xi = xSlotOf(e.pos);
                if (xi >= 0) {
                    Expansion& x = xs[xi];
                    const BuildRole r = e.bt().role;
                    x.nAll++;
                    switch (r) {
                    case BR_SUPPLY: x.nHub++; if (e.constructed) x.cHub++; xHubs.push_back(&e); break;
                    case BR_BARRACKS: x.nBar++; if (e.constructed) x.cBar++; xBarracks.push_back(&e); break;
                    case BR_FACTORY: x.nFac++; xFactories.push_back(&e); break;
                    case BR_POWER: x.nPow++; if (e.constructed) x.cPow++; break;
                    case BR_TURRET: x.nGun++; if (e.constructed) x.cGun++; break;
                    case BR_AATURRET: x.nAA++; break;
                    case BR_AIRFIELD: x.nAir++; airfields.push_back(&e); break;
                    case BR_NAVAL: x.nYard++; yards.push_back(&e); break;
                    case BR_WALL: case BR_FWALL: x.nWall++; break;
                    case BR_BUNKER: x.nBunker++; break;
                    default: break;
                    }
                    continue;
                }
            }
            if (e.constructed && e.hp < e.maxHp * 0.6f && !(smart && S.inFallout(e.pos))) damaged.push_back(&e);
            switch (e.bt().role) {
            case BR_HQ:
                if (!hq || !empire() || (e.constructed != hq->constructed ? e.constructed : dist2(e.pos, pl.basePos) < dist2(hq->pos, pl.basePos))) hq = &e;
                break;
            case BR_SUPPLY: supplyHubs.push_back(&e); break;
            case BR_BARRACKS: barracks.push_back(&e); break;
            case BR_FACTORY: factories.push_back(&e); break;
            case BR_AIRFIELD: airfields.push_back(&e); break;
            case BR_TURRET: case BR_AATURRET: turrets++; if (e.bt().role == BR_AATURRET) aaTurrets++; break;
            case BR_POWER: powerPlants++; break;
            case BR_TECH: techs++; break;
            case BR_INCOME: incomes++; break;
            case BR_NUKE: ramps++; break;
            case BR_NAVAL: yards.push_back(&e); break;
            case BR_ANTINUKE: antiNukes++; break;
            case BR_BUNKER: bunkers++; break;
            case BR_CIVIC: civics++; break;
            case BR_UNUKE: silos++; break;
            case BR_WALL: walls++; break;
            case BR_STRONGHOLD: break;   // neutral map landmarks are not the army's production
            case BR_ISLANDNUKE: break;
            case BR_FWALL: walls++; break;
            case BR_WAYMAKER: break;   // (gone again in a few seconds)
            case BR_HEALANT: masts++; break;
            case BR_RELICCOMMAND: case BR_RELICFOUNDRY: case BR_RELICPAD: case BR_RELICSILO: break;   // (the relic structures it holds: relicOps)
            case BR_STORM_CORE: break;  // Special outposts are handled by empire/frontier.
            case BR_BRIDGE: break;
            case BR_STORM_BASE: break;
            case BR_CBRIDGE: break;
            case BR_NONE: break;
            }
        }
    }
    // enemy intel (only what we've explored)
    int enemyInf = 0, enemyVeh = 0, enemyAir = 0, enemyAirfields = 0, enemyShips = 0, enemyRamps = 0; float enemyArmyValue = 0, threatValue = 0;
    Vec2 armyCen; float armyW = 0;   // F2_SOFTSPOT: the value-weighted centre of the enemy's combat units in sight
    Entity* threat = nullptr; float threatDist = 1e18f; int threatCount = 0;
    std::vector<Entity*> enemyUnits;
    std::vector<Entity*> ownBuildings;
    for (auto& e : S.ents) if (e.alive && e.isBuilding() && e.owner == player && e.district < 0 && !(e.bt().relic && dist(e.pos, pl.basePos) > 45.0f * TILE) && !(expanding && xSlotOf(e.pos) >= 0)) ownBuildings.push_back(&e);   // (its towns round the lake are defended apart: civilAffairs; a relic outpost far from home is not the base)
    // an enemy within 12 tiles of the edge of one of our structures: most enemies stand far outside the box round the base and are passed over at
    // once; the rest stop at the first structure in reach (it was the distance to every structure for every enemy on the map)
    float ox0 = 1e18f, oy0 = 1e18f, ox1 = -1e18f, oy1 = -1e18f;
    for (auto* b : ownBuildings) { ox0 = std::min(ox0, b->tx * (float)TILE); oy0 = std::min(oy0, b->ty * (float)TILE); ox1 = std::max(ox1, (b->tx + b->bt().w) * (float)TILE); oy1 = std::max(oy1, (b->ty + b->bt().h) * (float)TILE); }
    ox0 -= 12 * TILE; oy0 -= 12 * TILE; ox1 += 12 * TILE; oy1 += 12 * TILE;
    auto nearOwn = [&](Vec2 p) {
        if (p.x < ox0 || p.x > ox1 || p.y < oy0 || p.y > oy1) return false;
        for (auto* b : ownBuildings) if (S.distToEntity(p, *b) < 12 * TILE) return true;
        return false;
    };
    for (auto& e : S.ents) {
        if (!e.alive || e.kind == EK_RESOURCE || !S.enemies(player, e.owner)) continue;
        int tx = clampi(tileOf(e.pos.x), 0, MAP_W - 1), ty = clampi(tileOf(e.pos.y), 0, MAP_H - 1);
        if (!S.explored(player, tx, ty) || !S.visibleTo(e, player)) continue;   // (stealthy enemies stay unknown until a spy drone finds them)
        const bool islandGuard = e.owner == RIOT_PLAYER && e.stormUnit;
        if (e.owner == RIOT_PLAYER && (on(FEAT_RIOT) || islandGuard)) {   // local hazards are threats, not the opponent army the profile learns
            if (!e.isUnit()) continue;
            if (nearOwn(e.pos)) { threatCount++; float db = dist(e.pos, pl.basePos); if (db < threatDist) { threatDist = db; threat = &e; } }
            enemyUnits.push_back(&e);
            continue;
        }
        if (e.isUnit()) {
            const UnitType& ut = e.ut();
            if (ut.role == UR_COMBAT) {
                if (ut.kind == UK_INF) enemyInf++; else if (ut.kind == UK_AIR) enemyAir++; else { enemyVeh++; if (ut.naval) enemyShips++; }
                enemyArmyValue += unitValue(e);
                if (on2(F2_SOFTSPOT)) { const float v = unitValue(e); armyCen += e.pos * v; armyW += v; }
                enemyUnits.push_back(&e);
                // threats: enemy combat units close to any of our structures
                if (nearOwn(e.pos)) { threatCount++; threatValue += unitValue(e); float db = dist(e.pos, pl.basePos); if (db < threatDist) { threatDist = db; threat = &e; } }
            }
        } else if (e.isBuilding() && e.bt().role == BR_AIRFIELD) enemyAirfields++;
        else if (e.isBuilding() && e.bt().role == BR_NUKE) enemyRamps++;
    }
    if (on2(F2_SOFTSPOT) && armyW > 0) { armyAt = armyCen * (1.0f / armyW); armyAtT = S.time; }   // F2_SOFTSPOT: where the enemy's army was seen
    prof.mark("survey_intel");
    for (auto& n : S.nukes) if (n.id > seenNukeIds) { seenNukeIds = n.id; if (S.enemies(player, n.owner)) nukesSeen++; }   // warheads launched at anybody on our side's account count: a commander that has seen a nuke builds defences
    if (!threat) {
        // also react to harvesters being attacked near home
        for (auto& e : S.ents) {
            if (!e.alive || e.owner != player || !e.isUnit() || e.ut().role != UR_HARVESTER || S.time - e.lastDamaged > 3.0f) continue;
            Entity* a = S.get(e.attacker);
            if (a && a->isUnit() && S.enemies(player, a->owner) && dist(a->pos, pl.basePos) < 24 * TILE) { threat = a; threatCount = 1; break; }
        }
    }

    // FEAT_PUNISH: a raid on the base is over once no enemy fighter has been near it for a few seconds; one that came in force has spent the
    // attacker's army (beaten off, or gone home with what is left of it), and for a while a counterattack may go in on a thinner margin
    // (only a raid met at home counts: enemies round our structures while our own wave is out are the enemy's army defending, or its counter)
    if (on(FEAT_PUNISH)) {
        if (threatValue > 0) { raidPeak = std::max(raidPeak, threatValue); lastRaidT = S.time; if (attacking) raidPeak = -1e9f; }
        else if (raidPeak != 0 && S.time - lastRaidT > 5.0f) {
            if (raidPeak >= 1800.0f && !attacking) { punishUntil = S.time + 35.0f; if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] raid of %.0f beaten off: counterattack window\n", player, S.time, raidPeak); }
            raidPeak = 0;
        }
    }
    if (on(FEAT_PROFILE)) observe(enemyInf, enemyVeh, enemyAir, threatValue);
    // FEAT_PROFILE: what this kind of opponent did in earlier matches (two at least), to be ready for it before it shows
    const OppProfile* opp = oppProf = (on(FEAT_PROFILE) && useBrain && pl.difficulty >= 1 && brain->prof[docCtx].n >= 2) ? &brain->prof[docCtx] : nullptr;
    // allies: enemy fighters closing on a teammate's structures call for help (a computer ally defends the human's base too)
    Entity* allyThreat = nullptr;
    if (smart && !threat && wits && S.time > 120.0f) {
        std::vector<Entity*> allyBuildings;
        for (auto& e : S.ents) if (e.alive && e.isBuilding() && e.owner >= 0 && e.owner != player && S.players[e.owner].team == pl.team) allyBuildings.push_back(&e);
        float best = 1e18f;
        if (!allyBuildings.empty()) for (auto* u : enemyUnits) {
            float d = 1e18f; for (auto* b : allyBuildings) d = std::min(d, S.distToEntity(u->pos, *b));
            if (d > 10 * TILE) continue;
            float db = dist(u->pos, pl.basePos);
            if (db < 70 * TILE && db < best) { best = db; allyThreat = u; }
        }
    }

    // a human teammate's push: where their fighters are out in the field and what they are up against
    hasFront = false;
    Entity* frontTarget = nullptr; int frontHuman = -1;
    if (on(FEAT_ALLY) && wits) {
        Vec2 sum; int n = 0;
        for (auto& e : S.ents) {
            if (!e.alive || !e.isUnit() || e.isAir() || e.owner < 0 || e.owner == player || S.players[e.owner].isAI || S.players[e.owner].team != pl.team || e.ut().role != UR_COMBAT || e.weapon() < 0) continue;
            sum += e.pos; n++; frontHuman = e.owner;
        }
        if (n >= 5) {
            Vec2 c = sum * (1.0f / n);
            if (dist(c, S.players[frontHuman].basePos) > 16 * TILE) {   // out in the field, not parked at home
                float bd = 28 * TILE;
                for (auto& e : S.ents) {
                    if (!e.alive || !e.isBuilding() || !S.enemies(player, e.owner) || !(S.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && S.visibleTo(e, player))) continue;
                    float d = dist(e.pos, c); if (d < bd) { bd = d; frontTarget = &e; }
                }
                if (frontTarget) { humanFront = c; hasFront = true; }
            }
        }
    }

    learnOutcomes();

    // main enemy = nearest living enemy base (or, playing as a team, the one the team agreed on)
    if (on(FEAT_TEAM) && !attacking) { int f = teamFocus(); if (f >= 0 && f != mainEnemy && S.players[f].alive) { mainEnemy = f; enemyDir = (S.players[f].basePos - pl.basePos).norm(); } }
    if (mainEnemy < 0 || !S.players[mainEnemy].alive) {
        float bd = 1e18f; mainEnemy = -1;
        for (int p = 0; p < S.numPlayers; p++) if (S.players[p].alive && S.enemies(player, p)) { float d = dist2(S.players[p].basePos, pl.basePos); if (d < bd) { bd = d; mainEnemy = p; } }
        if (mainEnemy >= 0) enemyDir = (S.players[mainEnemy].basePos - pl.basePos).norm();
        else enemyDir = (Vec2(WORLD_W / 2, WORLD_H / 2) - pl.basePos).norm();
    }
    const bool seaEnemy = mainEnemy >= 0 && !g_map.sameGround(g_map.nearestFree(pl.basePos, 8), g_map.nearestFree(S.players[mainEnemy].basePos, 8));
    rally = g_map.nearestFree(pl.basePos + enemyDir * (9 * TILE), 6);
    if (smart) for (auto& f : S.fallouts) if (f.t < f.life - 10.0f && dist(rally, f.pos) < f.r + 2 * TILE) rally = g_map.nearestFree(pl.basePos + enemyDir * (3 * TILE), 6);   // never muster inside radiation
    // the rally must be ground the new units can walk to: a spot that the commander's own wall belt or a site had cut off left every fighter idle in
    // front of it, and each of them was sent there again on every think (a route search across the map each time: 20-30 ms a think, late in a match)
    for (Entity* prod : {barracks.empty() ? nullptr : barracks[0], factories.empty() ? nullptr : factories[0]}) {
        if (!prod || !prod->constructed) continue;
        Vec2 ex = S.unitExit(*prod);
        if (g_map.sameGround(rally, ex)) break;
        u16 rg = g_map.region[clampi(tileOf(ex.y), 0, MAP_H - 1) * MAP_W + clampi(tileOf(ex.x), 0, MAP_W - 1)];
        int bx, by;
        if (rg && g_map.closestInRegion(rg, clampi(tileOf(rally.x), 0, MAP_W - 1), clampi(tileOf(rally.y), 0, MAP_H - 1), bx, by)) { rally = tileCenter(bx, by); break; }
    }
    prof.mark("survey_ally");
    // radiation: whatever is not part of an attack wave walks out of a fallout zone and stays out of it
    if (smart && wits && !S.fallouts.empty()) {
        for (auto& f : S.fallouts) {
            if (f.t > f.life - 8.0f) continue;
            for (auto& e : S.ents) {
                if (!e.alive || e.owner != player || !e.isUnit() || e.isAir() || e.ut().role == UR_DECON || (e.ut().role == UR_HARVESTER && e.order == O_RETURN)) continue;   // (a decon truck is in the cloud on purpose)
                bool shielded = false;
                for (Ref tr : decon) { const Entity* t = S.get(tr); if (t && !t->carrier.valid() && t->disabledUntil <= S.time && dist(e.pos, t->pos) <= RADTRUCK_RADIUS * TILE) { shielded = true; break; } }
                if (shielded) continue;   // the decon truck's field is scrubbing this air: stay put and be safe
                if (dist(e.pos, f.pos) > f.r) continue;
                if (attacking && std::find(wave.begin(), wave.end(), S.refOf(e)) != wave.end()) continue;
                if (e.order == O_MOVE && dist(e.target, f.pos) > f.r + TILE) continue;
                Vec2 away = e.pos - f.pos; float l = away.len();
                if (l < 4) { away = pl.basePos - f.pos; l = away.len(); }
                S.cmdMove({S.refOf(e)}, f.pos + away * (1.0f / std::max(l, 1.0f)) * (f.r + 2.5f * TILE), false);
            }
        }
    }

    // decontamination: an idle anti-radiation truck heads for the nearest fallout within 70 tiles and sits in it until it is scrubbed away
    if (smart && !decon.empty() && !S.fallouts.empty()) {
        for (Ref dr : decon) {
            Entity* t = S.get(dr);
            if (!t || t->order != O_IDLE || t->carrier.valid()) continue;
            const Sim::Fallout* best = nullptr; float bd = 1e18f; Vec2 goal;
            for (auto& f : S.fallouts) {
                if (f.permanent || f.power <= 0.03f) continue;
                if (dist(t->pos, f.pos) <= f.r + RADTRUCK_RADIUS * TILE) { best = nullptr; bd = -1.0f; break; }   // already scrubbing this one
                float d = dist(t->pos, f.pos);
                if (d >= 70.0f * TILE || d >= bd) continue;
                // (the ground of the cloud it can drive to: a cloud over the sea or across a broken bridge sent it to the shore again and again)
                Vec2 g = g_map.nearestFree(f.pos, std::max(2, (int)(f.r / TILE)));
                if (dist(g, f.pos) > f.r + RADTRUCK_RADIUS * TILE || !g_map.sameGround(t->pos, g)) continue;
                bd = d; best = &f; goal = g;
            }
            if (best) S.cmdMove({dr}, goal, false);
        }
    }

    prof.mark("survey");
    // ---------- economy
    int hubs = (int)supplyHubs.size();
    const int hubsEco = hubs + (int)xHubs.size();   // (an expansion's hub feeds more haulers; the home base's own rebuilding still goes by 'hubs')
    int wantHarv = pl.brutal() ? std::min(8, hubsEco * 4) : std::min(6, hubsEco * 3);
    // a hauler pays for itself in about half a minute and the piles are vast: a smart commander keeps a bigger fleet on the road
    if (on(FEAT_ECON) && pl.difficulty >= 1) wantHarv = pl.difficulty == 1 ? std::min(8, hubsEco * 4) : std::min(pl.brutal() ? 14 : 12, hubsEco * (pl.brutal() ? 7 : 6));
    if (tu[TU_HARV] != 1.0f) wantHarv = std::min(16, (int)(wantHarv * tu[TU_HARV] + 0.5f));
    int queuedHarv = 0;
    for (auto* h : supplyHubs) for (int t : h->queue) if (UNITS[t].role == UR_HARVESTER) queuedHarv++;
    for (auto* h : xHubs) for (int t : h->queue) if (UNITS[t].role == UR_HARVESTER) queuedHarv++;
    haulersNow = harvesters;
    if (harvesters + queuedHarv < wantHarv) {
        for (auto* h : supplyHubs) if (h->constructed && h->queue.empty()) { S.cmdTrain(S.refOf(*h), ubase + 1); break; }
        if (harvesters + queuedHarv < wantHarv) for (auto* h : xHubs) if (h->constructed && h->queue.empty() && harvesters + queuedHarv < wantHarv) { if (S.cmdTrain(S.refOf(*h), ubase + 1)) queuedHarv++; }   // (the home hub's turn comes first; the expansion's hub makes up the rest)
    }
    int wantDozers = pl.difficulty >= 3 ? 5 : (pl.difficulty == 2 ? 4 : (pl.difficulty == 1 ? 3 : 2));
    if (on(FEAT_MACRO) && pl.difficulty >= 1) wantDozers += (pl.money > 6000 ? 1 : 0) + (pl.money > 14000 && pl.difficulty >= 2 ? 1 : 0);   // a rich army builds on several fronts at once
    if (expanding && wantDozers < 5) wantDozers++;   // (one more to raise the expansion while the home base keeps building)
    int queuedDozer = 0;
    if (hq) for (int t : hq->queue) if (UNITS[t].role == UR_DOZER && !civicDozerType(t)) queuedDozer++;
    prof.mark("economy");
    // ---------- recovery: most of the base is gone (a Command structure and at least one more core piece, or two pieces): rebuilding comes before
    // everything else as soon as there is a dozer and money for it (a relief drop, the bunker's trickle, what haulers still bring in)
    {
        int missing = (hq ? 0 : 2) + (hubs == 0 ? 1 : 0) + (powerPlants == 0 ? 1 : 0) + (barracks.empty() ? 1 : 0) + (factories.empty() ? 1 : 0);
        bool was = recovering;
        recovering = on(FEAT_RECOVER) && S.time > 150.0f && missing >= 2;
        if (aiDebug() && recovering != was) fprintf(stderr, "[ai%d t=%.0f] recovery mode %s (missing %d, dozers %d, $%d)\n", player, S.time, recovering ? "ON" : "off", missing, dozers, pl.money);
    }
    if (on(FEAT_RECOVER) && dozers > 0 && !idleDozer()) {   // every dozer sits in a bunker (or is busy): a stowed one is let out, it is no use underground
        bool outside = false;
        for (auto& e : S.ents) if (e.alive && e.isUnit() && e.owner == player && e.ut().role == UR_DOZER && !civicDozerType(e.type) && !e.carrier.valid()) outside = true;
        if (!outside) for (auto& e : S.ents) if (e.alive && e.isBuilding() && e.owner == player && e.bt().role == BR_BUNKER && !e.unloading && S.garrisonDozers(e) > 0) { S.cmdUnload(S.refOf(e), false, e.pos); break; }
    }
    if (recovering) wantDozers = std::max(wantDozers, 3);
    else if (empire()) wantDozers += wallCrewSize() + (hqProject.chosen ? 1 : 0);
    if (hq && hq->constructed && dozers + queuedDozer < wantDozers && hq->queue.size() < 2 && (dozers == 0 || pl.money > 1100 || (recovering && pl.money >= UNITS[ubase].cost))) S.cmdTrain(S.refOf(*hq), ubase + 0);

    // F2_EMPIRE: a due Command Center and the compound walls take their dozers and money before anything discretionary
    if (empire() && !recovering) { empireHqFounding(threat != nullptr); empireWalls(threat != nullptr, empireHqFund()); }
    else { hqProject = {}; wallCrew.clear(); }   // (lowered to Easy, or rebuilding: its dozers go back to general work)
    const int empireFund = empire() && !threat ? empireHqFund() : 0;

    const bool hellEnabled = on2(F2_GHOSTS) && pl.difficulty >= 1;
    const bool hellBlocked = recovering;
    const int hellTarget = hellEnabled ? updateHellReserve(hellBlocked) : 0;
    // This think is synchronous. Expose only spendable cash to ordinary orders, including
    // helpers that issue Sim commands directly; return the held cash before this think exits.
    struct SpendingBudget {
        int& money;
        int held = 0;
        void hold(int target) {
            money += held;
            held = std::min(money, target);
            money -= held;
        }
        ~SpendingBudget() { money += held; }
    } budget{pl.money};
    budget.hold(hellTarget + empireFund);

    prof.mark("recovery");
    // ---------- supply areas: every hub gets a gather circle around the piles near it; haulers are spread across them
    struct Mine { Vec2 c; float r; int workers; };
    std::vector<Mine> mines;
    std::vector<Entity*> allHubs = supplyHubs; allHubs.insert(allHubs.end(), xHubs.begin(), xHubs.end());
    for (auto* h : allHubs) {
        if (!h->constructed) continue;
        Vec2 sum; float wsum = 0; int n = 0;
        for (auto& p : S.ents) if (p.alive && p.kind == EK_RESOURCE && p.amount > 0 && dist(p.pos, h->pos) < 16 * TILE) { sum += p.pos * (float)p.amount; wsum += p.amount; n++; }
        if (n == 0) continue;
        Vec2 c = sum * (1.0f / wsum);
        float r = 0; for (auto& p : S.ents) if (p.alive && p.kind == EK_RESOURCE && p.amount > 0 && dist(p.pos, h->pos) < 16 * TILE) r = std::max(r, dist(p.pos, c));
        mines.push_back({c, clampf(r + 2.0f * TILE, 4.0f * TILE, 14.0f * TILE), 0});
    }
    for (auto r : haulers) { Entity* e = S.get(r); if (!e || e->zoneR <= 0) continue; for (auto& m : mines) if (dist(m.c, e->zone) < 5 * TILE) m.workers++; }
    for (auto r : haulers) {
        Entity* e = S.get(r);
        if (!e || e->zoneR > 0 || e->cargo > 0 || (e->order != O_IDLE && e->order != O_HARVEST)) continue;
        Mine* best = nullptr;
        for (auto& m : mines) if (!best || m.workers < best->workers || (m.workers == best->workers && dist(m.c, e->pos) < dist(best->c, e->pos))) best = &m;
        if (best) { S.cmdGatherArea({r}, best->c, best->r); best->workers++; }
        else if (e->order == O_IDLE) { Entity* pile = S.findPile(*e, 60 * TILE); if (pile) S.cmdHarvest({r}, S.refOf(*pile)); }   // nothing near a hub: fall back to the nearest pile anywhere
    }

    prof.mark("supply");
    // ---------- construction (one decision per think, with a reserve for economy; in recovery every free dozer gets the next core piece first)
    if (recovering && !hq) relocateBase();
    if (recovering) recoverBase(dozers, hq != nullptr);
    if (on2(F2_EXPAND))   // the second base (and its guards and the answer to a raid on it): only once the home base runs
        expansionOps(tm, !recovering && hq && hq->constructed && hubs > 0 && powerPlants > 0 && !barracks.empty() && !factories.empty(), threat != nullptr, enemyUnits, idleArmy, harvesters);
    // F2_FORTIFY: the ground routes the enemy walks to the base, once the core stands (a new home plans them again at once)
    const bool fortify = on2(F2_FORTIFY) && pl.difficulty >= 1;
    if (fortify && !recovering && hq && hq->constructed && ((S.time >= 90.0f + player * 7.0f && S.time >= nextLanes) || (!lanes.empty() && dist(lanesHome, pl.basePos) > 3.0f * TILE))) planLanes();
    Entity* dz = idleDozer();
    if (dz) {
        bool built = false;
        // 1. power
        if (pl.powerMade < pl.powerUsed) { managePower(); built = idleDozer() != dz; }
        // 2. a lost Command Core is rebuilt as soon as the treasury allows: it is the only source of dozers
        if (!built && !hq && S.countRole(player, BR_HQ, false) == 0) built = tryBuild(base + BR_HQ, pl.basePos, 14);
        // 3. supply
        if (!built && hubs == 0) {
            // nearest pile to base
            Entity* pile = nullptr; float bd = 1e18f;
            for (auto& e : S.ents) if (e.alive && e.kind == EK_RESOURCE) { float d = dist2(e.pos, pl.basePos); if (d < bd) { bd = d; pile = &e; } }
            built = tryBuild(base + BR_SUPPLY, pile ? pile->pos : pl.basePos, 26);
        }
        if (!built && powerPlants == 0) built = tryBuild(base + BR_POWER, pl.basePos);
        if (!built && barracks.empty()) built = tryBuild(base + BR_BARRACKS, pl.basePos + enemyDir * 100);
        const bool impendingAir = opp && opp->airPeak > 0.2f && S.time > opp->airAt - 90.0f;
        // Earlier policy took max(baseline, prediction). A prediction close to
        // the ordinary build plan then made no difference. Budget extra sites
        // proportional to the predicted share, discounted for short histories.
        const int baselineAA = pl.difficulty >= 3 ? 6 : (pl.difficulty == 2 ? 4 : 2);
        const float history = opp ? opp->n / (opp->n + 1.0f) : 0;
        const int learnedAA = impendingAir ? baselineAA + int(std::round(baselineAA * history * opp->airPeak)) : 0;
        // An imminent learned air threat gets a battery while the factory is
        // still being built. Existing core power, supply and barracks keep
        // priority, so an alarm cannot prevent a broken economy recovering.
        if (!built && smart && impendingAir && minutes > 3.0f && pl.difficulty >= 1 && !pl.lowPower() && aaTurrets < learnedAA)
            built = tryBuild(base + BR_AATURRET, pl.basePos, 14);
        if (!built && factories.empty()) built = tryBuild(base + BR_FACTORY, pl.basePos);
        if (!built) { int before = S.countRole(player, BR_POWER, false); managePower(); built = S.countRole(player, BR_POWER, false) != before; }
        // income structures pay for themselves in well under a minute: a smart commander raises them as soon as it has power and a first army
        // When previous matches predict an imminent air attack, finish the
        // planned air defenses before placing another income structure.
        if (!built && smart && !(impendingAir && aaTurrets < learnedAA) && incomes < style.incomes && tm > style.incomeFrom && powerPlants > 0 && !barracks.empty() && !factories.empty()) built = tryBuild(base + BR_INCOME, pl.basePos - enemyDir * 80);
        // defenses scale with time and difficulty
        int wantTurrets = std::min(pl.difficulty >= 3 ? 16 : (pl.difficulty == 2 ? 10 : (pl.difficulty == 1 ? 5 : 3)), (int)(minutes / (pl.difficulty >= 3 ? 0.8f : (pl.difficulty == 2 ? 1.0f : 1.5f))));
        if (smart) wantTurrets = (int)(wantTurrets * style.def * tu[TU_DEF] + 0.5f);
        // an opponent that hits early (by the opponent model) finds a few guns up before its usual time
        if (opp && opp->firstHit < 480.0f && S.time > opp->firstHit - 100.0f) wantTurrets = std::max(wantTurrets, pl.difficulty >= 2 ? 3 : 2);
        // anti-air follows the enemy's air power (bombers are no joke): batteries go beside the structures most worth protecting
        if (!built && smart && minutes > 3.0f && pl.difficulty >= 1) {
            int airThreat = enemyAir + 2 * enemyAirfields;
            int wantAA = std::min(12, std::max(baselineAA, (airThreat + 1) / 2 + (doctrine == DOC_AIR ? 1 : 0)));
            if (impendingAir) wantAA = std::max(wantAA, learnedAA);   // an air force is coming (as it always does)
            if (aaTurrets < wantAA) {
                Entity* key = nullptr; int bestCover = 1 << 30;
                for (auto* b : ownBuildings) {
                    BuildRole r = b->bt().role;
                    if (!b->constructed || !(r == BR_FACTORY || r == BR_AIRFIELD || r == BR_HQ || r == BR_TECH || r == BR_NUKE || r == BR_SUPPLY || r == BR_INCOME || r == BR_CIVIC || r == BR_UNUKE || r == BR_BUNKER)) continue;
                    int cover = 0; for (auto* t : ownBuildings) if (t->bt().role == BR_AATURRET && dist(t->pos, b->pos) < 9 * TILE) cover++;
                    if (cover < bestCover || (cover == bestCover && key && dist(b->pos, pl.basePos) < dist(key->pos, pl.basePos))) { bestCover = cover; key = b; }
                }
                if (key && bestCover < 2) { built = tryBuild(base + BR_AATURRET, key->pos, 10); if (built) aaTurrets++; }
            }
        }
        if (!built && turrets < wantTurrets && minutes > 2.5f && fortify && !lanes.empty()) built = fortGunsOps(enemyAir > 0 || enemyAirfields > 0 || (opp && opp->airPeak > 0.2f && S.time > opp->airAt - 90.0f));   // (the kill zones first; the spiral below gets what they do not take)
        if (!built && turrets < wantTurrets && minutes > 2.5f) {
            int kind = (enemyAir > 0 || nextTurretKind % 2 == 1) ? BR_AATURRET : BR_TURRET;
            float baseAng = std::atan2(enemyDir.y, enemyDir.x) + (nextTurretKind * 2.39996f - 1.2f) * 0.55f;
            float rad = (6.5f + (nextTurretKind % 4) * 2.2f) * TILE;
            Vec2 spot = pl.basePos + Vec2(std::cos(baseAng), std::sin(baseAng)) * rad;
            built = tryBuild(base + kind, spot, 14);
            if (built) nextTurretKind++;
        }
        if (!built && techs == 0 && tm > (pl.difficulty >= 2 ? 4.0f : 6.0f) * style.tech && pl.money > 2600) built = tryBuild(base + BR_TECH, pl.basePos);
        if (!built && airfields.size() < (seaEnemy ? 2u : 1u) && tm > (seaEnemy ? 2.0f : (pl.difficulty >= 2 ? 6.0f : 9.0f) * style.air) && pl.money > 2000) built = tryBuild(base + BR_AIRFIELD, pl.basePos);
        if (!built && factories.size() < 2 && tm > (pl.brutal() ? 4 : 7) && pl.money > (pl.brutal() ? 3000 : 4500)) built = tryBuild(base + BR_FACTORY, pl.basePos);
        // a smart commander with money piling up spends it on more production and a second airfield for the air doctrine
        if (!built && smart && !on(FEAT_MACRO) && !threat && pl.money > (pl.brutal() ? 4500 : 6500) && minutes > 5) {
            if (factories.size() < (pl.difficulty >= 3 ? 4u : (pl.difficulty == 2 ? 3u : 2u))) built = tryBuild(base + BR_FACTORY, pl.basePos);
            else if (barracks.size() < 3) built = tryBuild(base + BR_BARRACKS, pl.basePos);
            else if (doctrine == DOC_AIR && airfields.size() < 2 && techs > 0) built = tryBuild(base + BR_AIRFIELD, pl.basePos);
        }
        // production capacity follows the income: a bank that keeps growing means too few factories and barracks to turn credits into fighters
        // (and it is not put off by a fight at the door: the new buildings go up while the defenders hold)
        if (!built && on(FEAT_MACRO) && pl.difficulty >= 1 && minutes > 1.2f && powerPlants > 0) {
            float prodRate = 0;
            for (auto* f : factories) prodRate += f->constructed ? 75.0f : 40.0f;
            for (auto* b : barracks) prodRate += b->constructed ? 43.0f : 20.0f;
            prodRate *= pl.buildMul();
            static const unsigned facCap[4] = { 2, 3, 5, 7 }, barCap[4] = { 2, 3, 4, 5 };
            bool starved = pl.money > 7000 || (pl.money > 3000 && prodRate < incomeRate * 0.9f);
            if (starved) {
                bool facFirst = factories.size() * 2 <= barracks.size() * 3 + 2;
                if (factories.size() < facCap[pl.difficulty] && (facFirst || barracks.size() >= barCap[pl.difficulty])) built = tryBuild(base + BR_FACTORY, pl.basePos - enemyDir * 40);
                if (!built && barracks.size() < barCap[pl.difficulty]) built = tryBuild(base + BR_BARRACKS, pl.basePos - enemyDir * 40);
                if (!built && doctrine == DOC_AIR && airfields.size() < 2 && techs > 0 && pl.money > 5000) built = tryBuild(base + BR_AIRFIELD, pl.basePos);
            }
        }
        // expansion: a second hub near a farther pile once the closest piles thin out
        if (!built && hubs < 2 && tm > 8 && pl.money > 3000) {
            Entity* pile = nullptr; float bd = 1e18f;
            for (auto& e : S.ents) {
                if (!e.alive || e.kind != EK_RESOURCE) continue;
                float d = dist(e.pos, pl.basePos);
                bool covered = false;
                for (auto* h : supplyHubs) if (dist(h->pos, e.pos) < 14 * TILE) covered = true;
                if (!covered && d < bd && d < 40 * TILE) { bd = d; pile = &e; }
            }
            if (pile) {
                // build near the pile: temporarily search around the pile rather than the base
                Vec2 saved = pl.basePos; pl.basePos = pile->pos;
                built = tryBuild(base + BR_SUPPLY, pile->pos, 8);
                pl.basePos = saved;
            }
        }
        // steady income: oil wells / bitcoin datacenters, then nuke ramps once the economy is comfortable
        if (!built && incomes < (pl.difficulty >= 3 ? 4 : (pl.difficulty == 2 ? 3 : 2)) && tm > (pl.difficulty >= 2 ? 3.0f : 5.0f) && pl.money > 2200 && powerPlants > 0) built = tryBuild(base + BR_INCOME, pl.basePos - enemyDir * 80);
        if (!built && techs > 0 && ramps < (pl.difficulty >= 3 ? 2 : 1) && pl.difficulty >= 1 && tm > (pl.difficulty >= 3 ? 7.0f : (pl.difficulty == 2 ? 9.0f : 13.0f)) * style.nuke && pl.money > 5300) built = tryBuild(base + BR_NUKE, pl.basePos - enemyDir * 100);
        if (!built && barracks.size() < 2 && tm > 10 && pl.money > 3500) built = tryBuild(base + BR_BARRACKS, pl.basePos);
        if (!built && pl.difficulty >= 2 && on2(F2_GHOSTS) && !recovering && S.time >= nextHellBuild) {
            const int type = pl.faction == F_CYBER ? B_C_HELLBUNKER : B_K_HELLBUNKER;
            const int count = S.countBuildings(player, type);
            if (count < (pl.difficulty >= 3 ? 5 : 3) && pl.money >= BUILDS[type].cost + 1000 && S.buildAvailable(player, type)) {
                nextHellBuild = S.time + 12.0f;
                built = tryBuild(type, pl.basePos);
            }
        }
        // creative underground bunkers: placed in flanking corridors, ridges and expansion overlooks far away from the player's bunkers
        int bunkerType = pl.faction == F_CYBER ? B_C_BUNKER : B_K_BUNKER;
        int wantBunkers = pl.difficulty >= 3 ? 5 : (pl.difficulty == 2 ? 3 : (pl.difficulty == 1 ? 1 : 0));
        if (!built && smart && bunkers < wantBunkers && !barracks.empty() && tm > (pl.difficulty >= 3 ? 9.5f : 12.5f) && pl.money > BUILDS[bunkerType].cost + 2500 && S.time >= nextBunkerTry) {
            nextBunkerTry = S.time + 25.0f;
            built = tryBuild(bunkerType, pl.basePos);
        }
        // anti-nuke defences: once the enemy has a nuke ramp (or has launched a warhead) a commander with a tech structure rings its base centre with them. Every one has its
        // own chance at a warhead, so a few overlapping ones stop most of them; the more warheads have been seen, the more of them it builds
        if (!built && on(FEAT_AEGIS) && pl.difficulty >= 1 && techs > 0 && powerPlants > 0) {
            int wantAN = 0;
            const bool nukesDue = opp && opp->nukeAt < 1500.0f && S.time > opp->nukeAt - 120.0f;   // (its warheads usually start falling about now)
            if (enemyRamps > 0 || nukesSeen > 0 || nukesDue || tm > (pl.difficulty >= 3 ? 10.0f : 15.0f))
                wantAN = std::min(ANTINUKE_MAX, (pl.difficulty >= 3 ? 3 : (pl.difficulty == 2 ? 2 : 1)) + (nukesSeen > 0 ? 1 : 0) + std::min(2, nukesSeen / 2) + (enemyRamps > 1 ? 1 : 0) + (pl.money > 9000 ? 1 : 0));
            int anType = pl.faction == F_CYBER ? B_C_ANTINUKE : B_K_ANTINUKE;
            if (antiNukes < wantAN && pl.money > BUILDS[anType].cost + 1500) {
                float ang = antiNukes * 1.2566f + 0.4f;
                built = tryBuild(anType, pl.basePos + Vec2(std::cos(ang), std::sin(ang)) * (5.5f * TILE), 14);
            }
        }
        // Healing Antennas: a few cheap masts spread over the base mend whatever was hit and scrub fallout off it (more on the harder settings)
        int mastType = pl.faction == F_CYBER ? B_C_HEALANT : B_K_HEALANT;
        int wantMasts = pl.difficulty >= 3 ? 7 : (pl.difficulty == 2 ? 5 : (pl.difficulty == 1 ? 3 : 1));
        if (!built && masts < wantMasts && tm > 4.0f && pl.money > BUILDS[mastType].cost + 1200 && !threat) {
            // a mast behind the kill zone mends the walls and guns under fire (the first one, when no mast stands within 7 tiles of the heaviest gate)
            if (fortify && !lanes.empty() && dist(lanesHome, pl.basePos) <= 3.0f * TILE) {
                bool near = false;
                S.forEachNear(lanes[0].gate, 7.0f * TILE, [&](Entity& e) { if (e.isBuilding() && e.owner == player && e.bt().role == BR_HEALANT) near = true; });
                if (!near) built = fortTry(mastType, lanes[0].gate - lanes[0].dir * (6.0f * TILE), 3) == 1;   // (searched round the spot itself: tryBuild searches rings round the base)
            }
            if (!built) {
                float ang = masts * 2.39996f + 0.9f;   // (golden-angle spiral: they spread evenly over the base)
                float rad = (3.5f + 1.1f * masts) * TILE;
                built = tryBuild(mastType, pl.basePos + Vec2(std::cos(ang), std::sin(ang)) * rad, 10);
            }
        }
        // walls: a thick, unlimited belt around the base. The AI builds one segment per think toward a slowly turning ring, then
        // researches Anti-Rocket so the finished line becomes overlapping point-defence lasers.
        int wallType = pl.faction == F_CYBER ? B_C_WALL : B_K_WALL;
        int wantWalls = pl.difficulty >= 3 ? 90 : (pl.difficulty == 2 ? 52 : (pl.difficulty == 1 ? 24 : 0));
        if (tu[TU_WALLS] != 1.0f) wantWalls = (int)(wantWalls * tu[TU_WALLS] + 0.5f);
        if (!built && smart && !(empire() && pl.difficulty >= 2) && walls < wantWalls && minutes > 1.5f && pl.money > 650 && fortify && !lanes.empty()) built = fortWallsOps();   // (the funnels and chokes first)
        if (!built && smart && !(empire() && pl.difficulty >= 2) && walls + (fortify && !lanes.empty() ? fortWallsPending : 0) < wantWalls && minutes > 1.5f && pl.money > 650) {
            float ang = walls * 0.62f + 0.35f;
            float rad = (7.5f + 0.55f * (walls % 14)) * TILE;
            Vec2 spot = pl.basePos + Vec2(std::cos(ang), std::sin(ang) * 0.85f) * rad;
            built = tryBuild(wallType, spot, 12);
        }
        // a Naval Yard on the shore nearest to the base (the ocean behind it, as a rule), once money is piling up (the dozer drives out to it)
        if (!built && on(FEAT_NAVY) && pl.difficulty >= 1 && yards.empty() && !factories.empty() && powerPlants > 0 && tm > (seaEnemy ? 2.5f : (pl.difficulty >= 2 ? 7.5f : 10.5f)) && pl.money > (seaEnemy ? 2500 : 5200) && S.time >= nextYardTry && S.countRole(player, BR_NAVAL, false) == 0) {
            nextYardTry = S.time + 20.0f;
            int yardType = pl.faction == F_CYBER ? B_C_NAVAL : B_K_NAVAL, tx, ty;
            if (S.buildAvailable(player, yardType) && S.shoreSite(player, yardType, pl.basePos, tx, ty)) built = S.cmdBuild(S.refOf(*dz), yardType, tx, ty);
        }
        // repair
        if (!built && !damaged.empty() && dz->order != O_BUILD) {   // (a dozer already mending something keeps at it; the job picker spreads the others)
            Entity* job = S.repairJob(*dz);
            if (job) S.cmdAssist({S.refOf(*dz)}, S.refOf(*job));
        }
        // continue unfinished structures whose dozer died
        if (!built) for (auto& e : S.ents)
            if (e.alive && e.isBuilding() && e.owner == player && !e.constructed && Sim::canRaise(*dz, e.type) && S.canReachSite(*dz, e)) {   // (a civilian site waits for a civilian dozer; one across water waits for a dozer on its side)
                bool someone = false;
                for (auto& u : S.ents) if (u.alive && u.owner == player && u.isUnit() && u.order == O_BUILD && u.targetEnt == S.refOf(e)) someone = true;
                if (!someone) { S.cmdAssist({S.refOf(*dz)}, S.refOf(e)); break; }
            }
    }

    prof.mark("construction");
    // ---------- the town: once the base runs (hub, power, barracks, factory) a civilian dozer raises civilian structures behind it, the best
    // income for the money first, while the treasury can spare it. They pay on their own and send out free dozers; the base's defences cover them.
    if (on(FEAT_CIVIC) && pl.difficulty >= 1 && !recovering && hq && hq->constructed && hubs > 0 && powerPlants > 0 && !barracks.empty() && !factories.empty() && tm > (pl.difficulty >= 2 ? 9.0f : 11.0f)) {
        const int wantTown = pl.difficulty >= 2 ? 3 : 2;   // (a bigger, earlier town made bases rebuild faster than waves could flatten them: far more games stalled)
        int civType = pl.faction == F_CYBER ? U_C_CIVDOZER : U_K_CIVDOZER, queuedCiv = 0;
        for (int t : hq->queue) if (t == civType) queuedCiv++;
        if (civics < wantTown && civDozers + queuedCiv == 0 && hq->queue.size() < 2 && pl.money > 2600 && !threat) S.cmdTrain(S.refOf(*hq), civType);
        Entity* cz = idleDozer(true);
        if (cz && cz->order == O_IDLE && civics < wantTown && !threat && S.time >= nextCivicTry) {
            nextCivicTry = S.time + 4.0f;
            int cb = pl.faction == F_CYBER ? B_C_HOUSE : B_K_HOUSE, pick = -1; float best = 0;
            for (int k = 0; k < CV_COUNT; k++) {
                int t = cb + k;
                if (!S.buildAvailable(player, t) || pl.money < BUILDS[t].cost + (pl.difficulty >= 2 ? 3000 : 4000)) continue;   // (spare money only: the army comes first)
                float v = CIVICS[k].income / (float)BUILDS[t].cost + 0.02f * (k == CV_TOWNHALL);   // pay per credit (the Town Hall opens the big ones)
                if (v > best) { best = v; pick = t; }
            }
            int tx, ty;
            Vec2 behind = pl.basePos - enemyDir * (5.0f + 1.2f * std::min(civics, 8)) * TILE + Vec2(-enemyDir.y, enemyDir.x) * ((civics & 1 ? 1.0f : -1.0f) * (2.0f + civics) * TILE);
            if (pick >= 0 && findSpot(pick, behind, 18, tx, ty)) S.cmdBuild(S.refOf(*cz), pick, tx, ty);
        }
    }
    prof.mark("town");
    // ---------- the Underground Nuke: a commander rolling in money that already runs a Nuke Ramp sinks a silo far behind its base
    if (on(FEAT_DEEPNUKE) && pl.difficulty >= 1 && ramps > 0 && !threat && silos < (pl.difficulty >= 3 ? 2 : 1)) {
        int siloType = pl.faction == F_CYBER ? B_C_UNUKE : B_K_UNUKE;
        if (pl.money > BUILDS[siloType].cost + 3000 && idleDozer()) tryBuild(siloType, pl.basePos - enemyDir * 120, 20);
    }

    prof.mark("deep_nuke");
    // ---------- production
    int reserve = (hubs == 0 || pl.powerMade < pl.powerUsed) ? 1600 : 0;
    if (!hq && dozers > 0 && S.countRole(player, BR_HQ, false) == 0) reserve = std::max(reserve, BUILDS[base + BR_HQ].cost + 200);   // bank the price of a new Command Core
    if (harvesters + queuedHarv < 2 && hubs > 0) reserve = std::max(reserve, 900);
    if (recovering) {   // bank for the missing core before any soldier: the Command structure (with a dozer to raise it), a hub, power and production
        int need = (S.countRole(player, BR_HQ, false) == 0 && dozers > 0 ? BUILDS[base + BR_HQ].cost : 0) + (hubs == 0 ? BUILDS[base + BR_SUPPLY].cost : 0)
                 + (powerPlants == 0 ? BUILDS[base + BR_POWER].cost : 0) + (barracks.empty() ? BUILDS[base + BR_BARRACKS].cost : 0) + (factories.empty() ? BUILDS[base + BR_FACTORY].cost : 0);
        if (hq && dozers < 2) need += UNITS[ubase].cost;
        reserve = std::max(reserve, need + 200);
    }
    // save up for a nuke ramp once the tech structure stands
    if (techs > 0 && ramps < (pl.difficulty >= 3 ? 2 : 1) && pl.difficulty >= 1 && tm > (pl.difficulty >= 3 ? 6.5f : (pl.difficulty == 2 ? 8.0f : 12.0f)) && !threat) reserve = std::max(reserve, 5300);
    // a smart commander banks the price of the next income structure before spending on units
    if (smart && !threat && incomes < style.incomes && minutes > style.incomeFrom && powerPlants > 0 && !barracks.empty() && !factories.empty() && dz) reserve = std::max(reserve, BUILDS[base + BR_INCOME].cost + 250);
    if (hellEnabled) {
        if (hellTarget) {
            budget.hold(empireFund);
            hellConstruction(reserve, hellBlocked);
            if (hellSaveUntil) budget.hold(hellTarget + empireFund);
            ghostProduction(reserve);
        } else {
            ghostProduction(reserve);
            hellConstruction(reserve, hellBlocked);
        }
    }
    // early game: economy and structures first, a modest guard force, then ramp
    float rampStart = pl.difficulty >= 3 ? 1.0f : (pl.difficulty == 2 ? 2.0f : (pl.difficulty == 1 ? 3.0f : 4.0f));
    int armyCap;
    if (pl.difficulty >= 3) armyCap = minutes < rampStart ? 8 : (minutes < rampStart + 2.5f ? 18 : (minutes < rampStart + 5 ? 34 : 90));
    else if (pl.difficulty >= 2) armyCap = minutes < rampStart ? 6 : (minutes < rampStart + 2.5f ? 14 : (minutes < rampStart + 5 ? 26 : 60));
    else armyCap = minutes < rampStart ? 4 : (minutes < rampStart + 2.5f ? 9 : (minutes < rampStart + 5 ? 16 : (pl.difficulty == 0 ? 24 : 40)));
    if (smart) armyCap = (int)(armyCap * style.army * tu[TU_CAP] + 0.5f);
    if (opp && opp->firstHit < 480.0f && S.time > opp->firstHit - 100.0f) armyCap = std::max(armyCap, pl.difficulty >= 2 ? 16 : 10);   // ready for the early attack
    if (on(FEAT_MACRO) && pl.difficulty >= 1) armyCap += (int)(ease * clampf((pl.money - 3000.0f) / 450.0f, 0.0f, 60.0f));
    if (S.time < surgeUntil) armyCap += 12;   // surplus credits become soldiers, not a bank balance
    // The Chosen (F2_CHOSEN): Normal and up, once the tech structure stands and the treasury can spare it; one at a time
    if (on2(F2_CHOSEN) && pl.difficulty >= 1 && techs > 0 && !barracks.empty() && S.time > CHOSEN_OPEN + chosenDelay(pl.difficulty) && !recovering) {
        const int ct = pl.faction == F_CYBER ? U_C_CHOSEN : U_K_CHOSEN;
        const bool rebuy = chosenBought > 0;   // (one that was found and killed: the next waits a while and wants more in the bank)
        // it comes before the savings for a nuke ramp or an income structure (it takes more from the enemy than either brings): only the
        // money the base itself needs (power, a hub, a Command structure, recovery) is kept back
        const int need = (hubs == 0 || pl.powerMade < pl.powerUsed) ? 1600 : 0;
        if (!S.chosenInProduction(player) && pl.money - need > UNITS[ct].cost + (rebuy ? 1500 : 200) && (!rebuy || S.time - chosenLostAt > 150.0f) && S.unitAvailable(player, ct))
            for (auto* b : barracks) if (b->constructed && b->queue.size() < 2 && S.cmdTrain(S.refOf(*b), ct)) { chosenBought++; break; }
    }
    // The Phantom Jeep (F2_PHANTOM): a factory and the tech structure, and money above the usual reserve; one per army at a time
    if (on2(F2_PHANTOM) && techs > 0 && !factories.empty() && S.time >= phantomDelay(pl.difficulty) && !recovering) {
        const int pt = pl.faction == F_CYBER ? U_C_PHANTOM : U_K_PHANTOM;
        if (!S.phantomInProduction(player) && pl.money > UNITS[pt].cost + reserve && S.unitAvailable(player, pt))
            for (auto* f : factories) if (f->constructed && f->queue.size() < 2 && S.cmdTrain(S.refOf(*f), pt)) break;
    }
    int queuedArmy = 0;
    for (auto* b : barracks) queuedArmy += (int)b->queue.size();
    for (auto* f : factories) queuedArmy += (int)f->queue.size();
    for (auto* b : xBarracks) queuedArmy += (int)b->queue.size();
    for (auto* f : xFactories) queuedArmy += (int)f->queue.size();
    bool wantArmy = armyCount + queuedArmy < armyCap || threat;
    if (pl.money - reserve > 0 && wantArmy) {
        for (auto* b : barracks) if (b->constructed && b->queue.size() < 2 && pl.money - reserve > 400) { int t = chooseUnit(BR_BARRACKS, enemyInf, enemyVeh, enemyAir); if (t >= 0) S.cmdTrain(S.refOf(*b), t); }
        for (auto* f : factories) if (f->constructed && f->queue.size() < 2 && pl.money - reserve > 900) { int t = chooseUnit(BR_FACTORY, enemyInf, enemyVeh, enemyAir); if (t >= 0) S.cmdTrain(S.refOf(*f), t); }
        // an expansion's own production (its first fighters stay and guard it, see expansionOps; the rest walk to the home rally)
        for (auto* b : xBarracks) if (b->constructed && b->queue.size() < 2 && pl.money - reserve > 400) { int t = chooseUnit(BR_BARRACKS, enemyInf, enemyVeh, enemyAir); if (t >= 0) S.cmdTrain(S.refOf(*b), t); }
        for (auto* f : xFactories) if (f->constructed && f->queue.size() < 2 && pl.money - reserve > 900) { int t = chooseUnit(BR_FACTORY, enemyInf, enemyVeh, enemyAir); if (t >= 0) S.cmdTrain(S.refOf(*f), t); }
    }
    // medics: one per dozen fighters or so, trained once there is an army worth healing
    if (smart && pl.difficulty >= 1 && armyCount >= 8 && pl.money - reserve > 1500) {
        int medicType = pl.faction == F_CYBER ? U_C_MEDIC : U_K_MEDIC, queuedMed = 0;
        for (auto* f : factories) for (int t : f->queue) if (t == medicType) queuedMed++;
        if ((int)medics.size() + queuedMed < std::min(3, 1 + armyCount / 14))
            for (auto* f : factories) if (f->constructed && f->queue.empty() && S.cmdTrain(S.refOf(*f), medicType)) { medicsBuilt++; break; }
    }
    // anti-radiation trucks: once enemy warheads are falling (or a cloud is already down), keep a couple to scrub the base clean
    if (smart && wits && (nukesSeen > 0 || !S.fallouts.empty()) && pl.money - reserve > 1400) {
        int rt = pl.faction == F_CYBER ? U_C_RADTRUCK : U_K_RADTRUCK, queuedDec = 0;
        for (auto* f : factories) for (int t : f->queue) if (t == rt) queuedDec++;
        int wantDec = 1 + (nukesSeen > 2 ? 1 : 0) + (pl.difficulty >= 3 ? 1 : 0);
        if ((int)decon.size() + queuedDec < wantDec)
            for (auto* f : factories) if (f->constructed && f->queue.size() < 2 && S.cmdTrain(S.refOf(*f), rt)) break;
    }
    // spy drones: autonomous swarm reconnaissance that finds hidden snipers and enemy spy drones. A smart commander fields a coordinated swarm.
    // When the enemy has nothing else left, every level keeps a swarm hunting its hidden things
    bool hunting = enemyOnlyHidden(player);
    if (on(FEAT_SPECIAL) && (pl.difficulty >= 1 || hunting) && techs > 0 && tm > 5.0f && (armyCount >= 6 || hunting) && pl.money - reserve > 1200) {
        int droneType = pl.faction == F_CYBER ? U_C_SDRONE : U_K_SDRONE, queued = 0;
        for (auto* a : airfields) for (int t : a->queue) if (t == droneType) queued++;
        int wantDrones = hunting ? 3 : (pl.difficulty >= 3 ? 3 : (pl.difficulty >= 2 ? 2 : 1));
        if (pl.money > 8000 && pl.difficulty >= 2) wantDrones++;
        if ((int)scouts.size() + queued < wantDrones)
            for (auto* a : airfields) if (a->constructed && a->queue.empty() && S.cmdTrain(S.refOf(*a), droneType)) break;
    }
    // spies: two of them on Hard and Brutal, to take structures nobody is guarding
    if (on(FEAT_SPECIAL) && pl.difficulty >= 2 && techs > 0 && tm > 6.5f && armyCount >= 8 && pl.money - reserve > 1500) {
        int spyType = pl.faction == F_CYBER ? U_C_SPY : U_K_SPY, queued = 0;
        for (auto* b : barracks) for (int t : b->queue) if (t == spyType) queued++;
        if ((int)spies.size() + queued < 2)
            for (auto* b : barracks) if (b->constructed && b->queue.empty() && S.cmdTrain(S.refOf(*b), spyType)) break;
    }
    for (auto* a : airfields) if (a->constructed && a->queue.empty() && pl.money - reserve > 2500 && (int)aircraft.size() < (seaEnemy ? std::max(style.airCap, 16) : style.airCap)) { int t = chooseUnit(BR_AIRFIELD, enemyInf, enemyVeh, enemyAir); if (t >= 0) S.cmdTrain(S.refOf(*a), t); }
    // ships: a yard keeps its slipway busy while there is money to spare - destroyers for the fight on the lake, a few missile cruisers for the shore
    if (on(FEAT_NAVY) && !yards.empty()) {
        int cruiserT = pl.faction == F_CYBER ? U_C_CRUISER : U_K_CRUISER, destroyerT = pl.faction == F_CYBER ? U_C_DESTROYER : U_K_DESTROYER, patrolT = pl.faction == F_CYBER ? U_C_PATROL : U_K_PATROL;
        int carrierT = pl.faction == F_CYBER ? U_C_CARRIER : U_K_CARRIER;
        int queuedShips = 0, destroyers = 0, cruisers = 0, patrols = 0, carriers = 0;
        for (auto* y : yards) { queuedShips += (int)y->queue.size(); for (int q : y->queue) if (q == carrierT) carriers++; }
        for (auto r : fleet) if (Entity* e = S.get(r)) { if (e->type == carrierT) carriers++; else (e->type == cruiserT ? cruisers : (e->type == patrolT ? patrols : destroyers))++; }
        // a carrier for a rich Hard or Brutal commander once a few warships escort it: its wing does the rest
        if (pl.difficulty >= 2 && carriers == 0 && destroyers + cruisers >= 2 && pl.money - reserve > UNITS[carrierT].cost + 3000 && S.unitAvailable(player, carrierT))
            for (auto* y : yards) if (y->constructed && y->queue.empty()) { if (S.cmdTrain(S.refOf(*y), carrierT)) { queuedShips++; break; } }
        // a battleship (or two, Brutal) for a rich commander once destroyers screen it: heavy guns and cruise missiles for the shore
        int bsT = pl.faction == F_CYBER ? U_C_BATTLESHIP : U_K_BATTLESHIP, battleships = 0;
        for (auto r : fleet) if (Entity* e = S.get(r)) if (e->type == bsT) battleships++;
        for (auto* y : yards) for (int q : y->queue) if (q == bsT) battleships++;
        if (pl.difficulty >= 1 && battleships < (pl.difficulty >= 3 ? 2 : 1) && destroyers >= 2 && pl.money - reserve > UNITS[bsT].cost + 4000 && S.unitAvailable(player, bsT))
            for (auto* y : yards) if (y->constructed && y->queue.empty()) { if (S.cmdTrain(S.refOf(*y), bsT)) { queuedShips++; break; } }
        int fleetCap = (seaEnemy ? 8 : 3) + pl.difficulty + (enemyShips > 0 ? 2 : 0) + (pl.money > 9000 ? 1 : 0) + patrols / 2;   // (patrol boats are small: two take one berth)
        if (gambit == 2 && S.time < GAMBIT_SPAN) fleetCap = (int)(fleetCap * 1.4f + 0.5f);   // F2_GAMBIT: a navy emphasis holds a bigger fleet
        for (auto* y : yards) if (y->constructed && y->queue.empty() && (int)fleet.size() + queuedShips < fleetCap && pl.money - reserve > 800) {
            bool rich = pl.money - reserve > 2600;
            int want = (cruisers * 2 < destroyers && S.unitAvailable(player, cruiserT)) ? cruiserT : destroyerT;
            if (enemyShips > 0 && cruisers >= 1) want = destroyerT;   // an enemy navy first needs guns that answer it
            if (!rich || patrols * 2 < destroyers + cruisers) want = patrolT;   // cheap patrol boats fill the gaps: one for every two warships, and all of it when money is short
            if (S.cmdTrain(S.refOf(*y), want)) queuedShips++;
        }
        if (S.time - lastYardRally >= 5.0f) for (auto* y : yards) if (y->constructed) { lastYardRally = S.time; Vec2 ex = S.navalExit(*y); S.cmdSetRally(S.refOf(*y), g_map.nearestWater(ex + (ex - y->pos).norm() * (5.0f * TILE), 12, true, g_map.compAt(ex))); }   // (out from the slipway onto its own sea)
    }
    // jeeps take soldiers aboard: idle infantry near a jeep that is standing still climb in (the anti-armour troopers first), so the army rolls out with its infantry riding
    if (on(FEAT_NAVY) && !jeeps.empty() && S.time - lastJeepLoad > 2.5f) {
        lastJeepLoad = S.time;
        for (auto jr : jeeps) {
            Entity* j = S.get(jr);
            if (!j || j->unloading || dist(j->pos, j->prevPos) > 1.2f || j->fall > 0 || onSignalDuty(jr)) continue;
            int entering = 0; for (auto& u : S.ents) if (u.alive && u.isUnit() && u.owner == player && u.order == O_ENTER && u.targetEnt == jr) entering++;
            int room = JEEP_SEATS - (int)j->passengers.size() - entering;
            if (room <= 0) continue;
            std::vector<std::pair<float, Ref>> cand;
            for (auto ir : idleArmy) {
                Entity* u = S.get(ir);
                if (!u || u->ut().kind != UK_INF || u->carrier.valid() || onSignalDuty(ir) || !S.canBoard(*u, *j) || dist(u->pos, j->pos) > 14.0f * TILE || !g_map.sameGround(u->pos, j->pos)) continue;
                bool rocket = u->weapon() >= 0 && (WEAPONS[u->weapon()].proj == PJ_ROCKET || (WEAPONS[u->weapon()].mult[AR_HEAVY] >= 1.0f && WEAPONS[u->weapon()].range > 5.5f));
                cand.push_back({dist(u->pos, j->pos) - (rocket ? 3.0f * TILE : 0.0f), ir});
            }
            std::sort(cand.begin(), cand.end(), [](const std::pair<float, Ref>& a, const std::pair<float, Ref>& b) { return a.first < b.first; });
            std::vector<Ref> riders; for (auto& c : cand) { if ((int)riders.size() >= room) break; riders.push_back(c.second); }
            if (!riders.empty()) S.cmdEnter(riders, jr);
        }
    }
    // rally new units toward the front
    for (auto* b : barracks) S.cmdSetRally(S.refOf(*b), rally);
    for (auto* f : factories) S.cmdSetRally(S.refOf(*f), rally);

    prof.mark("production");
    // ---------- tech structure: the Advanced Program, a map scan when nothing is known about the enemy, and the strike
    if (techs > 0 && S.programAvailable(player) && tm > (pl.difficulty >= 2 ? 6.0f : 9.0f) && pl.money > PROGRAMS[pl.faction].cost + 1200) S.cmdResearch(player);
    // structure upgrades once the economy carries them: self-repair first, then the roof guns, then the rugged armour (easy skips the last two)
    if (techs > 0) {
        static const int order[UPG_COUNT] = { UPG_REPAIR, UPG_GUNS, UPG_RUGGED, UPG_DRONES, UPG_HYPER, UPG_ANTIROCKET };
        static const float from[UPG_COUNT] = { 13.0f, 11.0f, 8.0f, 14.0f, 12.0f, 10.0f };   // minutes, by UpgradeId
        float pace = pl.difficulty >= 3 ? 0.55f : (pl.difficulty == 2 ? 0.75f : (pl.difficulty == 1 ? 1.0f : 1.6f));
        for (int k = 0; k < UPG_COUNT; k++) {
            int u = order[k];
            if (pl.difficulty == 0 && u != UPG_REPAIR) continue;
            if (u == UPG_DRONES && shipsOrJeeps < 2) continue;   // the screen only pays for an army that has ships or jeeps
            if (u == UPG_ANTIROCKET && walls < 4) continue;       // the wall laser only matters when there is a line of walls to mount it on
            static const int upgMask = getenv("ONEHOUR_UPGMASK") ? atoi(getenv("ONEHOUR_UPGMASK")) : -1;   // (debug: bit u allows upgrade u)
            if (!(upgMask & (1 << u))) continue;
            if (!S.upgradeAvailable(player, u) || tm < from[u] * pace) continue;
            if (pl.money > UPGRADES[pl.faction][u].cost + (threat ? 3000 : 1500)) S.cmdUpgrade(player, u);
            break;   // one at a time, in order
        }
    }
    if (techs > 0 && enemyUnits.empty() && minutes > 4 && S.time >= pl.scanReady) S.cmdScan(player);
    // (a ready power, strike or warhead with nothing worth it yet looks again a second or two later, not on every think: the search over every
    // enemy for the best spot was a good share of a late match's thinks, and the targets do not change that fast)
    if (techs > 0 && S.time >= pl.powerReady && !enemyUnits.empty() && S.time >= nextPowerLook) {
        nextPowerLook = S.time + 1.0f;
        const PowerType& pw = POWERS[pl.faction];
        Vec2 bestPos; float bestScore = 0;
        // (what stands round each enemy is asked of the spatial grid: it was every enemy unit against every unit and every entity on the map, on
        // every think while the power waited for a target worth it)
        std::vector<char> isFoe(S.ents.size(), 0);
        for (auto* e : enemyUnits) isFoe[e - &S.ents[0]] = 1;
        const float PR = pw.radius * TILE, PR2 = PR * PR;
        for (auto* e : enemyUnits) {
            float score = 0;
            forNear(e->pos, PR, [&](Entity& o) {
                if (dist2(e->pos, o.pos) >= PR2) return;
                size_t oi = &o - &S.ents[0];
                if (oi < isFoe.size() && isFoe[oi]) score += (pl.faction == F_CYBER ? (o.ut().kind == UK_VEH ? UNITS[o.type].cost : 0) : UNITS[o.type].cost);
                else if (o.isBuilding() && S.enemies(player, o.owner)) score += 400;   // shell storm also loves supply hubs; EMP loves turrets
            });
            if (score > bestScore) { bestScore = score; bestPos = e->pos; }
        }
        if (bestScore >= (pl.faction == F_CYBER ? 2500.0f : 1800.0f)) S.cmdPower(player, bestPos);
    }

    prof.mark("tech");
    // ---------- nukes
    // a warhead kills ground units and small structures in the blast and wrecks the big ones: aim at whatever it would cost the enemy most
    auto nukeSpot = [&](float R, float& bestScore, float* rawOut = nullptr, bool deep = false) {
        std::vector<Entity*> cand;
        for (auto& e : S.ents) {
            if (!e.alive || Sim::invulnerable(e) || e.kind == EK_RESOURCE || !S.enemies(player, e.owner) || e.isAir()) continue;
            if (Sim::districtRuin(e) || e.owner == RIOT_PLAYER) continue;   // (rubble of a town and a street crowd are not worth a warhead)
            if (!(S.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && S.visibleTo(e, player))) continue;
            cand.push_back(&e);
        }
        // what lies round each candidate is asked of the spatial grid (it was every candidate against every candidate and three scans of the whole
        // entity list each: tens of milliseconds a think late in a match, while a ready warhead waited for a target worth it)
        std::vector<char> isCand(S.ents.size(), 0);
        for (auto* c : cand) isCand[c - &S.ents[0]] = 1;
        const float R2 = R * R, F2 = R * 0.95f * R * 0.95f;
        Vec2 bestPos; bestScore = 0; float bestRaw = 0;
        for (auto* c : cand) {
            float score = 0;
            forNear(c->pos, R, [&](Entity& o) {
                float d2 = dist2(c->pos, o.pos);
                size_t oi = &o - &S.ents[0];
                if (oi < isCand.size() && isCand[oi]) {
                    if (d2 > R2) return;
                    float d = std::sqrt(d2);
                    float f = d < R * 0.35f ? 1.0f : 1.0f - 0.75f * ((d - R * 0.35f) / (R * 0.65f));
                    if (o.isUnit()) score += UNITS[o.type].cost * (UNITS[o.type].hp > 1200 && f < 0.5f ? 0.3f : 1.0f);
                    else { float cost = (float)BUILDS[o.type].cost * (o.district >= 0 ? 0.1f : BUILDS[o.type].role == BR_CIVIC ? 0.4f : (BUILDS[o.type].role == BR_BUNKER && o.constructed ? BUNKER_NUKE_SHARE : 1.0f)); bool small = BUILDS[o.type].w * BUILDS[o.type].h <= 6; score += small ? cost * (f >= 0.62f ? 0.9f : 0.3f) : cost * 0.5f * f; }   // (a town is worth less to a warhead than an army, a town round the lake, which rebuilds itself, far less, and a nuclear-hardened bunker next to nothing)
                    return;
                }
                if (!o.isUnit() || o.owner < 0 || S.enemies(player, o.owner)) return;
                if (o.isAir() ? d2 < R2 : d2 < F2) score -= UNITS[o.type].cost * 1.2f;   // fallout hurts our own and our friends' troops too, and every aircraft in the blast falls
            });
            float raw = score;
            if (raw <= bestScore) continue;   // (the anti-nuke cover can only lower it)
            if (on(FEAT_AEGIS)) score *= 1.0f - 0.8f * S.antiNukeChance(c->pos, player, true, deep ? UNUKE_SCALE : 1.0f, deep);   // the enemy's anti-nuke cover makes a spot worth less: its defences may shoot the warhead down
            if (score > bestScore) { bestScore = score; bestPos = c->pos; bestRaw = raw; }
        }
        if (rawOut) *rawOut = bestRaw;
        return bestPos;
    };
    float nukeBar = pl.difficulty >= 3 ? 2200.0f : (pl.difficulty == 2 ? 2800.0f : 3500.0f);
    if (smart && ramps > 0 && S.nukesReady(player) > 0) {
      if (S.time >= nextNukeLook) {
        nextNukeLook = S.time + 2.0f;
        float bestScore, rawScore = 0; Vec2 bestPos = nukeSpot(NUKE_RADIUS * TILE, bestScore, &rawScore);
        int cover = on(FEAT_AEGIS) ? S.antiNukeCovering(bestPos, player, true) : 0;
        if (bestScore >= nukeBar) {
            // a covered target: with a second ramp ready a salvo goes - the defences that open fire on the first warhead are reloading when the second arrives,
            // so one of the two gets through whatever the cover; with one ramp the commander waits a little for the second
            if (cover > 0 && S.nukesReady(player) >= 2) { S.cmdNuke(player, bestPos); S.cmdNuke(player, bestPos); nukeHoldSince = -1.0f; }
            else if (cover > 0 && ramps >= 2) {
                if (nukeHoldSince < 0) nukeHoldSince = S.time;                        // start waiting for the second ramp ...
                if (S.time - nukeHoldSince >= 12.0f) { S.cmdNuke(player, bestPos); nukeHoldSince = -1.0f; }   // ... and go alone if it takes too long
            }
            else { S.cmdNuke(player, bestPos); nukeHoldSince = -1.0f; }
        } else if (cover > 0 && S.nukesReady(player) >= 2 && rawScore >= nukeBar * 1.3f) { S.cmdNuke(player, bestPos); S.cmdNuke(player, bestPos); }   // worth a salvo although the cover costs a warhead
      }
    } else if (!smart && ramps > 0 && S.nukesReady(player) > 0) {
        // legacy: fire at the densest cluster of enemy structures we know about
        Vec2 bestPos; float bestScore = 0;
        for (auto& e : S.ents) {
            if (!e.alive || Sim::invulnerable(e) || !e.isBuilding() || !S.enemies(player, e.owner) || !(S.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && S.visibleTo(e, player))) continue;
            float score = 0;
            for (auto& o : S.ents) if (o.alive && !Sim::invulnerable(o) && S.enemies(player, o.owner) && o.kind != EK_RESOURCE && dist(e.pos, o.pos) < NUKE_RADIUS * TILE * 0.8f && S.visibleTo(o, player)) score += o.isUnit() ? UNITS[o.type].cost : BUILDS[o.type].cost * 0.6f;
            for (auto& o : S.ents) if (o.alive && o.owner == player && o.kind != EK_RESOURCE && dist(e.pos, o.pos) < NUKE_RADIUS * TILE * 1.1f) score -= 4000;   // never nuke our own people
            if (score > bestScore) { bestScore = score; bestPos = e.pos; }
        }
        if (bestScore >= 3500.0f) S.cmdNuke(player, bestPos);
    }
    // the silver warhead of an Underground Nuke: three times the circle, so it waits for a target worth it (only enemy lasers can stop it)
    if (smart && silos > 0 && S.deepNukesReady(player) > 0 && (S.tick & 7) == (u32)((player + 3) & 7)) {
        float bestScore; Vec2 bestPos = nukeSpot(NUKE_RADIUS * TILE * std::sqrt(UNUKE_SCALE), bestScore, nullptr, true);
        if (bestScore >= nukeBar * 2.0f) S.cmdDeepNuke(player, bestPos);
    }
    // a bunker's small missile (a computer army only has one by capturing a bunker): a smaller circle, so a lower bar
    if (smart && S.miniNukesReady(player) > 0 && (S.tick & 7) == (u32)(player & 7)) {
        float bestScore; Vec2 bestPos = nukeSpot(NUKE_RADIUS * TILE * std::sqrt(MINI_NUKE_SCALE), bestScore);
        if (bestScore >= nukeBar * 0.4f) S.cmdMiniNuke(player, bestPos);
    }

    prof.mark("nukes");
    // ---------- paradrop: reinforce a base under attack, or land on the objective of a wave that is under way (never into a wall of flak)
    if (techs > 0 && wits && S.dropsReady(player) > 0 && S.time > (pl.difficulty >= 1 ? 150.0f : 300.0f)) {
        Vec2 at; bool go = false;
        if (threat && threatCount >= 3 && dist(threat->pos, pl.basePos) < 26 * TILE) {
            Vec2 d = threat->pos - pl.basePos; float l = std::max(1.0f, d.len());
            at = pl.basePos + d * (std::min(l, 7.0f * TILE) / l); go = true;
        } else if (attacking && !threat) {
            Entity* tgt = S.get(attackTarget);
            if (tgt && S.aaCover(*tgt, player) <= 3.0f) {
                Vec2 d = pl.basePos - tgt->pos; Vec2 n = d.norm();
                at = tgt->pos + n * (5.0f * TILE); go = true;
            }
        }
        if (go && S.cmdParadrop(player, at, true) && aiDebug()) fprintf(stderr, "[ai%d t=%.0f] PARADROP at %d,%d\n", player, S.time, tileOf(at.x), tileOf(at.y));
    }
    // ---------- the bunkers' own upgrades (FEAT_BUNKERUP): with money to spare the commander fits its bunkers one upgrade at a time - the shell and the
    // laser battery first - and a bunker with a radio mast calls its paratroopers in where a paradrop would go
    if (on(FEAT_BUNKERUP) && bunkers > 0 && pl.difficulty >= 1 && (S.tick & 15) == (u32)(player & 15)) {
        static const int order[BU_COUNT] = { BU_SHELL, BU_LASERS, BU_MEDIC, BU_SWIFT, BU_TRIPLE, BU_PARA, BU_RAIN, BU_TANKS };
        float from = pl.difficulty >= 3 ? 9.0f : (pl.difficulty == 2 ? 11.0f : 14.0f);
        Ref para, rain, tanks;
        for (size_t i = 0; i < S.ents.size(); i++) {
            const Entity& b = S.ents[i];
            if (!b.alive || !b.isBuilding() || b.owner != player || !b.constructed || b.bt().role != BR_BUNKER || b.disabledUntil > S.time) continue;
            if (!para.valid() && Sim::bunkerHas(b, BU_PARA) && S.bunkerParaWait(b) == 0) para = S.refOf(b);
            if (!rain.valid() && Sim::bunkerHas(b, BU_RAIN) && S.bunkerRainWait(b) == 0) rain = S.refOf(b);
            if (!tanks.valid() && Sim::bunkerHas(b, BU_TANKS) && S.bunkerTankWait(b) == 0) tanks = S.refOf(b);
        }
        if (rain.valid() && smart) {   // Rain Nukes: the five warheads spread over a wide circle, so the spot is scored over that circle (a lower bar per warhead)
            float bestScore; Vec2 bestPos = nukeSpot(RAIN_NUKE_AREA * TILE * 0.8f, bestScore);
            if (bestScore >= nukeBar * 0.9f && S.cmdBunkerRain(rain, bestPos) && aiDebug()) fprintf(stderr, "[ai%d t=%.0f] RAIN NUKES at %d,%d\n", player, S.time, tileOf(bestPos.x), tileOf(bestPos.y));
        }
        if (tm >= from) for (size_t i = 0; i < S.ents.size(); i++) {
            const Entity& b = S.ents[i];
            if (!b.alive || !b.isBuilding() || b.owner != player || !b.constructed || b.bt().role != BR_BUNKER || b.bunkerBusy >= 0) continue;
            int next = -1; for (int u : order) if (!Sim::bunkerHas(b, u)) { next = u; break; }
            if (next < 0) continue;
            if (pl.money > BUNKER_UPGS[next].cost + (threat ? 4000 : 2500)) S.cmdBunkerUpgrade(S.refOf(b), next);
            break;   // (one purchase per look)
        }
        if (para.valid() && wits) {
            Vec2 at; bool go = false;
            if (threat && threatCount >= 3 && dist(threat->pos, pl.basePos) < 26 * TILE) {
                Vec2 d = threat->pos - pl.basePos; float l = std::max(1.0f, d.len());
                at = pl.basePos + d * (std::min(l, 7.0f * TILE) / l); go = true;
            } else if (attacking && !threat) {
                Entity* tgt = S.get(attackTarget);
                if (tgt && S.aaCover(*tgt, player) <= 3.0f) { at = tgt->pos + (pl.basePos - tgt->pos).norm() * (5.0f * TILE); go = true; }
            }
            if (go && S.cmdBunkerPara(para, at, true) && aiDebug()) fprintf(stderr, "[ai%d t=%.0f] BUNKER PARA at %d,%d\n", player, S.time, tileOf(at.x), tileOf(at.y));
        }
        if (tanks.valid() && wits) {   // the Tank Drop goes where a paradrop would: onto a threat at home, or beside the objective of a wave under way
            Vec2 at; bool go = false;
            if (threat && threatCount >= 3 && dist(threat->pos, pl.basePos) < 26 * TILE) {
                Vec2 d = threat->pos - pl.basePos; float l = std::max(1.0f, d.len());
                at = pl.basePos + d * (std::min(l, 6.0f * TILE) / l); go = true;
            } else if (attacking && !threat) {
                Entity* tgt = S.get(attackTarget);
                if (tgt && S.aaCover(*tgt, player) <= 5.0f) { at = tgt->pos + (pl.basePos - tgt->pos).norm() * (7.0f * TILE); go = true; }
            }
            if (go && S.cmdTankDrop(tanks, at, true) && aiDebug()) fprintf(stderr, "[ai%d t=%.0f] TANK DROP at %d,%d\n", player, S.time, tileOf(at.x), tileOf(at.y));
        }
    }

    // ---------- Fleet Call (FEAT_FLEETCALL): a battle fleet from the open sea, free once per paradrop cooldown per tech structure. It is sent where the
    // ocean touches the war: onto an enemy fleet off our coast first, else just off the main enemy's shore when its base lies near the sea, else off
    // our own coast as a guard. From then on the fleet is part of the commander's navy (see the fleet orders below); an Easy commander waits longer
    if (on(FEAT_FLEETCALL) && techs > 0 && S.time >= nextFleetCall && S.fleetsReady(player) > 0) {
        nextFleetCall = S.time + (pl.difficulty == 0 ? 90.0f : (pl.difficulty == 1 ? 25.0f : 8.0f));
        Vec2 at; bool go = false;
        Entity* foeShip = nullptr; float fd = 40.0f * TILE;
        for (auto* e : enemyUnits) if (e->ut().naval && g_map.openSeaAt(e->pos) && S.visibleTo(*e, player)) { float d = dist(e->pos, pl.basePos); if (d < fd) { fd = d; foeShip = e; } }
        if (foeShip) { at = foeShip->pos; go = true; }
        else if (mainEnemy >= 0) {
            Vec2 eb = S.players[mainEnemy].basePos, w = g_map.nearestWater(eb, 40, true, Map::OPEN_SEA);
            if (g_map.openSeaAt(w) && dist(w, eb) < 34.0f * TILE) { at = w + (w - eb).norm() * (4.0f * TILE); go = true; }   // a little off the enemy's shore
        }
        if (!go) { Vec2 w = g_map.nearestWater(pl.basePos, 40, true, Map::OPEN_SEA); if (g_map.openSeaAt(w)) { at = w + (w - pl.basePos).norm() * (5.0f * TILE); go = true; } }
        if (go && S.cmdFleetCall(player, at) && aiDebug()) fprintf(stderr, "[ai%d t=%.0f] FLEET CALL to %d,%d\n", player, S.time, tileOf(at.x), tileOf(at.y));
    }

    prof.mark("paradrop_fleet");
    // ---------- phone strike: the strike power's louder cousin - instead of resolving on the spot it puts a swarm of aircraft over it
    if (techs > 0 && wits && S.time > (pl.difficulty >= 1 ? 150.0f : 300.0f) && S.strikesReady(player) > 0 && !enemyUnits.empty() && S.time >= nextStrikeLook) {
        nextStrikeLook = S.time + 1.0f;
        const float R = 6.0f * TILE;   // the package works a spot about this wide
        Vec2 at; float best = 0;
        for (auto* e : enemyUnits) {
            if (!S.visibleTo(*e, player)) continue;
            float score = 0;
            forNear(e->pos, R, [&](Entity& o) {   // (the grid round the spot, not the whole map for every enemy unit)
                if (Sim::invulnerable(o) || !S.visibleTo(o, player)) return;
                if (o.kind == EK_RESOURCE || !S.enemies(player, o.owner) || o.isAir()) return;
                if (o.isBuilding() && (BUILDS[o.type].role == BR_BUNKER || BUILDS[o.type].role == BR_UNUKE)) return;   // aircraft can never take a bunker (or a silo) below its floor: not a strike target
                if (dist2(e->pos, o.pos) > R * R) return;
                float v = o.isUnit() ? (float)UNITS[o.type].cost : (float)BUILDS[o.type].cost * 0.6f;
                if (!o.isUnit() && BUILDS[o.type].w * BUILDS[o.type].h > 6) v *= 0.5f;   // a big structure shrugs a strike off
                score += v;
            });
            if (score > best) { best = score; at = e->pos; }
        }
        // never right on top of our own people: the package shoots whatever it finds over the spot
        for (auto& o : S.ents) if (o.alive && o.kind != EK_RESOURCE && o.owner == player && dist(at, o.pos) < R * 0.75f) best = 0;
        if (best >= (pl.faction == F_CYBER ? 1800.0f : 1500.0f) && S.cmdPhoneStrike(player, at) && aiDebug()) fprintf(stderr, "[ai%d t=%.0f] PHONE STRIKE at %d,%d\n", player, S.time, tileOf(at.x), tileOf(at.y));
    }

    prof.mark("air_strike");
    if (S.signal.enabled)
        signalOps(army, idleArmy, armyCount, armyValue,
                  threatCount >= 3 && threatDist < 20 * TILE && threatValue > std::max(700.0f, armyValue * 0.65f));
    if (empire() && pl.difficulty >= 2) {
        empireRaidOps(idleArmy, threat != nullptr);
        if (!empireRaid.empty()) {
            auto raid = [&](Ref r) { return inEmpireRaid(r); };
            army.erase(std::remove_if(army.begin(), army.end(), raid), army.end());
            idleArmy.erase(std::remove_if(idleArmy.begin(), idleArmy.end(), raid), idleArmy.end());
            aircraft.erase(std::remove_if(aircraft.begin(), aircraft.end(), raid), aircraft.end());
        }
    }
    // ---------- army
    float waveThreshold = 3200.0f + minutes * 320.0f;
    if (pl.difficulty == 0) waveThreshold *= 1.7f; else if (pl.difficulty == 2) waveThreshold *= 0.85f; else if (pl.difficulty == 3) waveThreshold *= 0.6f;
    waveThreshold = std::min(waveThreshold * style.thr * tu[TU_THR] * (on(FEAT_PERSONA) ? pers().patience : 1.0f), 11000.0f);
    float firstWaveAt = (pl.difficulty >= 3 ? 120.0f : (pl.difficulty == 2 ? 180.0f : (pl.difficulty == 1 ? 240.0f : 420.0f))) * style.first * tu[TU_FIRST] * (on2(F2_VARY) ? pace : 1.0f) * (cunning() ? opening : 1.0f);
    if (on2(F2_COMMAND) && pl.difficulty >= 1) waveThreshold = std::min(waveThreshold * (1.0f + 0.04f * failStreak), 12500.0f);   // beaten back: the next wave is heavier
    if (empire() && pl.difficulty >= 3) { waveThreshold *= 0.85f; firstWaveAt *= 0.85f; }
    updateTemper(armyValue, enemyArmyValue);
    waveThreshold *= temperThreshold();
    if (S.time < surgeUntil) { waveThreshold *= 0.7f; firstWaveAt = 0; }   // its difficulty was just raised: it presses now, with what it has

    // medics keep up with the army (the healer's own AI handles the last few tiles: it drifts to wounded friends)
    if (smart && !medics.empty()) {
        Vec2 cen; int n = 0;
        for (auto r : (attacking && !wave.empty() ? wave : army)) { Entity* e = S.get(r); if (e && e->weapon() >= 0 && !e->isAir()) { cen += e->pos; n++; } }
        Vec2 want = n ? cen * (1.0f / n) : rally;
        if (n) {   // (the unit nearest the middle, not the middle itself: that can lie out in the lake or beyond a ridge, and a medic sent there stood still)
            const Entity* mid = nullptr; float bd = 1e18f;
            for (auto r : (attacking && !wave.empty() ? wave : army)) { const Entity* e = S.get(r); if (e && e->weapon() >= 0 && !e->isAir()) { float dd = dist2(e->pos, want); if (dd < bd) { bd = dd; mid = e; } } }
            if (mid) want = mid->pos;
        }
        for (auto r : medics) { Entity* m = S.get(r); if (m && m->order == O_IDLE && dist(m->pos, want) > 9 * TILE) S.cmdMove({r}, want, false); }
    }

    // a teammate's structures under attack: send most of the army that is not already committed to a wave
    bool helpingAlly = false;
    if (smart && !threat && allyThreat && armyCount >= 4) {
        helpingAlly = true;
        if (S.time - lastAllyHelp > 8.0f) {
            lastAllyHelp = S.time;
            std::vector<Ref> help;
            for (auto r : army) if (!attacking || std::find(wave.begin(), wave.end(), r) == wave.end()) help.push_back(r);
            if (help.size() >= 3) {
                if (on(FEAT_ALLY) && S.time - lastAllyNote > 25.0f && S.humanPlayer >= 0 && !S.players[S.humanPlayer].isAI && S.players[S.humanPlayer].team == pl.team) { lastAllyNote = S.time; S.emit(EV_MSG, S.humanPlayer, SND_NONE, allyThreat->pos, "Ally: sending units to defend your base"); }
                if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] ALLY under attack near %d,%d: sending %d units\n", player, S.time, tileOf(allyThreat->pos.x), tileOf(allyThreat->pos.y), (int)help.size());
                groupMove(help, allyThreat->pos, true);
            }
        }
    }

    // a teammate is pushing out: the army moves up to the same front and fights beside theirs
    if (frontTarget && !threat && !attacking && armyCount >= 6 && armyValue >= waveThreshold * 0.5f && S.time > regroupUntil && S.time - lastJoin > 30.0f) {
        lastJoin = S.time; attacking = true; waveValue = armyValue; attackStarted = S.time; attackTarget = S.refOf(*frontTarget); wave = army; reassessed = true; waveHasSample = false; beginWaveLearning();
        groupMove(army, frontTarget->pos, true);
        nextOrderTime = S.time + 6;
        if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] JOIN the teammate's push at %d,%d with %d units\n", player, S.time, tileOf(frontTarget->pos.x), tileOf(frontTarget->pos.y), armyCount);
        if (S.time - lastAllyNote > 20.0f) { lastAllyNote = S.time; S.emit(EV_MSG, frontHuman, SND_NONE, frontTarget->pos, "Ally: joining your attack"); }
    }

    if (on2(F2_CHOSEN)) {
        if (chosen.valid() && chosenFirstAt < 0) chosenFirstAt = S.time;
        if (chosen.valid()) chosenAlive = true; else if (chosenAlive && !S.chosenInProduction(player)) { chosenAlive = false; chosenLostAt = S.time; }
        chosenOps(chosen, threat, threatValue); shadowOps(chosen, threat, threatValue, shadowNow); if (S.time > nextSellLook) { nextSellLook = S.time + 3.0f; sellTaken(); }
    }
    if (on2(F2_HELIHUNT)) heliHunt(aircraft, airfields, reserve, hunting);
    if (on2(F2_PHANTOM) && S.time >= nextPhantom) { nextPhantom = S.time + 1.0f; phantomOps(phantomRef, enemyUnits); }   // (modest cadence: it steers on its own between looks)
    prof.mark("army_team");
    if (attacking || armyCount < 4) idleSince = S.time;   // F2_PUSH: the army has something to do (or nothing worth sending)
    // defense has priority
    if (threat && threatCount > 0 && S.time - lastDefend > 3.0f) {
        lastDefend = S.time;
        if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] DEFEND vs %s at %d,%d (count %d) attacking=%d\n", player, S.time, threat->ut().name, tileOf(threat->pos.x), tileOf(threat->pos.y), threatCount, (int)attacking);
        std::vector<Ref> defenders;
        for (auto r : army) { Entity* e = S.get(r); if (!e) continue; if (!attacking || dist(e->pos, pl.basePos) < 22 * TILE) defenders.push_back(r); }
        // a base under real attack outranks a wave in progress (the wave resumes once the threat is gone)
        if (attacking && threatCount >= 4) defenders = army;
        if (on(FEAT_MEASURED) && threatCount < 6 && defenders.size() > 4) {
            // a raid is met with what beats it with a margin (the combat estimate over the raiders round the spot), the nearest first; the rest keep
            // their posts instead of the whole army running after two jeeps. Whoever is already near the spot always joins in.
            Force F;
            for (auto* u : enemyUnits) if (dist(u->pos, threat->pos) < 9.0f * TILE) F.add(*u, 1.0f);
            std::vector<std::pair<float, Ref>> byDist;
            for (Ref r : defenders) if (const Entity* e = S.get(r)) byDist.push_back({dist(e->pos, threat->pos), r});
            std::sort(byDist.begin(), byDist.end(), [](const std::pair<float, Ref>& a, const std::pair<float, Ref>& b) { return a.first < b.first; });
            Force M; std::vector<Ref> pick;
            for (auto& c : byDist) {
                const Entity* e = S.get(c.second);
                if (!e) continue;
                bool enough = pick.size() >= 3 && Force::ratio(M, F) >= 2.2f;
                if (enough && c.first > 9.0f * TILE) break;
                pick.push_back(c.second); M.add(*e, 1.0f);
            }
            defenders.swap(pick);
        }
        if (on(FEAT_HOLD)) {   // whoever is already fighting at the spot, or already on the way to it, keeps at it: no new route, no broken-off fight
            const Vec2 tp = threat->pos;
            defenders.erase(std::remove_if(defenders.begin(), defenders.end(), [&](Ref r) {
                const Entity* e = S.get(r);
                if (!e) return true;
                if ((e->order == O_MOVE || e->order == O_ATTACKMOVE) && dist(e->target, tp) < 6.0f * TILE) return true;
                return e->engaged.valid() && dist(e->pos, tp) < 12.0f * TILE;
            }), defenders.end());
        }
        prof.mark("defend_pick"); if (!defenders.empty()) groupMove(defenders, threat->pos, true); prof.mark("defend_move");
        for (auto r : aircraft) { Entity* a = S.get(r); if (a && (a->ammo > 0 || a->ut().ammo <= 0) && a->order == O_IDLE) S.cmdAttack({r}, S.refOf(*threat)); }   // (helicopters that never run dry answer too)
        if (attacking && armyValue < waveValue * 0.5f) { endWave(armyValue); attacking = false; wave.clear(); }
    } else if (attacking) {
        // prune the wave and measure what is left of it
        wave.erase(std::remove_if(wave.begin(), wave.end(), [&](Ref r) { return S.get(r) == nullptr; }), wave.end());
        float waveNow = 0;
        for (auto r : wave) waveNow += unitValue(*S.get(r));
        Entity* tgt = S.get(attackTarget);
        if (tgt && (Sim::districtRuin(*tgt) || !S.enemies(player, tgt->owner))) tgt = nullptr;   // (a town block razed or taken over: on to the next objective)
        if (!tgt) {
            Vec2 wc; int wn = 0;   // FEAT_PRESS: the next objective is the one nearest the wave, which is already deep in the enemy's ground
            for (Ref r : wave) if (const Entity* e = S.get(r)) { wc += e->pos; wn++; }
            if (wn) wc = wc * (1.0f / wn);
            tgt = pickAttackTarget(on(FEAT_PRESS) && wn >= 3 ? &wc : nullptr); attackTarget = tgt ? S.refOf(*tgt) : NOREF; reassessed = false;   // (the next objective gets its own look)
            // the objective just dropped for radiation picked again (nothing better is in reach): the wave is already on its way there, so no new routes
            // for every unit (that re-routed the whole wave three times a second, up to 50 ms each time, while it stood still)
            const bool again = tgt && attackTarget == droppedTarget && S.time - lastRetarget < 8.0f;
            if (!again) lastRetarget = S.time;
            if (tgt && !again) {   // on to the next objective; units still in a fight finish it first (the idle ones are sent on below every few seconds)
                std::vector<Ref> go;
                for (Ref r : wave) { const Entity* e = S.get(r); if (e && !flankWaiting(r) && !(on(FEAT_HOLD) && e->engaged.valid())) go.push_back(r); }   // (a flank still on its way keeps its waypoint)
                if (!go.empty()) groupMove(go, tgt->pos, true);
            }
        }
        if (on2(F2_PINCER)) pincerOps(S.get(attackTarget));   // F2_PINCER: the flank goes in once it is in place
        prof.mark("wave_retarget"); bool exhausted = waveNow < waveValue * 0.5f || wave.empty();
        bool stale = S.time - attackStarted > 240.0f;
        if (smart && wits && !exhausted) {
            // outgunned? compare what is fighting around the wave with what stands around it; two bad readings in a row break the attack off
            Vec2 cen; int n = 0; for (auto r : wave) { Entity* e = S.get(r); if (e) { cen += e->pos; n++; } }
            cen = cen * (1.0f / std::max(1, n));
            float mine = 0; for (auto r : wave) { Entity* e = S.get(r); if (e && dist(e->pos, cen) < 10 * TILE) mine += unitValue(*e); }
            float foe = enemyStrengthNear(cen, 10);
            bool bad = n >= 4 && foe > mine * tu[TU_RETREAT] + 1200 && mine < waveValue * 0.85f;
            retreatVotes = bad ? retreatVotes + 1 : std::max(0.0f, retreatVotes - 1);
            if (retreatVotes >= 3) { exhausted = true; retreatVotes = 0; }
        }
        // FEAT_REASSESS: once the wave is close enough to see its objective, the defences there are weighed afresh (they were partly out of sight at
        // the launch, and the enemy's army may have come home since); a clearly lost assault is called off before it is fought, not after half the
        // wave has died in it
        if (on(FEAT_REASSESS) && tgt && !reassessed && !exhausted && wave.size() >= 4) {
            Vec2 cen; int n = 0; for (auto r : wave) if (Entity* e = S.get(r)) { if (!e->isAir()) { cen += e->pos; n++; } }
            if (n >= 3 && dist(cen * (1.0f / n), tgt->pos) < 16.0f * TILE) {
                reassessed = true;
                float R = assaultRatio(wave, tgt->pos, 11, false);
                if (R < tu[TU_REASSESS]) {
                    if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] REASSESS: called off at the objective (R=%.2f)\n", player, S.time, R);
                    exhausted = true;
                }
            }
        }
        // a target that radiation has made deadly is not worth marching into
        if (smart && tgt) for (auto& f : S.fallouts) if ((!f.permanent || f.power > 0.3f) && f.t < f.life - 15.0f && dist(tgt->pos, f.pos) < f.r) { droppedTarget = attackTarget; attackTarget = NOREF; break; }
        prof.mark("wave_votes"); if (exhausted || stale || !tgt) {
            if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] %s value=%.0f/%.0f units=%d\n", player, S.time, exhausted ? "RETREAT" : "REGROUP", waveNow, waveValue, (int)wave.size());
            endWave(waveNow);
            attacking = false; regroupUntil = S.time + (exhausted ? 40.0f : 10.0f) * (cunning() ? (temper == TM_PRESS ? 0.6f : 0.8f) + 0.5f * varyRng.f() : 1.0f);
            if (exhausted && tgt) { failedTarget = attackTarget; failedAt = S.time; brokeAt[1] = brokeAt[0]; brokeT[1] = brokeT[0]; brokeAt[0] = tgt->pos; brokeT[0] = S.time; }
            groupMove(wave, rally, true);
            wave.clear();
        } else {
            if (S.time > nextOrderTime) {
                nextOrderTime = S.time + 6;
                std::vector<Ref> idle;
                for (auto r : wave) {
                    Entity* e = S.get(r);
                    if (!e || flankWaiting(r)) continue;   // (a flank on its way to its waypoint is not idle: it is waiting there)
                    // idle, or stalled: its route ran out short of the objective and it is not fighting (a route planned through a crowd or a gap
                    // since closed) - it gets a fresh one
                    bool stalled = on(FEAT_HOLD) && !e->isAir() && (e->order == O_ATTACKMOVE || e->order == O_MOVE) && e->pathIdx >= e->path.size() && !e->engaged.valid() && dist(e->pos, tgt->pos) > 6.0f * TILE;
                    if (e->order == O_IDLE || stalled) idle.push_back(r);
                }
                if (!idle.empty()) groupMove(idle, tgt->pos, true);
            }
            prof.mark("wave_idle");
            // reinforcements mass at the rally and join as a second wave once they are worth it
            std::vector<Ref> reserveUnits; float reserveValue = 0;
            for (auto r : army) if (std::find(wave.begin(), wave.end(), r) == wave.end()) {
                const Entity* e = S.get(r);
                if (on(FEAT_MEDEVAC) && e->hp < e->maxHp * 0.5f) continue;   // (pulled out to be patched up: it does not go straight back in)
                reserveUnits.push_back(r); reserveValue += unitValue(*e);
            }
            std::vector<Ref> farIdle;
            for (auto r : reserveUnits) { Entity* e = S.get(r); if (e && e->order == O_IDLE && dist(e->pos, rally) > 4 * TILE && (e->isAir() || g_map.sameGround(e->pos, rally))) farIdle.push_back(r); }   // (one that cannot get there stays put: see below)
            if (!farIdle.empty()) S.cmdGuardArea(farIdle, rally, 6 * TILE);
            bool reinforce = reserveValue >= waveThreshold * tu[TU_REINFORCE] && reserveUnits.size() >= 5;
            if (reinforce && on2(F2_REGROUP)) {
                // F2_REGROUP: no trickling - only a group that is whole and already gathered sets off together. One tank leaving the factory alone
                // walked into the enemy's guns; the gatherers wait in the guard circle, join a second wave as soon as enough of them stand together
                int gathered = 0; float gatheredValue = 0;
                for (Ref r : reserveUnits) {
                    const Entity* e = S.get(r);
                    if (e && dist(e->pos, rally) <= 8.0f * TILE) { gathered++; gatheredValue += unitValue(*e); }
                }
                reinforce = gathered >= 5 && gatheredValue >= waveThreshold * tu[TU_REINFORCE];
                if (!reinforce && aiDebug()) fprintf(stderr, "[ai%d t=%.0f] REGROUP gathering %d/%d at the rally\n", player, S.time, gathered, (int)reserveUnits.size());
            }
            if (reinforce) {
                if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] REINFORCE value=%.0f units=%d\n", player, S.time, reserveValue, (int)reserveUnits.size());
                groupMove(reserveUnits, tgt->pos, true);
                for (Ref r : reserveUnits) if (Entity* e = S.get(r)) e->waveSerial = pl.waveSerial;
                wave.insert(wave.end(), reserveUnits.begin(), reserveUnits.end());
                waveValue += reserveValue;
            }
        }
    } else {
        // idle fighters take up a guard circle at the rally point; a few also protect the mining area
        if (!idleArmy.empty() && !helpingAlly) {
            std::vector<Ref> far;
            // (a unit that cannot walk to the rally - stranded beyond a wall or on another island - is left where it is: sent there it stopped at the
            // nearest reachable point, fell idle and was sent again on every think. It fights where it stands and goes with the next wave)
            for (auto r : idleArmy) { Entity* e = S.get(r); if (e && dist(e->pos, rally) > 4 * TILE && (e->isAir() || g_map.sameGround(e->pos, rally))) far.push_back(r); }
            if (!far.empty()) S.cmdGuardArea(far, rally, clampf((4.0f + armyCount * 0.15f) * TILE, 5.0f * TILE, 8.0f * TILE));
        }
        if (!mines.empty() && minutes > 3.0f) {
            const Mine& m = mines[0];
            int want = pl.difficulty >= 2 ? 3 : 2, have = 0;
            for (auto r : army) { Entity* e = S.get(r); if (e && e->zoneR > 0 && dist(e->zone, m.c) < 3 * TILE) have++; }
            if (have < want) {
                std::vector<Ref> pick;
                for (auto r : army) {
                    Entity* e = S.get(r);
                    if (!e || (int)pick.size() >= want - have) break;
                    bool atRally = e->zoneR > 0 && dist(e->zone, rally) < 3 * TILE;
                    if ((e->order == O_IDLE || atRally) && e->weapon() >= 0 && !(wingsPosted > 0 && inWing(r))) pick.push_back(r);
                }
                if (!pick.empty()) S.cmdGuardArea(pick, m.c, std::max(m.r + 2 * TILE, 6.0f * TILE));
            }
        }
        prof.mark("idle_guard"); bool overwhelming = armyValue > enemyArmyValue * 1.6f + 1500 && armyCount >= 6;
        bool eligible = (armyValue >= waveThreshold * (on(FEAT_LAUNCH) ? 0.7f : 1.0f) || (overwhelming && minutes > 6)) && !recovering;   // (a recovering army keeps its last units home)
        // FEAT_PUNISH: the enemy's attack was just beaten off - its army is spent, so ours goes now with less than a full wave, if it outguns what is left
        const bool punish = on(FEAT_PUNISH) && S.time < punishUntil && pl.difficulty >= 1 && !recovering && armyCount >= 6 && armyValue >= waveThreshold * tu[TU_PUNISH_THR];
        if (punish) eligible = true;
        // the opponent model says its attack usually comes about now: the army waits for it at home (and answers it with a counterattack) unless it
        // already outguns the enemy's whole army by far
        const bool braceFor = opp && opp->firstHit < 600.0f && S.time > opp->firstHit - 40.0f && S.time < opp->firstHit + 25.0f && obsFirstHit < 0;
        bool waveModel = useBrain && ablate() != 1;
        bool joined = !helpingAlly && S.time > regroupUntil && S.time > firstWaveAt * 0.7f && teamJoin(army, armyValue, waveThreshold);   // a teammate's attack under way: go in beside it
        prof.mark("team_join"); Entity* door = nullptr;
        if (!joined && !recovering && !helpingAlly && S.time > regroupUntil && S.time > firstWaveAt && armyCount >= 6 && armyValue >= waveThreshold * 0.4f && mainEnemy >= 0) door = openDoor(army);   // F2_CUNNING
        if (!joined && S.time > regroupUntil && (S.time > firstWaveAt || punish) && (eligible || door) && mainEnemy >= 0) {
            Entity* tgt = door && !eligible ? door : pickAttackTarget(); prof.mark("wave_target");
            float defense = tgt ? enemyStrengthNear(tgt->pos, 11) : 0;
            float x[WAVE_F]; Brain::waveFeatures(armyValue, defense, enemyArmyValue, minutes, armyCount, x);
            bool go = true;
            float Rt = 0;
            if (tgt && on(FEAT_LAUNCH)) {
                // attack when the estimate says the army outguns what waits for it (the learned model calibrates how much margin that takes)
                Rt = assaultRatio(army, tgt->pos, 11, false);
                float Ra = assaultRatio(army, tgt->pos, 11, true);
                Brain::waveFeaturesR(Rt, Ra, minutes, armyCount, x);
                float p = brain->waveProb(x);
                if (tu[TU_LAUNCH] != 0.0f) { float z = std::log(std::max(p, 1e-4f) / std::max(1.0f - p, 1e-4f)) + tu[TU_LAUNCH]; p = 1.0f / (1.0f + std::exp(-z)); }
                bool explore = useBrain && brain->learning && Rt > 0.8f && rng.f() < 0.12f;
                go = explore || (useBrain ? p >= 0.5f : Rt >= 1.35f) || (armyCount >= armyCap && Rt >= 1.0f);
                if (punish && Ra >= tu[TU_PUNISH_RA] && Rt >= 0.9f) go = true;
                if (door) { if (!eligible) go = true; else if (!go) { tgt = door; go = true; } else door = nullptr; }   // (a full army whose own objective is too strong takes the open door)
                if (braceFor && Ra < 1.6f) go = false;
                if (aiDebug() && !go && (int)S.time % 30 == 0) fprintf(stderr, "[ai%d t=%.0f] holding: R=%.2f (all %.2f) p=%.2f, army %.0f x%d vs the field %.0f, idle %.0f s\n", player, S.time, Rt, Ra, p, armyValue, armyCount, enemyArmyValue, S.time - idleSince);
            } else if (tgt) {
                if (waveModel) {
                    float p = brain->waveProb(x);
                    float thr = 0.45f;   // the model can only hold a wave back, never launch a smaller one
                    // exploration: now and then launch (or hold) against the model's advice so it keeps seeing both outcomes
                    bool explore = brain->learning && rng.f() < 0.15f;   // launch against its advice sometimes so it keeps seeing both outcomes
                    go = explore || p >= thr || armyCount >= armyCap;
                    if (aiDebug() && !go && (int)S.time % 30 == 0) fprintf(stderr, "[ai%d t=%.0f] holding: p=%.2f army %.0f vs defense %.0f\n", player, S.time, p, armyValue, defense);
                } else {
                    // heuristic: commit only when the wave outweighs what is waiting for it
                    float need = defense * (minutes < 15 ? 1.3f : 1.1f);
                    go = !(armyValue < need && armyCount < armyCap);
                }
            }
            // F2_PUSH: no idling. The preferred objective is too strong for the army, but the army outguns what the enemy has in the field and has stood
            // at home for 75 seconds: it goes for the softest economic objective it can take instead of waiting for a stronger wave
            if (tgt && !go && on2(F2_PUSH) && pl.difficulty >= 1 && !braceFor && !punish && S.time - idleSince > 75.0f && armyCount >= 6 && armyValue > enemyArmyValue * 1.25f + 600.0f) {
                if (Entity* soft = softObjective(army, tgt)) {
                    if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] PUSH: idle %.0f s, army %.0f vs the field %.0f -> %s at %d,%d instead of %s\n", player, S.time, S.time - idleSince, armyValue, enemyArmyValue, soft->isUnit() ? soft->ut().name : soft->bt().name, tileOf(soft->pos.x), tileOf(soft->pos.y), tgt->isUnit() ? tgt->ut().name : tgt->bt().name);
                    tgt = soft; go = true; pushes++;
                }
            }
            prof.mark("launch_rule"); if (tgt && go) {
                if (door) { doors++; if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] OPEN DOOR: the enemy's army is away\n", player, S.time); }
                if (punish) { punishUntil = -1; punishes++; if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] COUNTERATTACK after the raid\n", player, S.time); }
                attacking = true; waveValue = armyValue; attackStarted = S.time; attackTarget = S.refOf(*tgt); reassessed = false;
                if (cunning()) whim = 0.85f + 0.3f * varyRng.f();
                waveTaste = (u32)varyRng.next();   // (the next wave weighs its objectives anew)
                if (wavesLogged < 4) { waveLog[wavesLogged] = tgt->pos; waveRole[wavesLogged] = tgt->isBuilding() ? (int)tgt->bt().role : 100; waveAt[wavesLogged] = S.time; wavesLogged++; }
                if (firstWaveT < 0) firstWaveT = S.time;
                waveCount++; if (S.time - brokeT[0] < 240.0f) { wavesAfterBreak++; if (dist(tgt->pos, brokeAt[0]) < 13 * TILE) wavesBackAtBreak++; }
                wave = army;
                // a home guard stays behind: the commander's own habit (an Iron Wall keeps a quarter home), and more of it while order at home is low
                // and crowds may rise against the base (FEAT_RIOT). The ones nearest home stay; they hold the rally point.
                float keep = (on(FEAT_PERSONA) ? pers().guard : 0.0f) + tu[TU_GUARD];
                if (on(FEAT_RIOT) && S.time > RIOT_GRACE - 30.0f) keep += 0.35f * clampf((0.7f - S.control[player]) / 0.7f, 0.0f, 1.0f);
                int stay = (int)(army.size() * keep);
                if (stay > 0 && (int)army.size() - stay >= 4) {
                    std::vector<std::pair<float, Ref>> c;
                    for (auto r : army) c.push_back({dist(S.get(r)->pos, pl.basePos), r});
                    std::sort(c.begin(), c.end(), [](const std::pair<float, Ref>& a, const std::pair<float, Ref>& b) { return a.first < b.first; });
                    std::vector<Ref> home;
                    wave.clear(); waveValue = 0;
                    for (size_t k = 0; k < c.size(); k++) { if ((int)k < stay) home.push_back(c[k].second); else { wave.push_back(c[k].second); waveValue += unitValue(*S.get(c[k].second)); } }
                    S.cmdGuardArea(home, rally, clampf((4.0f + stay * 0.2f) * TILE, 5.0f * TILE, 8.0f * TILE));
                }
                if (on2(F2_GUILE) && pl.difficulty >= 1) launchFeint(wave, tgt);   // a fast detachment pulls the defence elsewhere first
                else if (on2(F2_SPLIT) && pl.difficulty >= 2) launchSplit(wave, tgt);   // (or a strike group takes an exposed target of its own)
                if (on2(F2_PINCER) && pl.difficulty >= 2) launchPincer(wave, tgt);   // (its fastest third walks round to the flank; the rest go straight in)
                memcpy(waveX, x, sizeof x); waveHasSample = true; beginWaveLearning();
                if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] WAVE value=%.0f units=%d (home guard %d) -> %s at %d,%d\n", player, S.time, waveValue, (int)wave.size(), (int)(army.size() - wave.size()), tgt->isUnit() ? tgt->ut().name : tgt->bt().name, tileOf(tgt->pos.x), tileOf(tgt->pos.y));
                { std::vector<Ref> mainGo; for (Ref r : wave) if (!flankWaiting(r)) mainGo.push_back(r); const Vec2 via = approachPoint(mainGo, *tgt);
                  if (via.x != tgt->pos.x || via.y != tgt->pos.y) {   // ships, and whoever stands on other ground, keep to their own way
                      std::vector<Ref> round, straight;
                      for (Ref r : mainGo) { const Entity* e = S.get(r); if (e) (e->isAir() || (!e->ut().naval && g_map.sameGround(e->pos, via)) ? round : straight).push_back(r); }
                      if (!straight.empty()) groupMove(straight, tgt->pos, true);
                      groupMove(round, via, true);
                  } else groupMove(mainGo, tgt->pos, true);
                }   // (F2_CUNNING: whoever reaches the corner of a way round falls idle there and is sent on to the objective in the groups of nextOrderTime)
                nextOrderTime = S.time + 6;
                if (on(FEAT_COMBO) && pl.difficulty >= 2 && S.strikesReady(player) > 0) {   // combined arms: the Air Strike goes in on the objective's guns as the wave sets off
                    Vec2 c; float w = 0;
                    for (auto& o : S.ents) {
                        if (!o.alive || o.kind == EK_RESOURCE || !S.enemies(player, o.owner) || o.isAir() || dist(o.pos, tgt->pos) > 9.0f * TILE) continue;
                        float v = o.isBuilding() ? (o.constructed && o.bt().weapon >= 0 && o.bt().role != BR_BUNKER && o.district < 0 ? BUILDS[o.type].cost * (o.bt().role == BR_FWALL ? 0.14f : 1.4f) : 0.0f)
                                                 : (o.ut().role == UR_COMBAT ? (float)UNITS[o.type].cost : 0.0f);
                        if (v > 0) { c += o.pos * v; w += v; }
                    }
                    if (w >= 1200.0f) {
                        c = c * (1.0f / w);
                        bool clear = true;   // (never onto our own people: the fighters bomb whatever stands there)
                        for (auto& o : S.ents) if (o.alive && o.kind != EK_RESOURCE && o.owner >= 0 && !S.enemies(player, o.owner) && dist(o.pos, c) < 6.0f * TILE) { clear = false; break; }
                        if (clear && S.cmdPhoneStrike(player, c) && aiDebug()) fprintf(stderr, "[ai%d t=%.0f] COMBINED ARMS: air strike on the objective's defences at %d,%d\n", player, S.time, tileOf(c.x), tileOf(c.y));
                    }
                }
                if (on(FEAT_TEAM) && S.time - lastAnnounce > 45.0f && tgt->owner >= 0) {   // a human teammate hears the plan and where to join it
                    lastAnnounce = S.time;
                    char m[160]; snprintf(m, sizeof m, "attacking the %s of the %s with %d units - join in!", tgt->isUnit() ? tgt->ut().name : tgt->bt().name, FACTION_NAME[S.players[tgt->owner].faction], (int)wave.size());
                    announce(m, tgt->pos);
                }
            }
        }
        prof.mark("launch");
        // only the enemy's hidden things are left (a bunker, snipers, spy drones): nothing is in sight to attack, so the army sweeps the ground around its
        // base, where the spy drones trailing it find what hides there. Without this the match would stall with the army idle at home
        if (hunting && !helpingAlly && armyCount > 0 && mainEnemy >= 0 && S.time > huntAt) {
            huntAt = S.time + 20.0f;
            Vec2 c = S.players[mainEnemy].basePos + Vec2(rng.f(-1, 1), rng.f(-1, 1)) * (rng.f(3.0f, 15.0f) * TILE);
            huntPoint = g_map.nearestFree(c, 20);
            if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] HUNT the enemy's hidden forces at %d,%d with %d units\n", player, S.time, tileOf(huntPoint.x), tileOf(huntPoint.y), armyCount);
            groupMove(army, huntPoint, true);
        }
        // harassment: hard AIs send a small fast squad after enemy harvesters (a raider by nature does it on Normal too, more often and in force)
        const float raid = (on(FEAT_PERSONA) ? pers().raid : 1.0f) * (cunning() && temper == TM_RAID ? 1.6f : 1.0f);
        if ((pl.difficulty >= 2 || (raid >= 1.5f && pl.difficulty >= 1)) && minutes > (pl.brutal() ? 3 : 4) && S.time - lastHarass > (pl.brutal() ? 55 : 90) / raid * (cunning() ? raidGap : 1.0f) && armyCount >= 5) {
            Entity* h = cunning() ? raidTarget((pl.brutal() ? 4 : 2) * raid * 800.0f) : nullptr; float bd = 1e18f;
            if (!cunning()) for (auto& e : S.ents) if (e.alive && e.isUnit() && S.enemies(player, e.owner) && e.ut().role == UR_HARVESTER && (S.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && S.visibleTo(e, player))) { float d = dist2(e.pos, pl.basePos); if (d < bd) { bd = d; h = &e; } }
            if (h) {
                lastHarass = S.time;
                if (cunning()) raidGap = 0.75f + 0.6f * varyRng.f();
                std::vector<Ref> squad;
                for (auto r : army) { Entity* e = S.get(r); if (e && e->ut().kind == UK_VEH && e->ut().speed >= 70) { squad.push_back(r); if ((int)squad.size() >= (int)((pl.brutal() ? 4 : 2) * raid + 0.5f)) break; } }
                if (!squad.empty()) S.cmdAttack(squad, S.refOf(*h));
            }
        }
    }
    prof.mark("army_waves");
    if (on2(F2_TRAP) && pl.difficulty >= 1) trapOps(army, idleArmy, enemyUnits, attacking || helpingAlly);   // F2_TRAP: the ambush wings hide by the lane, spring when the enemy walks in, and Hard and up bait it
    prof.mark("trap");
    if (on2(F2_FIRE) && pl.difficulty >= 1) fireOps(army, enemyUnits);   // F2_FIRE: firebreaks ahead of a fire coming at the base, and the torch
    prof.mark("fire");
    // spy drones coordinate autonomously as an intelligent swarm (updateScoutSwarm in Sim);
    // only pull a badly damaged drone back over a friendly medic if one exists
    for (auto r : scouts) {
        Entity* d = S.get(r);
        if (!d || d->hp > d->maxHp * 0.45f || medics.empty()) continue;
        if (Entity* m = S.get(medics[0])) if (dist(d->pos, m->pos) > 4.0f * TILE) S.cmdMove({r}, m->pos, false);
    }
    prof.mark("scouts");
    // spies go for the structure that is worth most and guarded least (nothing armed within six tiles), and the second one tags along
    if (!spies.empty() && S.time - lastSpyOrder > 5.0f) {
        lastSpyOrder = S.time;
        Entity* best = nullptr; float bs = -1e18f;
        for (auto& e : S.ents) {
            if (!e.alive || !e.isBuilding() || !e.constructed || !S.spyMayTake(player, e) || !S.enemies(player, e.owner) || !(S.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && S.visibleTo(e, player))) continue;
            float w = 1.0f;
            switch (e.bt().role) { case BR_NUKE: case BR_UNUKE: w = 2.2f; break; case BR_INCOME: w = 1.7f; break; case BR_CIVIC: w = 0.6f; break; case BR_TECH: w = 1.4f; break; case BR_FACTORY: case BR_AIRFIELD: w = 1.3f; break; case BR_SUPPLY: w = 1.2f; break; case BR_POWER: w = 1.1f; break; case BR_HQ: w = 0.8f; break; default: break; }
            float armed = 0;
            S.forEachNear(e.pos, 6.5f * TILE, [&](Entity& g) {
                if (g.kind == EK_RESOURCE || g.owner < 0 || !(g.owner == e.owner || S.players[g.owner].team == S.players[e.owner].team)) return;
                if (g.weapon() >= 0 && (g.isBuilding() ? g.constructed : g.ut().role == UR_COMBAT)) armed += g.isBuilding() ? (g.bt().role == BR_FWALL ? 0.15f : 1.5f) : 1.0f;
            });
            Entity* sp = S.get(spies[0]);
            float sc = BUILDS[e.type].cost * w * 0.4f - 900.0f * armed - (sp ? dist(e.pos, sp->pos) / TILE * 12.0f : 0.0f);
            if (int ns = S.bunkerSnipers(e)) sc -= 1500.0f * ns;   // (a bunker whose snipers hold the shaft takes many times as long, under fire)
            if (sc > bs) { bs = sc; best = &e; }
        }
        if (best && bs > -400.0f) {
            std::vector<Ref> idle;
            for (auto r : spies) { Entity* sp = S.get(r); if (sp && sp->order != O_CAPTURE && !sp->carrier.valid()) idle.push_back(r); }
            if (on(FEAT_TOWNS) && townTarget >= 0 && !idle.empty()) {   // the infiltrator nearest the town we want is kept for it (see civilAffairs)
                size_t k = 0; float kd = 1e30f;
                for (size_t i = 0; i < idle.size(); i++) { float d = dist(S.get(idle[i])->pos, S.districts[townTarget].center); if (d < kd) { kd = d; k = i; } }
                idle.erase(idle.begin() + k);
            }
            if (!idle.empty()) S.cmdCapture(idle, S.refOf(*best));
        }
    }
    prof.mark("spies");
    // the fleet keeps its sea (the ocean, or the lake if that is where its yard stands): it fights enemy ships on it first, shells what stands near
    // its shores that it can beat, and falls back to a post off its own yard
    if (on(FEAT_NAVY) && !fleet.empty()) {
        Vec2 cen; int nShips = 0;
        for (auto r : fleet) if (Entity* e = S.get(r)) { cen += e->pos; nShips++; }
        cen = cen * (1.0f / std::max(1, nShips));
        int sea = 0;
        for (auto r : fleet) if (Entity* e = S.get(r)) { sea = g_map.compAt(e->pos); if (sea) break; }
        Vec2 home = pl.basePos;
        for (auto* y : yards) if (g_map.compAt(S.navalExit(*y)) == sea) { home = S.navalExit(*y); break; }
        Entity* yardHurt = nullptr;
        for (auto* y : yards) if (S.time - y->lastDamaged < 6.0f) yardHurt = y;
        if (S.time - lastFleetOrder > 5.0f) {
            lastFleetOrder = S.time;
            Vec2 post = g_map.nearestWater(home + (home - pl.basePos).norm() * (5.0f * TILE), 14, true, sea);   // (worked out only when an order is due)
            // the target (only worked out when an order is due): the nearest by score, ships first. The cheap tests go over every enemy; the search
            // for water within reach of a land target and the guns round it are only paid for the best candidates, in score order (it used to be
            // every enemy on every think: tens of milliseconds late in a match)
            Entity* ftgt = nullptr;
            if (!yardHurt) {
                std::vector<std::pair<float, Entity*>> cand;
                for (auto& e : S.ents) {
                    if (!e.alive || e.kind == EK_RESOURCE || !S.enemies(player, e.owner) || e.carrier.valid()) continue;
                    if (!(S.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && S.visibleTo(e, player))) continue;
                    bool ship = e.isUnit() && e.ut().naval;
                    if (ship && g_map.compAt(e.pos) != sea) continue;   // (on the other sea: out of reach)
                    if (!ship) {
                        if (e.isAir() || (e.isBuilding() && e.bt().role == BR_AATURRET)) continue;
                        int tx = clampi(tileOf(e.pos.x), 0, MAP_W - 1), ty = clampi(tileOf(e.pos.y), 0, MAP_H - 1);
                        if (g_map.waterDist[ty * MAP_W + tx] > 14) continue;   // (far inland: no water within reach)
                    }
                    float d = dist(e.pos, cen) / TILE;
                    if (ship) d -= 7.0f;
                    else if (e.isUnit() && e.ut().role == UR_COMBAT) d -= 2.0f;
                    else if (e.isBuilding() && (e.bt().role == BR_NAVAL || e.bt().role == BR_NUKE || e.bt().role == BR_SUPPLY)) d -= 4.0f;
                    cand.push_back({d, &e});
                }
                std::stable_sort(cand.begin(), cand.end(), [](const std::pair<float, Entity*>& a, const std::pair<float, Entity*>& b) { return a.first < b.first; });
                int tries = 0;
                for (auto& c : cand) {
                    Entity& e = *c.second;
                    if (!(e.isUnit() && e.ut().naval)) {   // a land target must be within reach of the fleet's sea, and not under a wall of guns
                        if (++tries > 40) break;
                        Vec2 w = g_map.nearestWater(e.pos, 13, true, sea);
                        if (!g_map.navTile(tileOf(w.x), tileOf(w.y)) || g_map.compAt(w) != sea || dist(w, e.pos) > 12.0f * TILE) continue;
                        if (enemyStrengthNear(e.pos, 8) > fleetValue * 1.3f + 600.0f) continue;
                    }
                    ftgt = &e; break;
                }
            }
            Vec2 goal; bool have = false;
            if (yardHurt) { goal = yardHurt->pos; have = true; }
            else if (ftgt && (nShips >= 2 || ftgt->isBuilding() == false)) { goal = ftgt->pos; have = true; }
            if (have) {
                // ships already on their way there, or already fighting near it, keep what they are doing (re-planning a whole fleet's routes every five
                // seconds cost a lot and broke off fights); a carrier stands off: its jets do the fighting, the hull stays out of the guns' reach
                std::vector<Ref> go;
                for (auto r : fleet) {
                    Entity* e = S.get(r);
                    if (!e) continue;
                    if (on2(F2_GHOSTS) && pl.difficulty >= 1 && e->order == O_ATTACK) {
                        const Entity* t = S.get(e->targetEnt);
                        if (t && t->isUnit() && ghostType(t->type) && S.visibleTo(*t, player)) continue;
                    }
                    if (on(FEAT_FLEET2) && (e->type == U_C_CARRIER || e->type == U_K_CARRIER)) {
                        float dg = dist(e->pos, goal);
                        if (dg > 8.0f * TILE && dg < 17.0f * TILE) continue;
                        Vec2 back = goal + (cen - goal).norm() * (12.0f * TILE);
                        if ((cen - goal).len2() < 1.0f) back = goal + (home - goal).norm() * (12.0f * TILE);
                        S.cmdMove({r}, g_map.nearestWater(back, 14, true, sea), false);
                        continue;
                    }
                    if (on(FEAT_FLEET2)) {
                        if ((e->order == O_MOVE || e->order == O_ATTACKMOVE) && dist(e->target, goal) < 6.0f * TILE) continue;
                        if (e->engaged.valid() && dist(e->pos, goal) < 10.0f * TILE) continue;
                    }
                    go.push_back(r);
                }
                if (go.size() > 12) {   // (a big fleet is re-routed a dozen ships at a time, nearest the goal first; the rest follow at the next order, five
                                        // seconds on: routing thirty hulls round an island in one think was the longest hitch left late in a match)
                    std::sort(go.begin(), go.end(), [&](Ref a, Ref b) { return dist2(S.get(a)->pos, goal) < dist2(S.get(b)->pos, goal); });
                    go.resize(12);
                }
                if (!go.empty()) S.cmdMove(go, goal, true);
            }
            else if (dist(cen, post) > 7.0f * TILE) { std::vector<Ref> idleShips; for (auto r : fleet) { Entity* e = S.get(r); if (e && (e->order == O_IDLE || e->order == O_GUARDPOS)) idleShips.push_back(r); } if (!idleShips.empty()) S.cmdMove(idleShips, post, true); }
        }
    }
    prof.mark("fleet");
    // bombers (smart): wait until a flight is loaded, then go together for what hurts most and sits under the least flak:
    // a structure the enemy cannot do without (nuke ramps, income, supply, power), worth a bombing run, or a cluster of units a stick of bombs will catch
    if (smart) {
        std::vector<Ref> ready; int bombers = 0;
        for (auto r : aircraft) {
            Entity* a = S.get(r);
            if (!a || !a->ut().bomber) continue;
            bombers++;
            if (a->order == O_IDLE && a->weapon() >= 0) S.cmdGuardArea({r}, pl.basePos, 9 * TILE);   // between raids they patrol over the base
            if ((a->order == O_IDLE || a->order == O_GUARDAREA) && a->ammo >= a->ut().ammo) ready.push_back(r);
        }
        if (!ready.empty() && ((int)ready.size() >= std::min(3, bombers) || S.time - lastBombRun > 30.0f)) {
            Entity* lead = S.get(ready[0]);
            Entity* best = nullptr; float bestScore = 300.0f;
            for (auto& e : S.ents) {
                if (!e.alive || Sim::invulnerable(e) || e.kind == EK_RESOURCE || e.isAir() || !S.enemies(player, e.owner)) continue;
                if (!(S.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && S.visibleTo(e, player))) continue;
                float v = 0;
                if (e.isBuilding()) {
                    float w = 1.0f;
                    switch (e.bt().role) {
                    case BR_NUKE: case BR_UNUKE: w = 1.9f; break; case BR_INCOME: w = 1.5f; break; case BR_CIVIC: w = 0.45f; break; case BR_SUPPLY: w = 1.3f; break; case BR_POWER: w = 1.25f; break;   // (a town is expensive but fights nobody: bombing it instead of the army stalled games)
                    case BR_TECH: w = 1.1f; break; case BR_HQ: w = 0.55f; break; case BR_TURRET: w = 0.35f; break; case BR_AATURRET: w = 0.2f; break; default: break;
                    }
                    v = BUILDS[e.type].cost * w * (e.constructed ? 1.0f : 0.5f);
                } else if (e.ut().role == UR_HARVESTER) v = 900;
                else {
                    for (auto* o : enemyUnits) if (!o->isAir() && dist(o->pos, e.pos) < 2.2f * TILE) v += UNITS[o->type].cost * (0.5f + 0.5f * o->hp / o->maxHp);
                    if (e.ut().role != UR_COMBAT) v = 250;
                }
                float flak = S.aaCover(e, player);
                float sc = v - 650.0f * flak - (flak >= 3 ? 1500.0f : 0.0f) - dist(e.pos, lead->pos) / TILE * 14.0f;
                if (sc > bestScore) { bestScore = sc; best = &e; }
            }
            if (best) {
                if (aiDebug()) fprintf(stderr, "[ai%d t=%.0f] BOMB RUN: %d bombers -> %s score %.0f\n", player, S.time, (int)ready.size(), best->isUnit() ? best->ut().name : best->bt().name, bestScore);
                S.cmdAttack(ready, S.refOf(*best)); lastBombRun = S.time;
            }
        }
    }
    prof.mark("bombers");
    // aircraft strike on their own cadence: hit the juiciest known target
    std::vector<const Entity*> enemyAA; bool aaListed = false;   // (the enemy's anti-air batteries, listed once for every aircraft that looks for a target)
    for (auto r : aircraft) {
        Entity* a = S.get(r);
        if (!a) continue;
        if (smart && a->ut().bomber) continue;
        // between strikes drones patrol a circle over the base
        if (a->order == O_IDLE && a->weapon() >= 0) S.cmdGuardArea({r}, pl.basePos, 9 * TILE);
        if ((a->order != O_IDLE && a->order != O_GUARDAREA) || a->ammo < a->ut().ammo) continue;
        Entity* best = nullptr; float bs = 1e18f;
        for (auto& e : S.ents) {
            if (!e.alive || !S.enemies(player, e.owner) || e.kind == EK_RESOURCE) continue;
            if (!(S.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && S.visibleTo(e, player))) continue;
            if (!S.canTarget(*a, e)) continue;   // (a bunker at its floor, or a target the craft cannot shoot: it would only fly there and idle)
            float s = dist(e.pos, a->pos) / TILE;
            if (e.isUnit()) { if (e.ut().role == UR_HARVESTER) s -= 12; else if (e.ut().kind == UK_VEH) s -= 6; else if (e.ut().kind == UK_AIR) s -= 8; }
            else { if (e.bt().role == BR_AATURRET) s += 25; else if (e.bt().role == BR_POWER) s -= 6; else if (e.bt().role == BR_TURRET) s += 6; }
            if (s >= bs) continue;
            // avoid flying into AA nests
            if (!aaListed) { aaListed = true; for (auto& t : S.ents) if (t.alive && t.isBuilding() && t.bt().role == BR_AATURRET && t.constructed && S.enemies(player, t.owner)) enemyAA.push_back(&t); }
            for (const Entity* t : enemyAA) if (t->owner == e.owner && dist2(t->pos, e.pos) < 9 * TILE * 9 * TILE) s += 18;
            if (s < bs) { bs = s; best = &e; }
        }
        if (best && (attacking || threat || bs < 30)) S.cmdAttack({r}, S.refOf(*best));
    }
    prof.mark("aircraft");
    // FEAT_MEDEVAC: a valuable unit nearly dead pulls out of the wave and drives home to be patched up (repair crews, medics, the Field
    // Hospital), unless the enemy is already beaten round it; it rejoins the army there instead of being thrown away for one more shot
    if (on(FEAT_MEDEVAC) && attacking && wits) {
        for (size_t i = 0; i < wave.size();) {
            Entity* e = S.get(wave[i]);
            if (e && !e->isAir() && e->hp < e->maxHp * 0.3f && UNITS[e->type].cost >= 700 && S.time - e->lastDamaged < 4.0f
                && dist(e->pos, pl.basePos) > 16 * TILE && enemyStrengthNear(e->pos, 7) > unitValue(*e) * 2.0f) {
                S.cmdMove({wave[i]}, g_map.nearestFree(rally, 6), false);
                wave[i] = wave.back(); wave.pop_back();
                continue;
            }
            i++;
        }
    }
    // artillery micro: keep long-range units from leading the charge when idle at rally
    for (auto r : army) {
        Entity* e = S.get(r);
        if (!e || e->weapon() < 0) continue;
        if (e->hp < e->maxHp * 0.22f && e->ut().kind == UK_VEH && !attacking && dist(e->pos, pl.basePos) > 12 * TILE && e->order != O_MOVE) S.cmdMove({r}, pl.basePos, false);
    }
    prof.mark("artillery");
    if (!threat) prizeRush();
    if (S.time >= nextBunkerGarrison) {
        nextBunkerGarrison = S.time + 12.0f;
        Entity* bunker = nullptr;
        for (auto& e : S.ents) if (e.alive && e.owner == player && e.isBuilding() && e.constructed && e.bt().role == BR_BUNKER && S.garrisonInfantry(e) < 4) { bunker = &e; break; }
        if (bunker) {
            const Ref target = S.refOf(*bunker);
            int incoming = S.garrisonInfantry(*bunker);
            for (auto& e : S.ents) if (e.alive && e.owner == player && e.isUnit() && e.order == O_ENTER && e.targetEnt == target) incoming++;
            std::vector<Ref> boarding;
            for (Ref r : idleArmy) {
                Entity* e = S.get(r);
                if (incoming + (int)boarding.size() >= 4) break;
                if (e && e->ut().kind == UK_INF && !xGuard(*e) && !isHellGuard(r) && dist(e->pos, bunker->pos) < 25.0f * TILE && S.canBoard(*e, *bunker) && g_map.sameGround(e->pos, g_map.nearestFree(bunker->pos, 6))) boarding.push_back(r);
            }
            if (!boarding.empty()) S.cmdEnter(boarding, target);
        }
    }
    if (!threat && !attacking) garrisonStrongholds();
    prof.mark("garrison");
    civilAffairs(army, spies, threat != nullptr, dozers);   // the towns round the lake (FEAT_TOWNS, ai_civil.cpp)
    prof.mark("civil");
    // riots: once crowds have risen against us and order is still shaky, the softest spot of the economy (the hub or income structure with the
    // fewest guns round it) gets a turret of its own
    if (on(FEAT_RIOT) && S.riotsRaised[player] > 0 && S.control[player] < 0.6f && !threat && !recovering && S.time > nextSoftTurret && pl.money > 2500 + reserve && idleDozer()) {
        nextSoftTurret = S.time + 100.0f;
        Entity* soft = nullptr; int fewest = 99;
        for (auto* b : ownBuildings) {
            if (!b->alive || b->district >= 0 || !b->constructed || (b->bt().role != BR_SUPPLY && b->bt().role != BR_INCOME && b->bt().role != BR_POWER)) continue;
            int guns = 0;
            for (auto* t : ownBuildings) if (t->alive && t->constructed && (t->bt().role == BR_TURRET || t->bt().role == BR_AATURRET) && dist(t->pos, b->pos) < 8.0f * TILE) guns++;
            if (guns < fewest) { fewest = guns; soft = b; }
        }
        if (soft && fewest < 2) tryBuild(base + BR_TURRET, soft->pos, 10);
    }
    prof.mark("riots");
    if (on(FEAT_FRONTIER)) frontier();
    relicOps();
    if (on2(F2_GHOSTS) && pl.difficulty >= 1) ghostOps(threat);
    empireOps(threat != nullptr, enemyInf, enemyVeh, enemyAir);
    prof.mark("ghosts");
}
