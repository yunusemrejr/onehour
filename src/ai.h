// One Hour - skirmish AI (utility-driven base building, economy, army composition and attack waves)
#pragma once
#include "sim.h"
#include "brain.h"

// Features of the pro commander, each switchable on its own so --evalai can measure what a single one is worth (ONEHOUR_BASEMASK)
// (the estimate-based retreat was tried and measured no better than the cost-based one)
enum AiFeat { FEAT_MACRO = 1, FEAT_LAUNCH = 2, FEAT_COMP = 4, FEAT_ECON = 8, FEAT_ALLY = 16, FEAT_SPECIAL = 32,   // FEAT_SPECIAL: spy drones with the army, spies that capture structures
              FEAT_DOCPICK = 0x800,  // the opening is chosen knowing that an all-in rush throws its army at defences that hold (units that pick their targets
                                     // well make a base very hard to crack early): no rush unless this commander's own record says rushing pays here
              FEAT_NAVY = 64,    // a Naval Yard on the lake, a fleet of its own, the Guard Drones upgrade, jeeps loaded with infantry
              FEAT_AEGIS = 128,  // anti-nuke defences round the base and nuke targeting that reckons with the enemy's (and fires a salvo at a covered target)
              FEAT_RECOVER = 256,   // an army that has lost most of its base rebuilds the core first, with every free dozer, and keeps its last units home
              FEAT_CIVIC = 512,     // a civilian dozer raises a town behind the base once the economy is running (income and free dozers)
              FEAT_DEEPNUKE = 1024, // a rich commander with a Nuke Ramp sinks an Underground Nuke silo and fires its silver warhead
              FEAT_FRONTIER = 0x8000, // the island launchers (a lifter flies an infiltrator out to take one), their small nukes and the Nuclear Bomber call-in
              FEAT_TOWNS = 0x10000,   // the towns round the lake (ai_civil.cpp): infiltrators take them with an escort, the army defends and rebuilds them, retakes lost ones
              FEAT_RIOT = 0x20000,    // riots: a home guard stays behind while order is low, rioters do not skew the army's composition, soft spots get a turret
              FEAT_TEAM = 0x40000,    // allied commanders play as a team: one focus enemy for the whole team, joint attacks, plans called out to a human ally
              FEAT_PERSONA = 0x80000, // every commander is a person with a style of their own (see Persona): raids, patience, appetite for towns and spies
              FEAT_FLEET2 = 0x100000, // the fleet: ships already on their way or fighting keep at it, a carrier stands off and lets its jets fight
              FEAT_HOLD = 0x200000,   // defence and wave orders leave units that are already fighting at the spot alone (no mid-fight re-routing)
              FEAT_FLEETCALL = 0x400000, // the tech structure's Fleet Call: a battle fleet from the open sea, sent where the commander's fleet is needed
              FEAT_EASYWIT = 0x800000,   // an Easy commander plays sensibly (dodges nukes late, leaves radiation, helps allies, breaks off a lost attack,
                                         // uses its tech structure's powers); its economy, army size and reaction times stay Easy's
              FEAT_COMBO = 0x1000000,    // Hard and Brutal: combined arms - an Air Strike goes in on the objective's defences as a wave sets off
              FEAT_BUNKERUP = 0x2000000, // Normal and up: the bunkers' own upgrades bought when the money is there (shell and lasers first), Para Backup called
              // ---- the October micro & commander update
              FEAT_PRESS = 0x4000000,    // a wave that has taken its objective picks the next one near where it stands, not near home (no march back)
              FEAT_MEASURED = 0x8000000, // a raid on the base is met with enough to beat it (by the combat estimate), nearest first: the rest stay put
              FEAT_MEDEVAC = 0x10000000, // a valuable unit nearly dead in a wave pulls out to be patched up at home instead of dying for nothing
              FEAT_REASSESS = 0x20000000, // a wave that comes in sight of its objective weighs what it now sees there and turns back before a lost assault
              FEAT_ADAPT = 0x40000000,   // a plan that is failing changes: after a wave thrown away against the enemy's defences, an all-in opening
                                         // (rush, air first) turns into a defended, economic game with bigger waves instead of feeding it more armies
              // ---- the learning update
              FEAT_TUNED = 0x1000,       // Normal and up: the commander's numbers (TuneId) as trained by self-play against the commander before it
                                         // (tools/tune.py), not the hand-set ones
              FEAT_PUNISH = 0x2000,      // a beaten-off attack is answered at once: the attacker's army is spent, so a counterattack goes in before it rebuilds
              FEAT_PROFILE = 0x4000,     // the opponent model (OppProfile, brain.h): what this kind of opponent did in earlier matches - an air force, an early
                                         // attack, early nukes - readies the answer before it shows (a person's habits above all)
              FEAT_ALL = 0x7FFFFFFF,
    FEAT_DEFAULT = FEAT_MACRO | FEAT_LAUNCH | FEAT_COMP | FEAT_ECON | FEAT_ALLY | FEAT_SPECIAL | FEAT_NAVY | FEAT_AEGIS | FEAT_RECOVER | FEAT_CIVIC | FEAT_DEEPNUKE | FEAT_FRONTIER
                 | FEAT_TOWNS | FEAT_RIOT | FEAT_TEAM | FEAT_PERSONA | FEAT_FLEET2 | FEAT_HOLD | FEAT_FLEETCALL | FEAT_EASYWIT | FEAT_COMBO | FEAT_BUNKERUP
                 | FEAT_PRESS | FEAT_MEASURED | FEAT_MEDEVAC | FEAT_REASSESS | FEAT_ADAPT | FEAT_DOCPICK
                 | FEAT_TUNED | FEAT_PUNISH | FEAT_PROFILE };   // what ships

