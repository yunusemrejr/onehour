// One Hour - the commander's use of the October update (FEAT_FRONTIER): the Island Nuke Launchers out on the lake, the Nuclear Bomber call-in
// and the plain fighters.
//  * a launcher it does not hold (neutral, or the enemy's) is a prize: a cargo lifter flies an infiltrator out to the island, sets down beside the
//    launcher and the infiltrator takes it (with no lifter yet, one infiltrator swims out on its raft); a launcher it holds fires its Super Nuke at
//    the best target it knows
//  * a tech structure's Nuclear Bomber is called on a target worth a mid-sized warhead, not into a wall of anti-air
#include "ai.h"

namespace {

// Everything near p, riders included (Sim::forEachNear leaves out soldiers in a bunker or a jeep and vehicles in a cargo ship; these estimates always
// counted them where their carrier stands)
template <class F> void ridersOf(Entity& c, F& fn, int depth) {
    for (Ref r : c.passengers) if (Entity* q = g_sim.get(r)) { fn(*q); if (depth < 2 && !q->passengers.empty()) ridersOf(*q, fn, depth + 1); }
}
template <class F> void forNear(Vec2 p, float r, F&& fn) {
    g_sim.forEachNear(p, r, [&](Entity& e) { fn(e); if (!e.passengers.empty()) ridersOf(e, fn, 0); });
}

// Where a warhead of blast radius R would cost the enemy most, as far as this army has seen: units and small structures in the inner blast count in
// full, big structures half; friends and own units in the circle count against it; enemy anti-nuke cover and (for a bomber) flak on the way lower it.
Vec2 frontierTarget(int player, float R, float scale, bool bomber, float& best, bool unstoppable = false) {
    Sim& S = g_sim;
    std::vector<const Entity*> cand;
    for (auto& e : S.ents) {
        if (!e.alive || e.kind == EK_RESOURCE || !S.enemies(player, e.owner) || e.isAir() || Sim::invulnerable(e)) continue;
        if (Sim::districtRuin(e) || e.owner == RIOT_PLAYER) continue;   // (rubble of a town and a street crowd are not worth a warhead)
        if (!(S.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1)) && S.visibleTo(e, player))) continue;
        cand.push_back(&e);
    }
    // (what lies round each candidate is asked of the spatial grid - it was every candidate against every candidate and the whole map once or twice
    // more for each - and the anti-nuke cover and flak, which can only lower a score, only for a candidate that can still win)
    std::vector<char> isCand(S.ents.size(), 0);
    for (const Entity* c : cand) isCand[c - &S.ents[0]] = 1;
    std::vector<Vec2> flakAt;
    if (bomber) for (auto& o : S.ents) if (o.alive && o.isBuilding() && o.constructed && S.enemies(player, o.owner) && o.bt().role == BR_AATURRET) flakAt.push_back(o.pos);
    const float R2 = R * R, F2 = R * 1.05f * R * 1.05f;
    Vec2 bestPos; best = 0;
    for (const Entity* c : cand) {
        float score = 0;
        bool unsafe = false;
        forNear(c->pos, unstoppable ? R + 8*TILE : R * 1.05f, [&](Entity& o) {
            if (unstoppable && o.owner >= 0 && !S.enemies(player, o.owner) &&
                (o.owner != player || o.isBuilding()) && S.distToEntity(c->pos, o) <= R) unsafe = true;
            float d2 = dist2(c->pos, o.pos);
            size_t oi = &o - &S.ents[0];
            if (oi < isCand.size() && isCand[oi]) {
                if (d2 > R2) return;
                float d = std::sqrt(d2);
                float f = d < R * 0.35f ? 1.0f : 1.0f - 0.75f * ((d - R * 0.35f) / (R * 0.65f));
                if (o.isUnit()) score += UNITS[o.type].cost * f;
                else { const BuildType& bt = o.bt(); float cost = bt.cost * (o.district >= 0 ? 0.1f : bt.role == BR_CIVIC ? 0.4f : 1.0f); score += bt.w * bt.h <= 6 ? cost * (f >= 0.62f ? 0.9f : 0.3f) : cost * 0.5f * f; }
                return;
            }
            if (o.owner >= 0 && !S.enemies(player, o.owner) && d2 < F2) {
                if (o.isUnit()) score -= UNITS[o.type].cost * 1.2f;
                else if (unstoppable && o.isBuilding()) score -= BUILDS[o.type].cost;
            }
        });
        if (unsafe || score <= best) continue;
        const bool super = !bomber && scale >= ISLAND_NUKE_SCALE;   // (an island launcher's Super Nuke: only lasers try for it, at a fifth of their chance)
        const bool silver = super || (!bomber && scale >= UNUKE_SCALE);   // (an Underground Nuke's or a submarine's silver warhead: only lasers count)
        if (!unstoppable) score *= 1.0f - 0.8f * S.antiNukeChance(c->pos, player, true, scale, silver, super);
        if (bomber) {   // the bomber flies in from our corner over whatever stands in the way: count the batteries round the target
            int flak = 0;
            for (Vec2 a : flakAt) if (dist2(a, c->pos) < 12.0f * TILE * 12.0f * TILE) flak++;
            score *= flak >= 5 ? 0.2f : (1.0f - 0.12f * flak);
        }
        if (score > best) { best = score; bestPos = c->pos; }
    }
    return bestPos;
}

// The free ground right beside a launcher, on its island (where a lifter sets down and an infiltrator stands to work)
Vec2 besideLauncher(const Entity& l) {
    for (float r = 1.4f; r <= 3.5f; r += 0.7f)
        for (int k = 0; k < 8; k++) {
            float a = k * 0.785f + 1.57f;
            Vec2 p = l.pos + Vec2(std::cos(a), std::sin(a)) * (l.bt().w * 0.5f + r) * TILE;
            int tx = tileOf(p.x), ty = tileOf(p.y);
            if (g_map.passable(tx, ty) && g_map.tile(tx, ty) != T_WATER) return tileCenter(tx, ty);
        }
    return g_map.nearestFree(l.pos, 4);
}

}  // namespace

