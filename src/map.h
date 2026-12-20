// One Hour - the single map: terrain, occupancy, pathfinding
#pragma once
#include "common.h"
#include "data.h"

enum Tile : u8 { T_GRASS = 0, T_GRASS2, T_DIRT, T_SAND, T_ROAD, T_WATER, T_ROCK, T_TREE, T_COUNT };

enum MapLayout { MAP_LAKESIDE = 0, MAP_CROSSROADS, MAP_TIMBERLINE, MAP_LAYOUT_COUNT };

// What a ground unit's route may cross: PM_WALK open ground only; PM_SWIM an infiltrator's, which also paddles over open water; PM_CLIMB the Phantom Jeep's, which
// drives over everything (rock, trees, ridges, water) except Bastion Walls and the footprints of structures that are not wall segments (Map::climbPassable)
enum PathMode : u8 { PM_WALK = 0, PM_SWIM, PM_CLIMB };
enum WallMark : u8 { WM_NONE = 0, WM_WALL, WM_BASTION };   // what kind of wall segment stands on a tile (Map::wallMark)

struct StartSpot { int tx, ty; };
struct SupplySpot { int tx, ty; int amount; };
// Places on the map where the old civilian strongholds stand. kind: 0 castle, 1 civilian bunker, 2 watchtower, 3 cottage, 4 workshop,
// 5 Mountain Fortress (set into a ridge), 6 Island Nuke Launcher (one on each lake island) (see Sim::spawnMapLandmarks).
// They are filled in by generate() in four rotated copies, so every corner of the map gets the same set.
struct LandmarkSpot { int tx, ty; int kind; };
// A structure of an abandoned relic base, placed by the generator (BuildTypeId, top-left tile); secret: hidden on a secret island
struct RelicSpot { int type, tx, ty; bool secret; };
// A bridge over the canal (top-left tile of its BRIDGE_W x BRIDGE_L deck, which runs north-south)
struct BridgeSpot { int tx, ty; };
struct RoadSeg { float x0, y0, x1, y1, halfW; };
// The towns and cities round the lake (see DISTRICT_* in data.h and Sim::districts): a cluster of civic blocks (CivicKind, top-left tile) with a
// paved street round every block. 'city' areas use the glass-and-steel (Cyber) civic designs, the others the old brick (Clanker) ones.
struct DistrictBlock { int kind, tx, ty; };
struct DistrictSpot { const char* name; bool city; float cx, cy; std::vector<DistrictBlock> blocks; };   // tile units; kept so the baked terrain can paint centre lines

// The two jungle islands out at sea (Map::seaIslands[0] east, [1] west): squarish ovals RX x RY tiles round (SEA_ISLE_X and its mirror, the map's middle
// row), set midway between the main island's coast and the map's edge, so open water lies on both sides of them. Each holds an abandoned relic base.
static const float SEA_ISLE_X = (ISLE_X0 + ISLE_W + MAP_W) * 0.5f, SEA_ISLE_RX = 18.0f, SEA_ISLE_RY = 60.0f;
static const float SEA_ISLE_XW = MAP_W - SEA_ISLE_X;   // the west island's centre
// The two secret islands (seaIslands[2] north, [3] south): small jungle islands on the main island's north-south axis, each hiding a Sentinel Bunker and a
// Hydra Silo under the canopy (secret: nobody sees them until a unit of theirs has come close, see Entity.secret)
static const float SECRET_ISLE_Y = (ISLE_X0 - 4) * 0.5f + 1.0f, SECRET_ISLE_RX = 12.0f, SECRET_ISLE_RY = 10.0f;
// A basalt island beyond the north-west shipping lanes.  It is kept apart from
// the four historic islands and has room for a full forward base.
static constexpr float STORM_ISLE_X = 33.0f, STORM_ISLE_Y = 33.0f;
static constexpr float STORM_ISLE_RX = 23.0f, STORM_ISLE_RY = 22.0f;
// Fixed tile positions of the Storm Core and its four production bases (top-left of each footprint).
static constexpr int STORM_CORE_TX = 32, STORM_CORE_TY = 32;
static constexpr int STORM_BARRACKS_TX = 21, STORM_BARRACKS_TY = 32;
static constexpr int STORM_FACTORY_TX = 40, STORM_FACTORY_TY = 32;
static constexpr int STORM_AIRBASE_TX = 31, STORM_AIRBASE_TY = 20;
static constexpr int STORM_HARBOR_TX = 31, STORM_HARBOR_TY = 49;
float stormIslandInland(int x, int y);
// The canal: ten tiles of water (rows CANAL_Y0..CANAL_Y1) from each coast to the lake; at each mouth it splits round a delta island
static const int CANAL_Y0 = MAP_H / 2 - 5, CANAL_Y1 = MAP_H / 2 + 4;
float mainIslandInland(int x, int y);   // tiles inland from the main island's coast (<= 0: the sea)
float seaIslandInland(int x, int y);    // ... from the coast of the nearer of the two jungle islands (east or west)

