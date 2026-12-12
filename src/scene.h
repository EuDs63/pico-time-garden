#pragma once
#include "world.h"
#include <android/asset_manager.h>
#include <deque>
struct Hand {
    bool active=false;
    V joints[26]{};
    float radii[26]{};
    V palmUp{};
};
struct Finger {
    bool valid=false,down=false,pressed=false;
    V pinch{};
    int key=-1,root=-1;
};
struct Frame {
    V origin{},right{1,0,0},back{0,0,1};
    V local(V p)const{p=p-origin;return {dot(right,p),p.y,dot(back,p)};}
    V map(V p)const{return origin+right*p.x+up*p.y+back*p.z;}
    void face(V z){z.y=0;back=z.len()>.01f?unit(z):V{0,0,1};right=cross(up,back);}
};
constexpr float spacing=.061f;
inline float keyX(int i){return (i-2.5f)*spacing;}
enum Tool {Lotus, Chime, Feather, Future, Undo, Hide};
enum Hint {None, Planted, Moved, Removed, Recalled, Undone, NoUndo, Full, Crowded, Cancelled, Returned};
struct Scene {
    World world;
    Frame desk,bar;
    Hand hands[2];
    Finger fingers[2];
    V head{},facing{},start{},target{},grab{};
    int owner=-1,held=-1,seed=-1;
    bool ready=false, mr=false, handAccess=true, showUI=true;
    bool waiting=false,pendingSave=false,userPlaced=false,future=false;
    float time=0,night=0,sunset=0,recall=0,hold=0,compost=0,forecast=0;
    Hint notice=None;
    float hint=0;
    std::deque<std::vector<Plant>> history;
    int touch=-1;
    float pulse=0,cooldown=0;
    bool occupied()const;
    float stage(const Plant& p)const{
        float a=growth(world.time-p.born);
        return a+(1-a)*smooth(forecast);
    }
};
void step(Scene&,float dt,V head,V forward);
void restoreSystem(Scene&,V center,float yaw);
void onPlaced(V,float);
void sound(int note);
void initGraphics(AAssetManager*);
void prepare(const Scene&);
void render(const Scene&,const float* viewProj,V eye);
void shutdownGraphics();
void drawHands(const Scene&,const float* viewProj,V eye);
void shutdownHands();