void AiPlayer::frontier() {
    Sim& S = g_sim;
    Player& pl = S.players[player];
    if (S.time < nextFrontier) return;
    nextFrontier = S.time + 1.5f;
    const float minutes = S.time / 60.0f;
    const float nukeBar = pl.difficulty >= 3 ? 2200.0f : (pl.difficulty == 2 ? 2800.0f : 3500.0f);

    // ---------- fire what we hold. A wave on its way in gets its objective softened up first: the defences round it are struck while the wave is still
    // clear of the blast, so it arrives as the dust settles. Otherwise only a target worth a warhead is struck.
    Vec2 objective; bool soften = false;
    if (attacking) if (const Entity* t = S.get(attackTarget)) {
        Vec2 c; int n = 0;
        for (Ref r : wave) if (const Entity* u = S.get(r)) { c += u->pos; n++; }
        if (n > 0) { c = c * (1.0f / n); float d = dist(c, t->pos) / TILE; soften = d > 16.0f && d < 45.0f; objective = t->pos; }
    }
    auto strikeSpot = [&](float scale, bool bomber, float bar, Vec2& at) {
        float R = NUKE_RADIUS * TILE * std::sqrt(scale), score;
        at = frontierTarget(player, R, scale, bomber, score);
        if (soften) {   // the objective's own surroundings, if they are worth anything at all
            float best = 0; Vec2 bp;
            for (auto& e : S.ents) {
                if (!e.alive || !e.isBuilding() || !S.enemies(player, e.owner) || Sim::invulnerable(e) || dist(e.pos, objective) > 7.0f * TILE) continue;
                float v = 0;
                forNear(e.pos, R, [&](Entity& o) { if (o.kind != EK_RESOURCE && S.enemies(player, o.owner) && dist2(o.pos, e.pos) < R * R) v += o.isUnit() ? UNITS[o.type].cost : BUILDS[o.type].cost * ((o.bt().role == BR_TURRET || o.bt().role == BR_AATURRET || wallRole(o.bt().role)) ? 1.5f : 0.6f); });
                if (v > best) { best = v; bp = e.pos; }
            }
            if (best >= bar * 0.5f) { at = bp; return true; }
        }
        return score >= bar;
    };
    Vec2 at;
    if (S.islandNukesReady(player) > 0 && strikeSpot(ISLAND_NUKE_SCALE, false, nukeBar * 0.5f, at)) S.cmdIslandNuke(player, at);
    if (pl.difficulty >= 1 && S.bombersReady(player) > 0 && strikeSpot(NUKEBOMBER_SCALE, true, nukeBar * 0.9f, at)) S.cmdNukeBomber(player, at);

    // ---------- a Mountain Fortress in reach of the army is worth holding: a squad of infantry claims and fills it (a sniper first, to see
    // infiltrators coming), while the army is not out on a wave
    if (pl.difficulty >= 1 && !attacking && minutes >= 4.0f) {
        const Entity* fort = nullptr; float fd = 75.0f * TILE;
        for (auto& e : S.ents) {
            if (!e.alive || e.type != B_C_FORTRESS || (e.owner >= 0 && e.owner != player) || S.inFallout(e.pos)) continue;
            if (S.garrisonInfantry(e) >= 12) continue;
            float d = dist(e.pos, pl.basePos); if (d < fd) { fd = d; fort = &e; }
        }
        if (fort) {
            Ref fr = S.refOf(*fort);
            int coming = S.garrisonInfantry(*fort);
            for (auto& e : S.ents) if (e.alive && e.owner == player && e.order == O_ENTER && e.targetEnt == fr) coming++;
            std::vector<Ref> pick;
            for (int pass = 0; pass < 2 && coming + (int)pick.size() < 12; pass++)
                for (auto& e : S.ents) {
                    if (coming + (int)pick.size() >= 12) break;
                    if (!e.alive || e.owner != player || !e.isUnit() || e.ut().kind != UK_INF || e.ut().role != UR_COMBAT || e.carrier.valid() || e.fall > 0) continue;
                    if ((pass == 0) != (e.ut().sniper != 0)) continue;   // the snipers go first
                    if (e.order != O_IDLE && e.order != O_GUARDAREA && e.order != O_GUARDPOS) continue;
                    if (std::find(wave.begin(), wave.end(), S.refOf(e)) != wave.end() || !S.canBoard(e, *fort)) continue;
                    if (dist(e.pos, pl.basePos) > 30.0f * TILE) continue;   // (the home reserve, not troops posted elsewhere)
                    pick.push_back(S.refOf(e));
                }
            int reserve = 0; for (auto& e : S.ents) if (e.alive && e.owner == player && e.isUnit() && e.ut().kind == UK_INF && e.ut().role == UR_COMBAT && !e.carrier.valid()) reserve++;
            if ((int)pick.size() >= 3 && reserve >= 10) S.cmdEnter(pick, fr);   // (only with an army to spare: a lone squad is not sent off)
        }
    }

    // ---------- the island launchers we do not hold
    if (pl.difficulty < 1 || minutes < 6.0f) return;
    // A small air detachment can scout and suppress the distant storm island
    // while the main wave continues elsewhere. Only free aircraft are used.
    const Entity* storm = S.get(S.stormCore);
    if (storm && storm->owner < 0 && minutes >= 8 && S.time >= nextStormRaid) {
        std::vector<Ref> raid;
        for (const auto& e : S.ents) {
            if (!e.alive || e.owner != player || !e.isUnit() || !e.isAir() || e.ut().role != UR_COMBAT || e.weapon() < 0 || e.ut().temp ||
                e.carrier.valid() || e.engaged.valid() || e.ammo < e.ut().ammo || inEmpireRaid(S.refOf(e)) ||
                (e.order != O_IDLE && e.order != O_GUARDPOS && e.order != O_GUARDAREA) || islandReserved(S.refOf(e)) ||
                std::find(wave.begin(), wave.end(), S.refOf(e)) != wave.end()) continue;
            raid.push_back(S.refOf(e));
        }
        if (raid.size() >= 4) {
            if (raid.size() > 8) raid.resize(8);
            groupMove(raid, storm->pos, true);
            nextStormRaid = S.time + 180;
        } else nextStormRaid = S.time + 30;
    }
    const Entity* prize = nullptr; float prizeD = 1e30f;
    for (auto& e : S.ents) {
        if (!e.alive || !e.isBuilding() || (e.bt().role != BR_ISLANDNUKE && S.refOf(e) != S.stormCore)) continue;
        if (e.owner == player || (e.owner >= 0 && !S.enemies(player, e.owner))) continue;   // ours or a friend's
        float d = dist(e.pos, pl.basePos);
        if (S.refOf(e) == S.stormCore) {
            // The scouts must find it before the commander commits a spy.
            if (!S.explored(player, tileOf(e.pos.x), tileOf(e.pos.y))) continue;
            d *= 0.5f;
        }
        if (d < prizeD) { prizeD = d; prize = &e; }
    }
    if (!prize) return;
    Ref prizeRef = S.refOf(*prize);
    Vec2 landing = besideLauncher(*prize);
    int spyT = pl.faction == F_CYBER ? U_C_SPY : U_K_SPY, liftT = pl.faction == F_CYBER ? U_C_CARGO : U_K_CARGO;
    Entity* lifter = nullptr; std::vector<Entity*> spies;
    for (auto& e : S.ents) {
        if (!e.alive || !e.isUnit() || e.owner != player) continue;
        if (e.type == liftT && !lifter && !islandReserved(S.refOf(e))) lifter = &e;
        if (e.type == spyT) spies.push_back(&e);
    }
    // an infiltrator already on the island: take the launcher
    for (Entity* s : spies) {
        if (s->carrier.valid()) continue;
        if (dist(s->pos, prize->pos) < 5.5f * TILE && !(s->order == O_CAPTURE && s->targetEnt == prizeRef)) S.cmdCapture({S.refOf(*s)}, prizeRef);
        if (dist(s->pos, prize->pos) < 5.5f * TILE) return;
    }
    // what we need for the trip: an infiltrator and a lifter (the tech structure unlocks both)
    bool tech = S.techOnline(player);
    if (!tech || pl.money < 1800) return;
    if (spies.empty()) {
        for (auto& b : S.ents) if (b.alive && b.isBuilding() && b.owner == player && b.constructed && b.bt().role == BR_BARRACKS && b.queue.empty()) { if (S.cmdTrain(S.refOf(b), spyT)) break; }
        return;
    }
    if (!lifter) {   // no lifter yet: one infiltrator paddles out on its raft (slower and exposed on the water, but it needs no airframe)
        bool going = false;
        for (Entity* s : spies) if (s->order == O_CAPTURE && s->targetEnt == prizeRef) going = true;
        if (!going) for (Entity* s : spies) if (!s->carrier.valid() && s->order != O_CAPTURE) { S.cmdCapture({S.refOf(*s)}, prizeRef); break; }
        if (pl.money < 4200) return;
        for (auto& a : S.ents) if (a.alive && a.isBuilding() && a.owner == player && a.constructed && a.bt().role == BR_AIRFIELD && a.queue.empty()) { if (S.cmdTrain(S.refOf(a), liftT)) break; }
        return;
    }
    Ref lref = S.refOf(*lifter);
    bool aboard = false;
    for (Ref r : lifter->passengers) if (const Entity* u = S.get(r)) if (u->type == spyT) aboard = true;
    if (aboard) {   // fly out and set down beside the launcher
        if (lifter->order != O_UNLOAD && !lifter->unloading && dist(lifter->pos, landing) > 1.5f * TILE) S.cmdUnload(lref, true, landing);
        else if (dist(lifter->pos, landing) <= 1.5f * TILE && !lifter->unloading) S.cmdUnload(lref, false, landing);
        return;
    }
    // no infiltrator aboard: the nearest idle one walks to the lifter (which waits where it is)
    Entity* pick = nullptr; float pd = 1e30f;
    for (Entity* s : spies) {
        if (s->carrier.valid() || s->order == O_CAPTURE) continue;
        float d = dist(s->pos, lifter->pos);
        if (d < pd) { pd = d; pick = s; }
    }
    if (!pick) return;
    if (lifter->order == O_IDLE && !(pick->order == O_ENTER && pick->targetEnt == lref)) {
        if (dist(lifter->pos, pick->pos) > 14.0f * TILE) S.cmdUnload(lref, true, g_map.nearestFree(pick->pos + Vec2(40, 0), 6));   // (the lifter comes to fetch it: an empty unload is just a flight)
        else S.cmdEnter({S.refOf(*pick)}, lref);
    }
}

// ------------------------------------------------------------ the relic bases, the canal's bridges and the submarines (F2_RELIC, F2_SUBS)
//  * a Hydra Silo it holds fires at the best target it knows; relic factories it holds build their war machines while the money is there
//  * a relic structure nobody holds is a prize: a squad of the home infantry walks over and claims it (the Command first), an infiltrator swims out to one
//    on an island, and one goes to look at the secret islands once the match has run a while
//  * a broken bridge near home is raised again by a dozer; once it holds a Relic Command it raises a few relic defences at home
//  * its submarines stay down, and one surfaces to launch whenever a target is worth a warhead
void AiPlayer::subOps() {
    Sim& S = g_sim;
    Player& pl = S.players[player];
    const float minutes = S.time / 60.0f;
    const int subT = pl.faction == F_CYBER ? U_C_SUB : U_K_SUB;
    std::vector<Entity*> subs;
    for (auto& e : S.ents) if (e.alive && e.isUnit() && e.owner == player && subType(e.type)) subs.push_back(&e);
    const int cap = pl.difficulty >= 3 ? 3 : (pl.difficulty == 2 ? 2 : (pl.difficulty == 1 ? 1 : 0));   // (a submarine costs as much as a small army now)
    if (on2(F2_SUBS) && cap > 0 && minutes > 6.0f && S.subsOf(player) < cap && pl.money > UNITS[subT].cost + 2500 && S.unitAvailable(player, subT)) {
        for (auto& y : S.ents) if (y.alive && y.isBuilding() && y.owner == player && y.constructed && y.bt().role == BR_NAVAL && y.queue.empty() && g_map.compAt(S.navalExit(y)) == g_map.oceanComp) {
            if (S.cmdTrain(S.refOf(y), subT)) break;
        }
    }
    // down, out of every sight, unless it is up to launch, must stay up after one, or is up to torpedo a ship
    for (Entity* s : subs) if (s->subState == 0 && s->nukeSalvo == 0 && !s->subAutoDive && !s->subHunt && S.time >= s->exposedUntil && S.time - s->lastDamaged > 2.0f) S.cmdDive({S.refOf(*s)}, true);
    // an ambush: a dived boat in good shape with an enemy warship it can see close by closes in under water and surfaces only in torpedo range
    // (Sim::subAutonomy); it does not go for a battleship's guns, nor while its missile is about to launch
    if (pl.difficulty >= 1) for (Entity* s : subs) {
        if (s->subState != 2 || s->order == O_ATTACK || s->nukeSalvo > 0 || s->hp < s->maxHp * 0.75f || s->disabledUntil > S.time) continue;
        Entity* best = nullptr; float bd = 1e30f;
        S.forEachNearMask(s->pos, 16.0f * TILE, S.enemyMask(player), [&](Entity& t) {
            if (!t.isUnit() || !t.ut().naval || subType(t.type) || battleshipType(t.type) || t.owner < 0 || !S.enemies(player, t.owner) || !S.visibleTo(t, player)) return;
            float d = dist2(s->pos, t.pos);
            if (d < bd) { bd = d; best = &t; }
        });
        if (best) S.cmdAttack({S.refOf(*s)}, S.refOf(*best));
    }
    if (S.subNukesReady(player) > 0) {
        const float nukeBar = pl.difficulty >= 3 ? 2200.0f : (pl.difficulty == 2 ? 2800.0f : 3500.0f);
        float score; Vec2 at = frontierTarget(player, NUKE_RADIUS * TILE * std::sqrt(SUB_NUKE_SCALE), SUB_NUKE_SCALE, false, score);
        if (score >= nukeBar * 2.2f && S.cmdSubNuke(player, at)) subLaunches++;   // (the boat's one missile is a silver warhead wider than a deep silo's: save it for a target worth it)
    }
}