struct Map {
    u8 tiles[MAP_W * MAP_H];
    u8 blocked[MAP_W * MAP_H];      // bit0 terrain, bit1 structure, bit2 resource pile
    u8 variant[MAP_W * MAP_H];      // visual variation
    u8 bridge[MAP_W * MAP_H];       // road laid over a river (drawn as a timber deck)
    u8 cdeck[MAP_W * MAP_H];        // footprints reserved by player-built concrete bridge sections (0 = none)
    u16 waterComp[MAP_W * MAP_H];   // connected body of water a water tile belongs to (0 = not water), see waterSize
    u8 wallMark[MAP_W * MAP_H];     // WallMark: which tiles hold an ordinary wall segment (a Phantom Jeep drives over) or a Bastion Wall (it cannot); set with setStructure
    u8 hazard[MAP_W * MAP_H];       // extra ground path cost in quarter tiles per step: tiles next to a forest fire (written by Sim::updateFire)
    u8 clearable[MAP_W * MAP_H];    // vegetation a structure may be built over (it is cleared away): 1 a tree, 2 a small rock outcrop (not a ridge)
    std::vector<int> cleared;       // terrain edits since the last repaint: tile | kind << 24 (1 footprint, 2 quarried rock, 3 burnt tree), groups closed by -1
    std::vector<int> waterSize;     // tiles of each body of water, indexed by waterComp (the central lake is by far the biggest)
    int lakeComp = 0;               // waterComp id of the central lake on the main island
    std::vector<StartSpot> starts;   // 4 corner start positions (HQ center tile)
    std::vector<SupplySpot> supplies;
    std::vector<LandmarkSpot> landmarks;   // neutral civilian castles / bunkers / watchtowers, 4 rotated copies of each kind, the ridge fortresses and island launchers
    std::vector<DistrictSpot> districts;   // the civilian areas round the lake (four: either side of the north and south shore piles)
    std::vector<RelicSpot> relics;         // the abandoned relic bases' structures (the two deltas, the two jungle islands, the two secret islands)
    std::vector<BridgeSpot> bridgeSpots;   // the canal's bridges (the deck tiles are water: Map::bridge marks them, and they are passable while the bridge stands)
    struct Island { float cx, cy, r; };    // the lake's islands (tile units): [0] the big one in the middle, [1] the small one off the east shore
    std::vector<Island> islands;
    struct SeaIsland { float cx, cy, rx, ry; };   // out in the ocean: [0] the second island, then the islets (tile units)
    std::vector<SeaIsland> seaIslands;
    std::vector<LandmarkSpot> isletPrizes;   // where the map generator means to stand a prize on a cay (tile, kind): turned into landmarks once the ground is settled
    int oceanComp = 0;              // waterComp id of the ocean round the islands (the largest body of water)
    std::vector<RoadSeg> roads;
    // Interior water (water with water on all four sides), pre-grouped for the animated overlays. The lake and the rivers get caustics everywhere:
    // origins of aligned 4x4 all-interior blocks (one 128 px draw each) and every interior tile no block covers. Filled by generate().
    std::vector<int> waterBlocks;
    std::vector<int> waterTiles;
    // The whole ocean, shore to open sea, gets one slow swell (caustics there would read as a repeating grid): aligned 8x8 blocks (seaBlocks),
    // 4x4 blocks (seaQuads) and single tiles (seaTiles), so it covers every interior tile with no seam between "near shore" and "open sea";
    // its shallows (seaShallow: shoreDist <= SEA_CAUSTIC_REACH) also get caustics tile by tile, fading out as the bottom drops away.
    // shoreDist: tiles from the nearest land (chamfered, capped at 255).
    std::vector<int> seaBlocks, seaQuads, seaTiles, seaShallow;
    static constexpr int SEA_CAUSTIC_REACH = 6;
    std::vector<u8> shoreDist;
    std::vector<u8> waterDist;      // land tiles: tiles to the nearest water of any kind (chamfered, capped at 255; 0 on water)
    std::vector<u8> fresh;          // per tile: inside the main island's coast (its water is the lake's or the canal's: fresh water, caustics, reeds, lily pads)
    std::vector<u8> overgrown;      // per tile: ground the jungle has taken back (the relic bases, the jungle islands): a mossy, leaf-strewn floor, thick undergrowth
    bool overgrownAt(int x, int y) const { return inMap(x, y) && !overgrown.empty() && overgrown[(size_t)y * MAP_W + x]; }
    bool freshWater(int x, int y) const { return inMap(x, y) && tiles[y * MAP_W + x] == T_WATER && !fresh.empty() && fresh[(size_t)y * MAP_W + x]; }

