// One Hour - headless tests 20: the learning update (the opponent model, the counterattack, the trained numbers, the reachable rally)
#include "ai.h"
#include "testutil.h"
#include <unistd.h>
#include <functional>

#define VERIFY20(c, m) do { if (!(c)) { fprintf(stderr, "learnupdatetest: %s\n", m); return false; } } while (0)

// A headless match between computer armies (everyone's own feature mask and opponent model), set up; run20 plays it for 'secs' seconds, asking
// 'each' after every tick (before the tick's events are cleared) whether to go on
static void aiScene20(u64 seed, int players, const int* diff, const int* masks, Brain* brains) {
    Faction fac[4] = { F_CYBER, F_CLANKER, F_CLANKER, F_CYBER }; bool ai[4] = { true, true, true, true }; int team[4] = { 0, 1, 2, 3 };
    g_sim.init(players, fac, ai, diff, team, seed);
    for (int p = 0; p < 4; p++) { g_ai.brainEnabled[p] = true; g_ai.smartEnabled[p] = true; g_ai.proEnabled[p] = true; g_ai.featMask[p] = masks[p]; g_ai.brainOverride[p] = brains ? &brains[p] : nullptr; }
    g_ai.init(seed);
}
static void run20(float secs, const std::function<bool()>& each = nullptr) {
    for (int t = 0; t < (int)(secs * SIM_HZ) && !g_sim.gameOver; t++) { g_sim.step(); g_ai.update(); bool go = !each || each(); g_sim.events.clear(); if (!go) return; }
}

static bool adaptiveUnitModelTest() {
    constexpr int type = U_C_TANK;
    Brain model, frozen;
    frozen.learning = false;
    float armour[UNIT_F], air[UNIT_F];
    Brain::unitFeatures(0, 1, 0, armour);
    Brain::unitFeatures(0, 0, 1, air);
    for (int n = 0; n < 60; n++) model.learnUnit(type, armour, 1.7f);
    float confidence = model.estimateUnit(type, armour).confidence;
    VERIFY20(confidence > 0.85f && model.estimateUnit(type, air).confidence < 0.4f,
             "repeated lessons against vehicles created confidence against aircraft");
    VERIFY20(model.estimateUnit(U_C_JET, armour).confidence == 0, "one unit's trial changed a different unit");
    Brain fit;
    float oldWeights[UNIT_F] = {1, 0, 0, 0};
    int trained = 0;
    auto teach = [&](const float* x, float result) {
        // Previous per-unit SGD, including its lifetime learning rate and ridge.
        float prediction = 0, norm = 0;
        for (int i = 0; i < UNIT_F; i++) { prediction += oldWeights[i] * x[i]; norm += x[i] * x[i]; }
        float rate = (0.15f / (1 + trained * 0.05f) + 0.01f) / std::max(1.0f, norm);
        for (int i = 0; i < UNIT_F; i++) {
            float prior = i == 0 ? 1.0f : 0.0f;
            oldWeights[i] = clampf(oldWeights[i] + rate * ((result - prediction) * x[i] - 0.01f * (oldWeights[i] - prior)), -4, 6);
        }
        trained++;
        fit.learnUnit(type, x, result);
        frozen.learnUnit(type, x, result);
    };
    auto drawMix = [](Rng& rng, float* x) {
        int main = rng.range(0, 2);
        float counts[3] = {rng.f(0, 3), rng.f(0, 3), rng.f(0, 3)};
        counts[main] += 6;
        Brain::unitFeatures(counts[0], counts[1], counts[2], x);
    };
    auto expected = [](const float* x, int era) {
        return era == 0 ? 1.7f * x[1] + 2.6f * x[2] + 0.3f * x[3]
                        : 1.1f * x[1] + 0.5f * x[2] + 2.7f * x[3];
    };
    for (int era = 0; era < 2; era++) {
        Rng training(163 + era), test(591 + era);
        int lessons = era == 0 ? 420 : 160;
        float x[UNIT_F];
        for (int n = 0; n < lessons; n++) {
            drawMix(training, x);
            teach(x, expected(x, era) + training.f(-0.19f, 0.19f));
        }
        float currentError = 0, oldError = 0, frozenError = 0;
        constexpr int cases = 100;
        for (int n = 0; n < cases; n++) {
            drawMix(test, x);
            float result = expected(x, era), old = 0;
            for (int i = 0; i < UNIT_F; i++) old += oldWeights[i] * x[i];
            currentError += std::abs(fit.unitEff(type, x) - result);
            oldError += std::abs(clampf(old, 0.05f, 6.0f) - result);
            frozenError += std::abs(frozen.unitEff(type, x) - result);
        }
        printf("unit model held-out MAE (%s, %d cases): ridge %.3f, previous %.3f, frozen %.3f\n",
               era == 0 ? "stable mix" : "mix shift", cases, currentError / cases, oldError / cases, frozenError / cases);
        VERIFY20(currentError < oldError * 0.8f && currentError < frozenError * 0.75f,
                 "unit model did not improve the held-out mix predictions");
    }
    VERIFY20(frozen.unitSamples[type] == 0 && frozen.unitEff(type, armour) == 1.0f,
             "frozen model absorbed production lessons");
    const int before = model.unitSamples[type];
    model.learnUnit(type, armour, std::nanf(""));
    float invalid[UNIT_F] = {1, -0.5f, 1.5f, 0};
    model.learnUnit(type, invalid, 1.0f);
    VERIFY20(model.unitSamples[type] == before && model.estimateUnit(type, invalid).confidence == 0,
             "invalid production evidence was accepted");
    return true;
}