// Concrete bridge construction: a commander whose enemy holds ground it cannot walk to (another island, a cut-off shore) lays
// 3x3 bridge sections from its own shore or from its last finished section toward the nearest such target. Once the sections
// open, Map's ground regions join the two landmasses and the ordinary wave/pickAttackTarget logic crosses them.
void AiPlayer::bridgeOps() {
    Sim& S = g_sim;
    Player& pl = S.players[player];
    if (S.time < nextBridgeBuild) return;
    nextBridgeBuild = S.time + 5.0f;
    if (pl.difficulty < 1 || recovering) return;
    const int btype = pl.faction == F_CYBER ? B_C_BRIDGE : B_K_BRIDGE;
    if (!S.buildAvailable(player, btype) || pl.money < CBRIDGE_COST + 2400) return;
    Entity* dz = idleDozer();
    if (!dz) return;
    // One section at a time: wait for any of ours still under construction.
    for (auto& e : S.ents) if (e.alive && e.isBuilding() && e.owner == player && e.bt().role == BR_CBRIDGE && !e.constructed) return;
    const Vec2 home = pl.basePos;
    const Vec2 homeGround = g_map.nearestFree(home, 8, PM_WALK);   // (basePos sits in the HQ footprint)
    // Nearest known enemy ground target that no standing route reaches from home.
    Entity* target = nullptr; float targetD = 1e30f;
    for (auto& e : S.ents) {
        if (!e.alive || e.kind == EK_RESOURCE || !S.enemies(player, e.owner) || Sim::invulnerable(e)) continue;
        if (e.isAir() || (e.isUnit() && e.ut().naval) || Sim::districtRuin(e) || e.owner == RIOT_PLAYER) continue;
        const int rad = e.isBuilding() ? std::max(e.bt().w, e.bt().h) / 2 + 1 : 2;
        const int tx = clampi(tileOf(e.pos.x), 0, MAP_W - 1), ty = clampi(tileOf(e.pos.y), 0, MAP_H - 1);
        if (!S.explored(player, tx, ty)) continue;
        if (g_map.landNear(e.pos, rad) == g_map.landNear(home, 2)) continue;
        if (g_map.sameGround(homeGround, g_map.nearestFree(e.pos, rad + 1, PM_WALK))) continue;
        float d = dist(home, e.pos);
        if (d < targetD) { targetD = d; target = &e; }
    }
    if (!target) return;
    // Anchor candidates: the coast tile of our own land nearest the target (first span must touch land), and our finished sections,
    // closest to the target first (a long bridge has several). A candidate span must touch the anchor footprint itself, so a span can never
    // be dropped on a far shore across open water (the map's generic land rule alone would allow that).
    struct Anchor { int x, y, w, h; };
    Anchor anchors[12]; int na = 0;
    {
        const int htx = tileOf(home.x), hty = tileOf(home.y), SR = 45;
        const int homeLand = g_map.landNear(home, 2);
        Anchor shore{}; float bestShore = 1e30f; bool foundShore = false;
        for (int y = std::max(1, hty - SR); y <= std::min(MAP_H - 2, hty + SR); ++y)
            for (int x = std::max(1, htx - SR); x <= std::min(MAP_W - 2, htx + SR); ++x) {
                if (!g_map.passable(x, y) || dist(home, tileCenter(x, y)) > SR * TILE) continue;
                if (homeLand && g_map.landNear(tileCenter(x, y), 0) != homeLand) continue;   // our own shore, not an enemy islet across the water
                bool coast = false;
                for (int k = 0; k < 4 && !coast; ++k) coast = g_map.tile(x + (k == 0) - (k == 1), y + (k == 2) - (k == 3)) == T_WATER;
                if (!coast) continue;
                const float d = dist(tileCenter(x, y), target->pos);
                if (d < bestShore) { bestShore = d; shore = { x, y, 1, 1 }; foundShore = true; }
            }
        if (foundShore) anchors[na++] = shore;
    }
    std::vector<const Entity*> secs;
    for (auto& e : S.ents) if (e.alive && e.isBuilding() && e.owner == player && e.constructed && e.bt().role == BR_CBRIDGE) secs.push_back(&e);
    std::sort(secs.begin(), secs.end(), [&](const Entity* a, const Entity* b) { return dist(a->pos, target->pos) < dist(b->pos, target->pos); });
    for (const Entity* e : secs) { if (na >= 12) break; anchors[na++] = { e->tx, e->ty, e->bt().w, e->bt().h }; }
    if (na == 0) return;
    int bestTx = -1, bestTy = -1; float bestScore = 1e30f;
    for (int ai = 0; ai < na; ++ai) {
        const Anchor& an = anchors[ai];
        const int cx = an.x + an.w / 2, cy = an.y + an.h / 2;
        const Vec2 ac = tileCenter(cx, cy);
        for (int ty = std::max(0, an.y - 14); ty <= std::min(MAP_H - 3, an.y + an.h + 11); ++ty)
            for (int tx = std::max(0, an.x - 14); tx <= std::min(MAP_W - 3, an.x + an.w + 11); ++tx) {
                // footprint must touch the anchor on a side (or, for a 1x1 shore tile, may overlap it); no corner-to-corner leaps, no gaps
                const int ax0 = an.x, ay0 = an.y, ax1 = an.x + an.w, ay1 = an.y + an.h;
                const int bx0 = tx, by0 = ty, bx1 = tx + 3, by1 = ty + 3;
                const bool ovX = ax0 < bx1 && bx0 < ax1, ovY = ay0 < by1 && by0 < ay1;
                bool touches;
                if (an.w == 1 && an.h == 1) touches = (bx0 <= ax0 && ax0 < bx1 && by0 <= ay0 && ay0 < by1) ||
                                                    (ovX && (by1 == ay0 || ay1 == by0)) || (ovY && (bx1 == ax0 || ax1 == bx0));
                else touches = (ovX && (by1 == ay0 || ay1 == by0)) || (ovY && (bx1 == ax0 || ax1 == bx0));
                if (!touches) continue;
                if (!S.canPlace(player, btype, tx, ty)) continue;
                bool anyWater = false;
                for (int j = 0; j < 3 && !anyWater; ++j) for (int i = 0; i < 3; ++i)
                    if (g_map.tile(tx + i, ty + j) == T_WATER) { anyWater = true; break; }
                if (!anyWater) continue;
                const Vec2 c = tileCenter(tx + 1, ty + 1);
                if (dist(c, target->pos) >= dist(ac, target->pos) - 0.8f * TILE) continue;   // must advance toward the target
                const float sc = dist(c, target->pos) + 0.2f * dist(c, ac);
                if (sc < bestScore) { bestScore = sc; bestTx = tx; bestTy = ty; }
            }
    }
    if (bestTx < 0) return;
    if (dist(dz->pos, tileCenter(bestTx + 1, bestTy + 1)) > 70.0f * TILE) return;
    if (S.cmdBuild(S.refOf(*dz), btype, bestTx, bestTy)) bridgeBuilt++;
}

