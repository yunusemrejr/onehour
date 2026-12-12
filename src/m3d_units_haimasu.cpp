// Haimasu: a low, six-wheeled armoured reconnaissance jeep with a twin-barrel mount.
#include "m3d_parts.h"
using namespace m3d;
namespace {
void haimasu(Model& b, Model& t, bool cyber) {
    const Color plate = cyber ? C(0x526F80) : C(0x615A49);
    const Color light = cyber ? C(0xDFE7E8) : C(0xC6BEA1);
    const Color dark = C(0x333B40), rubber = C(0x202326), trim = C(0xAA8A51);
    b.dirt = .24f;
    for (float x : {-19.f,0.f,19.f}) for (int s : {-1,1}) {
        b.cyl('y',x,s*11.5f,4.2f,4.2f,2.3f,rubber).m(RUBBER).t(T_TREAD,2.2f).bev(.5f);
        b.cyl('y',x,s*13.7f,4.2f,2.35f,.2f,C(0x879198)).m(METAL).bev(.2f);
    }
    b.plan({{-27,-8},{-21,-11},{13,-11},{24,-8},{29,-4},{29,4},{24,8},{13,11},{-21,11},{-27,8}},3.5f,7.2f,dark).m(METAL).bev(.6f);
    b.taper(0,0,7.2f,24,10,4.0f,20,8,plate).m(METAL).t(T_PANEL,7,dark).bev(.5f);
    b.profileY({{-12,10},{-9,14},{5,14},{11,10}},-7,7,light).m(PAINT).bev(.4f);
    b.profileY({{4,10.8f},{6,13.5f},{10,10.8f}},-6,6,C(0x254450)).m(GLASS).bev(.2f);
    for (int s : {-1,1}) {
        b.box(-5,s*10,9.5f,10,.5f,1.3f,plate).m(METAL).bev(.3f);
        b.box(-6,s*10.6f,10,7,.15f,.5f,OWNER).bev(.1f);
        // A pair of swept brass rails flanks the low, dark nose.
        b.rod({8,s*8.f,12},{24,s*5.f,9},1.65f,C(0xDEA946)).m(METAL).bev(.3f);
        b.taper(-17,s*10.f,10,8,3.5f,3,5,2.5f,light).m(PAINT).bev(.5f);
        b.box(-17,s*10.f,13.2f,4,1.6f,.25f,OWNER).bev(.1f);
        b.profileY({{-24,8},{-28,16},{-23,16},{-9,8}},s*13.f-1.6f,s*13.f+1.6f,
                   C(0xD3A451)).m(METAL).bev(.5f);
        b.rod({-22,s*13.f,12},{-9,s*15.f,9},1.15f,OWNER).bev(.2f);
        b.box(27,s*5.6f,6.6f,.4f,1.3f,.5f,C(0xE6D6A2)).m(EMIT);
    }
    b.box(25,0,7,1,8,1,dark).m(METAL).t(T_GRILLE,1).bev(.3f);
    // Broad raised wheel arches and a dark divided canopy preserve the silhouette at play scale.
    for (float x : {-19.f, 0.f, 19.f}) for (int side : {-1,1}) {
        b.box(x,side*12.f,9.1f,5.2f,2.2f,.65f,dark).m(METAL).bev(.3f);
        b.box(x,side*13.8f,9.8f,4.5f,.35f,.25f,light).m(METAL).bev(.1f);
    }
    b.box(2,0,13.9f,3.5f,5.2f,.3f,C(0x254450)).m(GLASS).bev(.15f);
    b.box(2,0,14.3f,3.5f,.4f,.25f,light).m(METAL).bev(.1f);
    b.box(-16,0,11.5f,4,5,.45f,dark).m(METAL).t(T_GRILLE,1).bev(.2f);
    b.cyl('z',-2,0,14.3f,4,.5f,dark).m(METAL).bev(.2f);
    t.ground=false;
    t.taper(0,0,14.3f,5,5,2.5f,4,4,plate).m(METAL).bev(.4f);
    for(int s : {-1,1}) {
        t.rod({3,s*1.7f,16},{16,s*1.7f,16},.7f,dark).m(METAL).bev(.1f);
        t.cyl('x',16,s*1.7f,16,1,.5f,trim).m(METAL).bev(.1f);
    }
    t.box(-1,0,17,3.2f,3.2f,.4f,light).m(METAL).bev(.2f);
}
void cHaimasu(Model& b,Model& t,int) { haimasu(b,t,true); }
void kHaimasu(Model& b,Model& t,int) { haimasu(b,t,false); }
}
M3D_UNIT(U_C_HAIMASU,cHaimasu)
M3D_UNIT(U_K_HAIMASU,kHaimasu)
