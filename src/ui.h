// One Hour - menu, HUD, input and world rendering
#pragma once
#include "sim.h"
#include "gfx.h"
#include "audio.h"
#include "ai.h"

enum GameState { GS_MENU = 0, GS_PLAYING, GS_GAMEOVER };

struct MenuSettings {
    bool signalRun = false;
    MapLayout layout = MAP_LAKESIDE;
    int home = -1;  // random, or index into Map::starts
    Faction playerFaction = F_CYBER;
    int enemyFaction[3] = { 2, 2, 3 };   // per enemy army: 0 cyber, 1 clanker, 2 random, 3 off (the first enemy is always on)
    int enemyDiff[3] = { 1, 1, 1 };      // per enemy army: 0 easy, 1 normal, 2 hard, 3 brutal
    int allyFaction = 3;                 // your computer-controlled ally: 0 cyber, 1 clanker, 2 random, 3 none
    int allyDiff = 1;
    bool enemiesAllied = true;           // with two or more enemies: they fight together against your team, or each against everyone
    int cursor = 0;                      // row of the setup table
    int col = 0;                         // focused control within the row: 0 army, 1 difficulty
    bool hasAlly() const { return allyFaction != 3; }
    int enemyCount() const { int n = 0; for (int i = 0; i < 3; i++) if (enemyFaction[i] != 3) n++; return n; }
};

bool autosaveExists();
void clearAutosave();

struct Message { std::string text; float time; Color color; };

// Cosmetic, render-side effects: they never touch the simulation, pause with the game and are capped, so they stay cheap.
enum PKind : u8 { PK_SMOKE = 0, PK_DUST, PK_DEBRIS, PK_CONTRAIL, PK_SPARK, PK_FLAME, PK_RING, PK_GLOW };
struct Particle { float x, y, vx, vy, ay, drag, age, life, s0, s1, rot, vrot; Color col; u8 kind, var;
                  float z = 0, vz = 0; };   // height above the ground and its speed (px, px/s): a chunk or a hot spark flies, bounces and rests (see fx.cpp)
struct Decal { float x, y, r, rot, age, life; u8 kind; };       // ground scorch marks
struct Tread { float x, y, rot, age, life; u8 kind; };          // a short dark track-pressed dash left by a vehicle on soft ground

static const float SCIENCE_EVERY = 600.0f;      // real seconds of unpaused play between two Science Breaks, whatever the game speed
static const float SCIENCE_LOCK = 20.0f;        // seconds before the promise can be clicked
static const int   SCIENCE_CLICKS = 5;          // clicks of the promise that close it
std::vector<std::string> wrapTip(Gfx& g, const std::string& s, int maxW);   // (ui.cpp) words wrapped to lines no wider than maxW at scale 1

