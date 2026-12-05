// One Hour - the Cyber Command Core and Clanker Command Post.
#include "hq.h"
#include "m3d_parts.h"

namespace {
using namespace m3d;
using namespace m3d::pal;

constexpr float PI = 3.14159265f;
constexpr float Z0 = 0.9f;
const float HALF = HQ_TILES * BPX * 0.5f;
const Color SAND = C(0xC3A777), SAND_DARK = C(0xA58D65);
const Color SOOT = C(0x37342F), IRON = C(0x82817A);

void line(Model& m, V3 a, V3 b, float radius, Color c, Mat material = METAL) {
    m.rod(a, b, radius, c).m(material).bev(0.1f).f(F_NOSHADOW);
}

V3 polar(float x, float y, float z, float r, float a) {
    return { x + r * std::cos(a), y + r * std::sin(a), z };
}

void lattice(Model& m, V3 foot, float h, float w, float lean, Color metal, Color light) {
    auto rail = [&](float t, int side) {
        return foot + V3{t * lean + side * w * (1.0f - 0.78f * t), t * lean * 0.25f, t * h};
    };
    for (int side : {-1, 1}) line(m, rail(0, side), rail(1, side), 1.05f, metal);
    for (int i = 0; i < 4; ++i) {
        const float t = i * 0.25f, next = t + 0.25f;
        const int side = (i & 1) ? -1 : 1;
        line(m, rail(t, -side), rail(next, side), 1.0f, metal);
        line(m, rail(next, -1), rail(next, 1), 0.95f, metal);
    }
    const V3 tip = foot + V3{lean, lean * 0.25f, h + 1.0f};
    m.ball(tip.x, tip.y, tip.z, 1.6f, 1.6f, 1.6f, light).m(EMIT).f(F_NOSHADOW);
}

void whip(Model& m, V3 p, float h, float lean, bool cyber) {
    const V3 tip = p + V3{lean, 0, h};
    line(m, p, tip, 1.15f, cyber ? cSteel : IRON);
    line(m, tip + V3{-3.5f, 0, -3.5f}, tip + V3{3.5f, 0, -3.5f}, 1.05f, cyber ? cRoof : kSteel);
    m.ball(tip.x, tip.y, tip.z, 1.25f, 1.25f, 1.25f, cyber ? cGlow : kGlow).m(EMIT).f(F_NOSHADOW);
}

void dish(Model& m, float x, float y, float z, float r, bool cyber) {
    m.cyl('z', x, y, z + 2.7f, r * 0.32f, 2.8f, cyber ? cTrim : kSteel).m(METAL);
    m.ball(x, y, z + 6, r, r, r * 0.4f, cyber ? cRoof : kConc).rx(48);
    m.cyl('z', x, y + r * 0.24f, z + 6 + r * 0.22f, r * 0.84f, 0.55f, cyber ? cWin : kWin).m(METAL).rx(-48);
    line(m, {x - r * 0.74f, y, z + 6}, {x, y + r * 0.62f, z + 6 + r * 0.56f}, 1.0f, cyber ? cRoof : IRON);
    m.ball(x, y + r * 0.62f, z + 6 + r * 0.56f, 1.4f, 1.4f, 1.4f, cyber ? cGlow : kGlow).m(EMIT);
}

void sniperPost(Model& m, int i, bool cyber) {
    const float turn = 45.0f + (i == 0 ? 180 : i == 1 ? 270 : i == 2 ? 90 : 0);
    m.frame(HQ_SNIPER_X[i], HQ_SNIPER_Y[i], 0, turn);
    const float z = HQ_SNIPER_Z;
    if (cyber) {
        m.cyl('z', 0, 0, 2, 10, 1.1f, cTrim).m(METAL);
        m.taper(0, 0, 3, 7.5f, 7.5f, z - 7, 4.4f, 4.4f, cRoof).bev(1.3f);
        m.box(5.7f, 0, 15, 1.5f, 1.5f, 10.5f, cGlow).m(EMIT).f(F_NOSHADOW);
        m.cyl('z', 0, 0, z - 2.9f, 11.5f, 1.6f, OWNER);
        m.cyl('z', 0, 0, z - 0.7f, 11.2f, 0.7f, cRoof);
        m.box(7.8f, 0, z + 1.4f, 1.9f, 7.0f, 1.4f, cWin).m(GLASS);
    } else {
        m.slab(0, 0, 9.4f, 9.4f, Z0, 3.0f, kConc).m(MATTE);
        for (int s : {-1, 1}) for (int t : {-1, 1})
            m.rod({s * 7.0f, t * 7.0f, 3.8f}, {s * 8.6f, t * 8.6f, z - 2}, 1.55f, IRON).m(METAL);
        for (int s : {-1, 1})
            line(m, {-7, s * 7.4f, 5}, {8.5f, s * 8.5f, z - 3}, 1.3f, kSteel);
        m.slab(0, 0, 10.0f, 10.0f, z - 3.8f, 3.8f, kRoof).m(MATTE).t(T_PLANKS, 3.1f, kDark);
        m.box(7.5f, 0, z - 2.5f, 2.6f, 9.5f, 1.6f, OWNER);
        for (int j = -1; j <= 1; ++j)
            m.ball(7.7f, j * 5.8f, z + 1.5f, 2.6f, 3.4f, 2.0f, j ? SAND : SAND_DARK).m(MATTE);
    }
    m.frame(HQ_SNIPER_X[i], HQ_SNIPER_Y[i], z, turn);
    // Standalone construction: trooper() scales its entire input model.
    Model figure;
    Trooper p{};
    p.suit = cyber ? cDark : kHull2; p.armour = cyber ? cRoof : kRoof;
    p.helmet = cyber ? cRoof : kHull; p.pack = cyber ? cMid : kWall2;
    p.head = cyber ? 1 : 2; p.weapon = 2; p.light = cyber ? cGlow : C(0, 0);
    trooper(figure, p, 0);
    // The platform is sized for a standing guard; use the full trooper silhouette without its scaling the compound.
    const float a = turn * PI / 180, ca = std::cos(a), sa = std::sin(a);
    for (Prim q : figure.prims) {
        q.c = {HQ_SNIPER_X[i] + q.c.x * ca - q.c.y * sa, HQ_SNIPER_Y[i] + q.c.x * sa + q.c.y * ca, z + q.c.z};
        q.rz(turn);
        if (q.pn) { q.p0 += (int)m.planes.size(); }
        m.prims.push_back(q);
    }
    m.planes.insert(m.planes.end(), figure.planes.begin(), figure.planes.end());
    m.frame();
}

void perimeter(Model& m, bool cyber) {
    constexpr float edge = 9, far = 183;
    const float spans[][4] = { {edge,edge,far,edge}, {edge,edge,edge,far},
                              {far,edge,far,far}, {edge,far,72,far}, {120,far,far,far} };
    for (const auto& s : spans) {
        const float dx = s[2] - s[0], dy = s[3] - s[1], len = std::hypot(dx, dy);
        const int bays = (int)std::ceil(len / 29.0f);
        for (int i = 0; i <= bays; ++i) {
            const float t = (float)i / bays, x = s[0] + dx * t, y = s[1] + dy * t;
            if (cyber) {
                m.taper(x, y, Z0, 3.0f, 3.0f, 11, 1.8f, 1.8f, cRoof);
                m.box(x, y, 12, 1.8f, 1.8f, 1.1f, cGlow).m(EMIT).f(F_NOSHADOW);
            } else m.slab(x, y, 1.4f, 1.4f, Z0, 12, IRON).m(METAL);
            if (i == bays) continue;
            const float nx = x + dx / bays, ny = y + dy / bays;
            if (cyber) {
                for (float z : {5.0f, 10.0f}) line(m, {x,y,z}, {nx,ny,z}, 1.05f, cGlow, EMIT);
            } else {
                line(m, {x,y,7}, {nx,ny,7}, 0.96f, IRON);
                line(m, {x,y,11}, {nx,ny,11}, 1.05f, kSteel);
                for (int j = 1; j <= 3; ++j) {
                    const float f = j * 0.25f, bx = x + (nx-x)*f, by = y + (ny-y)*f;
                    line(m, {bx-1.5f,by+1,9}, {bx+1.5f,by-1,13.5f}, 0.95f, IRON);
                }
            }
        }
    }
    // Open south gate: posts and a threshold, not a beam across the vehicle lane.
    for (float x : {72.0f, 120.0f}) {
        m.taper(x, far, Z0, 5, 5, 15, 3.5f, 3.5f, cyber ? cRoof : kConc).m(cyber ? PAINT : MATTE);
        m.box(x, far, 12, 4, 4, 1.5f, OWNER);
        m.box(x, far, 17, 3, 3, 1.2f, cyber ? cGlow : kGlow).m(EMIT);
    }
    m.box(HALF, far, 1.2f, 19, 3, 0.25f, cyber ? cSteel : kHaz).m(MATTE).t(T_HAZARD, 3, cyber ? cDark : kDark);
    if (!cyber) for (int s : {-1, 1}) for (int i = 0; i < 8; ++i)
        m.ball(HALF + s * (28 + i * 6.4f), 179, 2.6f + (i % 2) * 0.6f, 3.7f, 3, 2.3f, i % 3 ? SAND : SAND_DARK).m(MATTE);
}

void courtyard(Model& m, bool cyber) {
    footing(m, HALF, HALF, HALF - 1, HALF - 1, cyber, cyber ? 141 : 142);
    m.box(HALF, 152, 1.02f, 18, 34, 0.12f, cyber ? cPave : kPave).m(MATTE).t(T_PANEL, 13).bev(0.1f);
    const float x = HQ_SILO_X, y = HQ_SILO_Y;
    m.cyl('z', x, y, 1.8f, 20, 0.9f, cyber ? cSteel : kConc).m(METAL);
    m.cyl('z', x, y, 2.85f, 17.8f, 0.45f, cyber ? cGlow : kHaz).m(cyber ? EMIT : PAINT);
    m.cyl('z', x, y, 3.35f, 15.2f, 0.6f, cyber ? cRoof : kHull2).t(cyber ? T_PANEL : T_RIBS, 7);
    m.box(x, y, 4.0f, 14.5f, 1.05f, 0.36f, cyber ? cDark : kDark).rz(cyber ? -24 : 12);
    for (float s : {-1, 1}) m.box(x, y + s * 7, 4.15f, 4.8f, 1.35f, 0.5f, cyber ? cTrim : kHaz).rz(cyber ? -24 : 12);
    for (int i = 0; i < HQS_COUNT; ++i) {
        const float px = HQ_STATION_X[i], py = HQ_STATION_Y[i];
        const float z = HQ_STATION_Z;
        if (cyber) m.cyl('z', px, py, (Z0 + z - 3) * 0.5f, 13, (z - 3 - Z0) * 0.5f, cWall, 0.74f);
        else m.taper(px, py, Z0, 11, 11, z - 3 - Z0, 8.8f, 8.8f, kConc).m(MATTE).t(T_BRICK, 5);
        m.cyl('z', px, py, z - 2.1f, 10, 1.05f, cyber ? cGlow : kHaz).m(cyber ? EMIT : PAINT);
        m.cyl('z', px, py, z - 0.65f, 8.2f, 0.65f, cyber ? cTrim : kSteel).m(METAL);
    }
    perimeter(m, cyber);
    for (int i = 0; i < HQ_SNIPER_POSTS; ++i) sniperPost(m, i, cyber);
}

void halo(Model& m, float x, float y, float z) {
    constexpr int segments = 20;
    for (int i = 0; i < segments; ++i) {
        const float a = i * 2 * PI / segments, b = (i + 1) * 2 * PI / segments;
        line(m, polar(x,y,z,22,a), polar(x,y,z,22,b), 1.85f, cGlow, EMIT);
    }
    for (int i = 0; i < 4; ++i) {
        const float a = (i + 0.5f) * PI / 2;
        const V3 p = polar(x,y,z - 1,22,a);
        m.box(p.x,p.y,p.z,4.0f,2.7f,1.5f,cRoof).rz(a * 180 / PI + 90);
    }
}

void cyberBase(Model& m) {
    m.dirt = 0.10f;
    courtyard(m, true);
    const float x = HALF, y = 72;
    m.cyl('z', x,y,3,24,2.1f,cWall2).m(MATTE);
    m.cyl('z', x,y,10,20,5,cWall,0.84f).t(T_PANEL,9);
    m.cyl('z', x,y,18.5f,17.5f,3.5f,cGlass,0.95f).m(GLASS).t(T_WINDOWS,7,cWin);
    m.cyl('z', x,y,23,18,1.25f,OWNER);
    m.cyl('z', x,y,31,13.5f,7,cRoof,0.60f);
    m.cyl('z', x,y,40,8.35f,2.4f,cTrim,0.88f).m(METAL);
    m.cyl('z', x,y,46,7.6f,3.8f,cHull,0.3f);
    m.dome(x,y,49.5f,4.3f,4.3f,5.0f,cRoof);
    m.ball(x,y,54.8f,1.5f,1.5f,1.4f,cGlow).m(EMIT);
    halo(m,x,y,46);
    for (int i = 0; i < 3; ++i) {
        const float a = (i + 0.5f) * 2 * PI / 3;
        line(m, polar(x,y,5,22,a), polar(x,y,39,9,a), 2.6f, cRoof, PAINT);
    }
    // The anti-nuke lens faces the clear approach over the courtyard.
    m.cyl('y',x,y+12,33,7.3f,3.0f,cTrim).m(METAL);
    m.ball(x,y+14.7f,33,5.8f,2.5f,5.8f,cWin).m(GLASS);
    m.ball(x,y+16.7f,33,2.8f,1.3f,2.8f,cGlow).m(EMIT);
    for (int s : {-1,1}) {
        const float px = x + s * 46, py = 95;
        const bool comms = s < 0;
        const float angle = std::atan2(py - y, px - x) * 180 / PI;
        m.frame(x,y,0,angle);
        m.box(26,0,12,14,5.2f,1.5f,cRoof);
        m.box(26,0,16,14,4.8f,3.0f,cGlass).m(GLASS).t(T_WINDOWS,6,cWin);
        m.box(26,0,19.4f,14,5.1f,0.55f,cHull2);
        m.frame();
        m.ball(px,py,6,22,17,5.5f,cWall2);
        m.ball(px,py,11,21,16,7.0f,comms ? cWin : cTrim).m(GLASS);
        m.dome(px,py,12,21.5f,16.5f,comms ? 12 : 10,cRoof);
        m.box(px,py+10,comms ? 21 : 19,8,3,0.75f,OWNER).rx(-20);
        if (comms) {
            dish(m,px-7,py-3,22,7.6f,true);
            lattice(m,{px+9,py-5,21},18,3.5f,0,cSteel,cGlow);
            whip(m,{px+4,py+7,22},14,-2,true);
            whip(m,{px-12,py+5,19},11,-3,true);
        } else {
            m.box(px,py+13.9f,8.6f,11,3.5f,7.6f,cHull2);
            m.box(px,py+17.6f,8.8f,9.2f,0.55f,6.9f,cDark).t(T_RIBS,3.4f,cMid);
            m.box(px,py+17.9f,16.4f,10.3f,0.6f,1.1f,cGlow).m(EMIT);
            dish(m,px-5,py-3,20,5.5f,true);
            whip(m,{px+9,py+1,21},11,3,true);
        }
    }
}

void clankerBase(Model& m) {
    m.dirt = 0.36f;
    courtyard(m, false);
    // Offset masonry keep: concrete batter, brick storey and iron crown.
    m.taper(74,69,Z0,27,23,12,24,21,kConc).m(MATTE).t(T_BRICK,7);
    m.slab(74,68,24,21,12,19,kBrick).m(MATTE).t(T_BRICK,7,SOOT);
    m.slab(74,68,26,22.6f,30.6f,3.2f,kConc).m(MATTE);
    m.slab(74,68,22,18,33.6f,3.0f,kWall2).t(T_PANEL,9,kDark);
    m.box(73,76,37.2f,15,5.0f,0.6f,OWNER);
    for (float xx : {56.0f,68.0f,80.0f,92.0f}) {
        m.box(xx,90.0f,24,4.5f,1.5f,2.5f,SOOT);
        m.box(xx,91.3f,24.3f,3.5f,0.6f,1.2f,kLit).m(EMIT);
    }
    m.box(74,91,8,8,1.25f,7,kDark).m(MATTE).t(T_RIBS,3.3f,kSteel);
    m.box(74,91.7f,16,10,1,1.35f,kHaz).t(T_HAZARD,3,kDark);
    // Chimney lip and hood; a dark mouth reads without baking stationary smoke.
    m.cyl('z',79,60,42,7.2f,8.2f,kRust,0.82f).t(T_PANEL,6,SOOT);
    m.cyl('z',79,60,48.2f,7.0f,1.05f,IRON).m(METAL);
    m.cyl('z',79,60,50.3f,7.1f,1.4f,SOOT).m(METAL);
    m.cyl('z',79,60,51.6f,5.1f,0.3f,kDark).m(MATTE);
    m.ball(85,62,52.2f,2.35f,2.35f,2.5f,kGlow).m(EMIT);
    lattice(m,{57,76,33},18,6,-6,IRON,kGlow);
    whip(m,{93,78,34},14,4,false);
    whip(m,{95,68,34},11,2,false);

    // The east barracks is a long ribbed half-cylinder, with personnel doors on the gable.
    constexpr float hx = 130, hy = 72, h = 19, w = 18, len = 26;
    std::vector<P2> arch;
    for (int i = 0; i <= 10; ++i) {
        const float a = PI * i / 10;
        arch.push_back({hx + w * std::cos(a), Z0 + h * std::sin(a)});
    }
    m.profileY(arch,hy-len,hy+len,kRoof).t(T_RIBS,3.0f,kRust).bev(0.6f);
    for (int i = 0; i < 4; ++i) {
        const float yy = hy - 18 + i * 12;
        const float a = 0.63f;
        m.box(hx+w*std::cos(a),yy,Z0+h*std::sin(a),0.9f,3.9f,2.7f,kWall2).ry(-42);
    }
    m.box(hx,hy+len+0.4f,7,6.5f,0.8f,6,kWall2).t(T_PANEL,4);
    m.box(hx,hy+len+0.9f,15.3f,8,1,1.3f,OWNER);
    m.box(hx+9,hy+len+0.8f,10,2.3f,0.9f,1.6f,kGlow).m(EMIT);
    dish(m,127,55,18,7,false);
    whip(m,{136,64,18},18,3,false);
    whip(m,{128,77,19},11,-2,false);

    // The motor pool sits lower and farther forward, facing the south gate.
    m.slab(55,132,23,16,Z0,16,kWall2).t(T_PANEL,7,kDark);
    m.taper(55,132,16,24,17,4,25,14,kRoof,-1,-3).t(T_RIBS,3.5f,kRust);
    m.box(55,149,8.4f,16,1.2f,7.5f,kDark).t(T_RIBS,3.0f,kSteel);
    m.box(55,149.8f,17,19,1.0f,1.3f,kHaz).t(T_HAZARD,3,kDark);
    for (float xx : {34.0f,76.0f}) m.box(xx,149,13.8f,1.8f,0.8f,1.4f,kGlow).m(EMIT);
    m.box(50,132,20,11,4,0.8f,OWNER).rx(-9);
    whip(m,{40,125,19},14,-4,false);
    // Interceptor rack on the separate east apron.
    m.taper(133,130,Z0,14,10,6,10,8,kConc).m(MATTE);
    for (int i = -1; i <= 1; ++i) {
        const float yy = 130 + 5.1f * i;
        line(m,{124,yy,7},{141,yy,17},2.6f,kSteel);
        m.rod({126,yy,9},{141,yy,18},1.7f,kRoof).m(PAINT);
        m.rod({141,yy,18},{145,yy,20.4f},1.7f,kHaz,0.15f).m(PAINT);
    }
}

float domeHeight(float x, float y) {
    const float dx = x - HALF, dy = y - HALF;
    return HQ_DOME_H * std::sqrt(std::max(0.0f, 1 - (dx*dx + dy*dy) / (HQ_DOME_R*HQ_DOME_R)));
}

void domePorts(Model& m, bool cyber) {
    for (int i = 0; i < HQS_COUNT; ++i) {
        const float x = HQ_STATION_X[i], y = HQ_STATION_Y[i];
        const float z = std::max(HQ_STATION_Z, domeHeight(x, y));
        const float a = std::atan2(y-HALF, x-HALF);
        // The collar bridges the sloping shell to the horizontal turntable.
        m.frame(x,y,z,a * 180 / PI);
        if (cyber) {
            m.cyl('z',0,0,-4,12.5f,4.5f,cWall2,0.9f);
            m.cyl('z',0,0,0.5f,11.1f,1.0f,cRoof).m(METAL);
            m.cyl('z',0,0,1.4f,9.4f,0.45f,cGlow).m(EMIT).f(F_NOSHADOW);
            m.cyl('z',0,0,1.85f,7.7f,0.25f,cDark).m(MATTE);
        } else {
            m.taper(0,0,-9,13,13,10,10.7f,10.7f,kRust).t(T_PANEL,6,SOOT);
            m.box(0,0,1.2f,10.5f,11,1.0f,IRON).m(METAL);
            m.box(0,0,2.15f,8.7f,9.0f,0.28f,kGlow).m(EMIT).f(F_NOSHADOW);
            m.box(0,0,2.43f,7.0f,7.6f,0.24f,kDark).m(MATTE);
        }
        m.frame();
    }
}

// The signals farm: tall masts and dishes all along the inside of the fence, between the towers and the gun pedestals.
void antennaFarm(Model& m, bool cyber) {
    const Color metal = cyber ? cRoof : kSteel, light = cyber ? cGlow : kGlow;
    const float at[8][3] = { {14,56,46}, {14,138,38}, {178,56,40}, {178,138,48}, {60,180,32}, {134,180,36}, {80,12,50}, {114,12,38} };
    for (int i = 0; i < 8; ++i) {
        lattice(m, {at[i][0], at[i][1], Z0}, at[i][2], 5.5f, (i & 1) ? 1.5f : -1.5f, metal, light);
        whip(m, {at[i][0] + ((i & 1) ? -7.0f : 7.0f), at[i][1] + 5, Z0}, at[i][2] * 0.62f, (i % 3 - 1) * 2.0f, cyber);
    }
    dish(m, 36, 182, Z0, 7, cyber);
    dish(m, 158, 182, Z0, 6, cyber);
}

void cyberShell(Model& m) {
    constexpr float seat = 0.9f;
    m.dome(HALF,HALF,seat,HQ_DOME_R,HQ_DOME_R,HQ_DOME_H-seat,C(0x8595A8)).m(METAL).t(T_PANEL,12,C(0x46546A)).bev(0.7f);
    for (int i = 0; i < 8; ++i) {
        const float a = (i + 0.5f) * PI / 4;
        auto point = [&](int j) {
            const float t = 0.20f + j * 0.195f;
            return polar(HALF,HALF,seat+(HQ_DOME_H-seat)*std::cos(t),HQ_DOME_R*std::sin(t),a);
        };
        for (int j = 0; j < 7; ++j) {
            const V3 p = point(j), q = point(j+1);
            line(m,p,q,j < 2 ? 1.0f : 2.15f,cRoof,METAL);
            if (j >= 3 && j <= 5) line(m,p+V3{0,0,1.9f},q+V3{0,0,1.9f},1.05f,cGlow,EMIT);
        }
    }
    m.cyl('z',HALF,HALF,57.5f,13,2,cTrim).m(METAL);
    m.cyl('z',HALF,HALF,60,9,0.8f,OWNER);
    for (int s : {-1,1}) { whip(m,{HALF+s*16.0f,HALF-4,56},22,s*3.0f,true); whip(m,{HALF+s*7.0f,HALF+10,57},15,s*1.5f,true); }
    domePorts(m,true);
}

void clankerShell(Model& m) {
    m.dome(HALF,HALF,Z0,HQ_DOME_R,HQ_DOME_R,HQ_DOME_H-Z0,kRust).m(PAINT).t(T_NOISE,8,C(0x593E31));
    // Twelve separate shoulder plates over the dark inner skin. Each has an angular crown, seam, and bolts.
    for (int i = 0; i < 12; ++i) {
        const float a = i * PI / 6, turn = a * 180 / PI;
        m.frame(HALF,HALF,0,turn);
        const Color plate = i % 4 == 1 ? kHull2 : i % 3 == 0 ? C(0xAE6940) : kRust;
        m.profileY({{19,36},{58,21},{76,5},{84,5},{80,24},{69,37},{53,51},{27,58}},-8,8,plate)
            .m(PAINT).t(T_PANEL,10,SOOT).bev(1.5f);
        line(m,{18,0,58},{51,0,52},2.4f,kSteel);
        line(m,{51,0,52},{67,0,39},2.4f,kSteel);
        line(m,{67,0,39},{80,0,27},2.4f,kSteel);
        for (int s : {-1,1}) {
            m.ball(49,s*6.2f,53,1.75f,1.75f,1.6f,IRON).m(METAL);
            m.ball(72,s*6.0f,33.5f,1.65f,1.65f,1.6f,IRON).m(METAL);
        }
        m.frame();
    }
    m.taper(HALF,HALF,51,27,20,9,18,14,kHull2).rz(16).t(T_PANEL,8,SOOT);
    m.box(HALF,HALF,60.5f,11,6,0.7f,OWNER).rz(16);
    for (int s : {-1,1}) { whip(m,{HALF+s*17.0f,HALF-5,58},22,s*3.0f,false); whip(m,{HALF+s*8.0f,HALF+9,59},15,s*1.5f,false); }
    domePorts(m,false);
}

void cyberHQ(Model& m, int state) { cyberBase(m); antennaFarm(m, true); if (state == 1) cyberShell(m); }
void clankerHQ(Model& m, int state) { clankerBase(m); antennaFarm(m, false); if (state == 1) clankerShell(m); }

// All heads pivot at the origin and use the same floor as their emplacements.
template<bool Cyber, HqStation Kind> void head(Model& m, int) {
    m.ground = false;
    const float z = HQ_STATION_Z;
    const Color shell = Cyber ? cRoof : kHull, dark = Cyber ? cDark : kDark;
    const Color metal = Cyber ? cSteel : kSteel, lamp = Cyber ? cGlow : kGlow;
    m.cyl('z',0,0,z+0.9f,7.4f,0.9f,metal).m(METAL);
    if (Cyber) m.taper(-1,0,z+1.8f,6.6f,6.4f,4.8f,5.1f,4.8f,shell).bev(1.15f);
    else m.box(-1,0,z+4.2f,6.1f,6.6f,2.4f,shell).t(T_PANEL,5,dark);
    m.box(-3.0f,0,z+6.75f,2.5f,3.3f,0.35f,OWNER);
    if (Kind == HQS_AA_W) {
        for (int s : {-1,1}) {
            const float y = s * 5.4f;
            if (Cyber) m.rod({-9,y,z+6},{12,y,z+12},3.6f,shell,0.87f).bev(0.6f);
            else m.box(1,y,z+8.5f,10.7f,3.65f,3.25f,shell).ry(-16).t(T_PANEL,5,dark);
            m.cyl('x',11.5f,y,z+11.6f,2.8f,1.35f,metal).ry(-16).m(METAL);
            m.cyl('x',12.8f,y,z+11.95f,1.65f,0.55f,lamp).ry(-16).m(EMIT);
        }
    } else if (Kind == HQS_AT) {
        m.cyl('x',8,0,z+7.3f,3.4f,5.5f,shell).m(METAL);
        m.cyl('x',19,0,z+7.3f,2.0f,10.5f,metal,0.82f).m(METAL);
        m.box(29,0,z+7.3f,2.4f,2.8f,2.4f,dark).bev(Cyber ? 0.65f : 0.25f);
        m.cyl('x',31.5f,0,z+7.3f,1.45f,0.35f,Cyber ? lamp : SOOT).m(Cyber ? EMIT : MATTE);
    } else if (Kind == HQS_AI) {
        m.box(3,0,z+7.4f,5.3f,7.2f,2.9f,shell).bev(Cyber ? 1 : 0.5f);
        for (int i = -1; i <= 1; ++i) {
            const float zz = z+7.3f+(i == 0 ? 2.3f : 0);
            m.cyl('x',11.5f,i*3.1f,zz,1.24f,5.2f,metal).m(METAL);
            m.cyl('x',16.4f,i*3.1f,zz,1.35f,0.75f,dark).m(METAL);
        }
        m.box(0,-5.4f,z+10.4f,2.4f,1.0f,0.65f,lamp).m(EMIT);
    } else {
        m.taper(5,0,z+4.2f,16,6.8f,8.1f,14.9f,5.5f,shell).bev(Cyber ? 1.35f : 0.4f).t(T_PANEL,7,dark);
        m.box(-4,0,z+12.65f,6,3.8f,0.4f,OWNER);
        m.box(20.6f,0,z+8.0f,2.0f,6.35f,3.6f,metal).m(METAL);
        for (int s : {-1,1}) {
            m.cyl('x',22.7f,s*2.8f,z+8.2f,2.4f,0.7f,dark);
            m.box(8,s*6.5f,z+8.1f,9,0.6f,0.95f,Cyber ? lamp : kHaz).m(Cyber ? EMIT : PAINT);
        }
    }
}

}  // namespace

M3D_BUILD(B_C_HQ, cyberHQ)
M3D_BUILD(B_K_HQ, clankerHQ)
M3D_PROP("head.c_hqaa", (head<true,HQS_AA_W>))
M3D_PROP("head.c_hqat", (head<true,HQS_AT>))
M3D_PROP("head.c_hqai", (head<true,HQS_AI>))
M3D_PROP("head.c_hqsea", (head<true,HQS_SEA>))
M3D_PROP("head.k_hqaa", (head<false,HQS_AA_W>))
M3D_PROP("head.k_hqat", (head<false,HQS_AT>))
M3D_PROP("head.k_hqai", (head<false,HQS_AI>))
M3D_PROP("head.k_hqsea", (head<false,HQS_SEA>))
