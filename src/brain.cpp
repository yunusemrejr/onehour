#include "brain.h"
#include <filesystem>
#include <unistd.h>

Brain g_brain;
std::string g_brainPath;

namespace {
constexpr float UNIT_RIDGE = 2.5f;
constexpr float UNIT_DECAY = 0.985f;
}

void Brain::reset() {
    // prior = the hand-written heuristic: launch when the army is ~1.3x the defence it meets
    for (int i = 0; i < WAVE_F; i++) ww[i] = 0;
    ww[0] = -0.9f; ww[1] = 3.2f; ww[2] = 0.5f; ww[3] = 0.35f; ww[4] = 0.25f;
    for (int t = 0; t < U_COUNT; t++) {
        unitSamples[t] = 0;
        for (int i = 0; i < UNIT_F; i++) wu[t][i] = i == 0 ? 1.0f : 0.0f;
        unitEvidence[t] = UnitEvidence();
        fitUnit(t);
    }
    waveSamples = 0; games = 0;
    for (int d = 0; d < DOCTRINES; d++) { docQ[d] = 0.5f; docN[d] = 0; }
    for (int c = 0; c < DOC_CTX; c++) for (int d = 0; d < DOCTRINES; d++) { ctxQ[c][d] = 0.5f; ctxN[c][d] = 0; }
    for (int c = 0; c < DOC_CTX; c++) prof[c] = OppProfile();
}

void Brain::waveFeatures(float A, float D, float E, float minutes, int armyCount, float* x) {
    x[0] = 1.0f;
    x[1] = clampf(std::log((A + 500.0f) / (D + 500.0f)), -2.5f, 2.5f);          // army vs defence at the target
    x[2] = clampf(std::log((A + 500.0f) / (E + 500.0f)), -2.5f, 2.5f) * 0.5f;   // army vs the enemy field army
    x[3] = std::min(minutes, 30.0f) / 15.0f - 1.0f;
    x[4] = std::min((float)armyCount, 40.0f) / 20.0f - 1.0f;
}
void Brain::waveFeaturesR(float Rt, float Ra, float minutes, int armyCount, float* x) {
    x[0] = 1.0f;
    x[1] = clampf(std::log(std::max(Rt, 0.05f)), -2.5f, 2.5f);
    x[2] = clampf(std::log(std::max(Ra, 0.05f)), -2.5f, 2.5f) * 0.5f;
    x[3] = std::min(minutes, 30.0f) / 15.0f - 1.0f;
    x[4] = std::min((float)armyCount, 40.0f) / 20.0f - 1.0f;
}
static float sigmoid(float z) { return 1.0f / (1.0f + std::exp(-clampf(z, -12, 12))); }
static bool finiteFeatures(const float* x, int n) {
    for (int i = 0; i < n; i++) if (!std::isfinite(x[i]) || std::abs(x[i]) > 8) return false;
    return true;
}
float Brain::waveProb(const float* x) const { if (!finiteFeatures(x, WAVE_F)) return 0.5f; float z = 0; for (int i = 0; i < WAVE_F; i++) z += ww[i] * x[i]; return sigmoid(z); }
// Online logistic regression pulled toward the prior: waves only launch where the estimate already says they should win, so the outcomes cover a narrow
// band of ratios and every single result is noisy. A small step and a pull back toward the calibrated weights let the model follow what the opponents
// really do (it takes many waves to move far) without being thrown off by a lucky or unlucky few.
void Brain::learnWave(const float* x, bool success) {
    if (!learning || !finiteFeatures(x, WAVE_F)) return;
    static const Brain prior;
    float p = waveProb(x), err = (success ? 1.0f : 0.0f) - p;
    float lr = 0.06f / (1.0f + waveSamples * 0.02f) + 0.008f;
    for (int i = 0; i < WAVE_F; i++) ww[i] = clampf(ww[i] + lr * (err * x[i] - 0.25f * (ww[i] - prior.ww[i])), -6, 6);
    waveSamples = std::min(waveSamples + 1, 100000000);
}

