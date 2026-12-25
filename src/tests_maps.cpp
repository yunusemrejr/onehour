#include "sim.h"
#include "terrain.h"
#include <cstring>
#include <memory>
#include <set>

namespace {
bool check(bool passed, MapLayout layout, const char* reason) {
    if (!passed) fprintf(stderr, "maptest layout %d: %s\n", layout, reason);
    return passed;
}

std::vector<u8> reachableLand(const Map& map, int sx, int sy) {
    std::vector<u8> reached(MAP_W * MAP_H);
    if (!map.passable(sx, sy)) return reached;
    std::vector<int> queue = { sy * MAP_W + sx };
    reached[queue[0]] = 1;
    const int dx[] = { 1, -1, 0, 0 }, dy[] = { 0, 0, 1, -1 };
    for (size_t i = 0; i < queue.size(); i++) for (int d = 0; d < 4; d++) {
        const int x = queue[i] % MAP_W + dx[d], y = queue[i] / MAP_W + dy[d];
        if (map.passable(x, y) && !reached[y * MAP_W + x]) {
            reached[y * MAP_W + x] = 1;
            queue.push_back(y * MAP_W + x);
        }
    }
    return reached;
}

bool checkResources(const Map& map, const Map& classic, const std::vector<u8>& reached) {
    if (!check(map.supplies.size() == classic.supplies.size(), map.layout, "supply count changed")) return false;
    float share[4] = {};
    int bonus = 0;
    for (size_t i = 0; i < map.supplies.size(); i++) {
        const SupplySpot& s = map.supplies[i];
        const SupplySpot& original = classic.supplies[i];
        if (!check(s.tx == original.tx && s.ty == original.ty, map.layout, "a supply pile moved")) return false;
        bool mainland = mainIslandInland(s.tx, s.ty) > 0;
        if (!check(s.amount >= original.amount && ((mainland && original.amount <= 34000) || s.amount == original.amount),
                   map.layout, "starting or island stock changed")) return false;
        bonus += s.amount - original.amount;
        if (!mainland) continue;
        bool access = false;
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++)
            access |= reached[(s.ty + dy) * MAP_W + s.tx + dx] != 0;
        if (!check(access, map.layout, "a mainland pile cannot be reached")) {
            fprintf(stderr, "supply at %d,%d has %d credits\n", s.tx, s.ty, s.amount);
            return false;
        }

        float distance[4];
        for (int p = 0; p < 4; p++) distance[p] = std::hypot((float)(s.tx - map.starts[p].tx), (float)(s.ty - map.starts[p].ty));
        float best = *std::min_element(distance, distance + 4);
        int closest = 0;
        for (float d : distance) closest += d < best + 2.5f;
        for (int p = 0; p < 4; p++) if (distance[p] < best + 2.5f) share[p] += s.amount / (float)closest;
    }
    for (int p = 1; p < 4; p++)
        if (!check(std::abs(share[p] - share[0]) < 1.0f, map.layout, "nearest mainland supply credits differ by corner")) return false;
    if (!check(bonus > 0, map.layout, "no shared depot rewards changed")) return false;
    printf("maptest layout %d: +%d mainland supply credits, nearest share %.0f per corner\n", map.layout, bonus, share[0]);
    return true;
}

bool checkSettlementSites(const Map& map, const Map& classic) {
    if (!check(map.landmarks.size() == classic.landmarks.size() && map.relics.size() == classic.relics.size(),
               map.layout, "a landmark or relic structure is missing")) return false;
    for (size_t i = 0; i < map.relics.size(); i++) {
        const RelicSpot& a = map.relics[i], &b = classic.relics[i];
        if (!check(a.tx == b.tx && a.ty == b.ty && a.type == b.type && a.secret == b.secret,
                   map.layout, "a relic site or its secrecy changed")) return false;
    }
    if (!check(map.districts.size() == classic.districts.size(), map.layout, "a town is missing")) return false;
    for (size_t i = 0; i < map.districts.size(); i++) {
        const DistrictSpot& a = map.districts[i], &b = classic.districts[i];
        if (!check(std::strcmp(a.name, b.name) == 0 && a.blocks.size() == b.blocks.size(),
                   map.layout, "a town lost buildings")) return false;
    }
    return true;
}