void AiPlayer::relicOps() {
    Sim& S = g_sim;
    Player& pl = S.players[player];
    if (S.time < nextRelic) return;
    nextRelic = S.time + 2.0f;
    const float minutes = S.time / 60.0f;
    const float nukeBar = pl.difficulty >= 3 ? 2200.0f : (pl.difficulty == 2 ? 2800.0f : 3500.0f);
    subOps();
    bridgeOps();
    if (!on2(F2_RELIC)) return;
    // ---------- a Hydra we hold: five warheads over a wide ring, so the target must be worth it
    if (S.relicNukesReady(player) > 0) {
        float R = (RELIC_SILO_SPREAD * 0.7f + NUKE_RADIUS * std::sqrt(RELIC_SILO_SCALE)) * TILE, score;
        Vec2 at = frontierTarget(player, R, RELIC_SILO_SCALE, false, score);
        if (score >= nukeBar * 1.2f && S.cmdRelicNuke(player, at)) hydras++;
    }
    // ---------- relic factories we hold: their war machines while there is money to spare
    if (pl.money > 7000) for (auto& b : S.ents) {
        if (!b.alive || !b.isBuilding() || b.owner != player || !b.constructed || !b.queue.empty() || b.disabledUntil > S.time) continue;
        if (b.bt().role == BR_RELICFOUNDRY) S.cmdTrain(S.refOf(b), rng.f() < 0.55f ? U_R_JUGGERNAUT : U_R_STRIDER);
        else if (b.bt().role == BR_RELICPAD) S.cmdTrain(S.refOf(b), U_R_THUNDERHAWK);
    }
    // ---------- a broken bridge near home: the nearest free dozer raises it again (unless one of ours is already at it)
    if (minutes >= 2.0f && !recovering) {
        for (auto& b : S.ents) {
            if (!b.alive || !Sim::bridgeEnt(b) || b.constructed || dist(b.pos, pl.basePos) > 95.0f * TILE || S.time - b.lastDamaged < 6.0f) continue;
            Ref br = S.refOf(b); bool working = false; int dozers = 0;
            for (auto& u : S.ents) if (u.alive && u.isUnit() && u.owner == player && u.ut().role == UR_DOZER && !civicDozerType(u.type)) { dozers++; if (u.order == O_BUILD && u.targetEnt == br) working = true; }
            if (working || dozers < 2) break;
            if (Entity* d = idleDozer()) { S.cmdAssist({S.refOf(*d)}, br); bridgeRepairs++; }
            break;
        }
    }
    // ---------- relic defences at home once we hold a Relic Command (its flak and lancer towers are far tougher than our own)
    if (S.relicBuildable(player) && pl.money > 9000 && S.time >= nextRelicBuild && !recovering) {
        nextRelicBuild = S.time + 45.0f;
        int have = 0;
        for (auto& b : S.ents) if (b.alive && b.isBuilding() && b.owner == player && (b.type == B_R_FLAK || b.type == B_R_LASER || b.type == B_R_CANNON) && dist(b.pos, pl.basePos) < 30.0f * TILE) have++;
        if (have < 2 + pl.difficulty) tryBuild(have % 3 == 2 ? B_R_CANNON : (have % 2 ? B_R_FLAK : B_R_LASER), pl.basePos + enemyDir * (8.0f * TILE), 18);
    }
    // ---------- relic structures nobody holds: claim them
    if (pl.difficulty < 1 || minutes < 3.0f || recovering) return;
    const Entity* goal = S.get(relicGoal);
    if (goal && (goal->owner >= 0 || !goal->constructed)) { goal = nullptr; relicGoal = NOREF; }
    Vec2 home = g_map.nearestFree(pl.basePos + enemyDir * (4.0f * TILE), 8);
    if (!goal) {
        float best = -1e30f;
        for (auto& e : S.ents) {
            if (!e.alive || !Sim::relicEnt(e) || e.owner >= 0 || !e.constructed || e.bt().role == BR_STRONGHOLD || e.bt().role == BR_WALL) continue;
            if (!S.visibleTo(e, player) || !S.explored(player, clampi(tileOf(e.pos.x), 0, MAP_W - 1), clampi(tileOf(e.pos.y), 0, MAP_H - 1))) continue;
            if (S.time - relicBadAt < 90.0f && S.refOf(e) == relicBad) continue;
            Vec2 door = g_map.nearestFree(e.pos + Vec2(0, (e.bt().h * 0.5f + 1.0f) * TILE), 4);
            bool walk = g_map.sameGround(home, door);
            float v = e.type == B_R_COMMAND ? 10.0f : (e.type == B_R_SILO ? 8.0f : ((e.type == B_R_FOUNDRY || e.type == B_R_AIRSTRIP) ? 6.0f : (e.type == B_R_REACTOR ? 5.0f : 3.5f)));
            float d = dist(e.pos, pl.basePos) / TILE;
            if (d > 140.0f) continue;
            float score = v * 100.0f - d * 3.0f - (walk ? 0.0f : 120.0f) - enemyStrengthNear(e.pos, 10.0f) * 0.05f;
            if (score > best) { best = score; goal = &e; }
        }
        if (goal) relicGoal = S.refOf(*goal);
    }
    if (!goal) {   // nothing known to claim: once in a while an infiltrator goes to look at a secret island we have not found yet
        if (minutes >= 8.0f && S.time >= nextSecretLook && g_map.seaIslands.size() >= 4) {
            nextSecretLook = S.time + 240.0f;
            const auto& isl = g_map.seaIslands[2 + (int)(rng.next() % 2)];
            Vec2 spot(isl.cx * TILE, isl.cy * TILE);
            int spyT = pl.faction == F_CYBER ? U_C_SPY : U_K_SPY;
            for (auto& e : S.ents) if (e.alive && e.isUnit() && e.owner == player && e.type == spyT && !e.carrier.valid() && e.order == O_IDLE) { S.cmdMove({S.refOf(e)}, spot, false); break; }
        }
        return;
    }
    Ref gref = S.refOf(*goal);
    Vec2 door = g_map.nearestFree(goal->pos + Vec2(0, (goal->bt().h * 0.5f + 1.0f) * TILE), 4);
    const bool walk = g_map.sameGround(home, door);
    // the squad: whoever of it is still alive and free, topped up with idle home infantry (never the wave, snipers or infiltrators)
    relicSquad.erase(std::remove_if(relicSquad.begin(), relicSquad.end(), [&](Ref r) { const Entity* u = S.get(r); return !u || u->carrier.valid(); }), relicSquad.end());
    if (walk) {
        if ((int)relicSquad.size() < 4) for (auto& e : S.ents) {
            if ((int)relicSquad.size() >= 4) break;
            if (!e.alive || e.owner != player || !e.isUnit() || e.carrier.valid() || e.fall > 0 || !S.relicClaimable(e, *goal)) continue;
            if (e.order != O_IDLE && e.order != O_GUARDAREA && e.order != O_GUARDPOS) continue;
            if (std::find(wave.begin(), wave.end(), S.refOf(e)) != wave.end() || std::find(relicSquad.begin(), relicSquad.end(), S.refOf(e)) != relicSquad.end()) continue;
            if (dist(e.pos, pl.basePos) > 40.0f * TILE || !g_map.sameGround(e.pos, door)) continue;   // (not one boxed in somewhere it cannot walk out of)
            relicSquad.push_back(S.refOf(e));
        }
        if (relicSquad.size() < 2) return;   // (not a lone soldier)
        std::vector<Ref> send;
        for (Ref r : relicSquad) if (const Entity* u = S.get(r)) if (!(u->order == O_CAPTURE && u->targetEnt == gref)) send.push_back(r);
        if (!send.empty()) { S.cmdCapture(send, gref); relicClaims++; }
        // a squad that has been at it for long without getting there gives up on that one for a while
        if (relicSince <= 0) relicSince = S.time;
        if (S.time - relicSince > 150.0f) { relicBad = gref; relicBadAt = S.time; relicGoal = NOREF; relicSince = 0; for (Ref r : relicSquad) S.cmdStop({r}); relicSquad.clear(); }
        return;
    }
    relicSince = 0;
    // out on an island: an infiltrator swims out and takes it
    int spyT = pl.faction == F_CYBER ? U_C_SPY : U_K_SPY;
    bool going = false;
    for (auto& e : S.ents) if (e.alive && e.isUnit() && e.owner == player && e.type == spyT && e.order == O_CAPTURE && e.targetEnt == gref) going = true;
    if (going) return;
    for (auto& e : S.ents) if (e.alive && e.isUnit() && e.owner == player && e.type == spyT && !e.carrier.valid() && e.order != O_CAPTURE) { S.cmdCapture({S.refOf(e)}, gref); relicClaims++; return; }
    if (S.techOnline(player) && pl.money > 2500) for (auto& b : S.ents) if (b.alive && b.isBuilding() && b.owner == player && b.constructed && b.bt().role == BR_BARRACKS && b.queue.empty()) { if (S.cmdTrain(S.refOf(b), spyT)) break; }
}

// ---------------------------------------------------------------------------------------------------------------------------------------------
// F2_EXPAND: expansion bases. From about minute five a dozer founds a second base beside supply piles 25 to 60 tiles from home, on the side away from
// the enemy: a supply hub first (the income), a gun, a barracks (its fighters stay and guard the place), power, an anti-air battery, a second gun, and
// a war factory for a rich Hard or Brutal commander. Its structures are tallied apart from the home base's in the survey, so they never count for the
// home's turrets, production or threat detection. A raid on it is met by the idle groups at home, and when the Command structure falls and the home is
// poor, the commander moves home to the best expansion standing (promoteExpansion, called from relocateBase). One that falls is looked for again after
// a pause, at a site away from where it fell.
// F2_SPREAD: up to four slots. Slot 0 stays the economic base; the others are forward bases 30 to 46 tiles from an enemy home (the team's focus first, then
// the other enemies in turn), on the side of it that the commander's own bases and its teammates' leave open - the commander and its allies close round the
// enemy instead of sitting at home. A forward base is guns, a barracks, power and anti-air first, the supply hub after.
namespace {
const float X_R = 13.0f;                 // tiles: how far from its centre an expansion's structures lie
bool aiDebugX() { static int v = -1; if (v < 0) v = getenv("ONEHOUR_DEBUG") ? 1 : 0; return v == 1; }
}

int AiPlayer::xSlotOf(Vec2 p) const {
    int best = -1;
    float nearest = dist(p, g_sim.players[player].basePos);
    for (int i = 0; i < MAX_X; i++) if (xs[i].active) {
        const float d = dist(p, xs[i].pos);
        if (d < X_R * TILE && d < nearest) { nearest = d; best = i; }
    }
    return best;
}

bool AiPlayer::xGuard(const Entity& e) const {
    const Ref r = g_sim.refOf(e);
    for (const Expansion& x : xs) for (Ref g : x.guards) if (g == r) return true;
    return false;
}

bool AiPlayer::buildAt(int buildType, Vec2 site, Vec2 prefer, int maxRing) {
    Sim& S = g_sim;
    Player& pl = S.players[player];
    if (!S.buildAvailable(player, buildType) || !S.canAfford(player, BUILDS[buildType].cost)) return false;
    if (BUILDS[buildType].role == BR_BUNKER) return fortTry(buildType, prefer, 4) == 1;
    Entity* d = idleDozer();
    if (!d) return false;
    int tx, ty;
    groundFrom = d->pos; groundCheck = true;   // (only where this dozer can drive)
    const Vec2 saved = pl.basePos; pl.basePos = site;   // (findSpot searches round home)
    const bool found = findSpot(buildType, prefer, maxRing, tx, ty);
    pl.basePos = saved; groundCheck = false;
    return found && S.cmdBuild(S.refOf(*d), buildType, tx, ty);
}