// The second set of commander features (the first set is full), each switchable for --evalai (ONEHOUR_BASEMASK2 / ONEHOUR_NEWMASK2)
enum AiFeat2 { F2_CHOSEN = 1,     // The Chosen (ai_chosen.cpp): trained once a tech structure stands, sent on a war of its own - the enemy's production taken
                                  // (and sold off, far from home), its armies turned, the Shadow Guard called in where it hurts - and pulled out of a helicopter's eye
               F2_HELIHUNT = 2,   // helicopters against an enemy Chosen: a watch over the base once one could exist, a hunt where the unseen struck
               F2_GUILE = 4,      // the waves are harder to read: a fast detachment feints at the enemy's economy as the main wave sets off
               F2_SHARP = 16,     // a sharper Normal commander: it thinks as often as Hard's and spends with the full engine (no economy or build-speed
                                  // bonus: those stay Brutal's). Measured with F2_VARY: Normal 59-32 and 69-26 against 41-51 and 45-44 baselines; on Hard,
                                  // thinking at Brutal's pace lost 43-53 against 50-42; Brutal's economy rules (44-45), holding the first wave home for the
                                  // enemy's (32-61) and an earlier first wave (43-48, 45-49) did not help either: Hard keeps its trained play
               F2_VARY = 32,      // a commander that is hard to read: every wave weighs the objectives that score about equally well with a taste of its own
                                  // (a different one each wave, up to 7 tiles' worth), so it hits the hub one time and the airfield the next, never a clearly
                                  // worse target; and the first wave's pace differs a little from match to match (0.92 to 1.08: a +-18% pace lost 41-50)
               F2_CAND = 8,       // (training only, never shipped: plays TUNE_CAND, see readTuneEnv in ai.cpp)
               F2_RELIC = 64,     // the abandoned relic bases (ai_frontier.cpp relicOps): squads claim them, Hydra Silos fire, relic factories build, bridges are raised
               F2_SUBS = 128,     // nuclear submarines (subOps): a few for a rich commander, kept dived, one surfacing to launch at a target worth a warhead
               F2_PINCER = 256,   // a pincer (launchPincer / pincerOps, Hard and Brutal): a wave of 14 or more sends its fastest third round the flank, to a spot 12 tiles
                                  // out from the objective on the side the enemy holds less; that group goes in once it is in place, or after 45 seconds
               F2_GAMBIT = 512,   // an emphasis for the first 12 minutes (Normal and up): with a 3-in-10 chance the commander leans on air, armour or (where a shore
                                  // site for a naval yard exists) navy, and weights that class up by 40% in its production (chooseUnit; fleet size for the navy)
               F2_SOFTSPOT = 1024,// the soft spot (pickAttackTarget): an objective far from where the enemy's army was last seen (within 90 seconds) scores better
               F2_REGROUP = 2048, // no trickling: reinforcements for a wave under way gather at the home rally and set off together (five at the least), never
                                  // one by one as they leave the factory (the value gate alone let a lone tank walk into the enemy's guns every 30 seconds)
               F2_COMMAND = 4096, // a commander that does not repeat itself (Normal and up): the ground a wave broke on is left alone for some minutes (Hard and
               F2_PRIZE = 8192,   // an Oil Derrick is an objective, not a chance find (Normal and up): a squad of three is told off for the nearest one nobody holds and walks there
                                  // whatever the army is doing, and a derrick once held is kept manned
                                  // Brutal remember the last two such places, for longer), and after a beating the next wave is heavier, not the same again
               F2_EXPAND = 16384, // expansion bases (Normal 1, Hard and Brutal 2; ai_frontier.cpp expansionOps): from about minute five a dozer founds a second base 25 to 60
                                  // tiles from home, near supply piles or a prize and away from the enemy, with a barracks, a supply hub, power, guns and a garrison of its own;
                                  // a raid on it is met by the nearest groups, and when the Command structure falls the commander moves home to a living expansion
               F2_SPLIT = 32768,  // a strike group: when the wave sets off strong, a quarter of it (the fastest) takes a second objective that is soft - a hauler, an outlying
                                  // economic structure - and goes back to the army when that is done (the feint of F2_GUILE only pulls the defence away)
               F2_PUSH = 65536,   // no idling: an army that outguns the enemy's field army and has stood at home for 75 seconds goes for the softest objective in reach
                                  // when the preferred one is too strong for it
               F2_PHANTOM = 131072, // the Phantom Jeep (ai_phantom.cpp): one per army from a factory and the tech structure. It mends at home when badly hurt
                                  // or hunted by three aircraft, meets the enemy's soldiers round its own base, and otherwise raids the enemy's power, tech,
                                  // airfields, nuke silos, factories and naval yards - planting TNT while it has charges, shelling them after. Never in a wave
               F2_WARY = 262144,  // a memory of where the army got hurt, and a safe new home: every structure of its own that dies (or is taken), and every fighter
                                  // that falls near home, leaves a scar that fades over some minutes (scarNear). A commander whose Command structure is gone and whose
                                  // old home is burned (scars worth 2500 there) or too hot never rebuilds on the ruins: it scores the supply piles, rings round its
                                  // dozer and spots beside its teammates' bases by risk (siteRisk: guns and fighters in sight, the scars, fallout, and nearness to
                                  // any enemy home), distance to drive, wealth and a random taste, and founds the new home there; new expansions avoid scarred ground too.
                                  // (--recoverytest: a razed base given a relief drop founds its Command structure 21 to 26 tiles from the ruins and not nearer to
                                  //  the enemy; without the bit it rebuilds 3 tiles from them. Hard, 48 games per seed set against the same commander with F2_WARY and
                                  //  F2_SPREAD off, wins-losses: 28-20 and 22-24 (2 unresolved), pooled 50-44: inside the noise of the null controls above.)
               F2_SPREAD = 524288,// more bases, ringing the enemy: expansion slots Normal 2, Hard 3, Brutal 4 (F2_EXPAND alone: 1, 2, 2). Slot 0 stays the economic
                                  // base; the others are forward bases 30 to 46 tiles from an enemy home (the team's focus first, then the other enemies in turn),
                                  // each on the side of the enemy that the commander and its allies hold least (the widest angle to every base of the team), with
                                  // a gun, a barracks, power and anti-air first and guards of their own. (Same series: the new side founded 160 expansions in 96
                                  //  games, 81 of them forward bases, of which 34 were finished and 28 lost; the old side 104, 0 forward. 2400 s, 2 against 2 selftests at
                                  //  Hard and Brutal, seeds 1-4: forward bases stood at 3 to 150 degrees round the enemy's home from the nearest base of the team.)
               F2_FORTIFY = 1048576, // kill zones (ai_fort.cpp, Normal and up): the ground routes from the enemy bases to home are walked, and where one crosses a ring
                                  // round the base (its gate) the defences are laid out for it: guns behind the gate whose fire crosses the gap, funnel walls (or a
                                  // partial wall across a choke) that squeeze the enemy into it, anti-air behind, Bastion Walls at the arms' ends, bunkers on the flanks
               F2_TRAP = 2097152,   // ambush wings (ai_trap.cpp, Normal and up): up to a third of the idle army hides in cover either side of the top lane and springs as a pincer
                                  // when the enemy walks in; Hard and Brutal also send out a few fast units as bait and pull them back through the gate
               F2_FIRE = 4194304,   // forest fires (ai_fire.cpp, Normal and up): Waymaker firebreaks ahead of a fire the wind drives at the base, and
                                  // two cheap infantry set alight a forest that runs downwind into the enemy
               F2_GHOSTS = 8388608, // Ghosts, Ghost2 and Bunkers from Hell (ai_ghosts.cpp, Normal and up)
               F2_CUNNING = 16777216, // hard to read (ai_cunning.cpp, Normal and up): a temper that changes with the war, approaches round known guns and used lanes,
                                  // attacks while the enemy's army is seen elsewhere, raids on unguarded haulers, uneven timing
               F2_EMPIRE = 1 << 25, // additional Command Centers, island colonies, gates and independent raids
               F2_ALL = 7 | 16 | 32 | 64 | 128 | 256 | 512 | 1024 | 2048 | 4096 | F2_EMPIRE,
               F2_DEFAULT = F2_CHOSEN | F2_HELIHUNT | F2_SHARP | F2_VARY | F2_RELIC | F2_SUBS | F2_GAMBIT | F2_COMMAND | F2_EXPAND | F2_SPLIT | F2_PUSH | F2_PHANTOM | F2_WARY | F2_SPREAD | F2_FORTIFY | F2_TRAP | F2_FIRE | F2_GHOSTS | F2_CUNNING | F2_EMPIRE };   // (feints are not on: Hard 42-51 with them, 51-40 without, against a 50-42 baseline; no gain on Brutal)
               // (Nov 2026, Hard, 48 games each against the defaults: null control 21-26, F2_GAMBIT 21-23 (on: no loss of strength, more variety between
               // matches), F2_PINCER 22-25 (off: most flanks time out at 45 s and lose units on the way round), F2_SOFTSPOT 19-27 (off))
               // (Nov 2026, new side with one bit against the defaults, 48 games per seed, wins-losses, seeds 1 and 2 pooled; the null control is the same masks on both sides:
               //  Normal: null 41-39, F2_EXPAND 42-42, F2_PUSH 40-39.   Hard: null 48-41, F2_EXPAND 49-43, F2_PUSH 47-41, F2_SPLIT 47-43.
               //  Every bit is inside the noise of the null control (a null series alone read 27-18 and 19-21): none shows a gain and none a loss. All three are on by default
               //  all the same, because they are what was asked for: commanders that found more than one base, raid soft targets and never stand idle.
               //  F2_EXPAND does what it is meant to: in 192 Normal and Hard games a second base was founded in 162, 194 of 214 founded were finished (hub where there are
               //  piles, barracks, power, guns), raids on them were met 246 times; but the commander moved home to an expansion in only 11 games and one of those armies
               //  was alive at the end, so it has not yet saved an army.
               //  F2_PUSH hardly ever has a case: when the army is idle it is almost always outgunned by the enemy's field army (army 6000 against 35000 in a traced game),
               //  and when it outguns the target the launch rule already sends it. F2_SPLIT fires only for waves of 12 or more.)

