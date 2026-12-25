// One Hour - baked world terrain: the whole map painted once into a single texture at startup
#pragma once
#include "gfx.h"
#include <functional>

// Paints the WORLD_W x WORLD_H ground: noise-shaded grass, dirt, sand and asphalt blended along organic borders, a height field that lights
// the cliffs and casts soft shadows from rocks and trees, lakes with depth, foam and wet sand, painted roads, individual trees, boulders and clutter.
// The world is never held whole: it is painted in bands of TERRAIN_BAND rows, top to bottom, and each finished band (WORLD_W wide, 32-bit
// Canvas::pack pixels) is handed to 'emit' with its first world row; the band's memory is reused for the next one.
static const int TERRAIN_BAND = 1024;
void terrainBake(const std::vector<u8>& halfTiles, const std::function<void(const Canvas& band, int y0)>& emit);
// Box-filtered overview of the baked world (minimap), gathered from the bands as they come out of terrainBake: Begin, Add every band, End.
struct TerrainOverview { int w = 0, h = 0; std::vector<float> sum; };
void terrainOverviewBegin(TerrainOverview& o, int w, int h);
void terrainOverviewAdd(TerrainOverview& o, const Canvas& band, int y0);
void terrainOverviewEnd(const TerrainOverview& o, Canvas& out);
// Structures were placed over trees, bushes or small rocks (Map::cleared: tile | kind << 24, kind 1 a footprint tile, 2 quarried rock). Repaints the
// baked world there: the felled trees and bushes vanish (the ground they stood on comes back with the trees round it redrawn), quarried rock becomes
// bare earth. 'out' gets the final pixels of the world rectangle (x, y, w, h) to upload; false when nothing visible changed.
bool terrainRepaint(const std::vector<int>& cleared, int& x, int& y, int& w, int& h, std::vector<u32>& out);
// The bake's own water coverage, one sample per 8 x 8 world pixels (0 dry land .. 255 water), filled by terrainBake: the moving water (water.cpp)
// lines its surf up with the painted shoreline from it. 'stamp' grows with every bake.
const std::vector<u8>& terrainWaterCover(int& w, int& h, u32& stamp);
// Runs f(y0, y1) over [0, rows) split across the machine's cores (the bake's helper, shared)
void bakeRows(int rows, const std::function<void(int, int)>& f);
// Counts of the six newer landmark kinds (sunflowers, bushes, apiaries, scarecrows, containers, wells) placed by the last bake.
void terrainDetailCounts(int out[6]);