    MapLayout layout = MAP_LAKESIDE;
    void generate(MapLayout requested = MAP_LAKESIDE);
    u8 tile(int x, int y) const { return tiles[y * MAP_W + x]; }
    bool passable(int x, int y) const { return inMap(x, y) && blocked[y * MAP_W + x] == 0; }
    // The Phantom Jeep's ground: every tile of the map but those of Bastion Walls and of structures that are not ordinary wall segments (a resource pile is no obstacle)
    bool climbPassable(int x, int y) const { return inMap(x, y) && ((blocked[y * MAP_W + x] & 2) == 0 || wallMark[y * MAP_W + x] == WM_WALL); }
    bool passableFor(PathMode m, int x, int y) const { return m == PM_CLIMB ? climbPassable(x, y) : (m == PM_SWIM ? swimPassable(x, y) : passable(x, y)); }
    // step cost of a tile for the Phantom's search: open 1, water 1.1, rock and trees 1.3, an ordinary wall tile 1.5 (a road keeps its 0.8)
    float climbCost(int x, int y) const {
        const int i = y * MAP_W + x;
        if (wallMark[i] == WM_WALL) return 1.5f;
        const u8 t = tiles[i];
        return t == T_WATER ? 1.1f : (t == T_ROCK || t == T_TREE) ? 1.3f : moveCost(x, y);
    }
    bool terrainPassable(int x, int y) const { return inMap(x, y) && (blocked[y * MAP_W + x] & 1) == 0; }
    // Trees, bushes and small rocks never stop a structure: they are cleared away when it is placed (clearForStructure). Water, ridges, other
    // structures, supply piles and bridge decks do.
    bool buildable(int x, int y) const {
        if (!inMap(x, y)) return false;
        int i = y * MAP_W + x;
        u8 t = tiles[i];
        if (bridge[i] != 0 || cdeck[i] != 0 || (blocked[i] & ~1) != 0 || t == T_WATER) return false;   // (nothing is built on a bridge deck: it would plug the crossing)
        if (t == T_TREE || t == T_ROCK) return clearable[i] != 0;
        return blocked[i] == 0;
    }
    bool vegetation(int x, int y) const { return inMap(x, y) && clearable[y * MAP_W + x] != 0 && (tiles[y * MAP_W + x] == T_TREE || tiles[y * MAP_W + x] == T_ROCK); }   // would be cleared by a structure
    void clearForStructure(int x, int y, int w, int h);   // trees / small rocks under a new structure's footprint turn into open ground
    void burnTree(int x, int y);                           // open ground, logged separately for the renderer
    // Waymaker ground: any land tile away from the map's border cliffs with no water, bridge deck, structure or supply pile on it. Trees, rock and
    // the ridges are all fair game: clearWay turns the whole footprint into a graded earth track (walkable, buildable) and logs it for the renderer.
    bool wayTile(int x, int y) const {
        if (x < 1 || y < 1 || x > MAP_W - 2 || y > MAP_H - 2) return false;
        int i = y * MAP_W + x;
        return tiles[i] != T_WATER && bridge[i] == 0 && (blocked[i] & ~1) == 0;
    }
    int clearWay(int x, int y, int w, int h);   // returns how many tiles were blocked before
    bool clearWayTile(int x, int y);           // one tile of it (true if it was blocked); end the footprint with clearWayDone()
    void clearWayDone() { if (cleared.size() < 200000) cleared.push_back(-1); }
    // Would a w x h structure at (x, y) cut the ground around it in two (a corridor between rock and water, a gap between two other structures)? Counts the
    // 4-connected regions of free ground in the window of a few tiles round the footprint before and after: more of them after means it would plug something.
    bool wouldPlug(int x, int y, int w, int h, bool strict = false) const;   // strict: sealing off even a small nook counts (the commander's walls: a unit may stand in it)
    void setStructure(int x, int y, int w, int h, bool on, WallMark wall = WM_NONE);   // wall: what kind of wall segment it is (cleared again with on = false)
    void setResource(int x, int y, bool on);
    // Connected ground: every passable tile carries the id of the 4-connected region it belongs to (0 = blocked). A* moves diagonally only between two
    // open orthogonal neighbours, so these are exactly the places a ground route can reach from each other. A search for a spot in another region is
    // bound to fail after flooding everything it can reach (most failed searches in a battle: units re-planning toward a target behind walls), so
    // findPath goes straight for the closest point of its own region instead. Rebuilt lazily after the map's own setters change 'blocked';
    // code that writes 'blocked' directly (tests) must call touch().
    mutable std::vector<u16> region;
    mutable std::vector<int> regionBox;
    mutable std::vector<u16> swimRegion;  // the same for an infiltrator, who may also cross open water: 4-connected over swimPassable tiles (0 = neither)
    mutable bool swimDirty = true;        // (built lazily by buildSwimRegions, after the ground regions)
    void buildSwimRegions() const;
    mutable std::vector<u8> moveMask;    // per free tile, bit d: the ground search may step in direction d (Map's DX/DY order; diagonals need both sides open), built with the regions  // per region id: x0, y0, x1, y1 of its tiles (closestInRegion starts at the first ring that can reach it)
    mutable std::vector<u8> clearance;   // per tile: free 8-neighbours blocked (0-8); used to keep ground routes off walls and corner traps
    mutable bool regionDirty = true;
    // Navigation diagnostics (reset by the tests; cheap counters in the hot path).
    mutable u64 pathSearches = 0, pathExpanded = 0, pathWaypoints = 0, pathCostlySteps = 0;
    void resetPathStats() const { pathSearches = pathExpanded = pathWaypoints = pathCostlySteps = 0; }
    mutable u32 cacheGen = 0;           // generation of closestInRegion's memo (0 after a rebuild: it starts afresh)
    void touch() { regionDirty = true; navGen++; navAllDirty = true; navStaticGen = nextStaticGeneration(); }
    bool sameGround(Vec2 a, Vec2 b) const {   // a ground route can get from a to b (both on free ground of one region)
        if (regionDirty) buildRegions();
        int ia = clampi(tileOf(a.y), 0, MAP_H - 1) * MAP_W + clampi(tileOf(a.x), 0, MAP_W - 1), ib = clampi(tileOf(b.y), 0, MAP_H - 1) * MAP_W + clampi(tileOf(b.x), 0, MAP_W - 1);
        return region[ia] != 0 && region[ia] == region[ib];
    }
    void buildRegions() const;
    bool closestInRegion(u16 rg, int gx, int gy, int& bx, int& by) const;   // the tile of region rg nearest to (gx, gy) (octile distance)
    float moveCost(int x, int y) const { const int i = y * MAP_W + x; return (tiles[i] == T_ROAD ? 0.8f : 1.0f) + 0.25f * hazard[i]; }

