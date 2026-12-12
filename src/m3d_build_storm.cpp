// Storm Island Command: a weathered coastal operations station, with radar, launch deck and diver lockers.
#include "m3d_parts.h"
using namespace m3d;
namespace {
void stormCore(Model& m, int) {
    const Color base=C(0x4A5557), wall=C(0x697A79), roof=C(0xAAB8AF), dark=C(0x293A3E);
    const Color copper=C(0xC09858), light=C(0xDBD5B8), water=C(0x416B74);
    m.plan({{18,3},{78,3},{93,18},{93,78},{78,93},{18,93},{3,78},{3,18}},0,3,base).m(MATTE).t(T_PAD,16).bev(.3f).seed(413);
    // Faceted revetment around the whole station.
    m.plan({{21,8},{75,8},{88,21},{88,75},{75,88},{21,88},{8,75},{8,21}},3,9,dark).m(METAL).t(T_PANEL,11,base).bev(.4f);
    m.taper(48,48,9,35,35,9,30,30,wall).m(MATTE).t(T_PANEL,12,dark).bev(.3f);
    // A large forward helicopter deck, with a visible approach strip and perimeter lamps.
    m.plan({{20,61},{76,61},{76,78},{68,86},{28,86},{20,78}},18,20,roof).m(METAL).bev(.25f);
    m.box(48,74,20.5f,1,8,.25f,dark).m(PAINT);
    m.box(48,74,20.5f,8,1,.25f,dark).m(PAINT);
    for (int s : {-1,1}) for (float y : {64.f,81.f})
        m.ball(48+s*24.f,y,21,1.2f,1.2f,.7f,copper).m(EMIT).f(F_NOSHADOW);
    // Control block sits behind the deck and has a blue-grey observation window.
    m.taper(48,37,18,25,18,13,22,16,dark).m(METAL).t(T_PANEL,8,base).bev(.3f);
    m.slab(48,37,22,15,31,3,wall).m(METAL).t(T_PANEL,9,dark).bev(.2f);
    m.box(48,53,28,15,.7f,2.1f,water).m(GLASS).bev(.2f);
    for (int i=-2;i<=2;i++) m.box(48+i*6.f,53.8f,28,.35f,.25f,2.f,light).m(METAL);
    // Twin cylindrical diver lockers and thick door hatches mark the shore operations side.
    for (int side : {-1,1}) {
        m.cyl('z',48+side*29.f,37,24,6,8,roof).m(METAL).t(T_BAND,4,dark).bev(.35f);
        m.cyl('z',48+side*29.f,37,33,5,.8f,dark).m(METAL).bev(.2f);
        m.box(48+side*29.f,37,34,4,1,.3f,copper).m(METAL);
        m.taper(48+side*37.f,49,10,3.5f,16,16,2,13,base).m(METAL).bev(.25f);
        m.box(48+side*37.f,49,27,1.2f,12,.5f,copper).m(METAL);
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
}
}
M3D_BUILD(B_STORM_CORE,stormCore)