bool checkNewRoads(const Map& map, size_t firstRoad) {
    if (!check(map.roads.size() == firstRoad + 4, map.layout, "expected four connecting roads")) return false;
    for (size_t k = firstRoad; k < map.roads.size(); k++) {
        const RoadSeg& r = map.roads[k];
        // Three samples per tile detect a gap anywhere along the centreline,
        // including after the landmark layout reserves building footprints.
        int steps = (int)std::hypot(r.x1 - r.x0, r.y1 - r.y0) * 3;
        for (int j = 0; j <= steps; j++) {
            float t = j / (float)steps;
            int x = (int)lerpf(r.x0, r.x1, t), y = (int)lerpf(r.y0, r.y1, t);
            if (!check(map.tile(x, y) == T_ROAD && map.passable(x, y), map.layout, "a new road has a gap")) return false;
        }
    }
    return true;
}
}

bool mapLayoutsTest() {
    // Use independent map instances, as the lobby does. Switching layouts
    // must invalidate pathfinding data and regenerate the same terrain.
    auto classic = std::make_unique<Map>(), map = std::make_unique<Map>();
    classic->generate();
    const int hqW = std::max(BUILDS[B_C_HQ].w, BUILDS[B_K_HQ].w);
    const int hqH = std::max(BUILDS[B_C_HQ].h, BUILDS[B_K_HQ].h);
    for (MapLayout layout : { MAP_CROSSROADS, MAP_TIMBERLINE }) {
        map->generate(layout);
        if (!check(map->layout == layout && map->starts.size() == 4, layout, "wrong layout or start count")) return false;
        if (!check(std::memcmp(map->waterComp, classic->waterComp, sizeof(map->waterComp)) == 0 &&
                   std::memcmp(map->bridge, classic->bridge, sizeof(map->bridge)) == 0 &&
                   map->lakeComp == map->oceanComp, layout, "canal, coast or bridge network changed")) return false;
        if (!checkSettlementSites(*map, *classic)) return false;

        std::vector<u8> terrain(map->tiles, map->tiles + MAP_W * MAP_H);
        std::vector<u8> blocked(map->blocked, map->blocked + MAP_W * MAP_H);
        map->generate(MAP_LAKESIDE);
        if (!check(std::memcmp(map->tiles, classic->tiles, sizeof(map->tiles)) == 0, layout, "Lakeside changed after switching back")) return false;
        map->generate(layout);
        if (!check(std::equal(terrain.begin(), terrain.end(), map->tiles) &&
                   std::equal(blocked.begin(), blocked.end(), map->blocked), layout, "terrain or occupancy was not deterministic")) return false;
        if (layout == MAP_CROSSROADS && !checkNewRoads(*map, classic->roads.size())) return false;
        if (layout == MAP_TIMBERLINE) {
            auto trees = [](const Map& m) { return std::count(m.tiles, m.tiles + MAP_W * MAP_H, T_TREE); };
            if (!check(trees(*map) > trees(*classic) * 1.5, layout, "forest density barely changed")) return false;
        }

        for (int p = 0; p < 4; p++) {
            const StartSpot& s = map->starts[p], &b = classic->starts[p];
            if (!check(s.tx == b.tx && s.ty == b.ty, layout, "an HQ moved")) return false;
            for (int y = s.ty - hqH / 2; y < s.ty - hqH / 2 + hqH; y++)
                for (int x = s.tx - hqW / 2; x < s.tx - hqW / 2 + hqW; x++)
                    if (!check(map->passable(x, y), layout, "an HQ footprint is obstructed")) return false;
            map->setStructure(s.tx - hqW / 2, s.ty - hqH / 2, hqW, hqH, true);
        }
        const StartSpot& start = map->starts[0];
        const int staging = hqH / 2 + 2;
        std::vector<u8> reached = reachableLand(*map, start.tx, start.ty + staging);
        if (!checkResources(*map, *classic, reached)) return false;
        for (const StartSpot& s : map->starts)
            if (!check(reached[(s.ty + staging) * MAP_W + s.tx], layout, "starting bases lost their land connection")) return false;
        for (const BridgeSpot& bridge : map->bridgeSpots) {
            const int x = bridge.tx + BRIDGE_W / 2, y = bridge.ty + BRIDGE_L / 2;
            if (!check(map->navTile(x, y) && reached[y * MAP_W + x], layout, "a bridge lost its land or naval access")) return false;
        }
        for (int p = 0; p < 4; p++) for (int q = p + 1; q < 4; q++) {
            const StartSpot& a = map->starts[p], &b = map->starts[q];
            std::vector<Vec2> path;
            if (!check(map->findPath(tileCenter(a.tx, a.ty + staging), tileCenter(b.tx, b.ty + staging), path)
                       && !path.empty(), layout, "a path search between starting bases failed")) return false;
            for (Vec2 node : path)
                if (!check(map->passable(tileOf(node.x), tileOf(node.y)), layout, "a path crosses an obstacle")) return false;
        }
    }
    // Exercise the same generator through real match initialization. A chosen
    // home must never duplicate another seat or lose a starting base.
    Faction fac[] = {F_CYBER, F_CLANKER, F_CYBER, F_CLANKER};
    bool ai[] = {false, true, true, true};
    int diff[] = {1, 1, 1, 1}, teams[] = {0, 1, 2, 3};
    for (int mode = 0; mode < MAP_LAYOUT_COUNT; ++mode) {
        auto layout = MapLayout(mode);
        for (int home = 0; home < 4; ++home) {
            g_sim.init(4, fac, ai, diff, teams, 2097, layout, home);
            int occupied = 0;
            for (int p = 0; p < 4; ++p) {
                occupied |= 1 << g_sim.players[p].startIdx;
                if (!check(g_sim.countRole(p, BR_HQ, true) == 1, layout, "failed to found a base")) return false;
            }
            if (!check(g_map.layout == layout && occupied == 15 && g_sim.players[0].startIdx == home,
                       layout, "incorrect skirmish deployment")) return false;
        }
    }
    Player& owner = g_sim.players[0];
    Ref hq;
    for (auto& e : g_sim.ents) if (e.alive && e.owner == 0 && Sim::isHq(e)) hq = g_sim.refOf(e);
    int money = owner.money;
    if (!check(g_sim.cmdTrain(hq, U_C_DOZER) && g_sim.cmdTrain(hq, U_C_DOZER), g_map.layout, "cannot queue builders")) return false;
    g_sim.cmdCancelTrain(hq, 1);
    if (!check(owner.spentOn[U_C_DOZER] == UNITS[U_C_DOZER].cost && owner.money == money-UNITS[U_C_DOZER].cost,
               g_map.layout, "cancellation changed past spending")) return false;
    g_sim.destroy(*g_sim.get(hq), false);
    if (!check(owner.money == money && owner.spentOn[U_C_DOZER] == 0, g_map.layout, "unbuilt order counted after refund")) return false;
    puts("maptest: distinct layouts, deterministic regeneration, balanced reachable supplies, four starting bases and eight standing bridges");
    return true;
}

