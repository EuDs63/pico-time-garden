#pragma once
#include "world.h"

// Local coordinates throughout. Pack colour and faceted normal in 8 bytes.
struct Vertex { V p; uint32_t rgb; int8_t nx,ny,nz,mat; };
struct Mesh {
    std::vector<Vertex> data;
    int8_t material=0;
    void tri(V a,V b,V c,uint32_t color);
    void quad(V a,V b,V c,V d,uint32_t color);
    void box(V center,V fullSize,uint32_t color,float yaw=0);
    void tube(V a,V b,float ra,float rb,uint32_t color,int sides=7);
    void ball(V center,V radii,uint32_t color,int sides=7,int rows=4);
};
void instruments(Mesh&,const struct Scene&);