// A commander's personality (FEAT_PERSONA). The opening doctrine (learned from match results) decides the broad plan; the persona is the person
// carrying it out and colours everything around it: how hard and how often they raid, how patient they are before a big push, how much they
// care for the towns round the lake and for infiltrators, and how they treat a beaten enemy.
enum PersonaId { PE_STRATEGIST = 0, PE_BLITZ, PE_IRONWALL, PE_SKYMARSHAL, PE_TYCOON, PE_SHADOW, PE_COUNT };
struct Persona {
    const char* title;      // "Blitz", "Iron Wall" ...
    const char* blurb;      // what the opponent should expect
    float raid;             // harassment: how often and how big (1 = the old default)
    float patience;         // multiplies the wave threshold (below 1 attacks sooner with less)
    float towns;            // appetite for the towns round the lake (infiltrators kept for them, escorts, defence)
    float spies;            // infiltrators used on enemy structures
    float guard;            // share of the army kept home (also more turrets at the soft spots)
    float finisher;         // weight on attacking the weakest enemy (one that riots and is losing) instead of the nearest
};
extern const Persona PERSONAS[PE_COUNT];

// The numbers behind the commander's big decisions, in one place so self-play can train them (tools/tune.py plays the commander with a candidate set
// against the commander before it, many headless matches at a time, and keeps what wins). The hand-set table is what every commander played with
// before: the multipliers 1, the offsets 0, the thresholds their old constants.
enum TuneId {
    TU_THR,         // army value a wave waits for (x the clock-based threshold)
    TU_FIRST,       // earliest first wave (x the difficulty's time)
    TU_LAUNCH,      // added to the launch model's log-odds (above 0: launches on a thinner margin)
    TU_CAP,         // army size cap (x)
    TU_DEF,         // turrets round the base (x)
    TU_WALLS,       // wall segments round the base (x)
    TU_REASSESS,    // a wave in sight of its objective turns back below this assault ratio
    TU_RETREAT,     // ... and breaks off when the enemy round it outweighs it this many times
    TU_REINFORCE,   // reserves join a wave under way once worth this share of the wave threshold
    TU_GUARD,       // share of the army kept home when a wave goes (added to the persona's)
    TU_HARV,        // haulers (x)
    TU_COUNTER,     // how hard the combat estimate steers the counter-pick of units (0 = not at all)
    TU_PUNISH_THR,  // FEAT_PUNISH: the counterattack goes with this share of the wave threshold ...
    TU_PUNISH_RA,   // ... when the estimate against the enemy's whole army is at least this
    TU_COUNT
};
extern const char* const TUNE_NAME[TU_COUNT];
extern const float TUNE_HAND[TU_COUNT];   // the hand-set numbers (every commander before the training played with these)
extern float TUNE_TRAINED[TU_COUNT];      // FEAT_TUNED, Hard and Brutal; ONEHOUR_TUNE="name=value,..." replaces some of them in a headless run (the trainer's candidates)
extern float TUNE_CAND[TU_COUNT];         // F2_CAND: the candidate of a training run against today's commander (ONEHOUR_TUNECAND)
extern float TUNE_TRAINED_N[TU_COUNT];    // FEAT_TUNED, Normal (trained on its own: a slower economy); Easy keeps TUNE_HAND