void Brain::unitFeatures(float fi, float fv, float fa, float* x) {
    float total = fi + fv + fa;
    x[0] = 1.0f;
    if (fi >= 0 && fv >= 0 && fa >= 0 && total > 0 && std::isfinite(total)) {
        x[1] = fi / total; x[2] = fv / total; x[3] = fa / total;
    } else {
        x[1] = x[2] = x[3] = 0;   // no army in sight
    }
}

static bool validUnitFeatures(const float* x) {
    if (x[0] != 1.0f) return false;
    for (int i = 1; i < UNIT_F; i++) if (!(x[i] >= 0 && x[i] <= 1)) return false;
    return x[1] + x[2] + x[3] <= 1.00001f;
}

bool Brain::fitUnit(int type) {
    UnitEvidence& evidence = unitEvidence[type];
    float rhs[UNIT_F];
    for (int i = 0; i < UNIT_F; i++) {
        // The ridge is centred on the prior, including when loading a legacy file.
        rhs[i] = evidence.target[i] + UNIT_RIDGE * wu[type][i];
        for (int j = 0; j <= i; j++) {
            float v = evidence.gram[i][j] + (i == j ? UNIT_RIDGE : 0);
            for (int k = 0; k < j; k++) v -= evidence.lower[i][k] * evidence.lower[j][k];
            if (i == j) {
                if (!(v >= UNIT_RIDGE - 0.001f)) return false;
                evidence.lower[i][j] = std::sqrt(v);
            } else evidence.lower[i][j] = v / evidence.lower[j][j];
        }
        for (int j = 0; j < i; j++) rhs[i] -= evidence.lower[i][j] * rhs[j];
        rhs[i] /= evidence.lower[i][i];
    }
    for (int i = UNIT_F - 1; i >= 0; i--) {
        float v = rhs[i];
        for (int j = i + 1; j < UNIT_F; j++) v -= evidence.lower[j][i] * evidence.weight[j];
        evidence.weight[i] = v / evidence.lower[i][i];
        if (!std::isfinite(evidence.weight[i])) return false;
    }
    return true;
}

UnitEstimate Brain::estimateUnit(int type, const float* x) const {
    if (type < 0 || type >= U_COUNT || !validUnitFeatures(x)) return {};
    const UnitEvidence& evidence = unitEvidence[type];
    float legacyConfidence = std::min(0.5f, evidence.legacySamples / (evidence.legacySamples + 8.0f));
    if (evidence.gram[0][0] == 0) {
        float prior = 0;
        for (int i = 0; i < UNIT_F; i++) prior += x[i] * wu[type][i];
        return {clampf(prior, 0.05f, 6.0f), legacyConfidence};
    }
    float efficiency = 0;
    float priorVariance = 0, posteriorVariance = 0, z[UNIT_F];
    for (int i = 0; i < UNIT_F; i++) {
        efficiency += x[i] * evidence.weight[i];
        // x' (X'X + ridge)^-1 x = squared norm of the triangular solve.
        // Confidence rises only in the directions the evidence constrains.
        priorVariance += x[i] * x[i] / UNIT_RIDGE;
        z[i] = x[i];
        for (int j = 0; j < i; j++) z[i] -= evidence.lower[i][j] * z[j];
        z[i] /= evidence.lower[i][i];
        posteriorVariance += z[i] * z[i];
    }
    float confidence = 1.0f - clampf(posteriorVariance / priorVariance, 0, 1) * (1.0f - legacyConfidence);
    return {clampf(efficiency, 0.05f, 6.0f), confidence};
}

