// Crown Spire: a monumental communications citadel. Its separate radar dish is drawn live.
#include "m3d_parts.h"
using namespace m3d;
namespace {
void spire(Model& m, bool cy) {
    const Color dark = C(0x333D46), steel = C(0x697A85), pale = cy ? C(0xD5DEE0) : C(0xB8B7A1);
    const Color gold = C(0xA88242), glass = C(0x294B58), joint = C(0x242B30);
    footing(m,80,80,78,78,cy,182);
    // Two concentric octagonal terraces sit fully inside the five-tile footprint.
    m.plan({{20,7},{140,7},{153,20},{153,140},{140,153},{20,153},{7,140},{7,20}},1,6,steel).m(METAL).t(T_PANEL,16,joint).bev(.5f);
    m.plan({{31,21},{129,21},{139,31},{139,129},{129,139},{31,139},{21,129},{21,31}},6,10,pale).m(PAINT).t(T_PANEL,14,steel).bev(.5f);
    m.taper(80,80,10,52,52,15,43,43,dark).m(METAL).t(T_PANEL,12,joint).bev(.5f);
    m.taper(80,80,25,42,42,8,36,36,pale).m(PAINT).t(T_PANEL,15,steel).bev(.5f);
    // Tall buttresses frame the central observation deck. Each fin is a real solid.
    for (int s : {-1,1}) {
        // The side towers and tapered gold crests make the crown legible from a distance.
        m.taper(80+s*32,80,30,7,31,24,4,25,steel).m(METAL).t(T_PANEL,10,joint).bev(.4f);
        m.taper(80,80+s*32,30,25,7,24,20,4,pale).m(PAINT).bev(.4f);
        m.box(80+s*32,80,55,2.5f,22,1.2f,gold).m(METAL).bev(.3f);
        m.box(80,80+s*32,55,19,2.5f,1.2f,gold).m(METAL).bev(.3f);
        m.box(80+s*39.1f,80,44,.3f,17,1,OWNER).bev(.1f);
    }
    m.taper(80,80,33,24,24,20,19,19,glass).m(GLASS).bev(.3f);
    m.taper(80,80,53,22,22,5,18,18,pale).m(METAL).bev(.4f);
    m.cyl('z',80,80,59,13,1.3f,dark).m(METAL).bev(.3f);
    m.cyl('z',80,80,61,4,2,gold).m(METAL).bev(.2f);
    // Four raised corner piers carry the communications crown and its outer equipment.
    for (int sx : {-1,1}) for (int sy : {-1,1}) {
        const float x=80.f+sx*38.f, y=80.f+sy*38.f;
        m.taper(x,y,17,7,7,26,4,4,pale).m(METAL).t(T_PANEL,7,steel).bev(.4f);
        m.taper(x,y,43,5,5,8,1.5f,1.5f,gold).m(METAL).bev(.2f);
        m.cyl('z',x,y,52,3.1f,1,OWNER).m(METAL).bev(.15f);
        m.rod({x,y,51},{80.f+sx*23.f,80.f+sy*23.f,57},.45f,steel).m(METAL).f(F_NOSHADOW);
    }
    // Stacked receiver panels and access hatches give the broad outer terrace purpose.
    for (int s : {-1,1}) {
        for (int k=-1;k<=1;k++) {
            m.box(80.f+s*51.f,80.f+k*14.f,12,5,5,.6f,glass).m(GLASS).bev(.2f);
            m.box(80.f+s*51.f,80.f+k*14.f,12.7f,4,.25f,.12f,gold).m(METAL);
        }
        m.box(80,80.f+s*48.f,16,12,4,1,pale).m(METAL).t(T_PANEL,6,steel).bev(.25f);
    }
    // The four swept fins form a visible crown around a suspended receiving dish.
    // Each radial section is a thick solid rising outward from the central deck.
    for (int i=0; i<4; i++) {
        m.frame(80,80,0,45.f+90.f*i);
        m.profileY({{24,32},{34,32},{57,63},{61,77},{54,75},{28,48}},-4.5f,4.5f,pale).m(METAL).t(T_PANEL,9,steel).bev(.4f);
        m.profileY({{33,40},{37,40},{56,66},{57,70},{53,68}},-5.f,5.f,gold).m(METAL).bev(.2f);
        m.box(46,0,56,7,.7f,.7f,OWNER).m(TEAM).ry(-45).bev(.1f);
        m.frame();
    }
    // A broad turntable anchors the live tracking dish. Nested rings read at game scale.
    m.cyl('z',80,80,62,23,1.8f,steel).m(METAL).bev(.3f);
    m.cyl('z',80,80,64,19,1.1f,pale).m(METAL).bev(.3f);
    m.cyl('z',80,80,65.3f,15,0.5f,dark).m(METAL).bev(.2f);
    for (int i=0;i<8;i++) {
        const float a=i*0.785398f;
        const float x=80+std::cos(a)*20, y=80+std::sin(a)*20;
        m.ball(x,y,66,1.2f,1.2f,.8f,gold).m(METAL).f(F_NOSHADOW);
    }
    // Armoured launch doors, ventilation and access gantries.
    m.box(80,119,17,17,8,1.4f,dark).m(METAL).t(T_PANEL,8,joint).bev(.3f);
    m.box(80,119,18.5f,1,7,0.3f,gold).m(METAL).bev(.1f);
    for (int i=-1;i<=1;i++) for(int s : {-1,1}) {
        m.box(80+s*46,80+i*17,14,2,5,1,steel).m(METAL).t(T_GRILLE,1,joint).bev(.2f);
    }
    for (int s : {-1,1}) for(int k : {-1,1}) {
        m.cyl('z',80+s*48,80+k*48,8,3,2,gold).m(METAL).bev(.2f);
        m.ball(80+s*48,80+k*48,10.3f,1,1,1,cy ? C(0x7ACDDD) : C(0xE5B860)).m(EMIT).f(F_NOSHADOW);
    }
}
void cSpire(Model& m,int) { spire(m,true); }
void kSpire(Model& m,int) { spire(m,false); }
}
M3D_BUILD(B_C_SPIRE,cSpire)
M3D_BUILD(B_K_SPIRE,kSpire)