struct AiPlayer {
    int player = -1;
    Rng rng;
    float nextThink = 0;
    Vec2 rally;
    Vec2 enemyDir;              // unit vector from base toward the main enemy
    int mainEnemy = -1;
    bool attacking = false;
    float waveValue = 0;        // army value when the wave launched
    float attackStarted = 0;
    float regroupUntil = 0;
    float lastDefend = 0;
    float lastHarass = 0;
    int nextTurretKind = 0;
    Ref attackTarget;
    float nextOrderTime = 0;
    std::vector<Ref> wave;      // units committed to the current attack
    std::vector<Ref> signalSquad;
    float nextSignalOrder = 0;
    int signalStageFor = -1;
    bool onSignalDuty(Ref r) const { return std::find(signalSquad.begin(), signalSquad.end(), r) != signalSquad.end(); }
    bool reassessed = false;    // FEAT_REASSESS: the wave has had its look at the objective
    int failedWaves = 0; bool adapted = false;   // FEAT_ADAPT: waves thrown away so far, and whether the plan has changed
    Ref droppedTarget; float lastRetarget = -100;   // the objective last dropped for radiation, and when the wave was last sent to a new one
    Ref failedTarget; float failedAt = -1000;   // last target a wave broke against
    Vec2 brokeAt[2]; float brokeT[2] = { -1000, -1000 }; int failStreak = 0;   // F2_COMMAND: where the last two waves broke, and how many broke in a row
    float surgeUntil = -1000;                   // the human raised this army's difficulty: until then it presses with what it has (AiManager::raiseDifficulty)
    Vec2 huntPoint; float huntAt = -1000;       // where the army sweeps when only the enemy's hidden things are left, and when to pick the next spot