void Brain::learnUnit(int type, const float* x, float obs) {
    if (!learning || type < 0 || type >= U_COUNT || !std::isfinite(obs) || !validUnitFeatures(x)) return;
    obs = clampf(obs, 0, 4.0f);
    UnitEvidence& evidence = unitEvidence[type];
    for (int i = 0; i < UNIT_F; i++) {
        evidence.target[i] = evidence.target[i] * UNIT_DECAY + x[i] * obs;
        for (int j = 0; j <= i; j++) evidence.gram[i][j] = evidence.gram[i][j] * UNIT_DECAY + x[i] * x[j];
    }
    fitUnit(type);   // a positive ridge and valid observations keep the system positive definite
    unitSamples[type] = std::min(unitSamples[type] + 1, 100000000);
}

float Brain::doctrineValue(int ctx, int d) const {
    const float K = 4.0f;   // the overall table counts as this many games in every context
    ctx = clampi(ctx, 0, DOC_CTX - 1);
    return (ctxN[ctx][d] * ctxQ[ctx][d] + K * docQ[d]) / (ctxN[ctx][d] + K);
}
int Brain::pickDoctrine(Rng& rng, int ctx, int exclude) const {
    ctx = clampi(ctx, 0, DOC_CTX - 1);
    int total = 0; for (int d = 0; d < DOCTRINES; d++) total += ctxN[ctx][d];
    int best = DOC_BALANCED; float bs = -1e9f;
    for (int d = 0; d < DOCTRINES; d++) {
        if (exclude >> d & 1) continue;
        float bonus = learning ? 0.45f * std::sqrt(std::log((float)total + 2.0f) / (ctxN[ctx][d] + 1.0f)) : 0.0f;
        float sc = doctrineValue(ctx, d) + bonus + rng.f(0.0f, 0.04f);
        if (sc > bs) { bs = sc; best = d; }
    }
    return best;
}
void Brain::learnDoctrine(int ctx, int d, float reward) {
    if (!learning || d < 0 || d >= DOCTRINES || !std::isfinite(reward)) return;
    reward = clampf(reward, 0, 1);
    ctx = clampi(ctx, 0, DOC_CTX - 1);
    docN[d] = std::min(docN[d] + 1, 100000000);
    docQ[d] += (reward - docQ[d]) / std::min(docN[d] + 1.0f, 24.0f);   // a running average that forgets slowly, so the table follows the player's habits
    ctxN[ctx][d] = std::min(ctxN[ctx][d] + 1, 100000000);
    ctxQ[ctx][d] += (reward - ctxQ[ctx][d]) / std::min(ctxN[ctx][d] + 1.0f, 16.0f);
}

void Brain::learnProfile(int ctx, float airPeak, const float* mix, float firstHit, float nukeAt, float airAt, float span) {
    if (!(learning || profileLearning) || !std::isfinite(span) || span < 150.0f) return;
    ctx = clampi(ctx, 0, DOC_CTX - 1);
    OppProfile& P = prof[ctx];
    const float a = 1.0f / std::min(P.n + 1.0f, 6.0f);   // a running average over about the last six matches
    auto lerpTo = [&](float& v, float x) { if (std::isfinite(x)) v += (x - v) * a; };
    lerpTo(P.airPeak, clampf(airPeak, 0, 1));
    float ms = mix[0] + mix[1] + mix[2];
    if (std::isfinite(ms) && ms > 0.01f) for (int k = 0; k < 3; k++) lerpTo(P.mix[k], mix[k] / ms);
    // a time: what happened, or "not before the end of what was watched" - which only says something once the watch passed the current belief
    auto time = [&](float& v, float t, float cap) { if (t >= 0) lerpTo(v, std::min(t, cap)); else if (span > v) lerpTo(v, std::min(span, cap)); };
    time(P.firstHit, firstHit, 1200.0f);
    time(P.nukeAt, nukeAt, 1800.0f);
    time(P.airAt, airAt, 1500.0f);
    P.n = std::min(P.n + 1, 100000000);
}

std::string Brain::defaultPath() {
    if (const char* e = getenv("ONEHOUR_BRAIN")) return e;
    const char* home = getenv("HOME");
    if (!home) return "";
    std::string dir = std::string(home) + "/.local/share/onehour";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return "";
    return dir + "/brain.txt";
}

