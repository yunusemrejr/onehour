// Storm Island's combat diver carries twin breathing cylinders and a full face mask.
#include "m3d_parts.h"
using namespace m3d;
namespace {
void diver(Model& b, Model&, int frame, bool cy) {
    Trooper p;
    p.suit = C(0x26383E); p.armour = C(0x364D52); p.helmet = C(0x1D2D34);
    p.pack = C(0x303D3B); p.boot = C(0x172326); p.gun = C(0x252E30);
    p.bulk = .9f; p.head = 3; p.weapon = 0; p.backpack = false;
    const Color cylinder = cy ? C(0xC2D6D8) : C(0xB7AB85);
    // Cylinders, straps and air hose attach to the back and mask.
    for (int s : {-1,1}) {
        b.cyl('z',-2.8f,s*.95f,9.5f,.9f,2.6f,cylinder).m(METAL).bev(.3f);
        b.box(-3.7f,s*.95f,9.4f,.2f,.9f,.35f,C(0x222C2B)).m(RUBBER).bev(.1f);
    }
    b.box(1.75f,0,13.85f,.45f,1.25f,.6f,C(0x416D78)).m(GLASS).bev(.2f);
    b.rod({-3.0f,-1.4f,11.7f},{0.4f,-1.7f,13.0f},.18f,C(0x1A2222)).m(RUBBER);
    b.cyl('x',8.4f,1.6f,10.8f,.48f,2.8f,C(0x171E20)).m(METAL).bev(.1f);
    trooper(b,p,frame);
}
void cDiver(Model& b,Model& t,int f) { diver(b,t,f,true); }
void kDiver(Model& b,Model& t,int f) { diver(b,t,f,false); }
}
M3D_UNIT(U_C_DIVER,cDiver)
M3D_UNIT(U_K_DIVER,kDiver)