bool learnUpdateTest(u64 seed) {
    if (!adaptiveUnitModelTest()) return false;
    std::string dir = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
    std::string path = dir + "/onehour_learnupdate_" + std::to_string((long)getpid()) + ".txt";
    // ---- the opponent model learns: a running average that follows the last half dozen matches; a thing that never came counts as "not before
    // the end of the match", and a match too short to tell teaches nothing
    {
        Brain b; b.learning = true;
        float mixAir[3] = { 10, 20, 70 };
        for (int k = 0; k < 6; k++) b.learnProfile(2, 0.7f, mixAir, 240.0f, -1.0f, 300.0f, 900.0f);
        const OppProfile& P = b.prof[2];
        VERIFY20(P.n == 6 && P.airPeak > 0.6f && P.mix[2] > 0.6f && std::abs(P.firstHit - 240.0f) < 30.0f && std::abs(P.airAt - 300.0f) < 40.0f, "six air-heavy matches with an early attack did not shape the model");
        VERIFY20(P.nukeAt == OppProfile().nukeAt, "no nuke in 900 s watched says nothing against the belief 'about 1200 s'");
        { Brain e; e.learning = true; for (int k = 0; k < 6; k++) e.learnProfile(0, 0.1f, mixAir, -1.0f, 300.0f, -1.0f, 1400.0f);
          for (int k = 0; k < 3; k++) e.learnProfile(0, 0.1f, mixAir, -1.0f, -1.0f, -1.0f, 1400.0f);
          VERIFY20(e.prof[0].nukeAt > 500.0f && e.prof[0].nukeAt < 1400.0f, "matches without a nuke (1400 s watched) did not push an early-nuke belief later"); }
        VERIFY20(b.prof[0].n == 0 && b.prof[3].n == 0 && b.prof[0].airPeak == OppProfile().airPeak, "another context was touched");
        Brain c = b; float mix[3] = { 50, 50, 0 };
        c.learnProfile(2, 0.0f, mix, -1.0f, -1.0f, -1.0f, 100.0f);
        VERIFY20(c.prof[2].n == 6 && c.prof[2].airPeak == P.airPeak, "a 100 s match taught the model");
        for (int k = 0; k < 8; k++) c.learnProfile(2, 0.0f, mix, 700.0f, 500.0f, -1.0f, 1000.0f);
        VERIFY20(c.prof[2].airPeak < 0.2f && c.prof[2].firstHit > 550.0f && c.prof[2].nukeAt < 700.0f, "the model did not follow an opponent that changed its habits");
        Brain off; off.learning = false; off.learnProfile(1, 0.5f, mixAir, 100.0f, 100.0f, 100.0f, 900.0f);
        VERIFY20(off.prof[1].n == 0, "the model learned with learning off");
        off.profileLearning = true; off.learnProfile(1, 0.5f, mixAir, 100.0f, 100.0f, 100.0f, 900.0f);
        VERIFY20(off.prof[1].n == 1, "profileLearning (headless evaluation) did not let the model learn");
        float bad[3] = { std::nanf(""), 1, 1 };
        Brain d = b; d.learnProfile(2, std::nanf(""), bad, std::nanf(""), -1.0f, -1.0f, 900.0f);
        VERIFY20(std::isfinite(d.prof[2].airPeak) && std::isfinite(d.prof[2].mix[0]) && std::isfinite(d.prof[2].firstHit), "nonfinite evidence poisoned the model");
        // ---- persistence: current round trip, unit evidence and migrations.
        b.unitSamples[U_C_TANK] = 17; b.docN[DOC_TURTLE] = 5;
        float fighterMix[UNIT_F]; Brain::unitFeatures(1, 1, 8, fighterMix);
        for (int k = 0; k < 12; k++) b.learnUnit(U_C_FIGHTER, fighterMix, 1.8f);
        VERIFY20(b.save(path.c_str()), "save failed");
        Brain r; VERIFY20(r.load(path.c_str()), "a current brain file did not load");
        VERIFY20(r.prof[2].n == 6 && std::abs(r.prof[2].airPeak - P.airPeak) < 1e-3f && std::abs(r.prof[2].firstHit - P.firstHit) < 0.11f && r.unitSamples[U_C_TANK] == 17 && r.docN[DOC_TURTLE] == 5, "the opponent model did not round-trip");
        FILE* f = fopen(path.c_str(), "r"); VERIFY20(f, "cannot read the brain file");
        std::string text; char buf[512]; while (fgets(buf, sizeof buf, f)) text += buf; fclose(f);
        VERIFY20(text.compare(0, 16, "onehour-brain " + std::to_string(BRAIN_FILE_VERSION)) == 0, "unexpected brain version");
        VERIFY20(r.unitSamples[U_C_FIGHTER] == 12 && std::abs(r.unitEff(U_C_FIGHTER, fighterMix) - b.unitEff(U_C_FIGHTER, fighterMix)) < 1e-5f &&
                 std::abs(r.estimateUnit(U_C_FIGHTER, fighterMix).confidence - b.estimateUnit(U_C_FIGHTER, fighterMix).confidence) < 1e-5f,
                 "production model's prediction or confidence did not round-trip");
        for (const char* section : {"doctrines", "contexts", "profiles"}) {
            auto cut = text.find(section);
            VERIFY20(cut != std::string::npos, "missing history section");
            f = fopen(path.c_str(), "w"); VERIFY20(f, "cannot write a truncated fixture");
            fwrite(text.data(), 1, cut, f); fclose(f);
            VERIFY20(!r.load(path.c_str()) && r.prof[2].n == 6 && r.docN[DOC_TURTLE] == 5,
                     "truncated history replaced the current brain");
        }
        // v24 had 86 unit rows with only its original per-unit weights.
        size_t evidence = text.find("unit-evidence");
        size_t doctrines = text.find("doctrines");
        VERIFY20(evidence != std::string::npos && doctrines > evidence, "production evidence missing from the file");
        size_t v24End = text.find('\n', text.find('\n') + 1) + 1;
        for (int k = 0; k < 86; ++k) v24End = text.find('\n', v24End) + 1;
        std::string v24 = "onehour-brain 24" + text.substr(16, v24End - 16) + text.substr(doctrines);
        f = fopen(path.c_str(), "w"); VERIFY20(f, "cannot write a v24 fixture"); fputs(v24.c_str(), f); fclose(f);
        Brain old;
        VERIFY20(old.load(path.c_str()) && old.unitSamples[U_C_TANK] == 17 && old.prof[2].n == 6 &&
                 old.unitSamples[U_C_FIGHTER] == 12 && old.estimateUnit(U_C_FIGHTER, fighterMix).confidence == 0.5f,
                 "v24 migration lost its prior or match history");
        constexpr int v23Rows = 84;
        size_t cutAgentQ = v24.find('\n', v24.find('\n') + 1) + 1;
        for (int k = 0; k < v23Rows; k++) cutAgentQ = v24.find('\n', cutAgentQ) + 1;
        std::string v23 = "onehour-brain 23" + v24.substr(16, cutAgentQ - 16) + v24.substr(v24.find("doctrines"));
        f = fopen(path.c_str(), "w"); VERIFY20(f, "cannot write a v23 fixture"); fputs(v23.c_str(), f); fclose(f);
        Brain beforeAgent;
        VERIFY20(beforeAgent.load(path.c_str()) && beforeAgent.unitSamples[U_C_TANK] == 17 && beforeAgent.prof[2].n == 6 &&
                 beforeAgent.unitSamples[U_C_AGENT] == 0 && beforeAgent.unitSamples[U_K_AGENT] == 0,
                 "v23 migration did not leave Special Agent Q on the prior");
        std::string badEvidence = text;
        badEvidence.replace(badEvidence.find('\n', evidence) + 1, 1, "nan");
        f = fopen(path.c_str(), "w"); VERIFY20(f, "cannot write a damaged v25 fixture"); fputs(badEvidence.c_str(), f); fclose(f);
        VERIFY20(!r.load(path.c_str()) && r.unitSamples[U_C_FIGHTER] == 12,
                 "a broken production model replaced the live brain");
        {   // a v22 file (78 unit rows: before the Ghosts joined the table) keeps its rows, doctrines and model; the Ghost rows start empty
            std::string v22 = "onehour-brain 22" + text.substr(16);
            size_t r0 = v22.find('\n', v22.find('\n') + 1) + 1, cut22 = r0;
            for (int k = 0; k < 78; k++) cut22 = v22.find('\n', cut22) + 1;
            v22 = v22.substr(0, cut22) + v22.substr(v22.find("doctrines"));
            FILE* f22 = fopen(path.c_str(), "w"); fputs(v22.c_str(), f22); fclose(f22);
            Brain o22; VERIFY20(o22.load(path.c_str()), "a v22 file (the player's brain before the Ghosts) did not load");
            VERIFY20(o22.unitSamples[U_C_TANK] == 17 && o22.docN[DOC_TURTLE] == 5 && o22.prof[2].n == 6 && o22.unitSamples[U_C_GHOSTSUB] == 0 && o22.unitSamples[U_C_GHOST2] == 0, "a v22 file lost its rows, doctrines or model");
        }
        {   // a v21 file (76 unit rows: before the Phantom Jeeps joined the table) keeps its rows, doctrines and model
            std::string v21 = "onehour-brain 21" + text.substr(16);
            size_t r0 = v21.find('\n', v21.find('\n') + 1) + 1, cut21 = r0;
            for (int k = 0; k < 76; k++) cut21 = v21.find('\n', cut21) + 1;
            v21 = v21.substr(0, cut21) + v21.substr(v21.find("doctrines"));
            FILE* f21 = fopen(path.c_str(), "w"); fputs(v21.c_str(), f21); fclose(f21);
            Brain o21; VERIFY20(o21.load(path.c_str()), "a v21 file (the player's brain before the Phantom Jeeps) did not load");
            VERIFY20(o21.unitSamples[U_C_TANK] == 17 && o21.docN[DOC_TURTLE] == 5 && o21.prof[2].n == 6 && o21.unitSamples[U_C_PHANTOM] == 0, "a v21 file lost its rows, doctrines or model");
        }
        {   // a v20 file (69 unit rows: before the submarines, battleships and relic units joined the table) keeps its rows, doctrines and model
            std::string v20 = "onehour-brain 20" + text.substr(16);
            size_t r0 = v20.find('\n', v20.find('\n') + 1) + 1, cut20 = r0;
            for (int k = 0; k < 69; k++) cut20 = v20.find('\n', cut20) + 1;
            v20 = v20.substr(0, cut20) + v20.substr(v20.find("doctrines"));
            FILE* f20 = fopen(path.c_str(), "w"); fputs(v20.c_str(), f20); fclose(f20);
            Brain o20; VERIFY20(o20.load(path.c_str()), "a v20 file (the player's brain before the submarines) did not load");
            VERIFY20(o20.unitSamples[U_C_TANK] == 17 && o20.docN[DOC_TURTLE] == 5 && o20.prof[2].n == 6 && o20.unitSamples[U_C_SUB] == 0, "a v20 file lost its rows, doctrines or model");
        }
        {   // a v19 file (65 unit rows: before The Chosen and its Shadow Guard joined the table) keeps its rows, doctrines and model
            std::string v19 = "onehour-brain 19" + text.substr(16);   // (the header is the same length in every version)
            size_t r0 = v19.find('\n', v19.find('\n') + 1) + 1, cut19 = r0;
            for (int k = 0; k < 65; k++) cut19 = v19.find('\n', cut19) + 1;
            v19 = v19.substr(0, cut19) + v19.substr(v19.find("doctrines"));
            FILE* f19 = fopen(path.c_str(), "w"); fputs(v19.c_str(), f19); fclose(f19);
            Brain o19; VERIFY20(o19.load(path.c_str()), "a v19 file (the player's brain before The Chosen) did not load");
            VERIFY20(o19.unitSamples[U_C_TANK] == 17 && o19.docN[DOC_TURTLE] == 5 && o19.prof[2].n == 6 && o19.unitSamples[U_C_CHOSEN] == 0, "a v19 file lost its rows, doctrines or model");
        }
        // the same brain as a v18 file: header 18, only the first 63 unit rows, no model
        std::string v18 = "onehour-brain 18" + text.substr(16);
        size_t rows = v18.find('\n', v18.find('\n') + 1) + 1;   // first unit row
        size_t cut = rows; for (int k = 0; k < 63; k++) cut = v18.find('\n', cut) + 1;
        size_t doc = v18.find("doctrines");
        v18 = v18.substr(0, cut) + v18.substr(doc, v18.find("profiles") - doc);
        f = fopen(path.c_str(), "w"); fputs(v18.c_str(), f); fclose(f);
        Brain o; VERIFY20(o.load(path.c_str()), "a v18 file (the player's brain before this update) did not load");
        VERIFY20(o.unitSamples[U_C_TANK] == 17 && o.docN[DOC_TURTLE] == 5 && o.prof[2].n == 0 && o.ctxN[0][0] == b.ctxN[0][0], "a v18 file lost its rows or doctrines, or the model did not start empty");
        // ... and one of the v18 files written with 65 rows (the laser commandos had joined the table without a new version)
        std::string v18b = "onehour-brain 18" + text.substr(16);
        size_t cutb = rows; for (int k = 0; k < 65; k++) cutb = v18b.find('\n', cutb) + 1;
        v18b = v18b.substr(0, cutb) + v18b.substr(v18b.find("doctrines"), v18b.find("profiles") - v18b.find("doctrines"));
        f = fopen(path.c_str(), "w"); fputs(v18b.c_str(), f); fclose(f);
        Brain o2; VERIFY20(o2.load(path.c_str()) && o2.unitSamples[U_C_TANK] == 17 && o2.docN[DOC_TURTLE] == 5, "a 65-row v18 file did not load");
        std::string damaged = text; size_t pr = damaged.find("profiles"); damaged.replace(damaged.find('\n', pr) + 1, 3, " x ");
        f = fopen(path.c_str(), "w"); fputs(damaged.c_str(), f); fclose(f);
        VERIFY20(!r.load(path.c_str()) && r.prof[2].n == 6, "invalid v25 history overwrote the live profile");
        // Legacy files could omit optional sections. Retain their partial recovery.
        damaged = v24;
        damaged.replace(damaged.find('\n', damaged.find("profiles")) + 1, 3, " x ");
        f = fopen(path.c_str(), "w"); VERIFY20(f, "cannot write damaged v24 fixture"); fputs(damaged.c_str(), f); fclose(f);
        Brain q; VERIFY20(q.load(path.c_str()), "a damaged legacy model line refused the whole brain");
        VERIFY20(q.prof[2].n == 0 && q.unitSamples[U_C_TANK] == 17 && q.docN[DOC_TURTLE] == 5, "a damaged model line was not reset alone");
        remove(path.c_str());
    }
    // ---- three commanders that faced the same opponent teach the model one lesson per match, pooled (not three)
    {
        Brain shared; shared.learning = true;
        int masks[4] = { FEAT_DEFAULT | FEAT_PROFILE, FEAT_DEFAULT | FEAT_PROFILE, FEAT_DEFAULT | FEAT_PROFILE, FEAT_DEFAULT | FEAT_PROFILE };
        int diff[4] = { 2, 2, 2, 2 };
        Brain brains[4];
        aiScene20(seed, 3, diff, masks, brains);
        for (int p = 0; p < 3; p++) { AiPlayer& a = g_ai.ais[p]; a.brain = &shared; a.docCtx = 2; a.profiled = false; a.obsFirstHit = -1; a.obsNukeAt = -1; a.obsAirAt = -1; a.obsInf = a.obsVeh = a.obsAir = 0; }
        g_ai.ais[0].obsAirPeak = 0.1f; g_ai.ais[1].obsAirPeak = 0.6f; g_ai.ais[2].obsAirPeak = 0.3f;
        g_ai.ais[1].obsFirstHit = 300.0f; g_ai.ais[2].obsFirstHit = 200.0f;
        g_ai.ais[0].obsAir = 10; g_ai.ais[1].obsInf = 10;
        g_sim.time = 600.0f;
        g_ai.learnProfiles(); g_ai.learnProfiles();   // (the second call finds nothing new)
        const OppProfile& P = shared.prof[2];
        VERIFY20(P.n == 1, "one match taught the opponent model more than once");
        VERIFY20(std::abs(P.airPeak - 0.6f) < 1e-3f && std::abs(P.firstHit - 200.0f) < 0.5f && std::abs(P.mix[0] - 0.5f) < 1e-3f && std::abs(P.mix[2] - 0.5f) < 1e-3f, "the commanders' observations were not pooled (biggest air force, earliest attack, the whole mix)");
    }
    // ---- Both runs face the same scripted arrival. Letting an independent
    // opponent choose when to fly gave the two commanders different deadlines.
    int aaWith = 0, aaWithout = 0, coverageWith = 0, coverageWithout = 0;
    constexpr float aircraftArrival = 300.0f;
    constexpr u64 profileScenarioSeed = 12345;  // keep the opening, build sites and opponent start fixed for this comparison
    for (int run = 0; run < 2; run++) {
        Brain brains[4];
        const int context = doctrineContext(false, F_CLANKER);
        const float mix[3] = {2, 3, 5};
        for (int match = 0; match < 5; match++)
            brains[0].learnProfile(context, 0.6f, mix, 900.0f, 1500.0f, 260.0f, 1500.0f);
        for (auto& b : brains) b.learning = false;
        const int noModel = FEAT_DEFAULT & ~FEAT_PROFILE;
        int masks[4] = { noModel | (run == 0 ? FEAT_PROFILE : 0), noModel, noModel, noModel };
        int diff[4] = { 2, 1, 1, 1 };
        aiScene20(profileScenarioSeed, 2, diff, masks, brains);
        // Isolate the home base construction policy from other builders.
        g_ai.ais[0].feat2 &= ~(F2_EXPAND | F2_FORTIFY | F2_EMPIRE);
        g_ai.ais[1].player = -1;
        g_sim.players[0].money += 10000;
        int coverage = 0;
        run20(aircraftArrival, [&] {
            if (g_sim.time >= 180.0f && g_sim.tick % (10 * SIM_HZ) == 0)
                coverage += g_sim.countRole(0, BR_AATURRET, true);
            return true;
        });
        int aa = g_sim.countRole(0, BR_AATURRET, true);
        (run == 0 ? aaWith : aaWithout) = aa;
        (run == 0 ? coverageWith : coverageWithout) = coverage;
        VERIFY20(g_ai.ais[0].oppProf == (run == 0 ? &brains[0].prof[context] : nullptr),
                 "the commander did not consult the opponent model (or did without FEAT_PROFILE)");
        Ref aircraft = g_sim.spawnUnit(U_K_JET, 1, g_sim.players[1].basePos);
        VERIFY20(g_sim.get(aircraft) && g_sim.get(aircraft)->isAir(), "scripted aircraft did not arrive");
    }
    if (aaWith < 5 || aaWith <= aaWithout || coverageWith <= coverageWithout)
        fprintf(stderr, "learnupdatetest: before %.0f s, batteries %d vs %d, cumulative ten-second coverage %d vs %d\n", aircraftArrival, aaWith, aaWithout, coverageWith, coverageWithout);
    VERIFY20(aaWith >= 5 && aaWith > aaWithout && coverageWith > coverageWithout, "an air force foretold by the model did not gain more and earlier anti-air coverage");
    // ---- an enemy commander that has met this person before tells them what it has readied for (and one meeting them first says nothing of it)
    for (int run = 0; run < 2; run++) {
        Brain brains[4];
        for (auto& b : brains) b.learning = false;
        OppProfile& P = brains[1].prof[doctrineContext(true, F_CYBER)];
        P.n = run == 0 ? 4 : 1; P.firstHit = 200.0f;
        Faction fac[4] = { F_CYBER, F_CLANKER, F_CLANKER, F_CYBER }; bool ai[4] = { false, true, true, true }; int diff[4] = { 1, 2, 1, 1 }, team[4] = { 0, 1, 2, 3 };
        g_sim.init(2, fac, ai, diff, team, seed);
        for (int p = 0; p < 4; p++) { g_ai.brainEnabled[p] = true; g_ai.smartEnabled[p] = true; g_ai.proEnabled[p] = true; g_ai.featMask[p] = FEAT_DEFAULT | FEAT_PROFILE; g_ai.brainOverride[p] = &brains[p]; }
        g_ai.init(seed);
        bool said = false;
        run20(8.0f, [&]() { for (auto& ev : g_sim.events) if (ev.type == EV_MSG && ev.player == 0 && ev.msg.find("strike early") != std::string::npos) said = true; return true; });
        VERIFY20(said == (run == 0), run == 0 ? "a commander that knows the player's early attacks did not say so" : "a commander that barely knows the player claimed to know its habits");
    }
    // ---- the counterattack window: a raid on the base beaten off at home opens it; the window is not opened for enemies met while our wave is out
    {
        const int plain = FEAT_DEFAULT & ~(FEAT_PUNISH | FEAT_TUNED);
        int masks[4] = { plain | FEAT_PUNISH, plain, plain, plain };
        int diff[4] = { 2, 2, 1, 1 };
        aiScene20(seed + 1, 2, diff, masks, nullptr);
        run20(60.0f);
        AiPlayer& a = g_ai.ais[0];
        VERIFY20(!a.attacking && a.punishUntil < 0, "a counterattack window before any raid");
        Vec2 base = g_sim.players[0].basePos;
        std::vector<Ref> raid;
        for (int k = 0; k < 6; k++) raid.push_back(g_sim.spawnUnit(U_K_TANK, 1, g_map.nearestFree(base + Vec2((k - 3) * TILE, 6 * TILE), 6)));
        for (int k = 0; k < 10; k++) g_sim.spawnUnit(U_C_TANK, 0, g_map.nearestFree(base + Vec2((k - 5) * TILE, 3 * TILE), 6));
        bool opened = false;
        run20(60.0f, [&]() { if (a.punishUntil > g_sim.time || a.punishes > 0) opened = true; return !opened; });
        bool raidGone = true; for (Ref r : raid) if (const Entity* e = g_sim.get(r)) if (dist(e->pos, base) < 14 * TILE) raidGone = false;   // (dead, or gone home)
        if (!(raidGone && opened)) fprintf(stderr, "learnupdatetest: raid gone %d, window %d, peak %.0f, last raid %.0f s, t %.0f s, attacking %d\n", (int)raidGone, (int)opened, a.raidPeak, a.lastRaidT, g_sim.time, (int)a.attacking);
        VERIFY20(raidGone && opened, "a raid beaten off at home did not open the counterattack window");
    }
    // ---- the trained numbers: a commander plays them only with FEAT_TUNED
    {
        const int hand = FEAT_DEFAULT & ~FEAT_TUNED;
        int masks[4] = { hand | FEAT_TUNED, hand, hand, hand };
        int diff[4] = { 2, 2, 1, 1 };
        aiScene20(seed, 2, diff, masks, nullptr);
        VERIFY20(g_ai.ais[0].tu == TUNE_TRAINED && g_ai.ais[1].tu == TUNE_HAND, "FEAT_TUNED does not pick the trained numbers");
        AiPlayer& a = g_ai.ais[0];
        VERIFY20(a.tuneFor(3) == TUNE_TRAINED && a.tuneFor(2) == TUNE_TRAINED && a.tuneFor(1) == TUNE_TRAINED_N && a.tuneFor(0) == TUNE_HAND, "the wrong table for a difficulty (Brutal/Hard trained, Normal its own, Easy hand-set)");
        g_sim.players[0].difficulty = 1; run20(3.0f);   // (the pause menu can raise an army's difficulty mid-match: the next think follows it)
        VERIFY20(a.tu == TUNE_TRAINED_N, "a commander did not switch tables with its difficulty");
        bool sane = true;
        for (int k = 0; k < TU_COUNT; k++) sane = sane && std::isfinite(TUNE_TRAINED[k]) && TUNE_NAME[k] && *TUNE_NAME[k];
        VERIFY20(sane, "a trained number is not finite");
    }
    // ---- the rally stays where new units can walk to, all match long (four Brutal armies raise wall belts round their bases)
    int checks = 0;
    {
        int masks[4] = { FEAT_DEFAULT, FEAT_DEFAULT, FEAT_DEFAULT, FEAT_DEFAULT };
        int diff[4] = { 3, 3, 3, 3 };
        aiScene20(seed + 2, 4, diff, masks, nullptr);
        bool bad = false; int badP = -1; float badT = 0;
        int cutOff[4] = {};   // consecutive checks (5 s apart) with the rally cut off: a structure placed later in the same think may close it for a moment,
                              // until the next think moves the rally; only one that stays cut off is a fault
        run20(900.0f, [&]() {
            if (g_sim.tick % (5 * SIM_HZ) != 0) return true;
            for (int p = 0; p < 4; p++) {
                const AiPlayer& a = g_ai.ais[p];
                if (!g_sim.players[p].alive) continue;
                const Entity* bar = nullptr;
                for (auto& e : g_sim.ents) if (e.alive && e.owner == p && e.isBuilding() && e.constructed && e.bt().role == BR_BARRACKS) { bar = &e; break; }
                if (!bar) continue;
                Vec2 ex = g_sim.unitExit(*bar);
                if (g_map.region[clampi(tileOf(ex.y), 0, MAP_H - 1) * MAP_W + clampi(tileOf(ex.x), 0, MAP_W - 1)] == 0) continue;
                checks++;
                if (!g_map.sameGround(a.rally, ex)) {
                    // (the first barracks may not be the one the rally was checked against: any production exit that reaches it will do)
                    bool any = false;
                    for (auto& e : g_sim.ents) if (e.alive && e.owner == p && e.isBuilding() && e.constructed && (e.bt().role == BR_BARRACKS || e.bt().role == BR_FACTORY) && g_map.sameGround(a.rally, g_sim.unitExit(e))) any = true;
                    if (!any && ++cutOff[p] >= 2) { bad = true; badP = p; badT = g_sim.time; return false; }
                    if (any) cutOff[p] = 0;
                } else cutOff[p] = 0;
            }
            return true;
        });
        if (bad) fprintf(stderr, "learnupdatetest: army %d's rally cut off from its production at %.0f s\n", badP, badT);
        VERIFY20(!bad && checks > 100, "a rally the new units cannot walk to");
    }
    printf("learnupdatetest: current and legacy brains load, %d completed batteries before %.0f s with the profile and %d without, known-player dialogue, counterattack window, difficulty tuning, rally reachable in %d checks\n",
           aaWith, aircraftArrival, aaWithout, checks);
    return true;
}