void AiPlayer::islandOps() {
    Sim& S = g_sim;
    const Player& pl = S.players[player];
    if (S.time < nextIsland) return;
    nextIsland = S.time + 2;
    const int cap = pl.difficulty >= 3 ? 4 : std::max(1, pl.difficulty);
    const int base = firstBuildOf(pl.faction);
    const bool cyber = pl.faction == F_CYBER;
    const int liftType = cyber ? U_C_CARGO : U_K_CARGO;
    const int bunker = cyber ? B_C_BUNKER : B_K_BUNKER;
    const Vec2 home = g_map.nearestFree(pl.basePos, 8);
    colonies.erase(std::remove_if(colonies.begin(), colonies.end(), [&](const Colony& c) {
        const Entity* e = S.get(c.anchor); return !e || e->owner != player;
    }), colonies.end());
    rejectedIslands.erase(std::remove_if(rejectedIslands.begin(), rejectedIslands.end(), [&](const auto& r) {
        return S.time >= r.second;
    }), rejectedIslands.end());
    // A dozer already ashore needs no expedition slot. Each can lay a
    // foundation while the cargo crew is preparing or flying another route.
    if (pl.money >= 4000) {
        std::vector<Ref> landed;
        for (const auto& e : S.ents) if (e.alive && e.owner == player && e.isUnit() && e.ut().role == UR_DOZER &&
            !civicDozerType(e.type) && !e.carrier.valid() && e.fall <= 0 && e.order == O_IDLE &&
            !dozerReserved(S.refOf(e)) && !g_map.sameGround(e.pos, home) && !S.inFallout(e.pos, 3*TILE))
            landed.push_back(S.refOf(e));
        for (Ref dr : landed) {
            const Vec2 at = S.get(dr)->pos;
            auto found = [&](Vec2 center, float rx, float ry, bool sea = false) {
                Vec2 delta = (at - center) * (1.0f / TILE);
                if (delta.x*delta.x/(rx*rx) + delta.y*delta.y/(ry*ry) > 1.06f) return false;
                if (island.active && dist(center, island.ground) < TILE) return true;
                for (const Colony& c : colonies) if (dist(center, c.ground) < TILE) return true;
                const Vec2 buildNear = sea ? center : at;   // (a sea island landing belongs beside its central clearing, not in the edge jungle)
                for (int type : {base+BR_HQ, bunker}) {
                    if (sea && type == base+BR_HQ) continue;   // (a sea rock is anchored by a low bunker on its clearing, leaving room for its base)
                    if (!S.buildAvailable(player, type) || pl.money < BUILDS[type].cost + 1000) continue;
                    if (empireBuildAt(dr, type, buildNear, type == base+BR_HQ ? 10 : 24)) {
                        colonies.push_back({center, S.get(dr)->targetEnt});
                        return true;
                    }
                }
                Vec2 site;
                return trimForHq(dr, base+BR_HQ, buildNear, 16, site, true);
            };
            bool lake = false;
            for (const auto& i : g_map.islands) if (found(Vec2(i.cx*TILE, i.cy*TILE), i.r, i.r)) { lake = true; break; }
            if (!lake) for (const auto& i : g_map.seaIslands) if (found(Vec2(i.cx*TILE, i.cy*TILE), i.rx, i.ry, true)) break;
        }
    }
    // Colonies continue growing after their landing mission has finished. A
    // temporary shortage or a blocked footprint must not freeze a base forever.
    // Work with a local idle builder so this never diverts the home economy.
    for (const Colony& c : colonies) {
        const Entity* anchor = S.get(c.anchor);
        if (!anchor || !anchor->constructed) continue;
        Entity* builder = nullptr;
        for (auto& e : S.ents) if (e.alive && e.owner == player && e.isUnit() && e.ut().role == UR_DOZER &&
            !civicDozerType(e.type) && !e.carrier.valid() && e.fall <= 0 && !dozerReserved(S.refOf(e)) &&
            (e.order == O_IDLE || (e.order == O_BUILD && S.get(e.targetEnt) && S.get(e.targetEnt)->constructed)) &&
            !g_map.sameGround(e.pos, home) && dist(e.pos, anchor->pos) < 30 * TILE) {
            builder = &e; break;
        }
        if (!builder) continue;
        const Ref dr = S.refOf(*builder);
        const int support[] = {base+BR_TURRET, base+BR_AATURRET, base+BR_INCOME, base+BR_POWER,
                               base+BR_BARRACKS, base+BR_FACTORY, base+BR_HQ, cyber ? B_C_ANTINUKE : B_K_ANTINUKE};
        for (int type : support) {
            bool has = false;
            for (const auto& e : S.ents) if (e.alive && e.owner == player && e.isBuilding() && e.type == type &&
                dist(e.pos, c.ground) < 18 * TILE && g_map.sameGround(g_map.nearestFree(e.pos, 5), builder->pos)) { has = true; break; }
            if (has || !S.buildAvailable(player, type) || pl.money < BUILDS[type].cost + 1400) continue;
            if (empireBuildAt(dr, type, anchor->pos, 14)) break;
            Vec2 cleared;
            if (trimForHq(dr, type, anchor->pos, 26, cleared, true)) break;
            if (dist(c.ground, anchor->pos) > 8 * TILE) {   // (a colony's open landing clearing may be nearer its centre than a distant foothold)
                if (empireBuildAt(dr, type, c.ground, 18)) break;
                if (trimForHq(dr, type, c.ground, 14, cleared, true)) break;
            }
        }
    }
    auto finish = [&](bool failed) {
        if (failed) rejectedIslands.push_back({island.ground, S.time + 200});
        if (const Entity* h = S.get(island.lifter)) if (h->owner == player) {
            if (!h->passengers.empty()) S.cmdUnload(island.lifter, true, home);
            else S.cmdMove({island.lifter}, home, false);
        }
        if (const Entity* d = S.get(island.dozer)) if (d->owner == player && d->order == O_ENTER) S.cmdStop({island.dozer});
        island = IslandMission{}; nextIsland = S.time + (failed ? 12 : 20);
    };
    if (!island.active) {
        if (pl.money < 4000 || (int)colonies.size() >= cap) return;
        if (S.time < (pl.difficulty == 3 ? 175 : 230)) return;
        float best = -1e9; Vec2 ground, landing;
        auto sample = [&](float cx, float cy, float rx, float ry) {
            Vec2 center(cx * TILE, cy * TILE);
            for (const auto& c : colonies) if (dist(center, c.ground) < TILE) return;
            for (const auto& r : rejectedIslands) if (dist(center, r.first) < TILE) return;
            // Choose a genuine island tile, enough inland to leave room for the chopper's rear ramp.
            bool occupied = false;
            for (const auto& e : S.ents) {
                if (!e.alive || e.owner < 0 || e.carrier.valid() || e.kind == EK_RESOURCE || e.isAir() || (e.isUnit() && e.ut().naval)) continue;
                const float x = e.pos.x / TILE - cx, y = e.pos.y / TILE - cy;
                if (x*x / (rx*rx) + y*y / (ry*ry) < 1.15f && (S.enemies(player, e.owner) || (e.owner != player && e.isBuilding()))) { occupied = true; break; }
            }
            if (occupied) return;
            for (int i = 0; i < 25; ++i) {
                float a = i * 2.3999632f, rad = 0.77f * std::sqrt(i / 24.0f);
                const int x = tileOf((cx + std::cos(a) * rx * rad) * TILE), y = tileOf((cy + std::sin(a) * ry * rad) * TILE);
                bool clear = true;
                for (int j = -1; j <= 1 && clear; ++j) for (int k = -1; k <= 1; ++k) if (!g_map.passable(x+k, y+j)) { clear = false; break; }
                if (!clear) continue;
                Vec2 at = tileCenter(x, y);
                if (g_map.sameGround(at, home) || S.inFallout(at, 3 * TILE)) continue;
                const float score = std::min(20.0f, std::min(rx, ry)) * 3 - dist(home, at) / TILE * 0.45f - siteRisk(at) / 120.0f;
                if (score > best) { best = score; ground = center; landing = at; }
            }
        };
        for (const auto& i : g_map.islands) sample(i.cx, i.cy, i.r, i.r);
        for (const auto& i : g_map.seaIslands) sample(i.cx, i.cy, i.rx, i.ry);
        if (best == -1e9) { nextIsland = S.time + 35; return; }
        island.active = true; island.ground = ground; island.landing = landing; island.deadline = S.time + 150;
    }
    if (S.time >= island.deadline) {
        const Entity* anchor = S.get(island.anchor);
        if (anchor && anchor->owner == player && anchor->constructed) { colonies.push_back({island.ground, island.anchor}); finish(false); }
        else finish(true);
        return;
    }
    Entity* d = S.get(island.dozer); Entity* h = S.get(island.lifter);
    if ((island.dozer.valid() && (!d || d->owner != player)) || (island.lifter.valid() && (!h || h->owner != player))) {
        const Entity* anchor = S.get(island.anchor);
        if (anchor && anchor->owner == player && anchor->constructed) { colonies.push_back({island.ground, island.anchor}); finish(false); }
        else finish(true);
        return;
    }
    if (island.stage == IslandMission::Acquire) {
        if (!S.techOnline(player)) {
            if (S.countRole(player, BR_TECH, false) == 0 && pl.money > BUILDS[base+BR_TECH].cost + 1600) tryBuild(base+BR_TECH, pl.basePos);
            return;
        }
        if (S.countRole(player, BR_AIRFIELD, true) == 0) {
            if (S.countRole(player, BR_AIRFIELD, false) == 0 && pl.money > BUILDS[base+BR_AIRFIELD].cost + 1600) tryBuild(base+BR_AIRFIELD, pl.basePos);
            return;
        }
        if (!h) {
            bool queued = false; Entity* field = nullptr;
            for (auto& u : S.ents) {
                if (!u.alive || u.owner != player) continue;
                if (u.isUnit() && u.type == liftType && u.passengers.empty() && !u.unloading && u.order == O_IDLE && u.hp >= u.maxHp * 0.45f) { h = &u; break; }
                if (u.isBuilding() && u.constructed && u.bt().role == BR_AIRFIELD) {
                    queued |= std::find(u.queue.begin(), u.queue.end(), liftType) != u.queue.end();
                    if (!field || u.queue.size() < field->queue.size()) field = &u;
                }
            }
            if (!h) {
                if (!queued && field && field->queue.size() < 3 && pl.money >= UNITS[liftType].cost + 1500) S.cmdTrain(S.refOf(*field), liftType);
                return;
            }
        }
        int homeDozers = 0;
        for (auto& u : S.ents) if (u.alive && u.owner == player && u.isUnit() && u.ut().role == UR_DOZER && !civicDozerType(u.type) && !u.carrier.valid() && g_map.sameGround(u.pos, home)) {
            ++homeDozers;
            if (u.order == O_IDLE && (!d || dist2(u.pos, h->pos) < dist2(d->pos, h->pos))) d = &u;
        }
        if (homeDozers < 2) {
            const int type = firstUnitOf(pl.faction);
            for (auto& b : S.ents) if (b.alive && b.owner == player && Sim::isHq(b) && b.constructed && b.queue.empty() &&
                                        g_map.sameGround(g_map.nearestFree(b.pos, 6), home) && pl.money > S.trainCost(b, type) + 1600) { S.cmdTrain(S.refOf(b), type); break; }
            return;
        }
        if (!d || !S.canBoard(*d, *h)) return;
        island.dozer = S.refOf(*d); island.lifter = S.refOf(*h);
        island.stage = IslandMission::Board; island.deadline = S.time + 45;
        S.cmdMove({island.lifter}, d->pos, false);
        S.cmdEnter({island.dozer}, island.lifter);
        return;
    }
    if (island.stage == IslandMission::Board) {
        if (d->carrier == island.lifter) {
            // Ocean islands can be far from the starting corner. Allow for
            // the actual flight distance, landing and unloading before retrying.
            island.stage = IslandMission::Fly;
            island.deadline = S.time + 45 + 1.8f * dist(h->pos, island.landing) / std::max(1.0f, h->ut().speed);
            S.cmdUnload(island.lifter, true, island.landing);
        } else if (h->order == O_IDLE && d->order != O_ENTER) S.cmdEnter({island.dozer}, island.lifter);
        return;
    }
    if (island.stage == IslandMission::Fly) {
        if (d->carrier.valid()) {
            if (h->order != O_UNLOAD && !h->unloading) S.cmdUnload(island.lifter, true, island.landing);
            return;
        }
        if (dist(d->pos, island.landing) > 6 * TILE || g_map.sameGround(d->pos, home)) { finish(true); return; }
        empireTrace("ISLAND LANDING", d->pos, island.dozer.idx);
        S.cmdMove({island.lifter}, home, false);
        island.lifter = NOREF; island.stage = IslandMission::Build; island.deadline = S.time + 180;
        island.landing = d->pos;
    }
    if (d->order != O_IDLE) return;
    const Ref dz = island.dozer;
    const Vec2 at = island.landing;
    auto build = [&](int type, int reserve) {
        if (pl.money < BUILDS[type].cost + reserve || !empireBuildAt(dz, type, at, type == base + BR_HQ ? 24 : 8)) return false;
        if (const Entity* u = S.get(dz)) if (const Entity* b = S.get(u->targetEnt)) empireTrace("ISLAND BUILD", b->pos, type);
        return true;
    };
    const Entity* anchor = S.get(island.anchor);
    if (!anchor || anchor->owner != player) {
        if (island.anchor.valid()) { finish(true); return; }
        bool hq = false;
        if (S.countRole(player, BR_HQ, false) < empireHqLimit()) hq = build(base+BR_HQ, 1500);
        if (hq || build(bunker, 950)) island.anchor = S.get(dz)->targetEnt;
        else {
            // Clear a usable footprint on a wooded island rather than leaving
            // the dozer idle until the mission times out.
            Vec2 site;
            trimForHq(dz, base+BR_HQ, at, 10, site);
        }
        return;
    }
    if (!anchor->constructed) { S.cmdAssist({dz}, island.anchor); return; }
    const int support[] = {base+BR_TURRET, base+BR_AATURRET, base+BR_INCOME, base+BR_BARRACKS};
    for (int type : support) {
        bool has = false;
        for (const auto& e : S.ents) if (e.alive && e.owner == player && e.isBuilding() && e.type == type && dist(e.pos, at) < 14 * TILE &&
            g_map.sameGround(g_map.nearestFree(e.pos, 5), d->pos)) { has = true; break; }
        if (!has && build(type, 1600)) return;
    }
    colonies.push_back({island.ground, island.anchor});
    finish(false);
}

