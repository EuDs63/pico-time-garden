#include "scene.h"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <vector>
std::vector<int> notes;
int placed=0;
void sound(int note){notes.push_back(note);}
void onPlaced(V p,float yaw){
    assert(p.len()<50 && std::isfinite(yaw));placed++;
}
constexpr V head={0,.25f,.55f},forward={0,0,-1};
void position(Hand& h,V p,bool down){
    h.active=true;
    V d={down?.008f:.031f,0,0};
    h.joints[5]=p+d;
    h.joints[10]=p-d;
}
void exercise(int rate){
    Scene s;
    float dt=1.f/rate;
    placed=0;
    auto ticks=[&](float sec){
        for(int i=0;i<int(sec*rate+.5f);i++){
            s.world.time+=dt;
            step(s,dt,head,forward);
        }
    };
    auto reach=[&](V p,bool down,float duration){
        position(s.hands[0],p,down);
        ticks(duration);
    };
    ticks(.125f);
    auto key=[&](int k){return s.bar.map({keyX(k),-.005f,.016f});};
    auto press=[&](int k){
        reach(key(k),false,.20f);
        assert(s.fingers[0].key==k);
        reach(key(k),true,.25f);
    };
    auto tap=[&](int k){press(k);reach(key(k),false,.1f);};
    V initial=s.desk.origin;
    V second=initial+V{.23f,.01f,.049f};
    V destination=second+up*.06f;
    press(Chime);
    assert(s.seed==Chime&&s.owner==0);
    reach(destination,true,.2f);reach(destination,false,.1f);
    assert(s.world.plants.size()==2 && s.world.plants[1].species==Chime);
    assert((s.desk.map(s.world.plants.back().pos)-second).len()<.002f);
    assert(s.pendingSave && placed==1);
    assert(!notes.empty()&&notes.back()==4);
    auto age=s.world.plants.back().born;
    press(Feather);
    reach(destination,true,.22f);reach(destination,false,.08f);
    assert(s.world.plants.size()==2&&s.notice==Crowded);
    tap(Future);ticks(2.5f);
    assert(s.night==1&&s.forecast==1&&s.stage(s.world.plants[1])==1);
    tap(Future);ticks(2.5f);
    assert(s.night==0&&s.stage(s.world.plants[1])<.30f&&s.world.plants.back().born==age);
    reach(destination,false,.21f);
    assert(s.fingers[0].root==1);
    reach(destination,true,.15f);
    assert(s.held==1);
    V shift={-.47f,0,0};
    reach(destination+shift,true,.3f);reach(destination+shift,false,.1f);
    assert((s.desk.map(s.world.plants.back().pos)-second-shift).len()<.002f);
    assert(s.world.plants.back().born==age && placed==1);
    tap(Undo);
    assert(s.notice==Undone&&s.world.plants.size()==2);
    reach(destination,false,.21f);reach(destination,true,.25f);
    reach(key(Chime),true,1.1f);
    assert(s.compost>.85f);
    reach(key(Chime),false,.12f);
    assert(s.notice==Removed&&s.world.plants.size()==1);
    tap(Undo);
    assert(s.world.plants.back().born==age&&s.world.plants.size()==2);
    press(Lotus);s.hands[0].active=false;ticks(.1f);
    assert(s.owner==-1&&s.world.plants.size()==2);
    reach(destination,true,.24f);
    assert(s.owner==-1); // stale pinch cannot start another gesture
    tap(Hide);assert(!s.showUI);
    for(int i=0;i<2;i++){
        auto& h=s.hands[i];
        h.palmUp=up;
        position(h,{i==0?-.11f:.11f,.09f,.19f},false);
    }
    ticks(1);assert(s.showUI);
    ticks(2.1f);assert(s.notice==Recalled&&s.history.size()==2);
    s.hands[1].active=false;s.hands[0].active=false;ticks(.1f);
    tap(Undo);
    assert((s.desk.map(s.world.plants.back().pos)-second).len()<.002f);
    press(Chime);
    step(s,0,head,forward);
    assert(s.owner==-1&&s.world.plants.size()==2);
    ticks(.25f);
    assert(s.owner==-1);
    std::printf("PASS %d Hz plant, spacing, preview, move, recycle, undo, recall, tracking loss, pause\n",rate);
}
int main(){
    for(int hz:{60,72,90,120})exercise(hz);
    Scene restored;
    V saved={.35f,.09f,.23f};
    restoreSystem(restored,saved,tau*.25f);
    step(restored,1/90.f,head,forward);
    assert((restored.desk.map({0,0,1})-saved-V{1,0,0}).len()<.001f);
    restoreSystem(restored,{},0);
    assert((restored.desk.origin-saved).len()<.001f);
    std::puts("PASS room anchor position and yaw");
}
