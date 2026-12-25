// Autosave / crash-resume: a versioned binary snapshot of the match (map, simulation and setup) written atomically to disk.
#include "ui.h"
#include "gfx.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <filesystem>
#include <string>
#include <vector>

namespace {
constexpr char MAGIC[8] = { 'O', 'H', 'S', 'A', 'V', 'E', '0', '3' };
constexpr u32 SAVE_VERSION = 3;

struct SaveMeta {
    u64 seed = 1;
    float wallTime = 0;
    Vec2 cam;
    float speed = 1.0f;
    MenuSettings menu;
    int colorSlot[MAX_PLAYERS] = {};
};

std::string savePath() {
    if (const char* p = getenv("ONEHOUR_AUTOSAVE")) return p;
    const char* home = getenv("HOME");
    std::string base = home && *home ? home : ".";
    return base + "/.local/share/onehour/autosave.sav";
}

struct Writer {
    std::vector<u8> b;
    template <class T> void pod(const T& v) {
        size_t o = b.size(); b.resize(o + sizeof(T)); std::memcpy(b.data() + o, (const void*)&v, sizeof(T));
    }
    void bytes(const void* p, size_t n) { if (!n) return; const u8* q = (const u8*)p; b.insert(b.end(), q, q + n); }
    template <class T> void vpod(const std::vector<T>& v) {
        u32 n = (u32)v.size(); pod(n);
        if (n) bytes(v.data(), (size_t)n * sizeof(T));
    }
};

struct Reader {
    const u8* p = nullptr; size_t n = 0, off = 0; bool ok = true;
    template <class T> bool pod(T& v) {
        if (!ok || off + sizeof(T) > n) { ok = false; return false; }
        std::memcpy((void*)&v, p + off, sizeof(T)); off += sizeof(T); return true;
    }
    bool bytes(void* out, size_t k) {
        if (!ok || off + k > n) { ok = false; return false; }
        if (k) std::memcpy(out, p + off, k);
        off += k;
        return true;
    }
    template <class T> bool vpod(std::vector<T>& v, size_t maxCount = 4000000) {
        u32 cnt = 0;
        // Validate remaining byte budget BEFORE resize: with -fno-exceptions an oversized resize on a corrupt file aborts the process.
        if (!pod(cnt) || cnt > maxCount || off > n || (size_t)cnt > (n - off) / sizeof(T)) { ok = false; return false; }
        v.resize(cnt);
        if (cnt && !bytes(v.data(), (size_t)cnt * sizeof(T))) return false;
        return true;
    }
};

template <class T> void releaseVec(std::vector<T>& v) { std::vector<T>().swap(v); }

void clearEntityVectors(Entity& e) {
    releaseVec(e.path); releaseVec(e.queue); releaseVec(e.passengers); releaseVec(e.deck); releaseVec(e.siteQueue);
}
void clearSimVectors(Sim& s) {
    releaseVec(s.ents); releaseVec(s.freeList); releaseVec(s.projs); releaseVec(s.fx); releaseVec(s.events);
    releaseVec(s.fires); releaseVec(s.storms); releaseVec(s.nukes);
    s.clearSaveTransient();
    releaseVec(s.interceptors); releaseVec(s.airlifts); releaseVec(s.aidDrops); releaseVec(s.strikeMarks);
    releaseVec(s.strikeWaves); releaseVec(s.fleetArrivals); releaseVec(s.fleetMarks); releaseVec(s.districts);
    releaseVec(s.riots); releaseVec(s.fallouts); releaseVec(s.cellBeg); releaseVec(s.cellEnd); releaseVec(s.gridIdx);
    releaseVec(s.gridUsed); releaseVec(s.gridOwners); releaseVec(s.tnts); releaseVec(s.hqMissiles); releaseVec(s.inSight);
    for (int p = 0; p < MAX_PLAYERS; ++p) { releaseVec(s.exFull[p]); releaseVec(s.exChecked[p]); }
    for (int p = 0; p < MAX_PLAYERS; ++p) { releaseVec(s.players[p].explored); releaseVec(s.players[p].unitOutcomes); }
}

void writeEntity(Writer& w, const Entity& e) {
    Entity c = e; clearEntityVectors(c); w.pod(c);
    w.vpod(e.path); w.vpod(e.queue); w.vpod(e.passengers); w.vpod(e.deck); w.vpod(e.siteQueue);
}
bool readEntity(Reader& r, Entity& e) {
    Entity raw;
    if (!r.pod(raw)) return false;
    std::vector<Vec2> path; std::vector<int> queue; std::vector<Ref> passengers; std::vector<float> deck; std::vector<Ref> siteQueue;
    if (!r.vpod(path, 1000000) || !r.vpod(queue, 65536) || !r.vpod(passengers, 4096) || !r.vpod(deck, 4096) || !r.vpod(siteQueue, 65536)) return false;
    e = raw;
    e.path = std::move(path); e.queue = std::move(queue); e.passengers = std::move(passengers);
    e.deck = std::move(deck); e.siteQueue = std::move(siteQueue);
    return true;
}

void writeNuke(Writer& w, const Sim::Nuke& n) {
    Sim::Nuke c = n; releaseVec(c.engagedBy); w.pod(c); w.vpod(n.engagedBy);
}
bool readNuke(Reader& r, Sim::Nuke& n) {
    Sim::Nuke raw;
    if (!r.pod(raw)) return false;
    std::vector<int> engagedBy;
    if (!r.vpod(engagedBy)) return false;
    n = raw; n.engagedBy = std::move(engagedBy); return true;
}

void writeDistrict(Writer& w, const District& d) {
    District c = d; c.name = nullptr; releaseVec(c.blocks); w.pod(c); w.vpod(d.blocks);
}
bool readDistrict(Reader& r, District& d, const char* fallbackName) {
    District raw;
    if (!r.pod(raw)) return false;
    std::vector<Ref> blocks;
    if (!r.vpod(blocks)) return false;
    d = raw; d.name = fallbackName ? fallbackName : "Town"; d.blocks = std::move(blocks); return true;
}

void writeRiot(Writer& w, const Riot& ri) {
    Riot c = ri; releaseVec(c.members); w.pod(c); w.vpod(ri.members);
}
bool readRiot(Reader& r, Riot& ri) {
    Riot raw;
    if (!r.pod(raw)) return false;
    std::vector<Ref> members;
    if (!r.vpod(members)) return false;
    ri = raw; ri.members = std::move(members); return true;
}

u64 fnv1a(const u8* p, size_t n) {
    u64 h = 1469598103934665603ull;
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}
}

