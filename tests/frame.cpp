#include "scene.h"
void drawRoom(const float*){}
void sound(int){}
void onPlaced(V,float){}
extern "C" __declspec(dllexport) void frame(float elapsed,float a,float aspect,int mode,int index){
    Scene s;
    s.mr=mode==1;
    s.time=elapsed;
    s.world.time=day*48;
    s.ready=true;s.showUI=false;
    s.sunset=(mode==3||mode==4)?0:1;
    float azimuth=a*.017453293f;
    float f=2.47f;
    V eye{.66f*sinf(azimuth),.34f,.66f*cosf(azimuth)},focus{0,.16f,0};
    if(mode==2){
        s.ready=false;s.world.time=0;
        eye={0,.265f,.555f};focus={0,.114f,.015f};f=1.83f;
    }else if(mode==3||mode==4){
        s.world.plants[0].species=index;
        if(mode==4){s.world.time=elapsed;s.world.plants[0].born=0;}
        float radius=mode==4?.235f:.39f;
        eye={radius*sinf(azimuth),.26f,radius*cosf(azimuth)};
        focus={0,mode==4?.065f:.145f,0};
        f=mode==4?3.6f:1.98f;
    }else if(mode==5){
        s.world.plants.clear();
        for(int i=0;i<maxPlants;i++)s.world.plants.push_back({{((i%4)-1.5f)*.25f,.04f*(i/4),-.24f*(i/4)},i%3,200u+i,-12*day});
        focus={0,.21f,-.21f};eye={.12f,.74f,.83f};f=2.32f;
    }else{
        s.world.plants.push_back({{-.263f,.026f,-.065f},1,48,-12*day});
        s.world.plants.push_back({{ .272f,.013f,-.039f},2,42,-12*day});
    }
    step(s,.011f,eye,unit(focus-eye));
    V z=unit(eye-focus),x=unit(cross(up,z)),y=cross(z,x);
    float nearClip=.032f,farClip=100;
    float b=(nearClip+farClip)/(nearClip-farClip),d=2*nearClip*farClip/(nearClip-farClip);
    x=x*(f/aspect);y=y*f;
    float vp[]={x.x,y.x,b*z.x,-z.x,x.y,y.y,b*z.y,-z.y,x.z,y.z,b*z.z,-z.z,
        -dot(x,eye),-dot(y,eye),d-b*dot(z,eye),dot(z,eye)};
    initGraphics(nullptr);
    prepare(s);
    render(s,vp,eye);
    shutdownHands();shutdownGraphics();
}