struct Game {
    GameState state = GS_MENU;
    MenuSettings menu;
    Vec2 cam;                       // top-left world px
    Vec2 camVel;                    // camera pan velocity (px/s): eased so edge/key scrolling glides instead of snapping
    Vec2 camLast;                   // where the last scroll pass left the camera (a jump made elsewhere drops the glide, so the view never drifts)
    std::vector<Ref> selection;
    std::vector<Ref> groups[10];
    bool dragging = false; Vec2 dragStart, dragNow;
    bool midDrag = false; Vec2 midStart;
    int placingType = -1;           // build type being placed
    bool bulkDrag = false;          // shift-drag while placing: a line of the structure from the footprint at (bulkTx, bulkTy) to the one under the mouse
    int bulkTx = 0, bulkTy = 0;
    void bulkSpots(int type, int tx1, int ty1, std::vector<std::pair<int, int>>& out) const;   // the footprints of that line, start first, none overlapping
    Ref paraBunker;                 // dropMode for a bunker's Para Backup (BU_PARA) instead of the tech structure's drop
    Ref tankBunker;                 // dropMode for a bunker's Tank Drop (BU_TANKS)
    Ref rainBunker;                 // nukeMode for a bunker's Rain Nukes (BU_RAIN): the big circle the five warheads fall in
    bool attackMoveMode = false;
    bool forceMode = false;         // Force Fire button: the next click attacks whatever is under it, your own or an ally's units and structures included
    bool forceLatch = false;        // F while aiming a strike power: the blast hits friendly ground too (same as holding Ctrl)
    bool powerMode = false;
    bool nukeMode = false;          // picking a nuke target
    bool nukeMini = false;          // ... for a bunker's small missile
    bool nukeIsland = false;        // ... for an island launcher's small nuke
    bool bomberMode = false;        // picking the spot a Nuclear Bomber flies to
    bool nukeDeep = false;          // ... for an Underground Nuke silo's silver warhead
    bool nukeRelic = false;         // ... for a Hydra Silo's missile (five warheads)
    bool nukeSub = false;           // ... for a submarine's missile
    bool nukeGhost = false;         // ... for the Ghost Strike (both Ghost warheads at one spot)
    Ref nostopmeBunker;             // nukeMode for this Bunker from Hell's nostopme warhead
    float ghostStrikeWait() const;  // seconds until the human's Ghost Strike is ready (0 ready, -1 no pair)
    bool relicPage = false;         // the dozer bar shows the relic structures (an army holding a Relic Command)
    bool hqRecruitPage = false;
    Ref hqPageOwner;
    Ref hqTargetSource;             // the Command Center that opened the target picker
    bool hqSalvoMode = false;       // nukeMode with hqTargetSource: salvo instead of Trident
    bool launchNuke(Vec2 at);       // fires the missile (a selected ready bunker's, else any ready one); false if none could go
    bool dropMode = false;          // picking a paradrop zone
    bool strikeMode = false;        // picking the spot a Phone Strike package is called in on
    bool fleetMode = false;         // picking the stretch of ocean a Fleet Call sails to
    bool heliMode = false;          // picking the spot a Gunship Call flies to
    bool aidMode = false;           // picking the spot for an Aid Drop
    bool rallyMode = false;
    bool dropoffMode = false;       // picking the spot where a cargo chopper sets down and unloads
    bool plantMode = false;         // Plant TNT: the next click on an enemy structure sends the selected Phantom Jeeps to plant a charge there
    bool areaMode = false;          // picking the circle a selection should guard / gather in
    bool areaDrag = false; Vec2 areaStart; float areaRadius = 0;
    struct ZoneFlash { Vec2 pos; float r; float time; bool gather; };
    std::vector<ZoneFlash> zoneFlashes;
    int mouseX = 0, mouseY = 0;
    bool mouseInWindow = true;
    float lastClickTime = -1; Ref lastClickEnt;
    std::vector<Message> messages;
    float speed = 1.0f;
    bool paused = false;
    bool showHelp = false;
    bool atlasOpen = false;
    Vec2 atlasCursor, bookmark;
    bool hasBookmark = false;
    void jumpTo(Vec2 world);
    void atlasEvent(const SDL_Event& e);
    void renderAtlas();
    void renderStatus();
    void drawFlightLine(int x, int y, int height);
    Sprite horizon[F_COUNT], formation[F_COUNT];
    int lastSite = -1, lastHolder = -1;
    void updateSignal();
    void drawSignalZone();
    void drawSignalPanel(int x, int y);
    void drawSignalMarkers(int x, int y, int size, bool preview = false);
    bool signalEvent(const SDL_Event& e);
    static SDL_Rect queueSlot(int index);
    void renderBriefing();
    bool captureGallery(const char* dir);
    float renderAlpha = 0;
    float wallTime = 0;
    float gameOverAt = 0;
    int hoverButton = -1;
    u64 seed = 1;
    bool quitRequested = false;
    // pause menu (Esc): game speed, sound, help, restart, surrender, quit
    // Science Break (ui_facts.cpp): every SCIENCE_EVERY seconds of a human player's match the game stops for one lesson
    bool scienceBreaks = false;     // only the interactive game loop turns them on (tests and screenshots never meet one)
    bool scienceOpen = false;
    int scienceFact = 0, scienceClicks = 0;
    float scienceOpenedAt = 0, scienceNextAt = SCIENCE_EVERY;
    float sciencePlayed = 0;        // real seconds the match has run unpaused (the Science Break clock: game speed does not shorten it)
    bool pausedBeforeScience = false;
    void checkScience();
    void openScience(int fact = -1);
    void scienceEvent(const SDL_Event& e);
    void renderScience();
    bool scienceButton(int& x, int& y, int& w, int& h);
    bool menuOpen = false;
    int menuCursor = 0;
    int menuConfirm = -1;           // row waiting for a second confirmation, -1 none
    bool pausedBeforeMenu = false;
    void openPauseMenu();
    void closePauseMenu();
    void stepSpeed(int dir);        // move to the next/previous entry of SPEED_STEPS
    static constexpr int SPEED_COUNT = 7;
    struct Ping { Vec2 pos; float time; };
    std::vector<Ping> pings;
    std::vector<Particle> parts;
    std::vector<Decal> decals;
    // A smoke column still rising from a big blast: it puffs smoke off the spot (rate per second, thinning out over its last seconds) and the
    // puffs drift with the wind and darken as they climb (see Game::updateParticles). nuke: the warhead's column, not a heavy bomb's.
    struct Plume { Vec2 at; float t, life, rate, acc, size; bool nuke; };
    std::vector<Plume> plumes;
    std::vector<Tread> treads;      // ring of fading tread marks (capped)
    size_t treadHead = 0;
    float nukeFlash = 0;            // seconds of white-out left after a tactical nuke goes off on screen
    float frameDt = 0;              // wall time this frame, zero while paused (drives particle emission and ageing)
    // Effects detail, 0..3, set from what frames actually cost (noteFrameCost): a machine that cannot keep up draws fewer particles, puffs,
    // scorch marks and cloud billows instead of stuttering through a nuclear exchange. Nothing that matters to play is ever left out.
    int detail = 3;
    float frameCost = 0, detailAt = -100;
    void noteFrameCost(float ms);   // render + present time of the frame just shown
    // Smoke fill budget: the smoke, dust and haze of a big battle are large translucent sprites piled on each other, the most screen area the
    // GPU blends in a frame. When last frame's smoke covered more than SMOKE_BUDGET screens, the faintest puffs (below smokeCut) are left out,
    // and the cut eases off again once the air clears. The thick smoke a player reads stays.
    float smokeCut = 0;
    int fpsMode = 0;                // frame rate: 0 Balanced, 1 Full (every refresh), 2 Power saver (see targetFps)
    int targetFps(int refreshHz, bool idle) const;
    const char* fpsLabel(int refreshHz) const;
    double smokeFill = 0;
    Rng fxRng{ 0xFA11 };