bool autosaveExists() {
    FILE* f = fopen(savePath().c_str(), "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

void clearAutosave() { std::remove(savePath().c_str()); }

void Sim::clearSaveTransient() { releaseVec(fireIndex); releaseVec(hazardTiles); releaseVec(heliList); releaseVec(pdList); releaseVec(supplyList); releaseVec(incoming); }

void Sim::afterLoad() {
    // Rebuild caches that are deliberately not stored in the snapshot.
    inSight.clear();
    for (int p = 0; p < MAX_PLAYERS; ++p) { exFull[p].clear(); exChecked[p].clear(); }
    fireIndex.assign((size_t)MAP_W * MAP_H, 0);
    for (size_t i = 0; i < fires.size() && i < 65534; ++i) {
        const FireCell& f = fires[i];
        if (inMap(f.tx, f.ty)) fireIndex[f.ty * MAP_W + f.tx] = (u16)(i + 1);
    }
    rebuildGrid();
    updateVision();
    updateSight();
    updatePower();
}

bool Game::saveAutosave() {
    if (state != GS_PLAYING || g_sim.gameOver) return false;
    SaveMeta meta{};
    meta.seed = seed; meta.wallTime = wallTime; meta.cam = cam; meta.speed = speed; meta.menu = menu;
    for (int i = 0; i < MAX_PLAYERS; ++i) meta.colorSlot[i] = g_colorSlot[i];

    Writer w;
    w.pod(meta);
    // Mutable map layers
    w.bytes(g_map.tiles, sizeof(g_map.tiles));
    w.bytes(g_map.blocked, sizeof(g_map.blocked));
    w.bytes(g_map.variant, sizeof(g_map.variant));
    w.bytes(g_map.bridge, sizeof(g_map.bridge));
    w.bytes(g_map.cdeck, sizeof(g_map.cdeck));
    w.bytes(g_map.wallMark, sizeof(g_map.wallMark));
    w.bytes(g_map.hazard, sizeof(g_map.hazard));
    w.bytes(g_map.clearable, sizeof(g_map.clearable));
    w.vpod(g_map.overgrown);

    // Sanitised simulation core (containers released, then serialised explicitly below)
    Sim snap = g_sim;
    clearSimVectors(snap);
    w.pod(snap);

    w.vpod(g_sim.freeList);
    w.vpod(g_sim.projs);
    w.vpod(g_sim.fires);
    w.vpod(g_sim.storms);
    w.vpod(g_sim.interceptors);
    w.vpod(g_sim.fallouts);
    w.vpod(g_sim.tnts);
    w.vpod(g_sim.hqMissiles);
    w.vpod(g_sim.strikeMarks);
    w.vpod(g_sim.strikeWaves);
    w.vpod(g_sim.fleetArrivals);
    w.vpod(g_sim.fleetMarks);

    u32 ne = (u32)g_sim.ents.size(); w.pod(ne);
    for (const auto& e : g_sim.ents) writeEntity(w, e);
    u32 nn = (u32)g_sim.nukes.size(); w.pod(nn);
    for (const auto& n : g_sim.nukes) writeNuke(w, n);
    u32 nd = (u32)g_sim.districts.size(); w.pod(nd);
    for (const auto& d : g_sim.districts) writeDistrict(w, d);
    u32 nr = (u32)g_sim.riots.size(); w.pod(nr);
    for (const auto& ri : g_sim.riots) writeRiot(w, ri);
    for (int p = 0; p < MAX_PLAYERS; ++p) w.vpod(g_sim.players[p].explored);

    // Header + atomic file write
    const std::string path = savePath(), tmp = path + ".tmp";
    std::error_code ec;
    std::filesystem::path parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    u64 sz = w.b.size(), sum = fnv1a(w.b.data(), w.b.size());
    bool ok = fwrite(MAGIC, 1, 8, f) == 8;
    ok = ok && fwrite(&SAVE_VERSION, sizeof(SAVE_VERSION), 1, f) == 1;
    ok = ok && fwrite(&sz, sizeof(sz), 1, f) == 1;
    ok = ok && fwrite(&sum, sizeof(sum), 1, f) == 1;
    ok = ok && (w.b.empty() || fwrite(w.b.data(), 1, w.b.size(), f) == w.b.size());
    if (ok) { fflush(f); fsync(fileno(f)); }
    fclose(f);
    if (!ok) { std::remove(tmp.c_str()); return false; }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) { std::remove(tmp.c_str()); return false; }
    return true;
}

bool Game::loadAutosave() {
    const std::string path = savePath();
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char magic[8] = {}; u32 ver = 0; u64 sz = 0, sum = 0;
    bool ok = fread(magic, 1, 8, f) == 8 && std::memcmp(magic, MAGIC, 8) == 0 &&
              fread(&ver, sizeof(ver), 1, f) == 1 && fread(&sz, sizeof(sz), 1, f) == 1 && fread(&sum, sizeof(sum), 1, f) == 1;
    if (!ok || ver != SAVE_VERSION || sz > 512ull * 1024 * 1024) { fclose(f); return false; }
    std::vector<u8> data((size_t)sz);
    if (sz && fread(data.data(), 1, (size_t)sz, f) != sz) { fclose(f); return false; }
    fclose(f);
    if (fnv1a(data.data(), data.size()) != sum) return false;

    Reader r{data.data(), data.size(), 0, true};
    SaveMeta meta{};
    if (!r.pod(meta)) return false;
    // Read all sections into temporaries before touching live state, so a corrupt file never leaves a half-loaded game.
    std::vector<u8> tiles(sizeof(g_map.tiles)), blocked(sizeof(g_map.blocked)), variant(sizeof(g_map.variant)), bridge(sizeof(g_map.bridge)),
        cdeck(sizeof(g_map.cdeck)), wallMark(sizeof(g_map.wallMark)), hazard(sizeof(g_map.hazard)), clearable(sizeof(g_map.clearable));
    std::vector<u8> overgrown;
    if (!r.bytes(tiles.data(), tiles.size()) || !r.bytes(blocked.data(), blocked.size()) || !r.bytes(variant.data(), variant.size()) ||
        !r.bytes(bridge.data(), bridge.size()) || !r.bytes(cdeck.data(), cdeck.size()) || !r.bytes(wallMark.data(), wallMark.size()) ||
        !r.bytes(hazard.data(), hazard.size()) || !r.bytes(clearable.data(), clearable.size()) || !r.vpod(overgrown)) return false;

    Sim rawSim;
    if (!r.pod(rawSim)) return false;
    std::vector<int> freeList, storms; (void)storms;
    std::vector<Projectile> projs; std::vector<FireCell> fires; std::vector<Sim::Storm> stormV; std::vector<Sim::Interceptor> interceptors;
    std::vector<Sim::Fallout> fallouts; std::vector<Sim::TntCharge> tnts; std::vector<Sim::HqMissile> hqMissiles;
    std::vector<Sim::StrikeMark> strikeMarks; std::vector<Sim::StrikeWave> strikeWaves; std::vector<Sim::FleetShip> fleetArrivals;
    std::vector<Sim::FleetMark> fleetMarks;
    if (!r.vpod(freeList) || !r.vpod(projs) || !r.vpod(fires) || !r.vpod(stormV) || !r.vpod(interceptors) || !r.vpod(fallouts) ||
        !r.vpod(tnts) || !r.vpod(hqMissiles) || !r.vpod(strikeMarks) || !r.vpod(strikeWaves) || !r.vpod(fleetArrivals) ||
        !r.vpod(fleetMarks)) return false;
    u32 ne = 0; if (!r.pod(ne) || ne > 200000) return false;
    std::vector<Entity> ents; ents.reserve(ne);
    for (u32 i = 0; i < ne; ++i) { Entity e; if (!readEntity(r, e)) return false; ents.push_back(std::move(e)); }
    u32 nn = 0; if (!r.pod(nn) || nn > 10000) return false;
    std::vector<Sim::Nuke> nukes; nukes.reserve(nn);
    for (u32 i = 0; i < nn; ++i) { Sim::Nuke n; if (!readNuke(r, n)) return false; nukes.push_back(std::move(n)); }
    u32 nd = 0; if (!r.pod(nd) || nd > 1000) return false;
    std::vector<District> districts; districts.reserve(nd);
    for (u32 i = 0; i < nd; ++i) {
        District d; if (!readDistrict(r, d, i < g_map.districts.size() ? g_map.districts[i].name : nullptr)) return false;
        districts.push_back(std::move(d));
    }
    u32 nr = 0; if (!r.pod(nr) || nr > 10000) return false;
    std::vector<Riot> riots; riots.reserve(nr);
    for (u32 i = 0; i < nr; ++i) { Riot ri; if (!readRiot(r, ri)) return false; riots.push_back(std::move(ri)); }
    std::vector<u8> explored[MAX_PLAYERS];
    for (int p = 0; p < MAX_PLAYERS; ++p) if (!r.vpod(explored[p])) return false;
    if (!r.ok || r.off != r.n) return false;

    // Commit map and simulation
    g_map.generate(meta.menu.layout);
    std::memcpy(g_map.tiles, tiles.data(), tiles.size());
    std::memcpy(g_map.blocked, blocked.data(), blocked.size());
    std::memcpy(g_map.variant, variant.data(), variant.size());
    std::memcpy(g_map.bridge, bridge.data(), bridge.size());
    std::memcpy(g_map.cdeck, cdeck.data(), cdeck.size());
    std::memcpy(g_map.wallMark, wallMark.data(), wallMark.size());
    std::memcpy(g_map.hazard, hazard.data(), hazard.size());
    std::memcpy(g_map.clearable, clearable.data(), clearable.size());
    g_map.overgrown = overgrown;
    g_map.cleared.clear();
    g_map.touch();
    g_map.buildRegions();

    Sim fresh;
    std::memcpy((void*)&fresh, (const void*)&rawSim, sizeof(Sim));
    fresh.ents = std::move(ents);
    fresh.freeList = std::move(freeList);
    fresh.projs = std::move(projs);
    fresh.fires = std::move(fires);
    fresh.storms = std::move(stormV);
    fresh.nukes = std::move(nukes);
    fresh.interceptors = std::move(interceptors);
    fresh.fallouts = std::move(fallouts);
    fresh.districts = std::move(districts);
    fresh.riots = std::move(riots);
    fresh.tnts = std::move(tnts);
    fresh.hqMissiles = std::move(hqMissiles);
    fresh.strikeMarks = std::move(strikeMarks);
    fresh.strikeWaves = std::move(strikeWaves);
    fresh.fleetArrivals = std::move(fleetArrivals);
    fresh.fleetMarks = std::move(fleetMarks);
    for (int p = 0; p < MAX_PLAYERS; ++p) fresh.players[p].explored = std::move(explored[p]);
    g_sim = std::move(fresh);
    g_sim.afterLoad();

    // Commit UI / match metadata
    seed = meta.seed; wallTime = meta.wallTime; cam = meta.cam; speed = meta.speed; menu = meta.menu;
    for (int i = 0; i < MAX_PLAYERS; ++i) g_colorSlot[i] = meta.colorSlot[i];
    state = GS_PLAYING; paused = false; menuOpen = false; menuConfirm = -1; scienceOpen = false; atlasOpen = false;
    showHelp = false; dragging = false; midDrag = false; placingType = -1; bulkDrag = false;
    cancelModes();
    selection.clear(); for (auto& gr : groups) gr.clear();
    messages.clear(); pings.clear(); zoneFlashes.clear(); parts.clear(); decals.clear(); plumes.clear(); treads.clear(); treadHead = 0;
    nukeFlash = 0; frameDt = 0; accumulator = 0; sciencePlayed = 0; scienceNextAt = SCIENCE_EVERY;
    lastSite = lastHolder = -1; lastClickEnt = NOREF; hoverButton = -1;
    if (g_gfx.ren) {
        g_gfx.shroudClear.clear();
        if (g_gfx.miniFog) { SDL_DestroyTexture(g_gfx.miniFog); g_gfx.miniFog = nullptr; }
        g_gfx.bakedLayout = menu.layout;
        g_gfx.rebakeTerrain();
    }
    g_ai.init(seed);
    initWeather();
    addMessage("Match resumed from autosave.", rgb(185, 225, 245));
    return true;
}