    Brain* brain = &g_brain;    // the learned components this commander consults (a different one per army only in --evalai)
    const float* tu = TUNE_HAND;   // its numbers (see TuneId)
    const float* tuneFor(int difficulty) const { return on2(F2_CAND) && difficulty >= 2 ? TUNE_CAND : (!on(FEAT_TUNED) || difficulty < 1 ? TUNE_HAND : (difficulty == 1 ? TUNE_TRAINED_N : TUNE_TRAINED)); }
    // ---- the learning update: the counterattack (FEAT_PUNISH) and what the opponent model is told at the end of the match (FEAT_PROFILE)
    float raidPeak = 0, lastRaidT = -100, punishUntil = -1;   // the biggest enemy force at the base during the raid under way, when it was last there,
                                                              // and until when a counterattack may go in
    int punishes = 0;               // (statistics for the self-play report)
    float obsAirPeak = 0, obsInf = 0, obsVeh = 0, obsAir = 0; int obsN = 0;   // the opponent's air share at its peak, and its mix summed over the match
    float obsFirstHit = -1, obsNukeAt = -1, obsAirAt = -1;   // when it first hit the base in force, first fired a nuke and first flew three aircraft
    void observe(int enemyInf, int enemyVeh, int enemyAir, float threatValue);   // FEAT_PROFILE: one look at the opponent per think
    bool profiled = false;          // (what it saw has gone into the opponent model: AiManager::learnProfiles)
    const OppProfile* oppProf = nullptr;   // the opponent model this think consults (null: none yet, or FEAT_PROFILE off)
    u64 thinkId = 0;                // this think's number (0: outside a think), for what is worked out once per think
    int ownByType[U_COUNT] = {};    // its own units by type, counted in this think's survey
    int unitsOf(int type) const { return thinkId ? ownByType[type] : g_sim.countUnits(player, type); }
    bool useBrain = true;       // false = the original hand-tuned heuristics only (baseline for evaluation)
    bool smart = true;          // false = the oldest generation of commander: no doctrines, nuke evasion, medics, bomber tactics, ally defence
    int feat = FEAT_DEFAULT;        // which pro features are on (see AiFeat)
    bool pro = true;            // false = the previous generation (baseline for --evalai): no spending engine, combat estimates, adaptive defence or scouting
    int doctrine = DOC_BALANCED;
    int docCtx = 0;             // what the doctrine statistics were consulted for: who this commander faces (see doctrineContext)
    // what the doctrine and difficulty make of the shared build logic (1 = unchanged)
    struct Style { float first = 1, thr = 1, def = 1, tech = 1, air = 1, nuke = 1, army = 1; int airCap = 25, incomes = 2; float incomeFrom = 3.0f; } style;
    float lastSpyOrder = -100;     // when the spies were last sent after a structure
    float lastYardRally = -100, lastFleetOrder = -100, lastJeepLoad = -100, nextYardTry = 0, nextBunkerTry = 0, nextCivicTry = 0, nextFleetCall = 0;   // when the fleet was last given a target, and the jeeps last loaded
    float nextNukeLook = 0, nextPowerLook = 0, nextStrikeLook = 0;   // when a ready warhead, power or strike looks for a target again
    // a big group's move order is given a slice at a time (see groupMove): who is still waiting for it, with the order each had when it was given
    struct Pending { Ref ref; Order order; Vec2 target; Ref targetEnt; };
    struct PendingMove { std::vector<Pending> units; Vec2 to; bool attack = false; };
    std::vector<PendingMove> pendingMoves;
    void groupMove(const std::vector<Ref>& units, Vec2 to, bool attack);
    void flushMoves();
    float nukeHoldSince = -1;   // a covered nuke target is waited out for the second ramp since this time
    int nukesSeen = 0;             // enemy warheads launched so far (a commander that has been nuked builds anti-nuke defences)
    int seenNukeIds = 0;
    float lastBombRun = -100, lastAllyHelp = -100, lastNukeDodge = -100, retreatVotes = 0;
    int dodges = 0, medicsBuilt = 0;   // statistics for the self-play reports
    float waveX[WAVE_F] = {};   // features at launch, for learning from the outcome
    bool waveHasSample = false;
    float nextFortOrder = 0;
    float nextPrizeOrder = 0; Ref prizeBad[8]; int prizeBadN = 0;   // F2_PRIZE: derricks no soldier of ours can walk to
    void prizeRush();
    Vec2 humanFront; bool hasFront = false;   // where a human teammate's army is fighting (computer allies converge on it)
    float lastJoin = -100, lastAllyNote = -100;
    float incomeRate = 0, incomeAt = 0, incomeT = 0;   // credits per second coming in, measured over the last ten seconds or so
    bool recovering = false;    // most of the base is gone: rebuild the core before anything else (see FEAT_RECOVER)
    int haulersNow = 0;         // haulers at the last census (an army without a supply line has better things for its soldiers than a lighthouse)
    // ---- F2_WARY: where the army got hurt. Structures of its own (towns excepted) and the fighters near home are listed every think; what is gone from the
    // list at the next one died (or was taken) there and leaves a scar, which fades with a time constant of six minutes.
    struct Scar { Vec2 pos; float value, time; };
    struct Watched { Ref ref; Vec2 pos; float value; };
    std::vector<Scar> scars;                // at most 48; losses within 6 tiles of one merge into it
    std::vector<Watched> watched;
    void noteLosses();                      // one pass per think
    void addScar(Vec2 p, float value);
    float scarNear(Vec2 p, float rTiles) const;   // the faded value of the scars within rTiles of p
    float siteRisk(Vec2 p);                 // what makes p a poor place for a base: guns and fighters in sight, scars, fallout, nearness to an enemy home
    float relocatedAt = -100;   // when the commander last moved its home to a new site (relocateBase)
    int relocations = 0;        // (statistics)
    Vec2 groundFrom; bool groundCheck = false;   // findSpot: only spots a dozer standing at groundFrom can drive to
    // ---- the newer commander (ai_civil.cpp): persona, towns, riots, team play
    int persona = PE_STRATEGIST;
    const char* commander = "";     // the commander's name (messages, the selftest report)
    float nextCivil = 0, lastTownGuard = -100, lastTownRebuild = -100, lastEscort = -100, lastAnnounce = -100, lastTeamJoin = -100, nextSoftTurret = 0;
    int townTarget = -1;            // the town its infiltrators are after (-1 none)
    std::vector<Ref> escort;        // the squad covering the infiltrator on its way to a town
    int townDefences = 0, townRebuilds = 0, teamJoins = 0;   // (statistics for the self-play report)
    bool introduced = false;        // the commander has introduced itself to the human player
    const Persona& pers() const { return PERSONAS[on(FEAT_PERSONA) ? persona : PE_STRATEGIST]; }
    void choosePersona();
    void civilAffairs(const std::vector<Ref>& army, const std::vector<Ref>& spies, bool threat, int dozers);   // FEAT_TOWNS
    int teamFocus() const;          // FEAT_TEAM: the enemy the whole team goes after (-1: no team plan)
    bool teamJoin(const std::vector<Ref>& army, float armyValue, float waveThreshold);   // FEAT_TEAM: join a teammate's attack under way
    void announce(const char* what, Vec2 at);   // a computer ally tells the human teammate what it is doing

