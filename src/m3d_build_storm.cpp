// Storm Island: the neutral garrison's coastal strongpoint - the Command Core and its four indestructible production bases
// (barracks, factory, airbase, harbor). Weathered basalt and gunmetal against pale ash concrete, brass and dim teal lamps.
#include "m3d_parts.h"
#include <cmath>
using namespace m3d;
namespace {

const Color sBase = C(0x4A5557), sWall = C(0x6D7C79), sRoof = C(0xA6B3AA), sDark = C(0x28363B);
const Color sCopper = C(0xC09858), sLight = C(0xDBD5B8), sWater = C(0x3F6670), sGlow = C(0x8FE3CF);
const Color sRust = C(0x7E4A32), sSteel = C(0x8B979C), sPave = C(0x3F4B50), sBrass = C(0xB79254);

Prim& bx(Model& m, float x0, float x1, float y0, float y1, float z0, float z1, Color c) {
    return m.slab((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (x1 - x0) * 0.5f, (y1 - y0) * 0.5f, z0, z1 - z0, c);
}
void stormPad(Model& m, float inset, int seed) {
    m.plan({{inset + 14, 3}, {96 - inset - 14, 3}, {96 - 3, inset + 14}, {96 - 3, 96 - inset - 14},
            {96 - inset - 14, 96 - 3}, {inset + 14, 96 - 3}, {3, 96 - inset - 14}, {3, inset + 14}},
           0, 3, sBase).m(MATTE).t(T_PAD, 16).bev(0.35f).seed((float)seed);
}
void stormRail(Model& m, float x0, float x1, float y, float z) {
    bx(m, x0, x1, y - 0.35f, y + 0.35f, z, z + 0.55f, sSteel).m(METAL).bev(0.12f).f(F_NOSHADOW);
    for (float x = x0 + 2; x < x1; x += 8.0f) m.cyl('z', x, y, z + 0.55f, 0.45f, 1.4f, sDark).m(METAL).bev(0.12f).f(F_NOSHADOW);
}
void stormLamp(Model& m, float x, float y, float h, Color lit) {
    m.cyl('z', x, y, h * 0.5f, 0.55f, h * 0.5f, sDark).m(METAL).bev(0.2f);
    m.box(x, y, h + 0.4f, 1.8f, 1.8f, 0.4f, sCopper).m(METAL).bev(0.1f);
    m.ball(x, y, h + 1.5f, 1.1f, 1.1f, 0.9f, lit).m(EMIT).f(F_NOSHADOW);
}
void stormSandbags(Model& m, float x, float y, int n, float a) {
    for (int i = 0; i < n; i++) {
        const float u = (i - (n - 1) * 0.5f) * 4.6f;
        const float px = x + std::cos(a) * u, py = y + std::sin(a) * u;
        m.ball(px, py, 1.9f, 2.3f, 1.8f, 1.3f, C(0x8E8868)).m(MATTE).t(T_NOISE, 2.0f, C(0x6E6A52)).bev(0.2f);
        if (i & 1) m.ball(px, py, 3.4f, 2.0f, 1.7f, 1.1f, C(0x827C5E)).m(MATTE).bev(0.2f);
    }
}
void stormCrate(Model& m, float x, float y, float s, Color c) {
    m.slab(x, y, s, s, 0.9f, s * 0.9f, c).m(MATTE).t(T_PLANKS, 2.2f, sDark).bev(0.3f);
    m.slab(x, y, s * 0.86f, 0.5f, 0.9f + s * 0.9f, 0.5f, sCopper).m(METAL).bev(0.1f);
}
void stormTank(Model& m, float x, float y, float r, float h, Color c, Color band) {
    m.cyl('z', x, y, 0.9f + h * 0.5f, r, h * 0.5f, c).m(METAL).t(T_PANEL, 4, sDark).bev(0.45f);
    m.cyl('z', x, y, 0.9f + h + 0.35f, r * 0.94f, 0.4f, band).m(METAL).bev(0.15f);
    m.cyl('z', x, y, 2.4f, r + 0.35f, 0.5f, band).m(METAL).t(T_BAND, 1.2f, sDark).bev(0.1f);
    for (int k = 0; k < 3; k++) m.rod({ x + r * 0.4f, y + r * 0.4f, 1.0f }, { x + r * 0.4f, y + r * 0.4f, 0.9f + h + 0.3f }, 0.25f, sSteel).m(METAL).f(F_NOSHADOW);
}
void stormMast(Model& m, float x, float y, float h) {
    for (int k = 0; k < 2; k++) {
        const float ox = k ? 1.6f : -1.6f;
        m.rod({ x + ox, y, 0.9f }, { x + ox * 0.4f, y, h }, 0.55f, sDark).m(METAL);
    }
    for (int k = 1; k <= 3; k++) {
        const float z = 0.9f + (h - 0.9f) * k / 3.5f, w = 1.9f - k * 0.35f;
        m.rod({ x - w, y, z }, { x + w, y, z + 2.2f }, 0.35f, sCopper).m(METAL).f(F_NOSHADOW);
    }
    m.ball(x, y, h + 1.3f, 1.25f, 1.25f, 1.25f, sCopper).m(EMIT).f(F_NOSHADOW);
}

// 3x3: a low billet block and a second wing round a drill yard, with a corner watchtower and range targets.
void stormBarracks(Model& m, int) {
    m.dirt = 0.35f;
    stormPad(m, 0, 521);
    // main billet: long ribbed-roof hall, doors and slit windows along the front (south) wall
    bx(m, 14, 66, 16, 44, 3, 17, sWall).m(MATTE).t(T_BRICK, 5.0f, sDark).bev(0.35f);
    m.profileY({{ 13, 17 }, { 40, 27 }, { 67, 17 }}, 12, 48, sRoof).m(METAL).t(T_RIBS, 3.2f, sDark).bev(0.3f);
    bx(m, 18, 62, 30, 34, 26.5f, 28.0f, sDark).m(METAL).t(T_GRILLE, 2.5f, sSteel).bev(0.1f);
    for (float x : { 20.0f, 30.0f, 40.0f, 50.0f, 60.0f }) bx(m, x - 2.6f, x + 2.6f, 44, 44.6f, 8.5f, 12.5f, sDark).m(GLASS).t(T_WINDOWS, 1.6f, sGlow).bev(0.1f);
    bx(m, 35, 45, 44, 45.0f, 3.0f, 13.0f, sDark).m(METAL).t(T_PANEL, 2.0f, sSteel).bev(0.2f);
    bx(m, 34, 46, 45.0f, 45.7f, 13.0f, 14.0f, sCopper).m(METAL).bev(0.1f);
    m.ball(40, 46.0f, 15.4f, 1.1f, 0.7f, 1.1f, sGlow).m(EMIT).f(F_NOSHADOW);
    // roof vent and a stovepipe, the garrison banner pole
    m.cyl('z', 25, 29, 29.5f, 2.1f, 3.0f, sDark).m(METAL).t(T_BAND, 1.4f, sCopper).bev(0.2f);
    m.cyl('z', 56, 27, 30.5f, 1.25f, 4.2f, sRust).m(METAL).bev(0.15f);
    m.rod({ 60, 18, 24 }, { 60, 18, 58 }, 0.5f, sDark).m(METAL).f(F_NOSHADOW);
    bx(m, 49.2f, 60, 17.7f, 18.3f, 46, 56, OWNER).m(PAINT).bev(0.15f);
    // second wing (east): shorter hall at right angles
    bx(m, 68, 88, 30, 62, 3, 14.5f, sWall).m(MATTE).t(T_BRICK, 5.0f, sDark).bev(0.35f);
    m.profileX({{ 68.2f, 14.5f }, { 78, 22.5f }, { 87.8f, 14.5f } }, 29, 63, sRoof).m(METAL).t(T_RIBS, 3.0f, sDark).bev(0.3f);
    bx(m, 78.6f, 88, 40, 52, 6, 10.5f, sDark).m(GLASS).t(T_WINDOWS, 1.8f, sGlow).bev(0.1f);
    // corner watchtower: tapered stone shaft, timber gallery, glazed cab, tin roof and searchlight
    const float tx = 18, ty = 72;
    m.taper(tx, ty, 3, 9, 9, 27, 6.4f, 6.4f, sWall).m(MATTE).t(T_BRICK, 4.5f, sDark).bev(0.45f);
    bx(m, tx - 10, tx + 10, ty - 10, ty + 10, 28.5f, 30.5f, sDark).m(METAL).t(T_PANEL, 3.0f, sSteel).bev(0.25f);
    for (int k = 0; k < 4; k++) {
        const float a = k * 1.5708f;
        m.box(tx + std::cos(a) * 7.6f, ty + std::sin(a) * 7.6f, 36.5f, std::cos(a) > 0.5f || std::cos(a) < -0.5f ? 0.5f : 6.4f, std::sin(a) > 0.5f || std::sin(a) < -0.5f ? 0.5f : 6.4f, 4.0f, sDark).m(GLASS).bev(0.1f);
    }
    m.cyl('z', tx, ty, 42.0f, 9.2f, 2.0f, sRoof).m(METAL).t(T_PANEL, 3.0f, sDark).bev(0.3f);
    m.ball(tx, ty, 47.2f, 2.0f, 2.0f, 1.5f, sGlow).m(EMIT).f(F_NOSHADOW);
    m.ball(tx + 6.6f, ty + 5.5f, 34.4f, 1.6f, 1.6f, 1.6f, sLight).m(EMIT).f(F_NOSHADOW);
    // drill yard (south-west): sandbag arcs, crates, range boards
    stormSandbags(m, 34, 68, 7, 0.15f);
    stormSandbags(m, 22, 56, 5, 1.45f);
    for (float x : { 46.0f, 54.0f, 62.0f }) {
        m.rod({ x, 64, 3 }, { x, 64, 15 }, 0.45f, sDark).m(METAL).f(F_NOSHADOW);
        bx(m, x - 3.4f, x + 3.4f, 63.4f, 64.2f, 9, 15, C(0xC8B88E)).m(MATTE).bev(0.15f);
        m.ball(x, 63.2f, 12.2f, 1.0f, 0.25f, 1.0f, C(0x8E3A2E)).m(PAINT);
    }
    stormCrate(m, 76, 74, 4.6f, C(0x6E6A4E));
    stormCrate(m, 84, 70, 3.8f, C(0x77704E));
    stormLamp(m, 66, 76, 15, sGlow);
    stormLamp(m, 12, 48, 15, sGlow);
    stormRail(m, 38, 60, 82, 3.0f);
}

// 3x3: an assembly hall with a roller door and roof vents, a gantry crane, fuel store and a hull on the apron.
void stormFactory(Model& m, int) {
    m.dirt = 0.4f;
    stormPad(m, 1, 733);
    // main hall
    bx(m, 12, 62, 12, 56, 3, 22, sWall).m(MATTE).t(T_BRICK, 5.2f, sDark).bev(0.4f);
    m.profileY({{ 11, 22 }, { 37, 33 }, { 63, 22 }}, 10, 58, sRoof).m(METAL).t(T_RIBS, 3.4f, sDark).bev(0.35f);
    bx(m, 16, 58, 30, 36, 32.2f, 34.0f, sDark).m(METAL).t(T_GRILLE, 2.8f, sSteel).bev(0.1f);
    // banding and blown-out windows high on the south wall
    bx(m, 12.4f, 62.0f, 55.6f, 56.2f, 18.5f, 20.0f, sCopper).m(METAL).bev(0.1f);
    for (float x : { 20.0f, 32.0f, 44.0f, 55.0f }) bx(m, x - 4.2f, x + 4.2f, 55.5f, 56.2f, 10.2f, 14.6f, sDark).m(GLASS).t(T_WINDOWS, 2.0f, sGlow).bev(0.1f);
    // big segmented roller door on the south face, hazard-striped lintel, and a dim interior beyond
    bx(m, 22, 48, 55.7f, 56.6f, 3, 15.5f, C(0x1E2A2E)).m(MATTE).bev(0.1f);
    for (int k = 0; k < 5; k++) bx(m, 22.6f, 47.4f, 56.4f, 57.0f, 3.4f + k * 2.4f, 4.8f + k * 2.4f, sSteel).m(METAL).t(T_PANEL, 2.0f, sDark).bev(0.05f);
    bx(m, 21, 49, 56.0f, 57.4f, 15.5f, 17.4f, C(0xE0B544)).m(METAL).t(T_HAZARD, 2.4f, sDark).bev(0.15f);
    // roof vents, chimney stacks and steam pipes
    for (float x : { 20.0f, 30.0f, 52.0f }) {
        m.cyl('z', x, 30, 36.2f, 2.3f, 3.0f, sDark).m(METAL).t(T_BAND, 1.4f, sCopper).bev(0.2f);
        m.cyl('z', x, 30, 39.7f, 2.6f, 0.4f, sSteel).m(METAL).bev(0.1f);
    }
    m.cyl('z', 58, 20, 38.0f, 2.0f, 15.0f, sRust).m(METAL).t(T_BAND, 1.8f, sDark).bev(0.2f);
    m.cyl('z', 58, 20, 54.0f, 2.5f, 1.0f, sDark).m(METAL).bev(0.1f);
    m.rod({ 58, 20, 46 }, { 46, 34, 39 }, 1.1f, sCopper).m(METAL).bev(0.2f);
    // gantry crane straddling the east apron
    const float gx0 = 66, gx1 = 88, gy = 70;
    for (float x : { gx0, gx1 }) {
        m.rod({ x, gy - 7, 3 }, { x, gy - 7, 35 }, 1.05f, sDark).m(METAL);
        m.rod({ x, gy + 7, 3 }, { x, gy + 7, 35 }, 1.05f, sDark).m(METAL);
        m.rod({ x, gy - 7, 18 }, { x, gy + 7, 18 }, 0.65f, sCopper).m(METAL).f(F_NOSHADOW);
        m.rod({ x, gy - 7, 3 }, { x, gy + 7, 18 }, 0.55f, sDark).m(METAL).f(F_NOSHADOW);
    }
    bx(m, gx0 - 2, gx1 + 2, gy - 2.2f, gy + 2.2f, 35, 37.6f, C(0xD8B348)).m(METAL).t(T_HAZARD, 2.6f, sDark).bev(0.2f);
    bx(m, 72, 81, gy - 1.8f, gy + 1.8f, 32.0f, 35.0f, sDark).m(METAL).t(T_PANEL, 2.0f, sCopper).bev(0.25f);
    m.rod({ 76.5f, gy, 32 }, { 76.5f, gy, 22.5f }, 0.35f, sSteel).m(METAL).f(F_NOSHADOW);
    m.slab(76.5f, gy, 4.6f, 3.2f, 17.5f, 5.0f, sWall).m(METAL).t(T_PANEL, 2.2f, sDark).bev(0.4f);   // an engine block under the hook
    // hull under assembly on the apron (south-east): track pods, sloped glacis, turret ring
    const float hx = 74, hy = 84;
    for (int s = -1; s <= 1; s += 2) bx(m, hx - 12, hx + 12, hy + s * 4.8f - 2.2f, hy + s * 4.8f + 2.2f, 3.0f, 6.6f, C(0x2A2C2C)).m(RUBBER).t(T_TREAD, 2.0f, sDark).bev(0.4f);
    m.slab(hx, hy, 12.5f, 6.4f, 5.8f, 3.4f, sWall).m(METAL).t(T_PANEL, 4.0f, sDark).bev(0.45f);
    m.taper(hx - 2, hy, 9.0f, 6.0f, 4.6f, 3.0f, 4.6f, 3.6f, sBase).m(METAL).t(T_PANEL, 3.0f, sSteel).bev(0.3f);
    m.cyl('z', hx - 2, hy, 12.8f, 3.6f, 1.4f, sRoof).m(METAL).bev(0.3f);
    m.box(hx - 2, hy, 13.2f, 5.6f, 0.5f, 0.5f, sCopper).m(METAL);
    // fuel farm and clutter along the north wall
    stormTank(m, 16, 72, 5.6f, 11, sRust, sCopper);
    stormTank(m, 30, 76, 4.2f, 8, sWall, sCopper);
    for (int k = 0; k < 5; k++) m.cyl('z', 46.0f + (k % 3) * 4.4f, 72.0f + (k / 3) * 4.2f, 3.2f, 2.1f, 2.4f, k == 2 ? sRust : sDark).m(METAL).bev(0.3f);
    stormCrate(m, 54, 82, 4.4f, C(0x6A6A52));
    stormLamp(m, 64, 90, 16, sGlow);
    stormLamp(m, 10, 80, 16, sGlow);
    stormRail(m, 42, 60, 90, 3.0f);
}

// 3x3: control tower and radar to the west, hangar, a marked helipad to the east, fuel bowser and perimeter lights.
void stormAirbase(Model& m, int) {
    m.dirt = 0.3f;
    stormPad(m, 0, 947);
    // helipad deck (east/south): a raised pale apron with a painted ring and H
    m.cyl('z', 70, 66, 3.3f, 24.0f, 0.6f, sPave).m(MATTE).t(T_PANEL, 8, sBase).bev(0.3f);
    m.cyl('z', 70, 66, 3.95f, 20.0f, 0.22f, sRoof).bev(0.1f);
    m.cyl('z', 70, 66, 4.22f, 17.2f, 0.35f, sDark).bev(0.1f);
    m.cyl('z', 70, 66, 4.5f, 15.8f, 0.25f, sWall).bev(0.1f);
    bx(m, 61, 65, 62, 70, 4.6f, 4.9f, sBrass).m(PAINT);
    bx(m, 75, 79, 62, 70, 4.6f, 4.9f, sBrass).m(PAINT);
    bx(m, 65, 75, 64.8f, 67.2f, 4.6f, 4.9f, sBrass).m(PAINT);
    for (int k = 0; k < 8; k++) {
        const float a = k * 0.7854f;
        m.ball(70 + std::cos(a) * 22.0f, 66 + std::sin(a) * 22.0f, 4.9f, 1.2f, 1.2f, 0.8f, sGlow).m(EMIT).f(F_NOSHADOW);
    }
    // hangar (north-west): arched steel roof, open slot door, hazard apron
    bx(m, 12, 54, 14, 44, 3, 15, sWall).m(MATTE).t(T_PANEL, 5.0f, sDark).bev(0.35f);
    m.profileY({{ 11, 15 }, { 33, 28 }, { 55, 15 }}, 12, 46, sRoof).m(METAL).t(T_RIBS, 3.2f, sDark).bev(0.35f);
    bx(m, 21, 45, 43.6f, 44.6f, 3, 13.2f, C(0x1C262A)).m(MATTE).bev(0.1f);
    for (int k = 0; k < 4; k++) bx(m, 22, 44, 44.2f, 45.0f, 4.2f + k * 2.2f, 5.4f + k * 2.2f, sSteel).m(METAL).t(T_PANEL, 2.0f, sDark).bev(0.05f);
    bx(m, 20, 46, 44.0f, 45.4f, 13.2f, 15.0f, C(0xE0B544)).m(METAL).t(T_HAZARD, 2.4f, sDark).bev(0.15f);
    // control tower: square shaft with slit windows, cantilevered glass cab, dish antenna
    const float tx = 78, ty = 24;
    m.slab(tx, ty, 11, 11, 3, 4, sBase).m(MATTE).t(T_PAD, 12).bev(0.4f).seed(948);
    m.taper(tx, ty, 7, 8.4f, 8.4f, 34, 6.2f, 6.2f, sWall).m(MATTE).t(T_BRICK, 4.6f, sDark).bev(0.4f);
    for (int k = 0; k < 3; k++) bx(m, tx - 5.4f, tx + 5.4f, ty - 5.4f, ty + 5.4f, 14.0f + k * 8.0f, 15.6f + k * 8.0f, sDark).m(GLASS).t(T_WINDOWS, 1.4f, sGlow).bev(0.1f);
    bx(m, tx - 10.5f, tx + 10.5f, ty - 10.5f, ty + 10.5f, 41.0f, 43.2f, sDark).m(METAL).t(T_PANEL, 3.0f, sCopper).bev(0.3f);
    bx(m, tx - 9.0f, tx + 9.0f, ty - 9.0f, ty + 9.0f, 43.2f, 50.4f, sDark).m(GLASS).t(T_WINDOWS, 2.4f, sGlow).bev(0.25f);
    m.cyl('z', tx, ty, 52.2f, 10.2f, 1.8f, sRoof).m(METAL).t(T_PANEL, 3.0f, sDark).bev(0.3f);
    m.rod({ tx, ty, 53.5f }, { tx, ty, 62 }, 0.6f, sDark).m(METAL).f(F_NOSHADOW);
    m.ball(tx, ty, 62.8f, 1.35f, 1.35f, 1.35f, sGlow).m(EMIT).f(F_NOSHADOW);
    // radar dish on the cab roof (tilted), a second small antenna beside it
    m.ball(tx - 4.5f, ty + 3.0f, 55.4f, 6.4f, 1.1f, 5.0f, sRoof).m(METAL).t(T_PANEL, 3.0f, sDark).bev(0.2f).rx(28).ry(-18);
    m.rod({ tx - 4.5f, ty + 3.0f, 53.6f }, { tx - 2.4f, ty + 4.6f, 58.8f }, 0.3f, sCopper).m(METAL).f(F_NOSHADOW);
    // windsock and fuel bowser by the hangar
    m.rod({ 56, 58, 3 }, { 56, 58, 24 }, 0.45f, sDark).m(METAL).f(F_NOSHADOW);
    m.profileX({{ 19.5f, 24.4f }, { 22.4f, 25.3f }, { 19.5f, 26.2f } }, 56, 66, C(0xD86A34)).m(MATTE).bev(0.2f).rz(-12);
    // fuel bowser: cab + tank on wheels
    const float vx = 22, vy = 66;
    for (int s = -1; s <= 1; s += 2) for (float x : { vx - 7.0f, vx + 6.0f }) m.cyl('y', x, vy + s * 4.0f, 5.2f, 2.7f, 1.2f, C(0x1E2022)).m(RUBBER).bev(0.5f);
    bx(m, vx - 6.5f, vx - 1.5f, vy - 4.6f, vy + 4.6f, 4.0f, 11.0f, sWall).m(METAL).t(T_PANEL, 2.6f, sDark).bev(0.5f);
    bx(m, vx - 5.5f, vx - 2.5f, vy - 4.8f, vy + 4.8f, 8.6f, 10.2f, sDark).m(GLASS).bev(0.1f);
    m.cyl('x', vx + 4.2f, vy, 8.6f, 3.8f, 7.2f, sRust).m(METAL).t(T_PANEL, 3.0f, sDark).bev(0.5f);
    m.cyl('x', vx + 4.2f, vy, 8.6f, 4.0f, 0.6f, sCopper).m(METAL).t(T_BAND, 1.2f, sDark).bev(0.1f);
    stormSandbags(m, 38, 56, 6, 0.2f);
    stormTank(m, 10, 26, 3.8f, 8, sRust, sCopper);
    stormCrate(m, 64, 40, 4.0f, C(0x6E6C56));
    stormLamp(m, 60, 80, 15, sGlow);
    stormLamp(m, 88, 50, 15, sGlow);
}

// 3x3: a quayside boat shed on piles, crane and slipway, signal mast, fuel store and a patrol boat tied alongside.
void stormHarbor(Model& m, int) {
    m.dirt = 0.25f;
    // stone quay (west/north) and timber pier along the basin; open water shows on the east/south sides between the piles
    m.plan({{4, 4}, {74, 4}, {92, 18}, {92, 40}, {66, 40}, {66, 92}, {50, 92}, {50, 56}, {4, 56}}, 0, 4, sBase).m(MATTE).t(T_NOISE, 7, sDark).bev(0.5f).seed(221);
    m.slab(40, 40, 36, 26, 4.0f, 1.0f, sPave).m(MATTE).t(T_PANEL, 8, sBase).bev(0.3f);
    for (float x : { 8, 22, 36, 50, 64, 78, 90 }) for (float y : { 8, 22, 36 }) m.cyl('z', x, y, 4.2f, 0.85f, 4.2f, sDark).m(METAL).bev(0.15f);
    // sea wall cap and bollards
    bx(m, 4, 92, 4, 8, 5.0f, 6.8f, sWall).m(MATTE).t(T_BRICK, 4.5f, sDark).bev(0.3f);
    bx(m, 4, 8, 4, 90, 5.0f, 6.8f, sWall).m(MATTE).t(T_BRICK, 4.5f, sDark).bev(0.3f);
    for (float y : { 16.0f, 32.0f, 48.0f, 64.0f, 80.0f }) m.cyl('z', 68, y, 6.4f, 1.4f, 1.3f, sCopper).m(METAL).bev(0.25f);
    // boat shed: low ribbed roof over a dark boat bay, doors open to the water
    bx(m, 14, 56, 12, 38, 6.5f, 18, sWall).m(MATTE).t(T_PANEL, 5.0f, sDark).bev(0.35f);
    m.profileY({{ 12, 18 }, { 35, 26 }, { 58, 18 }}, 10, 40, sRoof).m(METAL).t(T_RIBS, 3.0f, sDark).bev(0.3f);
    bx(m, 22, 48, 37.6f, 38.6f, 6.5f, 15.5f, C(0x192327)).m(MATTE).bev(0.1f);
    bx(m, 20, 50, 38.0f, 39.4f, 15.5f, 17.4f, C(0xE0B544)).m(METAL).t(T_HAZARD, 2.4f, sDark).bev(0.15f);
    for (float x : { 24.0f, 34.0f, 44.0f }) bx(m, x - 3.2f, x + 3.2f, 38.0f, 38.6f, 9.0f, 12.0f, sDark).m(GLASS).t(T_WINDOWS, 1.6f, sGlow).bev(0.1f);
    // pier crane: timber legs, jib over the basin, hanging hook and a crate on the quay
    const float cx = 76, cy = 58;
    for (int sx = -1; sx <= 1; sx += 2) for (int sy = -1; sy <= 1; sy += 2) {
        m.rod({ cx + sx * 5.5f, cy + sy * 5.5f, 4 }, { cx + sx * 2.0f, cy + sy * 2.0f, 34 }, 0.95f, sDark).m(METAL);
        m.rod({ cx + sx * 5.5f, cy + sy * 5.5f, 4 }, { cx, cy, 22 }, 0.4f, sCopper).m(METAL).f(F_NOSHADOW);
    }
    m.slab(cx, cy, 4.2f, 4.2f, 33.5f, 2.4f, sWall).m(METAL).t(T_PANEL, 2.4f, sDark).bev(0.3f);
    m.rod({ cx, cy, 35.5f }, { cx - 20, cy + 12, 46 }, 1.3f, sDark).m(METAL).bev(0.2f);
    m.rod({ cx, cy, 35.5f }, { cx + 12, cy - 6, 42 }, 1.0f, sCopper).m(METAL).bev(0.2f);
    m.rod({ cx - 20, cy + 12, 46 }, { cx - 20, cy + 12, 26 }, 0.3f, sSteel).m(METAL).f(F_NOSHADOW);
    m.slab(cx - 20, cy + 12, 3.2f, 2.4f, 21.5f, 4.5f, sWall).m(METAL).t(T_PLANKS, 1.8f, sDark).bev(0.4f);
    // signal mast with yardarm and lamp
    stormMast(m, 86, 24, 54);
    m.rod({ 86, 24, 42 }, { 72, 24, 42 }, 0.5f, sDark).m(METAL).f(F_NOSHADOW);
    bx(m, 73, 86, 23.7f, 24.3f, 50, 53, OWNER).m(PAINT).bev(0.15f);
    // fuel tanks, crates, life rings and a watch lamp
    stormTank(m, 14, 68, 5.2f, 9, sRust, sCopper);
    stormTank(m, 28, 76, 4.0f, 7, sWall, sCopper);
    stormCrate(m, 44, 66, 4.6f, C(0x6A6852));
    stormCrate(m, 52, 74, 3.6f, C(0x757056));
    for (float x : { 58.0f, 64.0f }) { m.cyl('y', x, 44, 8.5f, 1.7f, 0.45f, C(0xD8D2C0)).bev(0.2f); m.cyl('y', x, 44, 8.5f, 1.1f, 0.55f, C(0x9A4032)).bev(0.1f); }
    // a patrol boat tied along the east pier: low dark hull, cabin, gun mount, owner's pennant
    const float px = 80, py = 74;
    m.taper(px, py, 3.5f, 14, 3.4f, 4.6f, 11, 2.6f, C(0x39474C)).m(MATTE).t(T_PANEL, 4.0f, sDark).bev(0.5f);
    m.box(px - 2, py, 8.8f, 6.0f, 2.4f, 3.2f, sWall).m(METAL).t(T_PANEL, 2.4f, sDark).bev(0.4f);
    m.box(px - 2, py, 10.6f, 4.6f, 2.4f, 1.6f, sDark).m(GLASS).t(T_WINDOWS, 1.4f, sGlow).bev(0.15f);
    m.cyl('z', px + 4, py, 9.5f, 1.2f, 1.5f, sDark).m(METAL).bev(0.2f);
    m.rod({ px + 4, py, 10.5f }, { px + 12, py, 11.5f }, 0.35f, sSteel).m(METAL).f(F_NOSHADOW);
    m.rod({ px - 8, py, 7 }, { px - 8, py, 16 }, 0.3f, sDark).m(METAL).f(F_NOSHADOW);
    bx(m, px - 14.5f, px - 8, py - 0.3f, py + 0.3f, 13.5f, 15.5f, OWNER).m(PAINT).bev(0.1f);
    stormLamp(m, 64, 14, 15, sGlow);
    stormLamp(m, 10, 46, 15, sGlow);
    stormRail(m, 22, 44, 84, 4.0f);
}

// 3x3: the Storm Core - a weathered coastal operations station: faceted basalt revetment, helipad deck, control block,
// diver lockers, radar, lattice masts and perimeter lights.
void stormCore(Model& m, int) {
    const Color base = sBase, wall = sWall, roof = sRoof, dark = sDark;
    const Color copper = sCopper, light = sLight, water = sWater;
    m.plan({{18,3},{78,3},{93,18},{93,78},{78,93},{18,93},{3,78},{3,18}},0,3,base).m(MATTE).t(T_PAD,16).bev(.3f).seed(413);
    // Faceted revetment around the whole station.
    m.plan({{21,8},{75,8},{88,21},{88,75},{75,88},{21,88},{8,75},{8,21}},3,9,dark).m(METAL).t(T_PANEL,11,base).bev(.4f);
    // Corner bastions on the revetment, each with a searchlight.
    for (int sx = -1; sx <= 1; sx += 2) for (int sy = -1; sy <= 1; sy += 2) {
        const float x = 48 + sx * 32.0f, y = 48 + sy * 32.0f;
        m.taper(x, y, 9, 7.2f, 7.2f, 13, 5.0f, 5.0f, wall).m(MATTE).t(T_BRICK, 4.0f, dark).bev(0.35f);
        m.box(x, y, 22.8f, 6.0f, 6.0f, 0.9f, copper).m(METAL).bev(0.2f);
        m.ball(x, y, 24.6f, 1.3f, 1.3f, 1.0f, light).m(EMIT).f(F_NOSHADOW);
    }
    m.taper(48,48,9,35,35,9,30,30,wall).m(MATTE).t(T_PANEL,12,dark).bev(.3f);
    // A large forward helicopter deck, with a visible approach strip and perimeter lamps.
    m.plan({{20,61},{76,61},{76,78},{68,86},{28,86},{20,78}},18,20,roof).m(METAL).bev(.25f);
    m.cyl('z', 48, 74, 20.6f, 9.2f, 0.4f, dark).m(MATTE).bev(0.1f);
    m.cyl('z', 48, 74, 21.05f, 7.6f, 0.14f, light).bev(0.05f);
    m.box(48,74,20.5f,1,8,.25f,dark).m(PAINT);
    m.box(48,74,20.5f,8,1,.25f,dark).m(PAINT);
    for (int s : {-1,1}) for (float y : {64.f,81.f})
        m.ball(48+s*24.f,y,21,1.2f,1.2f,.7f,copper).m(EMIT).f(F_NOSHADOW);
    // Control block sits behind the deck and has a blue-grey observation window.
    m.taper(48,37,18,25,18,13,22,16,dark).m(METAL).t(T_PANEL,8,base).bev(.3f);
    m.slab(48,37,22,15,31,3,wall).m(METAL).t(T_PANEL,9,dark).bev(.2f);
    m.box(48,53,28,15,.7f,2.1f,water).m(GLASS).bev(.2f);
    for (int i=-2;i<=2;i++) m.box(48+i*6.f,53.8f,28,.35f,.25f,2.f,light).m(METAL);
    // roof railing and a small dish on the control roof
    stormRail(m, 28, 68, 53.0f, 34.2f);
    m.ball(36, 31, 38.5f, 5.0f, 0.9f, 4.0f, roof).m(METAL).t(T_PANEL, 3.0f, dark).bev(0.2f).rx(24).ry(20);
    m.rod({ 36, 31, 35.5f }, { 39, 31, 40.5f }, 0.3f, copper).m(METAL).f(F_NOSHADOW);
    // Twin cylindrical diver lockers and thick door hatches mark the shore operations side.
    for (int side : {-1,1}) {
        m.cyl('z',48+side*29.f,37,24,6,8,roof).m(METAL).t(T_BAND,4,dark).bev(.35f);
        m.cyl('z',48+side*29.f,37,33,5,.8f,dark).m(METAL).bev(.2f);
        m.box(48+side*29.f,37,34,4,1,.3f,copper).m(METAL);
        m.taper(48+side*37.f,49,10,3.5f,16,16,2,13,base).m(METAL).bev(.25f);
        m.box(48+side*37.f,49,27,1.2f,12,.5f,copper).m(METAL);
        // exterior pipe run hugging the east and west plinths
        m.rod({ 48+side*40.f, 32, 12 }, { 48+side*40.f, 58, 12 }, 1.0f, copper).m(METAL).bev(0.2f);
        m.rod({ 48+side*40.f, 58, 12 }, { 48+side*40.f, 58, 19 }, 1.0f, copper).m(METAL).bev(0.2f);
    }
    // The central coastal-search antenna and two lattice masts rise over the building.
    m.cyl('z',48,33,36,8,1.5f,copper).m(METAL).bev(.2f);
    m.cyl('z',48,33,41,2,5,dark).m(METAL).bev(.1f);
    m.ball(48,33,47,13,9,3,roof).m(METAL).rx(25);
    m.ball(48,33,49,9,6,1,water).m(GLASS).rx(25);
    m.rod({39,32,48},{48,39,54},.55f,light).m(METAL).f(F_NOSHADOW);
    m.ball(48,39,54,1.3f,1.3f,1.3f,copper).m(EMIT).f(F_NOSHADOW);
    for (int side : {-1,1}) {
        const float x=48+side*31.f;
        m.rod({x-3,17,18},{x,17,51},.7f,dark).m(METAL);
        m.rod({x+3,17,18},{x,17,51},.7f,dark).m(METAL);
        for (int k=0;k<3;k++) {
            const float z=24+k*8.f, w=2.6f-k*.65f;
            m.rod({x-w,17,z},{x+w,17,z+7},.45f,copper).m(METAL).f(F_NOSHADOW);
        }
        m.ball(x,17,52,1.4f,1.4f,1.4f,copper).m(EMIT).f(F_NOSHADOW);
    }
    // The garrison's banner and a pair of roof vents for the lower block.
    m.rod({ 74, 80, 20 }, { 74, 80, 46 }, 0.5f, dark).m(METAL).f(F_NOSHADOW);
    bx(m, 64.5f, 74, 79.7f, 80.3f, 36, 44, OWNER).m(PAINT).bev(0.15f);
    for (float x : { 31.0f, 65.0f }) m.cyl('z', x, 22, 14.0f, 2.2f, 3.0f, dark).m(METAL).t(T_BAND, 1.4f, copper).bev(0.2f);
}
}
M3D_BUILD(B_STORM_CORE,stormCore)
M3D_BUILD(B_STORM_BARRACKS,stormBarracks)
M3D_BUILD(B_STORM_FACTORY,stormFactory)
M3D_BUILD(B_STORM_AIRBASE,stormAirbase)
M3D_BUILD(B_STORM_HARBOR,stormHarbor)