bool Brain::save(const char* path) const {
    if (!path || !*path) return false;
    // Write beside the destination and replace only after a complete, flushed write.
    // A crash or a full disk must not truncate the last good learned state.
    std::string pattern = std::string(path) + ".tmp.XXXXXX";
    std::vector<char> tmp(pattern.begin(), pattern.end()); tmp.push_back('\0');
    int fd = mkstemp(tmp.data());
    if (fd < 0) return false;
    FILE* f = fdopen(fd, "w");
    if (!f) { close(fd); remove(tmp.data()); return false; }
    fprintf(f, "onehour-brain %d %d %d\n", BRAIN_FILE_VERSION, games, waveSamples);
    for (int i = 0; i < WAVE_F; i++) fprintf(f, "%.5f ", ww[i]);
    fprintf(f, "\n");
    for (int t = 0; t < U_COUNT; t++) { fprintf(f, "%d", unitSamples[t]); for (int i = 0; i < UNIT_F; i++) fprintf(f, " %.5f", wu[t][i]); fprintf(f, "\n"); }
    fprintf(f, "unit-evidence\n");
    for (const UnitEvidence& evidence : unitEvidence) {
        fprintf(f, "%d", evidence.legacySamples);
        for (int i = 0; i < UNIT_F; i++) {
            fprintf(f, " %.9g", evidence.target[i]);
            for (int j = 0; j <= i; j++) fprintf(f, " %.9g", evidence.gram[i][j]);
        }
        fprintf(f, "\n");
    }
    fprintf(f, "doctrines");
    for (int d = 0; d < DOCTRINES; d++) fprintf(f, " %d %.5f", docN[d], docQ[d]);
    fprintf(f, "\n");
    fprintf(f, "contexts\n");   // v9: the doctrine table per opponent context
    for (int c = 0; c < DOC_CTX; c++) { for (int d = 0; d < DOCTRINES; d++) fprintf(f, " %d %.5f", ctxN[c][d], ctxQ[c][d]); fprintf(f, "\n"); }
    fprintf(f, "profiles\n");   // v19: the opponent model per context
    for (int c = 0; c < DOC_CTX; c++) { const OppProfile& P = prof[c]; fprintf(f, " %d %.4f %.4f %.4f %.4f %.1f %.1f %.1f\n", P.n, P.airPeak, P.mix[0], P.mix[1], P.mix[2], P.firstHit, P.nukeAt, P.airAt); }
    bool ok = !ferror(f) && fflush(f) == 0 && fsync(fd) == 0;
    if (fclose(f) != 0) ok = false;
    if (ok && rename(tmp.data(), path) == 0) return true;
    remove(tmp.data()); return false;
}