void AiPlayer::expansionOps(float tm, bool coreReady, bool threat, const std::vector<Entity*>& enemyUnits, const std::vector<Ref>& idleArmy, int harvesters) {
    Sim& S = g_sim;
    Player& pl = S.players[player];
    const bool spread = on2(F2_SPREAD);
    const bool push = empire() && pl.difficulty >= 2;
    const bool promoted = push && S.time - promotedAt < 55;
    bool openedSite = false;
    const int slots = pl.difficulty >= 3 ? 8 : (pl.difficulty == 2 ? 6 : (pl.difficulty == 1 ? 4 : 2));
    if (!on2(F2_EXPAND) || slots == 0 || S.time < nextExpand) return;
    nextExpand = S.time + 1.5f;
    const int base = firstBuildOf(pl.faction);
    const int guardCap = pl.difficulty >= 3 ? 14 : (pl.difficulty == 2 ? 10 : 6);
    const Vec2 fwd = enemyDir;
    for (const Expansion& x : xs) if (x.active && x.finished) xHeldSecs += std::min(3.0f, S.time - xLastT);
    xLastT = S.time;

    // where: supply piles of some wealth 25 to 60 tiles from home, on ground the dozer can drive to, in country we have seen, away from the
    // enemy (never nearer to it than to home) and from its guns, and clear of the other expansion and of where one fell lately; prizes nearby count
    auto chooseSite = [&](const Entity& d, int slot, Vec2& out, bool& piles) {
        const Vec2 home = pl.basePos;
        const Vec2 foe = mainEnemy >= 0 ? S.players[mainEnemy].basePos : Vec2(WORLD_W * 0.5f, WORLD_H * 0.5f);
        std::vector<Vec2> cand;   // supply piles and prizes in reach, and rings of open ground round home (the piles are few: a base may stand without any)
        for (auto& e : S.ents) {
            if (!e.alive) continue;
            if ((e.kind == EK_RESOURCE && e.amount > 0) || (e.isBuilding() && prizeType(e.type) && (e.owner < 0 || e.owner == player))) cand.push_back(e.pos);
        }
        for (float r : { 16.0f, 24.0f, 32.0f, 42.0f, 52.0f, 62.0f }) for (int k = 0; k < 16; k++) {
            const Vec2 p = home + Vec2(std::cos(k * 0.3927f), std::sin(k * 0.3927f)) * (r * TILE);
            if (p.x > 8 * TILE && p.y > 8 * TILE && p.x < WORLD_W - 8 * TILE && p.y < WORLD_H - 8 * TILE) cand.push_back(p);
        }
        float best = -1e18f; bool any = false; int nSeen = 0, nOpen = 0, nQuiet = 0;
        for (Vec2 c : cand) {
            const Vec2 g = g_map.nearestFree(c, 6);
            const float dh = dist(g, home) / TILE, df = dist(g, foe) / TILE;
            if (dh < 14.0f || dh > 62.0f || df < 40.0f || df < dh * 0.9f) continue;
            if (!S.explored(player, clampi(tileOf(g.x), 0, MAP_W - 1), clampi(tileOf(g.y), 0, MAP_H - 1)) || !g_map.sameGround(d.pos, g)) continue;
            nSeen++;
            bool clash = false;
            for (int j = 0; j < MAX_X; j++) if (j != slot && xs[j].active && dist(g, xs[j].pos) < 16.0f * TILE) clash = true;
            for (auto& l : xLostSites) if (S.time - l.second < 400.0f && dist(g, l.first) < 20.0f * TILE) clash = true;
            if (clash || S.inFallout(g, 6.0f * TILE)) continue;
            int open = 0;   // room to build: free ground within 6 tiles
            for (int j = -6; j <= 6; j++) for (int i = -6; i <= 6; i++) if (g_map.passable(tileOf(g.x) + i, tileOf(g.y) + j)) open++;
            if (open < 42) continue;   // (of 169)
            nOpen++;
            float rich = 0, prize = 0;
            S.forEachNear(g, 14.0f * TILE, [&](Entity& o) {
                if (dist(o.pos, g) > 14.0f * TILE) return;
                if (o.kind == EK_RESOURCE) rich += (float)o.amount;
                else if (o.isBuilding() && prizeType(o.type) && (o.owner < 0 || o.owner == player)) prize += 5.0f;
            });
            const float danger = on2(F2_WARY) ? siteRisk(g) : enemyStrengthNear(g, 18.0f);   // (F2_WARY: ground where earlier structures fell counts too)
            if (danger > 1500.0f) continue;
            nQuiet++;
            const float score = std::min(rich, 90000.0f) / 5000.0f + prize - dh * 0.3f + df * 0.25f - danger / 150.0f + (open - 42) / 20.0f;
            if (score > best) { best = score; out = g; piles = rich >= 15000.0f; any = true; }
        }
        if (!any && aiDebugX()) fprintf(stderr, "[ai%d t=%.0f] no expansion site: %d candidates, %d seen and reachable, %d open, %d quiet\n", player, S.time, (int)cand.size(), nSeen, nOpen, nQuiet);
        return any;
    };

    // the enemy a forward base is raised against: the team's focus first (else the main enemy), then the other living enemies in turn
    auto foeFor = [&](int slot) {
        std::vector<int> foes;
        const int first = teamFocus() >= 0 ? teamFocus() : mainEnemy;
        if (first >= 0 && first != player && S.players[first].alive && S.enemies(player, first)) foes.push_back(first);
        for (int q = 0; q < S.numPlayers; q++) if (q != first && q != player && S.players[q].alive && S.enemies(player, q)) foes.push_back(q);
        return foes.empty() ? -1 : foes[(slot - 1) % foes.size()];
    };
    // where a forward base goes: open ground 30 to 46 tiles from that enemy's home (rings, and supply piles 28 to 50 tiles from it), never within 28 tiles of any
    // enemy home, quiet by siteRisk, clear of the commander's other expansions and of lost sites. Best is the site the widest angle (seen from the enemy's
    // home) away from every base of the commander and its teammates, with a taste for wealth and nearness to home. Explored ground is not required.
    auto chooseForward = [&](const Entity& d, int slot, int target, Vec2& out, bool& piles, float& gapDeg) {
        const Vec2 foeHome = S.players[target].basePos;
        std::vector<Vec2> cand;
        for (float r : { 30.0f, 38.0f, 46.0f }) for (int k = 0; k < 24; k++) {
            const float a = k * (6.2831853f / 24.0f);
            const Vec2 p = foeHome + Vec2(std::cos(a), std::sin(a)) * (r * TILE);
            if (p.x > 8 * TILE && p.y > 8 * TILE && p.x < WORLD_W - 8 * TILE && p.y < WORLD_H - 8 * TILE) cand.push_back(p);
        }
        for (auto& e : S.ents) if (e.alive && e.kind == EK_RESOURCE && e.amount > 0) { const float dt = dist(e.pos, foeHome) / TILE; if (dt >= 28.0f && dt <= 50.0f) cand.push_back(e.pos); }
        std::vector<Vec2> bases = { pl.basePos };   // what the angle is measured against: this commander's home and other expansions, its teammates' homes and expansions
        for (int j = 0; j < MAX_X; j++) if (j != slot && xs[j].active) bases.push_back(xs[j].pos);
        for (int q = 0; q < S.numPlayers; q++) {
            if (q == player || !S.players[q].alive || S.enemies(player, q)) continue;
            bases.push_back(S.players[q].basePos);
            if (q < MAX_PLAYERS && g_ai.ais[q].player >= 0) for (const Expansion& x : g_ai.ais[q].xs) if (x.active) bases.push_back(x.pos);
        }
        float best = -1e18f; bool any = false; int nReach = 0, nFar = 0, nOpen = 0, nQuiet = 0;
        for (Vec2 c : cand) {
            const Vec2 g = g_map.nearestFree(c, 6);
            if (!g_map.sameGround(d.pos, g)) continue;
            nReach++;
            bool bad = false;
            for (int q = 0; q < S.numPlayers && !bad; q++) if (S.players[q].alive && S.enemies(player, q) && dist(g, S.players[q].basePos) < 28.0f * TILE) bad = true;
            for (int j = 0; j < MAX_X && !bad; j++) if (j != slot && xs[j].active && dist(g, xs[j].pos) < 16.0f * TILE) bad = true;
            for (auto& l : xLostSites) if (S.time - l.second < 400.0f && dist(g, l.first) < 20.0f * TILE) bad = true;
            if (bad || S.inFallout(g, 6.0f * TILE)) continue;
            nFar++;
            int open = 0;   // room to build: free ground within 6 tiles
            for (int j = -6; j <= 6; j++) for (int i = -6; i <= 6; i++) if (g_map.passable(tileOf(g.x) + i, tileOf(g.y) + j)) open++;
            if (open < 42) continue;   // (of 169)
            nOpen++;
            const float risk = siteRisk(g);
            if (risk > 3000.0f) continue;
            nQuiet++;
            float rich = 0;
            S.forEachNear(g, 14.0f * TILE, [&](Entity& o) { if (o.kind == EK_RESOURCE && dist(o.pos, g) <= 14.0f * TILE) rich += (float)o.amount; });
            const float ang = std::atan2(g.y - foeHome.y, g.x - foeHome.x);
            float gap = 6.2831853f;
            for (Vec2 b : bases) gap = std::min(gap, std::fabs(std::remainder(ang - std::atan2(b.y - foeHome.y, b.x - foeHome.x), 6.2831853f)));
            const float score = gap * 40.0f + std::min(rich, 90000.0f) / 5000.0f - risk / 120.0f - dist(g, pl.basePos) / TILE * 0.15f + rng.f(0.0f, 6.0f);
            if (score > best) { best = score; out = g; piles = rich >= 15000.0f; gapDeg = gap * 57.2958f; any = true; }
        }
        if (!any && aiDebugX()) fprintf(stderr, "[ai%d t=%.0f] no forward site against P%d: %d candidates, %d reachable, %d clear of enemy homes, %d open, %d quiet\n", player, S.time, target, (int)cand.size(), nReach, nFar, nOpen, nQuiet);
        return any;
    };

    for (int i = 0; i < slots; i++) {
        Expansion& x = xs[i];
        bool forward = spread && i >= 1 && (i % 2 == 1);   // (a slot's kind is fixed by its number: an expansion that falls is replaced by one of the same kind)
        if (x.active) {
            const Vec2 xf = x.forward ? (S.players[x.target].basePos - x.pos).norm() : fwd;   // (a forward base faces the enemy it was raised against)
            // the guards: the dead leave the list; idle fighters standing at the place join it, up to the cap
            x.guards.erase(std::remove_if(x.guards.begin(), x.guards.end(), [&](Ref r) { const Entity* e = S.get(r); return !e || e->owner != player; }), x.guards.end());
            if (x.nBar > 0) for (Ref r : idleArmy) {
                if ((int)x.guards.size() >= guardCap + (x.forward ? 2 : 0)) break;
                Entity* e = S.get(r);
                if (e && !e->isAir() && dist(e->pos, x.pos) < 12.0f * TILE && std::find(x.guards.begin(), x.guards.end(), r) == x.guards.end()) {
                    x.guards.push_back(r); S.cmdGuardArea({r}, x.pos + xf * (3.0f * TILE), 6.0f * TILE);
                }
            }
            // lost (every structure of it is gone), or never took (nothing placed in 150 s)
            if ((x.firstAt >= 0 && x.nAll == 0 && S.time - x.firstAt > 5.0f) || (x.firstAt < 0 && S.time - x.chosenAt > 150.0f)) {
                if (x.firstAt >= 0) { xLost++; if (x.forward) xFwdLost++; }
                xLostSites.push_back({x.pos, S.time});
                if (aiDebugX()) fprintf(stderr, "[ai%d t=%.0f] EXPANSION %d (%s) %s at %d,%d\n", player, S.time, i, x.forward ? "forward" : "economic", x.firstAt >= 0 ? "LOST" : "abandoned", tileOf(x.pos.x), tileOf(x.pos.y));
                const float lost = x.firstAt >= 0 ? S.time : S.time - 90.0f;
                x = Expansion(); x.lostAt = lost;
                continue;
            }
            if (!x.finished && (x.cHub > 0 || !x.piles) && x.cBar > 0 && x.cPow > 0 && x.cGun > 0) {
                x.finished = true; xFinished++; if (x.forward) xFwdFinished++;
                if (aiDebugX()) fprintf(stderr, "[ai%d t=%.0f] EXPANSION %d (%s) finished at %d,%d (%d guards)\n", player, S.time, i, x.forward ? "forward" : "economic", tileOf(x.pos.x), tileOf(x.pos.y), (int)x.guards.size());
            }
            // a raid on it: the idle groups at home go to meet it unless home itself is under attack (the guards and the guns are already at it)
            float fv = 0; Vec2 fc; int fn = 0;
            for (Entity* u : enemyUnits) if (u->isUnit() && u->ut().role == UR_COMBAT && dist(u->pos, x.pos) < 16.0f * TILE) { const float v = UNITS[u->type].cost * (u->hp / u->maxHp); fv += v; fc += u->pos * v; fn++; }
            if (fn > 0 && !threat && S.time - x.lastHelp > 3.0f) {
                float gv = 0;
                for (Ref r : x.guards) if (const Entity* e = S.get(r)) gv += UNITS[e->type].cost * (e->hp / e->maxHp);
                if (fv > gv * 0.7f + 100.0f) {
                    x.lastHelp = S.time;
                    const Vec2 at = fc * (1.0f / fv);
                    std::vector<std::pair<float, Ref>> c;
                    for (Ref r : idleArmy) { const Entity* e = S.get(r); if (e && !e->isAir() && g_map.sameGround(e->pos, x.pos) && dist(e->pos, x.pos) < 90.0f * TILE) c.push_back({dist(e->pos, x.pos), r}); }
                    std::sort(c.begin(), c.end(), [](const std::pair<float, Ref>& a, const std::pair<float, Ref>& b) { return a.first < b.first; });
                    std::vector<Ref> pick; float pv = gv;
                    for (auto& k : c) { pick.push_back(k.second); pv += UNITS[S.get(k.second)->type].cost; if (pv > fv * 1.8f) break; }
                    if (!pick.empty()) {
                        groupMove(pick, at, true); xHelps++;
                        if (aiDebugX()) fprintf(stderr, "[ai%d t=%.0f] EXPANSION %d raided (%d enemies worth %.0f, guards %.0f): %d units sent\n", player, S.time, i, fn, fv, gv, (int)pick.size());
                    }
                }
            }
        }
        if (!coreReady) continue;   // (no new work while home is short of its core or under attack)
        if (!x.active) {
            // the slot's turn: later slots wait for the earlier one to be finished, or lost and resting (not for ever behind one that never finishes)
            const float startT = push ? 58.0f + 30.0f * i : 75.0f + 45.0f * i;
            const float startTm = push ? startT / 60.0f : 1.25f + 0.75f * i;
            const int needMoney = push ? 600 : 1100;
            bool prevOk = true;
            if (i > 0) {
                const Expansion& q = xs[i - 1];
                if (!spread) prevOk = q.finished;
                else if (q.finished) prevOk = true;
                else if (q.active) prevOk = S.time - q.chosenAt > 60.0f;
                else prevOk = q.lostAt > -999.0f || S.time > 75.0f + 45.0f * (i - 1) + 60.0f;
            }
            if (promoted && S.time >= promotedAt + 3.0f * i) prevOk = true;
            if ((push && openedSite) || !prevOk || S.time - x.lostAt < (push ? 95.0f : 150.0f) || tm < startTm || S.time < startT || pl.money < needMoney || harvesters < (push ? 1 : 2) || S.time < x.nextStep) continue;
            Entity* d = idleDozer();
            if (!d) continue;
            Vec2 site; bool piles = false; float gapDeg = 0; int target = -1;
            if (forward) {
                target = foeFor(i);
                if (target < 0 || !chooseForward(*d, i, target, site, piles, gapDeg)) { forward = false; target = -1; if (!chooseSite(*d, i, site, piles)) { x.nextStep = S.time + 20.0f; continue; } }
            } else if (!chooseSite(*d, i, site, piles)) { x.nextStep = S.time + 20.0f; continue; }
            openedSite = true;
            x = Expansion(); x.active = true; x.pos = site; x.chosenAt = S.time; x.piles = piles; x.forward = forward; x.target = target;
            if (aiDebugX()) {
                if (forward) fprintf(stderr, "[ai%d t=%.0f] EXPANSION %d (forward) chosen at %d,%d: against P%d, %.0f tiles from its home at %.0f deg, %.0f deg from the nearest base of the team, %.0f tiles from our home, %s\n", player, S.time, i, tileOf(site.x), tileOf(site.y), target, dist(site, S.players[target].basePos) / TILE,
                                       std::atan2(site.y - S.players[target].basePos.y, site.x - S.players[target].basePos.x) * 57.2958f, gapDeg, dist(site, pl.basePos) / TILE, piles ? "beside supply piles" : "no piles near");
                else fprintf(stderr, "[ai%d t=%.0f] EXPANSION %d (economic) chosen at %d,%d (%.0f tiles from home, %s)\n", player, S.time, i, tileOf(site.x), tileOf(site.y), dist(site, pl.basePos) / TILE, piles ? "beside supply piles" : "no piles near");
            }
        }
        bool siteThreat = false;
        for (const Entity* u : enemyUnits) if (u->isUnit() && u->ut().role == UR_COMBAT && dist(u->pos, x.pos) < 14.0f * TILE) { siteThreat = true; break; }
        if (siteThreat || S.time < x.nextStep) continue;
        x.nextStep = S.time + 2.0f;
        const Vec2 xf = x.forward ? (S.players[x.target].basePos - x.pos).norm() : fwd, xside(-xf.y, xf.x);
        struct Step { int role, have, want; Vec2 at; };
        const Step economic[] = {
            { BR_SUPPLY,   x.nHub, x.piles ? 1 : 0, x.pos },
            { BR_TURRET,   x.nGun, 1, x.pos + xf * (6.0f * TILE) },
            { BR_BARRACKS, x.nBar, 1, x.pos - xf * (3.0f * TILE) + xside * (4.0f * TILE) },
            { BR_POWER,    x.nPow, 1, x.pos - xf * (7.0f * TILE) },
            { BR_AATURRET, x.nAA,  2, x.pos - xside * (5.0f * TILE) },
            { BR_TURRET,   x.nGun, pl.difficulty >= 2 ? 4 : 2, x.pos + xside * (7.0f * TILE) },
            { BR_FACTORY,  x.nFac, 1, x.pos - xf * (5.0f * TILE) - xside * (4.0f * TILE) },
        };
        const Step forwardBase[] = {   // (guns and a barracks first: it stands in the enemy's reach)
            { BR_TURRET,   x.nGun, 1, x.pos + xf * (6.0f * TILE) },
            { BR_BARRACKS, x.nBar, 1, x.pos - xf * (3.0f * TILE) + xside * (4.0f * TILE) },
            { BR_POWER,    x.nPow, 1, x.pos - xf * (7.0f * TILE) },
            { BR_AATURRET, x.nAA,  2, x.pos - xside * (5.0f * TILE) },
            { BR_TURRET,   x.nGun, pl.difficulty >= 2 ? 4 : 2, x.pos + xside * (7.0f * TILE) },
            { BR_SUPPLY,   x.nHub, x.piles ? 1 : 0, x.pos },
            { BR_FACTORY,  x.nFac, 1, x.pos - xf * (5.0f * TILE) - xside * (4.0f * TILE) },
        };
        bool ordered = false;
        for (const Step& st : (x.forward ? forwardBase : economic)) {
            if (st.have >= st.want) continue;
            const int type = base + st.role;
            if (pl.money < BUILDS[type].cost + (push ? 250 : 500)) break;   // (the next piece in its turn: the army keeps its share of the money)
            if (buildAt(type, x.pos, st.at, 12)) {
                ordered = true;
                if (x.firstAt < 0) { x.firstAt = S.time; xFounded++; if (x.forward) xFwdFounded++; }
                if (aiDebugX()) fprintf(stderr, "[ai%d t=%.0f] EXPANSION %d: %s placed\n", player, S.time, i, BUILDS[type].name);
            }
            break;
        }
        if (ordered || !x.finished || pl.money < 1800) continue;
        if (x.nAir == 0 && S.buildAvailable(player, base + BR_AIRFIELD)) {
            if (buildAt(base + BR_AIRFIELD, x.pos, x.pos - xf * (6.0f * TILE), 11)) continue;
        }
        const int yardType = pl.faction == F_CYBER ? B_C_NAVAL : B_K_NAVAL;
        const int bunkerType = pl.faction == F_CYBER ? B_C_BUNKER : B_K_BUNKER;
        const int wallType = pl.faction == F_CYBER ? B_C_WALL : B_K_WALL;
        if (x.nYard == 0 && S.time >= x.nextShoreTry && S.buildAvailable(player, yardType)) {
            x.nextShoreTry = S.time + 60.0f;
            int tx, ty; Entity* d = idleDozer();
            if (d && S.shoreSite(player, yardType, x.pos, tx, ty)) {
                Vec2 at = S.buildingCenter(yardType, tx, ty);
                if (dist(at, x.pos) < 12.0f * TILE && g_map.sameGround(d->pos, g_map.nearestFree(at, 6)) && S.cmdBuild(S.refOf(*d), yardType, tx, ty)) continue;
            }
        }
        if (x.nBunker == 0 && pl.money > 4000 && S.buildAvailable(player, bunkerType)) {
            if (buildAt(bunkerType, x.pos, x.pos + xf * (8.0f * TILE), 11)) continue;
        }
        if (x.nWall < (pl.difficulty >= 2 ? 12 : 6)) {
            const float angle = x.nWall * 0.65f;
            buildAt(wallType, x.pos, x.pos + Vec2(std::cos(angle), std::sin(angle)) * (9.0f * TILE), 11);
        }
    }
}

