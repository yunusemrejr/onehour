// The Command Center compound (Command Core / Command Post): the numbers and the plan layout shared by the sim (sim_hq.cpp),
// the models (m3d_build_hq.cpp), the renderer (ui.cpp / gfx.cpp) and the computer commanders (ai_empire.cpp).
#pragma once

// ---------------------------------------------------------------- plan layout, in pixels from the footprint's north-west corner (32 to a tile)
static const int HQ_TILES = 6;                       // footprint HQ_TILES x HQ_TILES
enum HqStation { HQS_AA_W = 0, HQS_AA_E, HQS_AT, HQS_AI, HQS_SEA, HQS_COUNT };   // the self-defence emplacements
static const float HQ_STATION_X[HQS_COUNT] = { 52, 140, 20, 172, 96 };
static const float HQ_STATION_Y[HQS_COUNT] = { 22, 22, 96, 96, 172 };
static const float HQ_STATION_Z = 14;                // height of an emplacement's pedestal top (model units): its turning head stands on it
static const int HQ_SNIPER_POSTS = 4;
static const float HQ_SNIPER_X[HQ_SNIPER_POSTS] = { 17, 175, 17, 175 };
static const float HQ_SNIPER_Y[HQ_SNIPER_POSTS] = { 17, 17, 175, 175 };
static const float HQ_SNIPER_Z = 30;                 // floor of a sniper tower's platform
static const float HQ_SILO_X = 96, HQ_SILO_Y = 130;  // the hatch of the underground silo (courtyard)
static const float HQ_DOME_R = 86, HQ_DOME_H = 58;   // Emergency mode's steel dome: centred on the compound (the corner towers stand outside it)

// ---------------------------------------------------------------- durability and healing
static const float HQ_REGEN = 0.0004f;               // share of max health per second in Standard mode, once left alone ...
static const float HQ_REGEN_DELAY = 20.0f;           // ... this long
static const float HQ_DOME_TIME = 2.0f;              // seconds for the walls to rise into the dome (and to open again)
static const float HQ_DOME_ARMOR = 0.5f;             // share of the damage that still gets through a shut dome (on top of HQ_ARMOR / the warhead cap)
static const float HQ_DOME_REGEN = 0.005f;           // share of max health per second under a shut dome, paid from the repair reserve ...
static const float HQ_RESERVE = 0.40f;               // ... which holds this share of max health ...
static const float HQ_RESERVE_REFILL = 0.001f;       // ... and refills this fast (share of max health per second) in Standard mode

// ---------------------------------------------------------------- money, sight, silo
static const int   HQ_INCOME = 25;                   // credits per payout (a bunker pays 60 every 5 s)
static const float HQ_INCOME_INTERVAL = 8.0f;
static const float HQ_SCAN_FIRST = 240.0f, HQ_SCAN_COOLDOWN = 480.0f;          // its own satellite pass (a bunker's: 240 s)
static const float HQ_TRIDENT_FIRST = 150.0f, HQ_TRIDENT_COOLDOWN = 300.0f;    // Trident: three warheads at once ...
static const int   HQ_TRIDENT_WARHEADS = 3;
static const float HQ_TRIDENT_SCALE = 0.3f, HQ_TRIDENT_SPREAD = 4.0f;          // ... each this share of a full warhead's blast area, in a triangle (tiles)
static const float HQ_MISSILE_FIRST = 60.0f, HQ_MISSILE_COOLDOWN = 75.0f;      // ballistic salvo: small conventional missiles, no radiation
static const int   HQ_MISSILES = 8;
static const float HQ_MISSILE_FLIGHT = 3.5f, HQ_MISSILE_SPREAD = 3.0f, HQ_MISSILE_RADIUS = 2.0f, HQ_MISSILE_DAMAGE = 420.0f;
static const float HQ_DEFENSE_COOLDOWN = 45.0f, HQ_DEFENSE_TRIGGER = 10.0f, HQ_PULSE_RADIUS = 9.0f;
static const float HQ_BARRAGE_FLIGHT = 1.2f, HQ_BARRAGE_RADIUS = 1.2f;

// ---------------------------------------------------------------- production (barracks infantry and jeeps beside its own dozers)
static const float HQ_PRICE_MUL = 1.3f;              // infantry and jeeps cost this much more here ...
static const float HQ_SPEED_SHARE = 0.5f;            // ... and come at this share of a Barracks' / War Factory's speed

// ---------------------------------------------------------------- guards
static const float HQ_SNIPER_RANGE = 11.0f;          // tiles
static const float HQ_SNIPER_DETECT = 9.0f;          // tiles: they see infiltrators, snipers and The Chosen this close
static const float HQ_SNIPER_COOLDOWN = 4.0f;
static const float HQ_SNIPER_SPY_HIT = 0.26f;        // share of an infiltrator's health one sniper round takes
static const float HQ_CAPTURE_TIME = 30.0f;          // seconds of work for an infiltrator (The Chosen too: no instant take)
static const float HQ_ANTINUKE_COVER = 18.0f;        // tiles
static const float HQ_ANTINUKE_CHANCE = 0.55f;       // its interception chance per warhead
static const int   W_HQ_BASE = 79;                   // WEAPONS: four per army from here, army * 4 + (0 anti-air, 1 anti-tank, 2 anti-infantry, 3 anti-ship)