    bool on(int f) const { return pro && (feat & f) != 0; }
    int feat2 = F2_DEFAULT;         // the second set (AiFeat2)
    bool on2(int f) const { return pro && (feat2 & f) != 0; }
    // ---- The Chosen (ai_chosen.cpp)
    Ref chosenGoal;                 // the structure or the spot it is after
    Vec2 chosenGoalPos; float chosenGoalAt = -100, chosenFleeUntil = -100, nextChosenLook = 0, nextShadowOrder = 0, nextHeliOrder = 0, nextSellLook = 0;
    Ref chosenBadGoal; float chosenBadAt = -1000;   // a goal it could not reach (walled in, out on the water): left alone for a while
    std::vector<Ref> shadows;       // its Shadow Guard (led apart from the waves)
    std::vector<Ref> feint;         // F2_GUILE: the detachment feinting at the enemy's economy, and until when
    float feintUntil = -100;
    std::vector<Ref> flank;         // F2_PINCER: the flank group of the wave under way (it stays in the wave: its losses and its retreat count there)
    int flankPhase = 0;             // 0: on its way to the waypoint and held there, 1: sent on the objective (or no flank)
    Vec2 flankTo; float flankAt = -1000;   // the waypoint, and when the flank set off for it
    int gambit = -1;                // F2_GAMBIT: the emphasis for the first 12 minutes (0 air, 1 armour, 2 navy), -1 none
    Vec2 armyAt; float armyAtT = -1000;    // F2_SOFTSPOT: where the enemy's combat units were last seen (value-weighted centroid) and when
    int pincers = 0, gambits = 0;   // (statistics)
    int chosenSold = 0, feints = 0, heliHunts = 0;   // (statistics)
    u32 waveTaste = 0; float pace = 1.0f;   // F2_VARY: this wave's taste among near-equal objectives, the first wave's pace this match (0.92 .. 1.08)
    Rng varyRng{ 1 };                       // (their own random stream: everything else plays as before)
    float firstWaveT = -1; int wavesLogged = 0; Vec2 waveLog[4]; int waveRole[4] = { -1, -1, -1, -1 }; float waveAt[4] = {};   // (--variety: what the first waves went for)
    int waveCount = 0, wavesAfterBreak = 0, wavesBackAtBreak = 0;   // (--variety: waves launched, those launched within four minutes of a wave breaking, and those of them sent back at the place it broke on)
    int chosenBought = 0; bool chosenAlive = false; float chosenLostAt = -1000, chosenFirstAt = -1;   // Chosen trained so far, when the last one fell, when the first took the field
    void chosenOps(Ref chosen, Entity* threat, float threatValue);
    void shadowOps(Ref chosen, Entity* threat, float threatValue, const std::vector<Ref>& shadowNow);
    // ---- the Phantom Jeep (ai_phantom.cpp): led apart from every wave, group and defence
    Ref phantomGoal; float phantomGoalAt = -100, nextPhantom = 0;   // the structure it raids, and when it last looked for one
    Ref phantomBad; float phantomBadAt = -1000;   // a goal that would not die or could not be reached: left alone for a while
    bool phantomHome = false;                      // it is mending at home (or hiding from aircraft) until it is well again
    void phantomOps(Ref phantom, const std::vector<Entity*>& enemyUnits);
    void heliHunt(const std::vector<Ref>& aircraft, const std::vector<Entity*>& airfields, int reserve, bool hunting);
    void sellTaken();               // structures the Chosen took deep in enemy ground are sold off (the enemy loses them, the money is ours)
    bool launchFeint(std::vector<Ref>& waveUnits, Entity* mainTarget);
    bool launchSplit(std::vector<Ref>& waveUnits, Entity* mainTarget);   // F2_SPLIT: a quarter of a strong wave strikes an exposed economic target of its own, then is back with the army
    float idleSince = 0; int pushes = 0, splits = 0;   // F2_PUSH: when the army last had something to do (a wave out, too few to go); (statistics: pushes at a soft objective, splits)
    void launchPincer(std::vector<Ref>& waveUnits, Entity* mainTarget);   // F2_PINCER: the flank share of a wave sets off round to its waypoint
    void pincerOps(Entity* mainTarget);                                    // F2_PINCER: the flank goes in once it is in place (or after 45 seconds)
    bool flankWaiting(Ref r) const;                                        // F2_PINCER: a unit of the flank that is still on its way to the waypoint
    // ---- F2_CUNNING (ai_cunning.cpp)
    enum Temper { TM_STEADY = 0, TM_PRESS, TM_BIDE, TM_RAID, TM_AIR, TM_ARMOUR, TM_COUNT };
    int temper = TM_STEADY; float temperUntil = 0, whim = 1.0f, opening = 1.0f, nextDoor = 0, raidGap = 1.0f;   // the temper and its end; this wave's size, the first wave's time, the next look for an open door, the next raid's delay
    Vec2 lane[2]; float laneT[2] = { -1000, -1000 };   // the middles of the last two waves' routes
    int detours = 0, doors = 0;                        // (statistics)
    bool cunning() const { return on2(F2_CUNNING) && g_sim.players[player].difficulty >= 1; }
    void updateTemper(float armyValue, float enemyArmyValue);
    float temperThreshold() const;
    Vec2 approachPoint(const std::vector<Ref>& units, const Entity& tgt);
    Entity* openDoor(const std::vector<Ref>& army);
    Entity* raidTarget(float guardMax);
    // ---- F2_EMPIRE: independent clocks so a stalled project never blocks the main army
    Rng empireRng{ 1 };
    float nextHqTry = 0;               // the next look for a Command Center site
    // The Command Center being founded: its dozer stays on the job from the choice of site until the structure stands or falls
    struct HqProject { Ref dozer, site; Vec2 want; bool chosen = false; float giveUpAt = 0; } hqProject;
    // A walled compound: its bounds (tiles) and, per side (top, right, bottom, left), the first of the four tiles of that side's gate (NO_GATE: none)
    static constexpr int NO_GATE = -100;
    struct Enclosure { int lx, ly, rx, ry, gate[4]; };
    std::vector<Enclosure> enclosures;
    std::vector<Ref> wallCrew;         // the dozers that do nothing but raise the enclosures
    float nextEmpireHq = 0, nextHqPower = 0, nextEmpireWall = 0, nextWaymaker = 0, nextIsland = 0, nextEmpireRaid = 0, nextEmpireProduction = 0;
    float promotedAt = -1000;
    struct HqWatch { Ref hq; float dangerAt; };
    std::vector<HqWatch> hqWatch;
    std::vector<float> waymakerTimes;
    struct Colony {
        Vec2 ground;
        Ref anchor;
    };
    std::vector<Colony> colonies;
    struct IslandMission {
        enum Stage { Acquire, Board, Fly, Build } stage = Acquire;
        bool active = false;
        Vec2 ground, landing;
        Ref lifter, dozer, anchor;
        float deadline = 0;
    } island;
    std::vector<std::pair<Vec2, float>> rejectedIslands;
    std::vector<Ref> empireRaid;
    Ref empireRaidGoal, lastEmpireRaidGoal;
    Vec2 lastEmpireRaidAt;
    float empireRaidUntil = 0;
    bool empire() const { return on2(F2_EMPIRE) && g_sim.players[player].difficulty >= 1; }
    bool islandReserved(Ref r) const { return island.active && (r == island.dozer || r == island.lifter); }
    bool dozerReserved(Ref r) const { return islandReserved(r) || r == hqProject.dozer || std::find(wallCrew.begin(), wallCrew.end(), r) != wallCrew.end(); }
    int wallCrewSize() const;
    bool inEmpireRaid(Ref r) const { return std::find(empireRaid.begin(), empireRaid.end(), r) != empireRaid.end(); }
    void promoteEmpire(int difficulty);
    void empireOps(bool threatened, int enemyInf, int enemyVeh, int enemyAir);
    void empireHqOps();
    int empireHqLimit() const;
    void empireProduction(int enemyInf, int enemyVeh, int enemyAir);
    void islandOps();
    void empireRaidOps(const std::vector<Ref>& idleArmy, bool threatened);
    void empireWalls(bool threatened, int hqFund);
    bool planEnclosure(Vec2 center, int minHalf);   // false: no side offers a way through
    void empireHqFounding(bool threatened);
    int empireHqFund() const;          // money held back for the Command Center under way
    bool empireSite(Ref dozer, int type, Vec2 near, int maxRing, int& x, int& y);
    bool empireBuildAt(Ref dozer, int type, Vec2 near, int maxRing);
    bool trimForHq(Ref dozer, int type, Vec2 near, int maxRing, Vec2& site, bool urgent=false);
    bool layWaymaker(Ref dozer, int tx, int ty, int reserve, bool urgent=false);
    void empireTrim();
    void empireTrace(const char* event, Vec2 at, int value) const;
    void init(int p, u64 seed);
    void endWave(float remainingValue);
    void learnOutcomes();
    void beginWaveLearning();
    void garrisonStrongholds();
    void frontier();                    // FEAT_FRONTIER (ai_frontier.cpp): take the island launchers, fire them, call the Nuclear Bomber
    float nextFrontier = 0;
    float nextStormRaid = 0;
    // ---- F2_EXPAND (ai_frontier.cpp): a second base (two on Hard and Brutal; F2_SPREAD: up to four, the later ones forward bases round the enemy) beside
    // supply piles 25 to 60 tiles from home. Its structures are kept apart
    // from the home base's in the survey (they do not count for its turrets, production or threat), its fighters stay and guard it, and a raid on it is met
    // by the nearest idle groups. When the Command structure falls and the home is poor, home moves to a living expansion (promoteExpansion).
    struct Expansion {
        bool active = false;            // a site is chosen
        Vec2 pos;                       // its centre: a supply pile
        float chosenAt = 0, firstAt = -1, lostAt = -1000, nextStep = 0, nextShoreTry = 0, lastHelp = -100;
        bool forward = false;           // F2_SPREAD: a forward base against the enemy 'target' (an economic one is beside supply piles, away from the enemy)
        int target = -1;
        bool finished = false;          // supply hub (where there are piles), barracks, power and a gun are up
        bool piles = false;             // supply piles lie round the site (then its first structure is a hub)
        int nAll = 0, nHub = 0, nBar = 0, nFac = 0, nPow = 0, nGun = 0, nAA = 0, nAir = 0, nYard = 0, nWall = 0, nBunker = 0;   // its structures, counted in the survey (the site and the finished)
        int cHub = 0, cBar = 0, cPow = 0, cGun = 0;                                 // ... the finished ones among them
        std::vector<Ref> guards;        // the fighters that stay (not part of any wave)
    };
    static const int MAX_X = 8;         // maximum expansion slots
    Expansion xs[MAX_X];
    float nextExpand = 0, nextBunkerGarrison = 0;
    std::vector<std::pair<Vec2, float>> xLostSites;     // where an expansion fell or never took, and when (a new site keeps clear of them for a while)
    int xFounded = 0, xFinished = 0, xLost = 0, xPromoted = 0, xHelps = 0;   // (statistics: sites founded, finished, lost, made the new home, raids met)
    int xFwdFounded = 0, xFwdFinished = 0, xFwdLost = 0;                       // (statistics: the same for the forward bases alone, which are counted in the totals too)
    float xHeldSecs = 0; float xLastT = 0;                                    // (statistics: seconds with a finished expansion standing)
    int xSlotOf(Vec2 p) const;          // the expansion whose ground p lies on (-1 none)
    bool xGuard(const Entity& e) const; // a guard of one of them
    void expansionOps(float tm, bool coreReady, bool threat, const std::vector<Entity*>& enemyUnits, const std::vector<Ref>& idleArmy, int harvesters);
    bool promoteExpansion(float homeDanger, Vec2 dozerAt);   // home is lost: the commander moves to the best expansion standing that the dozer can reach (true if home moved)
    bool buildAt(int buildType, Vec2 site, Vec2 prefer, int maxRing);   // a structure round a site far from home, by the dozer that is free
    // ---- F2_FORTIFY (ai_fort.cpp): kill zones on the ground routes the enemy walks to the base
    // A lane is one such route, seen from home: its gate is the first point of the route that lies outside the ring round the base (the ring's radius
    // reaches past the farthest production structure), dir points from the gate out toward the enemy. The defences for it stand about the gate.
    struct Lane {
        int enemy = -1;                 // the player whose base the route comes from
        Vec2 gate, dir, perp;           // perp: dir turned a quarter circle
        float weight = 0;               // how much the lane matters: the enemy's strength (the team's focus x1.5) and the scars near the gate
        float width = 0;                // open ground across the lane at the gate, in tiles (terrain only: our own walls do not narrow it)
        bool choke = false;             // width of 6 tiles or less: a bridge, a canal crossing, a gap between rock and water
    };
    std::vector<Lane> lanes;            // at most three, heaviest first
    Vec2 lanesHome;                     // the home the lanes were planned for (a new home plans them again)
    float nextLanes = 0;
    struct FortFail { int tx, ty, kind; float until; };
    std::vector<FortFail> fortFails;    // spots no structure fitted at, left alone for a minute
    int fortWallsPending = 0;           // kill-zone wall tiles still to raise (fortWallsOps): the old ring of walls leaves that much of the budget to them
    int lanesFound = 0, fortGuns = 0, fortWalls = 0, fortBastions = 0;   // (statistics: lanes held now, structures ordered for kill zones)
    void planLanes();                   // every 45 s: the routes, their gates, the weight and width
    bool fortGunsOps(bool airSeen);     // one gun of the heaviest lane's kill zone that is still missing (true: a dozer was sent)
    bool fortWallsOps();                // one funnel wall (or a Bastion Wall at an arm's end) that is still missing
    void laneAnchors(std::vector<Vec2>& out) const;   // where the flank bunkers want to stand
    // ---- F2_TRAP (ai_trap.cpp): the ambush wings, the spring and the lure on the heaviest lane
    std::vector<Ref> wing[2];           // the two wings (fighters of the idle army, hidden in cover either side of the lane)
    Vec2 wingPost[2];
    float wingsAt = -1000, nextLure = 0, lureAt = -1000, lastFoeNear = -1000, springAt = -1000;
    bool sprung = false;                // the wings are out after an enemy that walked into the zone
    Vec2 trapGate;                      // the gate the wings were posted for
    std::vector<Ref> bait, baitBack;    // the lure's fast units, and those of them already on their way back
    int wingsPosted = 0, springs = 0, lures = 0;   // (statistics: fighters in the wings now, springs, lures)
    bool inWing(Ref r) const { return std::find(wing[0].begin(), wing[0].end(), r) != wing[0].end() || std::find(wing[1].begin(), wing[1].end(), r) != wing[1].end(); }
    void trapOps(const std::vector<Ref>& army, const std::vector<Ref>& idleArmy, const std::vector<Entity*>& enemyUnits, bool attacking);
    // ---- F2_FIRE (ai_fire.cpp): firebreaks and the torch
    std::vector<Ref> torchers;          // the infantry sent to set a forest alight
    int torchX = -1, torchY = -1;       // the tree tile they are to light (-1: none out)
    Vec2 torchStand;                    // where they stand to light it
    bool isTorcher(Ref r) const { return torchX >= 0 && std::find(torchers.begin(), torchers.end(), r) != torchers.end(); }
    float torchUntil = 0, nextTorch = 0, nextBreak = 0, breakWindowEnd = 0;
    int breakWindow = 0;                // Waymakers dropped as firebreaks in the current minute
    int torches = 0, firebreaks = 0;    // (statistics: forests set alight, Waymakers dropped as firebreaks)
    void fireOps(const std::vector<Ref>& army, const std::vector<Entity*>& enemyUnits);
    // ---- F2_GHOSTS (ai_ghosts.cpp)
    struct HellGuard { Ref bunker; std::vector<Ref> troops; };
    std::vector<HellGuard> hellGuards;
    float nextGhostBuy = 0, nextGhostStrikeLook = 0, nextHellBuild = 0, hellDefendUntil = 0;
    float hellSaveUntil = 0, hellSaveRetryAt = 0;
    int updateHellReserve(bool blocked);
    void hellConstruction(int reserve, bool blocked);
    void ghostProduction(int reserve);
    void ghostOps(const Entity* threat);
    bool isHellGuard(Ref r) const;
    void relicOps();                    // F2_RELIC / F2_SUBS (ai_frontier.cpp): the relic bases, the canal's bridges, the submarines
    void bridgeOps();                   // concrete bridge building across water toward otherwise unreachable enemy ground
    Entity* pickAttackTargetForTest(const Vec2* from = nullptr) { return pickAttackTarget(from); }   // (tests: reachability of bridge-connected targets)
    void subOps();
    float nextRelic = 0, nextRelicBuild = 0, nextSecretLook = 0, relicSince = 0, relicBadAt = -1000, nextBridgeBuild = 0;
    Ref relicGoal, relicBad;            // the relic structure the squad is claiming, and one it could not get to
    std::vector<Ref> relicSquad;
    int relicClaims = 0, hydras = 0, subLaunches = 0, bridgeRepairs = 0, bridgeBuilt = 0;   // (statistics for the self-play report)
    void think();
    void dodgeNukes();                  // cheap per-tick check: pull units out of the circle of an incoming enemy nuke
    bool findSpot(int buildType, Vec2 preferNear, int maxRing, int& tx, int& ty);
    bool findBunkerSpot(int buildType, int& tx, int& ty);
private:
    void signalOps(std::vector<Ref>& army, std::vector<Ref>& idleArmy, int& armyCount, float& armyValue, bool defendHome);
    bool tryBuild(int buildType, Vec2 preferNear, int maxRing = 22);
    int fortTry(int buildType, Vec2 want, int tol, Ref dozer = NOREF);   // F2_FORTIFY: a structure on the tile nearest to want (within tol tiles) that the usual rules allow: 1 ordered, 0 no dozer or money, 2 no such tile
    bool slotHeld(BuildRole role, Vec2 at, float tolTiles) const;   // F2_FORTIFY: one of ours (finished or not) of this role stands within tolTiles of at
    int chooseUnit(BuildRole role, int enemyInf, int enemyVeh, int enemyAir);
    Entity* softObjective(const std::vector<Ref>& attackers, const Entity* skip);   // F2_PUSH: the softest economic objective the army outguns (null: none)
    Entity* pickAttackTarget(const Vec2* from = nullptr);   // from: score the distance from there (a wave in the field) instead of from home
    float assaultRatio(const std::vector<Ref>& attackers, Vec2 at, float radiusTiles, bool wholeEnemy);
    float enemyStrengthNear(Vec2 p, float radiusTiles);
    Entity* idleDozer(bool civic = false);   // civic: a civilian dozer (they raise only the town; the others only the base)
    bool relocateBase();                        // recovery without a Command structure: found the new base where a surviving dozer can build and live
    bool recoverBase(int dozers, bool hasHq);   // recovery mode: every free dozer raises the next missing core structure (-> something was placed)
    void managePower();
};

