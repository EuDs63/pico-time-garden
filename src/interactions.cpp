#include "scene.h"
#include <android/log.h>

namespace {
void home(Scene& s,bool garden){
    s.bar.face(s.facing*(-1));
    s.bar.origin=s.head-s.bar.back*.39f-up*.246f;
    if(garden){
        s.desk=s.bar;s.desk.origin=s.head-s.desk.back*.555f-up*.263f;
    }
    s.showUI=true;
}
void hint(Scene& s,Hint what){
    s.notice=what;s.hint=2.55f;
}
void remember(Scene& s){
    if(s.history.size()>=10)s.history.pop_front();
    s.history.push_back(s.world.plants);
}
void changed(Scene& s){
    s.pendingSave=true;
    if(!s.userPlaced){
        onPlaced(s.desk.origin,atan2f(s.desk.back.x,s.desk.back.z));
        s.userPlaced=true;
    }
}
void cancel(Scene& s){
    s.owner=s.held=s.seed=-1;
    s.hold=s.compost=0;
}
void sample(Scene& s,int i,float dt){
    const auto& hand=s.hands[i];
    auto& f=s.fingers[i];
    if(!hand.active){f={};return;}
    V p=(hand.joints[5]+hand.joints[10])*.5f;
    float gap=(hand.joints[5]-hand.joints[10]).len();
    bool was=f.down;
    f.down=gap<(was?.040f:.027f);
    f.pressed=f.down&&!was&&f.valid;
    f.pinch=f.valid?f.pinch+(p-f.pinch)*(1-expf(-dt*42)):p;
    f.valid=true;
    f.key=f.root=-1;
    if(s.showUI){
        V q=s.bar.local(f.pinch);
        int k=int(floorf(q.x/spacing+3.f));
        if(k>=0&&k<6 && fabsf(.83f*q.y-.558f*q.z+.012f)<.043f &&
                fabsf(.558f*q.y+.83f*q.z-.012f)<.056f)f.key=k;
    }
    if(f.key>=0)return;
    float best=.088f;
    for(int j=0;j<int(s.world.plants.size());j++){
        V q=s.desk.map(s.world.plants[j].pos);
        float d=(q+up*.055f-f.pinch).len();
        if(d<best){f.root=j;best=d;}
    }
}
void select(Scene& s,int i){
    auto& f=s.fingers[i];
    int k=f.key;
    if(k==Future){
        s.future=!s.future;
        sound(s.future?6:7);s.hint=0;
    }else if(k==Hide){
        s.showUI=false;sound(10);
    }else if(k==Undo){
        if(s.history.empty()){hint(s,NoUndo);return;}
        s.world.plants=std::move(s.history.back());
        s.history.pop_back();changed(s);hint(s,Undone);sound(7);
    }else if(k>=0||f.root>=0){
        if(k>=0&&s.world.plants.size()>=maxPlants){hint(s,Full);sound(9);return;}
        s.owner=i;s.held=f.root;
        s.seed=k>=0?k:s.world.plants[f.root].species;
        s.grab=k>=0?V{0,-.06f,0}:s.desk.map(s.world.plants[f.root].pos)-f.pinch;
        s.start=f.pinch;
        s.target=f.pinch+s.grab;
        s.hold=s.compost=0;s.hint=0;
        sound(s.seed);
    }
}
void drag(Scene& s,float dt){
    auto& f=s.fingers[s.owner];
    if(!f.valid){cancel(s);hint(s,Cancelled);return;}
    if(f.down){
        s.hold+=dt;
        s.target=f.pinch+s.grab;
        s.compost=s.held>=0&&f.key>=0?s.compost+dt:0;
        return;
    }
    auto& plants=s.world.plants;
    if(s.held>=0 && f.key>=0 && s.compost>=.85f){
        remember(s);plants.erase(plants.begin()+s.held);
        changed(s);sound(7);hint(s,Removed);
    }else if(f.key>=0||s.hold<.085f||(s.target-s.head).len()<.22f||
             s.desk.local(s.target).len()>=48.f){
        hint(s,Cancelled);
    }else if(s.occupied()){
        hint(s,Crowded);sound(9);
    }else{
        remember(s);
        V local=s.desk.local(s.target);
        if(s.held>=0){
            plants[s.held].pos=local;hint(s,Moved);
        }else{
            plants.push_back({local,s.seed,++s.world.counter,s.world.time});
            hint(s,Planted);
        }
        s.touch=s.held<0?int(plants.size()-1):s.held;
        s.pulse=1;s.cooldown=.95f;
        sound(3+s.seed);changed(s);
        __android_log_print(ANDROID_LOG_INFO,"TimeGarden","placed species %d total=%zu",s.seed,plants.size());
    }
    cancel(s);
}
// Touch the canopy to hear this species and send a pulse up the veins.
void chime(Scene& s){
    if(s.cooldown>0)return;
    for(auto& h:s.hands)if(h.active){
        for(int i=0;i<int(s.world.plants.size());i++){
            auto& p=s.world.plants[i];
            float a=s.stage(p);
            V q=s.desk.local(h.joints[10])-p.pos;
            if(q.y>.113f&&q.y<.095f+a*.298f&&hypotf(q.x,q.z)<.038f+a*.092f){
                s.touch=i;s.pulse=1;s.cooldown=2.4f;sound(3+p.species);
                return;
            }
        }
    }
}
}
bool Scene::occupied()const{
    for(int j=0;j<int(world.plants.size());j++)
        if(j!=held&&(desk.map(world.plants[j].pos)-target).len()<.099f)return true;
    return false;
}
void restoreSystem(Scene& s,V center,float yaw){
    if(s.userPlaced||s.owner>=0)return;
    s.desk.origin=center;
    s.desk.face({sinf(yaw),0,cosf(yaw)});
    s.userPlaced=true;
    hint(s,Returned);
}
void step(Scene& s,float dt,V head,V forward){
    s.head=head;s.facing=forward;
    dt=std::clamp(dt,0.f,.067f);
    if(!s.ready){
        home(s,!s.userPlaced);
        s.ready=dt>0;
    }
    s.time+=dt;s.hint-=dt;
    s.pulse=sat(s.pulse-dt*.65f);s.cooldown-=dt;
    s.forecast=sat(s.forecast+(s.future?dt:-dt)*.44f);
    s.night=s.sunset+(1-s.sunset)*smooth(s.forecast);
    for(int i=0;i<2;i++)sample(s,i,dt);
    if(!dt){
        cancel(s);s.waiting=true;s.recall=0;return;
    }
    auto& l=s.fingers[0];
    auto& r=s.fingers[1];
    if(!l.down&&!r.down)s.waiting=false;
    bool palms=l.valid&&r.valid&&!l.down&&!r.down&&
        s.hands[0].palmUp.y>.63f&&s.hands[1].palmUp.y>.63f;
    if(!palms)s.recall=0;
    else{
        float prev=s.recall;
        s.recall+=dt;
        if(prev<.85f&&s.recall>=.85f){home(s,false);sound(10);}
        if(prev<3&&s.recall>=3){
            // Reposition by changing each plant, so undo keeps the same room origin.
            remember(s);
            Frame f=s.bar;
            f.origin=s.head-f.back*.54f-up*.25f;
            int n=int(s.world.plants.size());
            for(int i=0;i<n;i++){
                int row=i/4;
                float x=.191f*((i%4)-.5f*(std::min(4,n-row*4)-1));
                s.world.plants[i].pos=s.desk.local(f.map({x,.014f*row,-row*.22f}));
            }
            changed(s);sound(6);hint(s,Recalled);
        }
        return;
    }
    if(s.waiting)return;
    if(s.owner>=0)drag(s,dt);
    else{
        for(int i=0;i<2;i++)if(s.fingers[i].pressed){select(s,i);return;}
        if(!l.down&&!r.down)chime(s);
    }
}