// The decorated world bake is cosmetic only: it must leave every gameplay field of the map untouched, repeat bit for bit, and actually
// carry the newer colour detail (sunflowers, blossom shrubs, meadow washes) instead of silently painting none.
bool visualDetailTest() {
    struct Fingerprint { u64 hash; size_t pixels; size_t gold; size_t blush; size_t teal; size_t landmarks; int counts[6]; };
    auto bake = [](MapLayout layout, bool check) -> Fingerprint {
        g_map.generate(layout);
        std::vector<u8> tiles(g_map.tiles, g_map.tiles + MAP_W * MAP_H);
        std::vector<u8> blocked(g_map.blocked, g_map.blocked + MAP_W * MAP_H);
        std::vector<u8> bridge(g_map.bridge, g_map.bridge + MAP_W * MAP_H);
        std::vector<int> clearable(g_map.clearable, g_map.clearable + MAP_W * MAP_H);
        std::vector<StartSpot> starts = g_map.starts;
        std::vector<SupplySpot> supplies = g_map.supplies;
        Fingerprint fp{ 1469598103934665603ull, 0, 0, 0, 0, 0, {} };
        std::vector<u8> half(MAP_W * MAP_H, 0);
        terrainBake(half, [&](const Canvas& band, int) {
            for (u32 v : band.px) {
                fp.hash ^= v; fp.hash *= 1099511628211ull; fp.pixels++;
                Color c = Canvas::unpack(v);
                if (c.r > 215 && c.g > 150 && c.b < 90) fp.gold++;                       // sunflower petals and straw washes
                if (c.r > 205 && c.g < 155 && c.b > 125) fp.blush++;                    // heather haze and blossom
                if (c.r < 95 && c.g > 100 && c.b > 105) fp.teal++;                      // bloomed vehicle teal and sea current
            }
        });
        int counts[6] = {};
        terrainDetailCounts(counts);
        if (check) {
            check = check && std::equal(tiles.begin(), tiles.end(), g_map.tiles) && std::equal(blocked.begin(), blocked.end(), g_map.blocked) &&
                    std::equal(bridge.begin(), bridge.end(), g_map.bridge) && std::equal(clearable.begin(), clearable.end(), g_map.clearable) &&
                    g_map.starts.size() == starts.size() && std::equal(starts.begin(), starts.end(), g_map.starts.begin(), [](const StartSpot& a, const StartSpot& b) { return a.tx == b.tx && a.ty == b.ty; }) &&
                    g_map.supplies.size() == supplies.size() && std::equal(supplies.begin(), supplies.end(), g_map.supplies.begin(), [](const SupplySpot& a, const SupplySpot& b) { return a.tx == b.tx && a.ty == b.ty && a.amount == b.amount; });
            if (!check) { fprintf(stderr, "visualdetailtest layout %d: terrain bake altered map state\n", (int)layout); exit(1); }
        }
        fp.landmarks = 0;
        for (int i = 0; i < 6; i++) { fp.landmarks += (size_t)counts[i]; fp.counts[i] = counts[i]; }
        return fp;
    };
    bool ok = true;
    const size_t world = (size_t)WORLD_W * WORLD_H;
    for (MapLayout layout : { MAP_LAKESIDE, MAP_CROSSROADS, MAP_TIMBERLINE }) {
        Fingerprint a = bake(layout, true);
        if (!check(a.pixels == world, layout, "bake did not emit the whole world")) return false;
        if (!check(a.gold > 1500 && a.blush > 1500, layout, "meadow colour washes are missing from the baked world")) return false;
        // Each of the six newer landmark kinds must actually be placed by every layout's bake.
        for (int k = 0; k < 6; k++) if (!check(a.counts[k] > 0, layout, "a new landmark kind was not placed by the bake")) return false;
        if (!check(a.landmarks >= 20, layout, "too few new landmarks placed")) return false;
        printf("visualdetailtest layout %d: %zu px, gold %zu, pink %zu, landmarks %zu (sunflower %d, bush %d, apiary %d, scarecrow %d, container %d, well %d), hash %016llx\n",
               (int)layout, a.pixels, a.gold, a.blush, a.landmarks, a.counts[0], a.counts[1], a.counts[2], a.counts[3], a.counts[4], a.counts[5], (unsigned long long)a.hash);
        Fingerprint b = bake(layout, false);
        if (!check(a.hash == b.hash && a.gold == b.gold && a.blush == b.blush && a.landmarks == b.landmarks, layout, "terrain bake is not deterministic")) return false;
    }
    puts("visualdetailtest: terrain bake is deterministic, cosmetic-only, and carries the new meadow and prop colour detail");
    return ok;
}
