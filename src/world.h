#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

struct V {
    float x=0,y=0,z=0;
    V operator+(V v)const{return {x+v.x,y+v.y,z+v.z};}
    V operator-(V v)const{return {x-v.x,y-v.y,z-v.z};}
    V operator*(float s)const{return {x*s,y*s,z*s};}
    float len()const{return sqrtf(x*x+y*y+z*z);}
};
inline float dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline V unit(V v){return v*(1.f/std::max(.000001f,v.len()));}
inline float sat(float t){return std::clamp(t,0.f,1.f);}
inline float smooth(float t){t=sat(t);return t*t*(3-2*t);}
constexpr float tau=6.283185307f;
constexpr V up{0,1,0};
constexpr int maxPlants=12;
constexpr double day=86400;
struct Plant {
    V pos;
    int species=0;
    uint32_t seed=1;
    double born=0;
};
struct World {
    double time=0;
    uint32_t counter=23;
    std::vector<Plant> plants={{{},0,17,-12*day}};
    bool save(const char*,int64_t now)const;
    bool load(const char*,int64_t now);
    int64_t prior=0;
    void advance(int64_t now,float dt);
};
float growth(double age);
float darkness(float hour);
