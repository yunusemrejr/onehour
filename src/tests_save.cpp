#include "ui.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>

bool saveTest(u64 seed) {
    char path[128]; snprintf(path, sizeof path, "/tmp/onehour_savetest_%d.sav", (int)getpid());
    setenv("ONEHOUR_AUTOSAVE", path, 1);
    auto check = [](bool ok, const char* why) {
        if (!ok) fprintf(stderr, "save: %s\n", why);
        return ok;
    };
    clearAutosave();
    if (!check(!autosaveExists(), "autosave exists before match")) return false;
    g_game.seed = seed;
    g_game.menu = MenuSettings();
    g_game.menu.layout = MAP_LAKESIDE;
    g_game.menu.playerFaction = F_CYBER;
    g_game.menu.enemyFaction[0] = 1;
    g_game.menu.enemyFaction[1] = 3;
    g_game.menu.enemyFaction[2] = 3;
    g_game.startGame();
    if (!check(g_game.state == GS_PLAYING && g_sim.time == 0, "startGame failed")) return false;
    // build some state: capture storm core, concrete bridge, move/time
    Ref core = g_sim.stormCore;
    if (Entity* c = g_sim.get(core)) { c->owner = 0; }
    g_sim.updateStormIsland();
    std::fill(g_sim.players[0].explored.begin(), g_sim.players[0].explored.end(), 1);
    for (int t = 0; t < 180; ++t) { g_sim.step(); if (t % 30 == 0) g_sim.events.clear(); }
    g_sim.players[0].money = 12345;
    g_game.cam = Vec2(321, 654);
    g_game.speed = 2.0f;
    g_game.wallTime = 42.5f;
    u64 rng0 = g_sim.rng.s;
    float time0 = g_sim.time;
    u32 tick0 = g_sim.tick;
    size_t n0 = g_sim.ents.size();
    int owner0 = g_sim.stormOwner;
    int cdeckSum0 = 0; for (int i = 0; i < MAP_W * MAP_H; ++i) cdeckSum0 += g_map.cdeck[i];
    int expSum0 = 0; for (u8 v : g_sim.players[0].explored) expSum0 += v;
    std::string msg0 = g_sim.events.empty() ? "" : g_sim.events.back().msg;
    if (!check(g_game.saveAutosave(), "saveAutosave failed")) return false;
    if (!check(autosaveExists(), "autosave file missing after save")) return false;
    // mutate live state away from the snapshot
    for (int t = 0; t < 240; ++t) { g_sim.step(); if (t % 30 == 0) g_sim.events.clear(); }
    g_sim.players[0].money = 1;
    g_sim.stormOwner = 99;
    g_map.cdeck[0] = 7;
    g_sim.players[0].explored[0] = 0;
    g_game.cam = Vec2(0, 0);
    g_game.state = GS_GAMEOVER;
    if (!check(g_game.loadAutosave(), "loadAutosave failed")) return false;
    if (!check(g_game.state == GS_PLAYING && !g_game.paused && !g_game.menuOpen, "loaded state not playing")) return false;
    if (!check(g_sim.time == time0 && g_sim.tick == tick0, "time/tick not restored")) return false;
    if (!check(g_sim.players[0].money == 12345, "money not restored")) return false;
    if (!check(g_sim.ents.size() == n0, "entity count not restored")) return false;
    if (!check(g_sim.rng.s == rng0, "rng state not restored")) return false;
    if (!check(g_sim.stormOwner == owner0 && g_sim.get(g_sim.stormCore) && g_sim.get(g_sim.stormCore)->owner == 0, "storm state not restored")) return false;
    int cdeckSum1 = 0; for (int i = 0; i < MAP_W * MAP_H; ++i) cdeckSum1 += g_map.cdeck[i];
    int expSum1 = 0; for (u8 v : g_sim.players[0].explored) expSum1 += v;
    if (!check(cdeckSum1 == cdeckSum0 && expSum1 == expSum0, "map/explored not restored")) return false;
    if (!check(g_game.cam.x == 321 && g_game.cam.y == 654 && g_game.speed == 2.0f && g_game.wallTime == 42.5f, "game metadata not restored")) return false;
    // loaded match continues stepping
    for (int t = 0; t < 10; ++t) { g_sim.step(); g_sim.events.clear(); }
    if (!check(g_sim.time > time0, "loaded sim does not step")) return false;
    (void)msg0;
    // corrupt file is rejected without clobbering live state
    float liveTime = g_sim.time;
    FILE* f = fopen(path, "wb");
    if (f) { const char bad[] = "not a save file"; fwrite(bad, 1, sizeof bad, f); fclose(f); }
    if (!check(!g_game.loadAutosave(), "corrupt save accepted")) return false;
    if (!check(g_sim.time == liveTime, "corrupt load clobbered live state")) return false;
    // Forged-header corruption (valid magic, version and FNV-1a checksum) with an oversized inner vector count:
    // must be rejected by the byte-budget guard without OOM/abort and without touching the live match.
    if (!g_game.saveAutosave()) return check(false, "re-save before forged corruption failed");
    FILE* vf = fopen(path, "rb");
    if (!vf) return check(false, "could not reopen autosave");
    std::vector<u8> raw;
    u8 chunk[65536]; size_t nr;
    while ((nr = fread(chunk, 1, sizeof chunk, vf)) > 0) raw.insert(raw.end(), chunk, chunk + nr);
    fclose(vf);
    const u64 hdr = 8 + 4 + 8 + 8;
    struct MetaMirror { u64 seed; float wallTime; Vec2 cam; float speed; MenuSettings menu; int colorSlot[MAX_PLAYERS]; };
    size_t cntOff = (size_t)hdr + sizeof(MetaMirror) + sizeof(g_map.tiles) + sizeof(g_map.blocked) + sizeof(g_map.variant) + sizeof(g_map.bridge)
        + sizeof(g_map.cdeck) + sizeof(g_map.wallMark) + sizeof(g_map.hazard) + sizeof(g_map.clearable);
    if (raw.size() <= cntOff + 4) return check(false, "autosave smaller than expected layout");
    u32 bigCount = 4000000u;
    std::memcpy(raw.data() + cntOff, &bigCount, 4);   // overgrown vpod count: claims 4M bytes, remaining file is smaller
    u64 sum = 1469598103934665603ull;
    for (size_t i = hdr; i < raw.size(); ++i) { sum ^= raw[i]; sum *= 1099511628211ull; }
    std::memcpy(raw.data() + hdr - 8, &sum, 8);
    vf = fopen(path, "wb");
    if (!vf || fwrite(raw.data(), 1, raw.size(), vf) != raw.size()) { if (vf) fclose(vf); return check(false, "could not write forged save"); }
    fclose(vf);
    const float liveTime2 = g_sim.time;
    if (!check(!g_game.loadAutosave(), "forged oversized-vector autosave accepted")) return false;
    if (!check(g_sim.time == liveTime2, "forged load clobbered live time")) return false;
    clearAutosave();
    if (!check(!autosaveExists(), "autosave not cleared")) return false;
    unsetenv("ONEHOUR_AUTOSAVE");
    std::puts("autosave: round-trip map/sim/storm/game state, continue stepping, corruption rejection and clear pass");
    return true;
}