    // Pathfinding: fills out with tile centers (excluding start tile), returns false if unreachable.
    // If the goal is blocked, the nearest reachable tile is used.
    // swim: an infiltrator may also cross open water (see swimTile); it costs more than walking, so land is still preferred where it goes.
    bool findPath(Vec2 from, Vec2 to, std::vector<Vec2>& out, int maxNodes = MAP_W * MAP_H, PathMode mode = PM_WALK) const;
    // Path to the nearest reachable tile beside a w x h footprint at (x, y) (any of its sides, by real path length): dozers and spies walk up to
    // the face of a structure that is on their side instead of a fixed doorstep that may be round the back. False if no side can be reached.
    bool findPathToRect(Vec2 from, int x, int y, int w, int h, std::vector<Vec2>& out, int maxNodes = MAP_W * MAP_H, PathMode mode = PM_WALK) const;
    bool lineClear(Vec2 a, Vec2 b, PathMode mode = PM_WALK) const;   // straight ground line free of blocked tiles (swim: water is free too; climb: see climbPassable)
    void pullString(Vec2 from, const std::vector<Vec2>& tiles, std::vector<Vec2>& out, PathMode mode = PM_WALK) const;   // a tile route into straight-line waypoints
    // Water an infiltrator can swim through: any water tile (lake, river, pond) with nothing standing in it
    bool swimTile(int x, int y) const { return inMap(x, y) && tiles[y * MAP_W + x] == T_WATER && (blocked[y * MAP_W + x] & ~1) == 0; }
    bool swimPassable(int x, int y) const { return passable(x, y) || swimTile(x, y); }
    Vec2 nearestFree(Vec2 p, int maxR = 6, PathMode mode = PM_WALK) const;