bool Brain::load(const char* path) {
    if (!path || !*path) return false;
    FILE* f = fopen(path, "r");
    if (!f) return false;
    Brain b;
    int ver = 0;
    bool ok = fscanf(f, "onehour-brain %d %d %d", &ver, &b.games, &b.waveSamples) == 3 && (ver >= 2 && ver <= BRAIN_FILE_VERSION);
    for (int i = 0; ok && i < WAVE_F; i++) { float v = 0; ok = fscanf(f, "%f", &v) == 1; if (ver >= 8) b.ww[i] = v; }   // (v8: the wave features are the combat-estimate ratios; older weights mean something else, so the prior stays)
    if (ver < 8) b.waveSamples = 0;
    // v18 was written with 63 unit rows, and for a while with 65 (the laser commandos joined the table without a new version): count them
    int rows18 = 63;
    if (ok && ver == 18) {
        long at = ftell(f); char line[512]; int n = -1;   // (the first line read is the end of the wave weights' line)
        while (fgets(line, sizeof line, f) && strncmp(line, "doctrines", 9) != 0) n++;
        if (n == 63 || n == 65) rows18 = n;
        fseek(f, at, SEEK_SET);
    }
    // Row counts are fixed by the saved format. New types start with the prior.
    constexpr int legacyRows[] = {
        0, 0, 22, 24, 26, 26, 28, 29, 29, 29, 35, 43, 45, 47, 49, 53,
        55, 57, 63, 65, 69, 76, 78, 84, 86
    };
    static_assert(sizeof legacyRows / sizeof *legacyRows == 25 && U_COUNT >= 86);
    // v25 predates Haimasu (and the Divers that followed it); v26 carried the two Haimasu rows, which
    // were removed again in v27. Older files are mapped onto the current type table, skipped rows
    // start from the prior.
    const int diverIdx = (int)U_C_DIVER;   // (the two Divers follow their Cyber/Clanker pair)
    int rows = ok ? (ver == 18 ? rows18 : ver < 25 ? legacyRows[ver] : ver == 25 ? diverIdx : ver == 26 ? (int)U_COUNT + 2 : (int)U_COUNT) : 0;
    auto rowType = [&](int row) -> int {
        if (ver == 2 && row >= 11) return row + 1;   // the Clanker block moved up by one to make room for the Cyber jet
        if (ver == 26) {
            if (row == diverIdx || row == diverIdx + 1) return -1;   // old Haimasu rows
            return row > diverIdx + 1 ? row - 2 : row;
        }
        return row;
    };
    for (int row = 0; ok && row < rows; row++) {
        int t = rowType(row);
        int samples = 0; float w[UNIT_F];
        ok = fscanf(f, "%d", &samples) == 1;
        for (int i = 0; ok && i < UNIT_F; i++) ok = fscanf(f, "%f", &w[i]) == 1;
        if (ok && t >= 0 && t < (int)U_COUNT) {
            b.unitSamples[t] = samples;
            for (int i = 0; i < UNIT_F; i++) b.wu[t][i] = w[i];
        }
    }
    if (ok && ver >= 25) {
        char tag[16];
        ok = fscanf(f, "%15s", tag) == 1 && std::strcmp(tag, "unit-evidence") == 0;
        for (int row = 0; ok && row < rows; ++row) {
            int t = rowType(row);
            UnitEvidence tmp{}, &evidence = (t >= 0 && t < (int)U_COUNT) ? b.unitEvidence[t] : tmp;
            ok = fscanf(f, "%d", &evidence.legacySamples) == 1;
            for (int i = 0; ok && i < UNIT_F; i++) {
                ok = fscanf(f, "%f", &evidence.target[i]) == 1;
                for (int j = 0; ok && j <= i; j++) ok = fscanf(f, "%f", &evidence.gram[i][j]) == 1;
            }
        }
    }
    // Legacy writers sometimes omitted the final sections. Our current
    // writer always emits all three, so a missing tail means a torn file.
    const bool strict = ver >= 25;
    if (ok && ver >= 5) {
        char tag[16] = {};
        bool dok = fscanf(f, "%15s", tag) == 1 && std::strcmp(tag, "doctrines") == 0;
        for (int d = 0; dok && d < DOCTRINES; d++) dok = fscanf(f, "%d %f", &b.docN[d], &b.docQ[d]) == 2;
        if (strict && !dok) ok = false;
        if (!strict && !dok) for (int d = 0; d < DOCTRINES; d++) { b.docN[d] = 0; b.docQ[d] = 0.5f; }
        if (dok && ver >= 9) {   // (older files have no contexts: they start empty and lean on the overall table)
            bool cok = fscanf(f, "%15s", tag) == 1 && std::strcmp(tag, "contexts") == 0;
            for (int c = 0; cok && c < DOC_CTX; c++) for (int d = 0; cok && d < DOCTRINES; d++) cok = fscanf(f, "%d %f", &b.ctxN[c][d], &b.ctxQ[c][d]) == 2;
            if (strict && !cok) ok = false;
            if (!strict && !cok) for (int c = 0; c < DOC_CTX; c++) for (int d = 0; d < DOCTRINES; d++) { b.ctxN[c][d] = 0; b.ctxQ[c][d] = 0.5f; }
            if (cok && ver >= 19) {   // (a missing or damaged opponent model only resets the model)
                bool pok = fscanf(f, "%15s", tag) == 1 && std::strcmp(tag, "profiles") == 0;
                for (int c = 0; pok && c < DOC_CTX; c++) { OppProfile& P = b.prof[c]; pok = fscanf(f, "%d %f %f %f %f %f %f %f", &P.n, &P.airPeak, &P.mix[0], &P.mix[1], &P.mix[2], &P.firstHit, &P.nukeAt, &P.airAt) == 8; }
                if (strict && !pok) ok = false;
                if (!strict && !pok) for (int c = 0; c < DOC_CTX; c++) b.prof[c] = OppProfile();
            }
        }
    }
    fclose(f);
    // Validate before installing anything; NaN, negative counts and huge counters
    // otherwise poison all future matches or overflow the bandit's arithmetic.
    auto countOk = [](int n) { return n >= 0 && n <= 100000000; };
    ok = ok && countOk(b.games) && countOk(b.waveSamples);
    for (float v : b.ww) ok = ok && std::isfinite(v) && v >= -6 && v <= 6;
    for (int t = 0; t < U_COUNT; t++) {
        ok = ok && countOk(b.unitSamples[t]);
        for (float v : b.wu[t]) ok = ok && std::isfinite(v) && v >= -4 && v <= 6;
        UnitEvidence& evidence = b.unitEvidence[t];
        if (ver < 25) evidence.legacySamples = b.unitSamples[t];
        ok = ok && evidence.legacySamples >= 0 && evidence.legacySamples <= b.unitSamples[t];
        constexpr float MAX_MASS = 1.0f / (1.0f - UNIT_DECAY) + 0.01f;
        float mass = evidence.gram[0][0];
        ok = ok && mass >= 0 && mass <= MAX_MASS;
        for (int i = 0; ok && i < UNIT_F; i++) {
            ok = evidence.target[i] >= 0 && evidence.target[i] <= 4 * mass + 0.001f;
            for (int j = 0; ok && j <= i; j++)
                ok = evidence.gram[i][j] >= 0 && evidence.gram[i][j] <= mass;
        }
        ok = ok && b.fitUnit(t);
    }
    for (int d = 0; d < DOCTRINES; d++) {
        if (!countOk(b.docN[d]) || !std::isfinite(b.docQ[d]) || b.docQ[d] < 0 || b.docQ[d] > 1) { if (strict) ok = false; b.docN[d] = 0; b.docQ[d] = 0.5f; }
        for (int c = 0; c < DOC_CTX; c++)
            if (!countOk(b.ctxN[c][d]) || !std::isfinite(b.ctxQ[c][d]) || b.ctxQ[c][d] < 0 || b.ctxQ[c][d] > 1) { if (strict) ok = false; b.ctxN[c][d] = 0; b.ctxQ[c][d] = 0.5f; }
    }
    for (int c = 0; c < DOC_CTX; c++) {
        const OppProfile& P = b.prof[c];
        bool pok = countOk(P.n) && P.airPeak >= 0 && P.airPeak <= 1 && P.firstHit >= 0 && P.firstHit <= 1200 && P.nukeAt >= 0 && P.nukeAt <= 1800 && P.airAt >= 0 && P.airAt <= 1500;
        for (float m : P.mix) pok = pok && m >= 0 && m <= 1;   // (NaN fails every comparison)
        if (!pok) { if (strict) ok = false; b.prof[c] = OppProfile(); }
    }
    if (!ok) return false;
    bool lrn = learning, plrn = profileLearning;
    *this = b; learning = lrn; profileLearning = plrn;
    return true;
}