    void startGame();
    bool saveAutosave();             // write the current match to the atomic autosave slot (save.cpp)
    bool loadAutosave();             // restore the last autosave into a running match
    void update(float dt);          // called each frame; runs fixed sim ticks
    void render();
    void handleEvent(const SDL_Event& e);
    void addMessage(const char* text, Color c);
    bool screenshot(const char* path);
    void spawnFromFx();
    void updateParticles(float dt);
    void updateAmbience();                    // ui_audio.cpp: the sea, rain, storm and battle beds follow the view and the sky
    friend bool uiNewTest(Faction, Faction, u64);   // tests2.cpp drives the real input code
    // ---- weather.cpp: the day and the weather (cosmetic only: nothing in the simulation sees them) and the lake's wildlife
    struct Weather {
        float phase0 = 0;                    // seconds into the day cycle when the match started (a random start: dawn, morning, day, sunset or night)
        float rain = 0, rainTo = 0;          // rain now and where it is heading (0 dry .. 1 downpour)
        float bolt = 0, nextBolt = 0;        // lightning: flash level, and the sim time of the next strike in a downpour
        float lastT = -1;                    // sim time of the last update
        bool forced = false;                 // ONEHOUR_WEATHER fixed the sky (screenshots): it never changes
        Rng rng{ 0x5EA5 };
        std::vector<Vec2> boltPath;          // the last lightning strike (world px): its main channel, side forks, where it hit, and the wall time it struck
        std::vector<std::vector<Vec2>> boltBranches;
        Vec2 boltAt; float boltT = -1;
        float wind = 0.4f, windTo = 0.4f;    // the wind's direction (radians) and where it is turning: rain and the storm sea follow it
    } weather;
    // The sea life (weather.cpp): whales, dolphin pods, sharks and fish schools swim the open water of the big bodies of water and never leave
    // the one they spawned in. The big animals are shaded body pieces bent along a spine (drawSeaLife); the fish are boids.
    struct SeaBody { int id; std::vector<int> open; };   // a body of water of 400+ tiles, and the tiles of it with water all round
    struct SeaBeast {                // kind 0 whale, 1 dolphin, 2 shark
        u8 kind = 0, st = 0;         // whales and dolphins: 0 under, 1 rising, 2 at the surface, 3 diving; sharks: 0 cruise, 1 burst
        u16 bi = 0;                  // index into seaBodies: the body it swims in
        int lead = -1;               // dolphins: the index in sea of the pod's leader (-1 for a leader)
        Vec2 pos, goal, off;         // off: a pod member's place, in the leader's frame
        float ang = 0, speed = 0, bend = 0, len = 0, wide = 0;   // heading, cruise speed, body flex from turning, length and half width (px)
        float phase = 0, t = 0, dur = 1, e = 0;                 // undulation phase, time left in this state, its length, progress through it (0..1)
        float surf = 0, fluke = 0, roll = 0;                    // how far it shows above the water, the fluke raised, the back rolling forward
    };
    struct SeaFish { Vec2 pos, vel; float ph = 0; };   // a fish of a school (its place in seaFish is first + k)
    struct SeaSchool { int first = 0, n = 0, bi = 0; Vec2 goal, cen; float t = 0, speed = 24, glintT = 0, glint = 0, fleeT = 0; };   // glint: the silver wave's progress (0 = none)
    std::vector<SeaBody> seaBodies;
    std::vector<SeaBeast> sea;
    std::vector<SeaFish> seaFish;
    std::vector<SeaSchool> seaSchools;
    int seaTick = 0;                 // updates so far (the schools out of view update every fourth tick)
    bool seaFree(Vec2 p, int bi) const;   // the 5x5 tiles round p are water of body bi (the showcase places animals with it)
    void seaUpdate(float dt);                // one step of the sea life (updateWeather)
    void seaBreach(const SeaBeast& b);       // a whale's spray or a dolphin's splash as it breaks the surface
    void commandBarCheck(bool& onScreen, bool& fwall, bool& way);   // (tests) lays the command bar out for the selection: every button inside the screen? a Bastion Wall / Waymaker button?
    void initWeather();                       // a new match: a random point in the day, maybe rain, and the lake's wildlife
    void updateWeather();                     // once a frame (follows the simulation clock: pausing stops the sky too)
    float dayPhase() const;                   // 0..1 through the day cycle (0 dawn, ~0.55 sunset, ~0.8 deep night)
    Color ambientTint() const;                // what the world's colours are multiplied by (white at noon on a dry day)
    float nightLevel() const;                 // 0 by day .. 1 in the dead of night (lights come on)
    const char* weatherLabel() const;         // "Dawn", "Day", "Sunset", "Night" ... with ", rain" / ", storm"
    void drawSeaLife();                       // fins, backs and spouts in the open lake (under the ships)
    // light.cpp: the light buffer (ambient, cloud shadows and every lamp, multiplied over the ground world once per frame)
    void drawLighting();
    void drawWildfire();                      // fx_fire.cpp: flames, charring, smoke and embers of the forest fires
    void drawLightBuffer();
    void drawLightEmitters();
    void collectLamps(float night);
    bool lightBufferOn() const;
    Color lightAmbient() const;
    Color postLightTint() const;              // the light that passes drawn after the buffer (smoke, aircraft) take
    void drawWeatherTint();                   // the light of the hour and the weather over the ground world, then the lights of the night
    void drawRain();                          // streaks, splashes and lightning over everything on the battlefield
    // ---- water.cpp: the living water over the baked sea (surf, wash, storm sea, glitter) and the lightning
    void waterFieldUpdate();                  // the shore-distance field follows a new bake of the world
    float stormLevel() const;                 // 0 calm .. 1 a full storm (from the rain)
    void drawSunShadows(float vx0, float vy0, float vx1, float vy1);   // ui.cpp: the structures' shadows on the ground, by the hour
    void drawWaterOverlay();                  // surf, the wash at the waterline and the storm sea: one quarter-resolution overlay of the view
    void drawWaterGlitter();                  // sun glints winking on open water by day
    void drawWhitecaps();                     // short breaking crests over open water in a blow
    void lightningStrike();                   // a new forked bolt in or near the view, and its thunder
    void drawLightning();
private:
    float accumulator = 0;
    void processEvents();
    void menuEvent(const SDL_Event& e);
    void gameEvent(const SDL_Event& e);
    void renderMenu();
    void renderWorld();
    void renderHud();
    void renderGameOver();
    void renderPauseMenu();
    void pauseMenuEvent(const SDL_Event& e);
    void pauseMenuActivate(int row);
    void cancelModes();
    void drawNukes();
    void drawShipWake(const Entity& e, Vec2 p);                    // ui2.cpp: the newer features' rendering
    void drawSonar();                                              // ui_sonar.cpp: a computer army's dived boat the human's sonar has found (ring, shadow out of sight, HP), a feather for one in sight
    void drawSonarMinimap(int x, int y, int size);                 // ui_sonar.cpp: a blinking dot on the minimap for each sonar contact
    void drawShipMounts(const Entity& e, Vec2 p, Color mod, u8 alpha = 255);
    void drawCarrierDeck(const Entity& e, Vec2 p, float ang, Color mod, u8 alpha);   // ui2.cpp: the wing parked on deck, the deck crew, the catapults' blast deflectors and steam
    void drawJeepCrew(const Entity& e, Vec2 p);
    void drawEscorts(const Entity& e, Vec2 p);
    void drawDozerBeacon(const Entity& e, Vec2 p);                // ui2.cpp: a builder dozer blinks red and a civilian dozer blue (a roof light and a ground ring), so they show in a crowd
    void drawPhantomMark(const Entity& e, Vec2 p);                // ui2.cpp: your Phantom Jeep's blinking ring and caret, an ally's ring
    void drawTntCharges(float vx0, float vy0, float vx1, float vy1);   // ui2.cpp: the red light on every structure with a charge on it, blinking faster as the fuse runs down
    void drawStrikeMarks();
    void drawFleetCall();          // ui2.cpp: the Fleet Call target (where the fleet would come in) and the lanes of fleets still coming in
    void drawCoverRing(Vec2 sp, float radiusPx, Color col, bool powered, const char* label);
    bool hideGhostNukeLaunch(const Sim::Nuke& n) const;
    static Vec2 nukeDrawPos(const Sim::Nuke& n, float t, bool hideLaunch);
    void drawInterceptors();
    void drawDock(const Entity& e, Vec2 p);                       // a Naval Yard's pier into the lake
    void drawAirlifts();
    void drawAidDrops();
    void scroll(float dt);
    Vec2 screenToWorld(int sx, int sy) const { return Vec2(sx + cam.x, sy + cam.y); }
    Vec2 worldToScreen(Vec2 w) const { return Vec2(w.x - cam.x, w.y - cam.y); }
    Vec2 entPos(const Entity& e) const { return e.isUnit() ? e.prevPos + (e.pos - e.prevPos) * renderAlpha : e.pos; }
    Entity* pickEntity(Vec2 world, bool ownOnly);
    void selectSingle(Entity* e, bool add);
    void selectBox(Vec2 a, Vec2 b, bool add);
    void selectSameType(Entity* e);
    void issueAttackMove(Vec2 world);
    bool issuePlant(Vec2 world);      // Plant TNT: send the selected Phantom Jeeps at the enemy structure under the click
    bool issueForceFire(Vec2 world);   // Force Fire button: attack the unit or structure under the click on purpose (friends included)
    void cleanSelection();
    struct Button { int x, y, w, h; int kind; int id; bool enabled; const char* label; std::string tip; };
    std::vector<Button> buttons;
    void buildButtons();
    void buildButtonsRaw();   // (the layout without the compact fit buildButtons applies past twelve buttons)
public:
    void issueRightClick(Vec2 world);
    void buildButtonsPublic() { buildButtons(); }                 // test hooks
    const std::vector<Button>& buttonsPublic() const { return buttons; }
private:
    void clickButton(const Button& b);
    bool selectionHasRole(UnitRole r) const;
    Entity* selectedBuilding() const;
    int selectionOwner() const;
    void drawEntity(Entity& e);
    void drawBuildingAnim(const Entity& e, Vec2 p, bool disabled);
    void drawTownsfolk(const Entity& e, Vec2 p);   // the townsfolk walking about a civilian structure (decoration)
    void drawDistrictLife();                       // ui2.cpp: the streets of the towns round the lake (walkers and cars), under the structures
    void drawRebuildCrew(const Entity& e, Vec2 p); // ui2.cpp: the townsfolk raising a razed block again / patching a damaged one
    void drawDistrictLabels();                     // ui2.cpp: each town's name, holder and state over its streets
    void drawBuildingDamage(const Entity& e, Vec2 p);
    void drawIndestructible(const Entity& e, Vec2 p);   // island launcher / Bastion Wall: its flames (Entity.heat) and the launcher's live laser cage
    void drawFx();
    void drawGroundLights();        // fx.cpp: at dusk, night and in storms, blasts, flashes, beams and burning structures light the ground round them
    void drawClouds();
    void drawGroundFx();            // scorch marks, ruins and wrecks: on the ground, under everything that stands or drives
    void drawParticles(int pass);
    // spawnFromFx(): cosmetic debris, sparks, smoke and scorch for sim effects the first frame they show up
    void emitP(float x, float y, float vx, float vy, float life, float s0, float s1, Color col, u8 kind, u8 var = 0, float ay = 0, float drag = 0, float rot = 0, float vrot = 0);
    bool onScreen(float x, float y, float pad = 48) const { return x > cam.x - pad && y > cam.y - pad && x < cam.x + SCREEN_W + pad && y < cam.y + VIEW_H + pad; }
    void drawShroud();
    void drawZones();
    void drawRangeRings();
    void rangeRing(Vec2 screenPos, float radiusPx, int weapon, const char* label, bool powered, bool enemy, bool faint);
    void applyArea(Vec2 center, float radius);
    bool selectionCanArea() const;
    void drawMinimap(int x, int y, int size);
    void hotkey(SDL_Keycode k, u16 mod);
    void cmdSelection(int kind, int id);
};
extern Game g_game;