// Home is gone (no Command structure, the old ground lost or too hot): an expansion with a hub or a barracks standing becomes home, and what stands
// there counts as the home base from the next survey on. It is chosen only if the old home keeps no more production and supply than it does, or the
// enemy holds the old home (homeDanger, as relocateBase measures it).
bool AiPlayer::promoteExpansion(float homeDanger, Vec2 dozerAt) {
    Sim& S = g_sim;
    Player& pl = S.players[player];
    if (!on2(F2_EXPAND)) return false;
    int home = 0;
    for (auto& e : S.ents) if (e.alive && e.isBuilding() && e.owner == player && e.constructed && xSlotOf(e.pos) < 0 && e.district < 0 && dist(e.pos, pl.basePos) < 30.0f * TILE) {
        const BuildRole r = e.bt().role;
        if (r == BR_BARRACKS || r == BR_FACTORY || r == BR_SUPPLY) home++;
    }
    int best = -1, bestN = 0;
    for (int i = 0; i < MAX_X; i++) {
        const Expansion& x = xs[i];
        const int n = x.cHub + x.cBar + x.nFac;
        if (x.active && x.firstAt >= 0 && x.cBar + x.cHub > 0 && n > bestN && g_map.sameGround(dozerAt, x.pos)
            && (!on2(F2_WARY) || siteRisk(x.pos) < std::max(homeDanger, 2500.0f))) { best = i; bestN = n; }   // (F2_WARY: never to ground as hot as the home it leaves, or hotter)
    }
    if (best < 0 || (home > bestN && homeDanger < 2500.0f)) return false;
    const Vec2 from = pl.basePos;
    pl.basePos = xs[best].pos; relocatedAt = S.time; relocations++; xPromoted++;
    if (aiDebugX()) fprintf(stderr, "[ai%d t=%.0f] EXPANSION %d is home now: %d,%d -> %d,%d (old home kept %d, expansion %d)\n", player, S.time, best, tileOf(from.x), tileOf(from.y), tileOf(pl.basePos.x), tileOf(pl.basePos.y), home, bestN);
    xs[best] = Expansion(); xs[best].lostAt = S.time - 60.0f;
    return true;
}