    // ---- the lake: ships sail on water only. A tile is sailable if it is water with no structure on it (bridges are road, so they close a
    // river to ships); a tile is "open" if it and its four neighbours are sailable, which leaves room for a hull between the shores.
    bool navTile(int x, int y) const { return inMap(x, y) && tiles[y * MAP_W + x] == T_WATER && (blocked[y * MAP_W + x] & ~1) == 0; }
    bool navOpen(int x, int y) const { return navTile(x, y) && navTile(x + 1, y) && navTile(x - 1, y) && navTile(x, y + 1) && navTile(x, y - 1); }
    // the lake or the ocean (the two seas ships sail), not a pond or a stretch of river cut off by a bridge
    bool seaComp(int c) const { return c != 0 && (c == lakeComp || c == oceanComp) && waterSize[c] >= NAVAL_WATER_MIN; }
    bool bigWater(int x, int y) const { return inMap(x, y) && seaComp(waterComp[y * MAP_W + x]); }
    // centre of the nearest open water tile (p itself when it already is one); bigOnly: on the lake or the ocean, not in a pond or a cut-off river;
    // comp: only in that body of water; OPEN_SEA: the salt sea only, not the lake or the canal inside the main island's coast (the canal makes them
    // one body of water, but a fleet called in from the horizon stays out on the sea)
    static const int OPEN_SEA = -1;
    bool openSea(int x, int y) const { return inMap(x, y) && waterComp[y * MAP_W + x] == oceanComp && !(!fresh.empty() && fresh[(size_t)y * MAP_W + x]); }
    bool openSeaAt(Vec2 p) const { return openSea(tileOf(p.x), tileOf(p.y)); }
    Vec2 nearestWater(Vec2 p, int maxR = 12, bool bigOnly = false, int comp = 0) const;
    std::vector<u16> landComp;      // per tile: the landmass it belongs to (0 = water); built with the map
    // the landmass at p, or the one within 'r' tiles of it (a structure on the shore, a ship lying off it); 0 if there is none
    int landNear(Vec2 p, int r = 0) const {
        int tx = clampi(tileOf(p.x), 0, MAP_W - 1), ty = clampi(tileOf(p.y), 0, MAP_H - 1);
        if (landComp.empty()) return 0;
        for (int k = 0; k <= r; k++) for (int dy = -k; dy <= k; dy++) for (int dx = -k; dx <= k; dx++) {
            if (std::max(std::abs(dx), std::abs(dy)) != k || !inMap(tx + dx, ty + dy)) continue;
            int c = landComp[(ty + dy) * MAP_W + tx + dx];
            if (c) return c;
        }
        return 0;
    }
    int compAt(Vec2 p) const { int tx = clampi(tileOf(p.x), 0, MAP_W - 1), ty = clampi(tileOf(p.y), 0, MAP_H - 1); return waterComp[ty * MAP_W + tx]; }
    // like findPath for ships; the goal is moved to the nearest open water of the body the ship is on (the ocean's routes round the islands are long)
    bool findNavalPath(Vec2 from, Vec2 to, std::vector<Vec2>& out, int maxNodes = 40000) const;
    bool navLineClear(Vec2 a, Vec2 b) const;                                     // straight line over open water
    // Per-tile answers to the tests above, kept so the naval search does not redo them for every tile it looks at. NF_WET is navTile, NF_OPEN is
    // navOpen, NF_SHORE marks a tile with land or a structure among its eight neighbours (the search charges it extra). navLabel numbers the stretches
    // of open water a hull can sail between (0 = not open), built only when a long search asks for them. Rebuilt on the first naval search after
    // navGen moves; navGen moves wherever navTile can change: generate, touch, setStructure and setResource.
    static constexpr u8 NF_WET = 1, NF_OPEN = 2, NF_SHORE = 4;
    mutable u8 navFlag[MAP_W * MAP_H];
    mutable u32 navLabel[MAP_W * MAP_H];
    mutable u32 navGen = 1, navFlagGen = 0, navLabelGen = 0;
    // the box of tiles whose navTile may have changed since the flags were last built (all of the map after generate or touch())
    mutable bool navAllDirty = true;
    mutable int navBx0 = MAP_W, navBy0 = MAP_H, navBx1 = -1, navBy1 = -1;
    void noteNavChange(int x0, int y0, int x1, int y1) { navGen++; navBx0 = std::min(navBx0, x0); navBy0 = std::min(navBy0, y0); navBx1 = std::max(navBx1, x1); navBy1 = std::max(navBy1, y1); }
    bool buildNavFlags() const;     // (true when a flag changed: the stretches must be labelled again)
    static u64 nextStaticGeneration();
    u64 navStaticGen = nextStaticGeneration();   // process-wide revision of static terrain for the shared landmark tables
    void buildNavLabels() const;
    u8 navFlagAt(int x, int y) const { return inMap(x, y) ? navFlag[y * MAP_W + x] : 0; }
};

extern Map g_map;