struct AiManager {
    AiPlayer ais[MAX_PLAYERS];
    bool brainEnabled[MAX_PLAYERS] = { true, true, true, true };
    bool smartEnabled[MAX_PLAYERS] = { true, true, true, true };
    bool proEnabled[MAX_PLAYERS] = { true, true, true, true };
    Brain* brainOverride[MAX_PLAYERS] = {};   // (--evalai: the baseline side plays with its own brain)
    int featMask[MAX_PLAYERS] = { FEAT_DEFAULT, FEAT_DEFAULT, FEAT_DEFAULT, FEAT_DEFAULT };
    int featMask2[MAX_PLAYERS] = { F2_DEFAULT, F2_DEFAULT, F2_DEFAULT, F2_DEFAULT, F2_DEFAULT };
    void init(u64 seed);
    void update();
    void finish(int winnerTeam);        // the match is over: every commander's doctrine learns whether it won
    void left();                        // the human left a match before its end: the opponent models still learn what it showed so far
    void learnProfiles();               // FEAT_PROFILE: one lesson per match and kind of opponent, pooled from every commander that faced it
    int focus[MAX_PLAYERS];             // FEAT_TEAM: per team index (0..MAX_PLAYERS-1 by team id modulo), the enemy army the team goes after
    float focusAt = 0;
    void updateTeamFocus();
    bool raiseDifficulty(int p);        // the human raised a computer army's difficulty mid-match (pause menu): one step up, never down
};
extern AiManager g_ai;
