#include "world.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <filesystem>

// The first leaves take seconds. Later branches and flowers arrive in real days.
float growth(double age){
    double t=std::max(0.,age);
    return .24f*smooth(float(t/8))+.12f*smooth(float(t/90))+
           .38f*float(1-exp(-t/(1.7*day)))+.26f*float(1-exp(-t/(23*day)));
}
float darkness(float hour){
    return 1.f-smooth((hour-5)/2)*smooth((20-hour)/2);
}
void World::advance(int64_t now,float dt){
    // Use wall time for sleep and pauses. Between second boundaries interpolate
    // growth without double-counting the fraction on the next wall clock tick.
    if(!prior)prior=now;
    if(now>prior){
        time=floor(time)+double(now-prior);
        prior=now;
    }else if(now==prior && dt>0){
        time=std::min(floor(time)+.999999,time+dt);
    }
}

namespace {
using Bytes=std::vector<uint8_t>;
template<class T> void put(Bytes& b,T v){
    auto p=reinterpret_cast<const uint8_t*>(&v);
    b.insert(b.end(),p,p+sizeof(T));
}
uint32_t checksum(const Bytes& b){
    uint32_t c=~0u;
    for(auto x:b){
        c^=x;
        for(int i=0;i<8;i++)c=c&1?(c>>1)^0xedb88320u:c>>1;
    }
    return ~c;
}
constexpr uint32_t magic=0x31424754; // TGB1, little endian
}
bool World::save(const char* path,int64_t now)const{
    Bytes data;
    put(data,magic);put(data,prior?prior:now);put(data,time);put(data,counter);
    put(data,uint32_t(plants.size()));
    for(const auto& p:plants){
        put(data,p.pos.x);put(data,p.pos.y);put(data,p.pos.z);
        put(data,int32_t(p.species));put(data,p.seed);put(data,p.born);
    }
    put(data,checksum(data));
    std::string tmp=std::string(path)+".tmp";
    auto file=fopen(tmp.c_str(),"wb");
    if(!file)return false;
    bool ok=fwrite(data.data(),1,data.size(),file)==data.size();
    if(fclose(file)||!ok){remove(tmp.c_str());return false;}
#ifdef _WIN32
    std::error_code ec;
    std::filesystem::rename(tmp,path,ec);
    return !ec;
#else
    if(rename(tmp.c_str(),path)){remove(tmp.c_str());return false;}
    return true;
#endif
}
bool World::load(const char* path,int64_t now){
    auto file=fopen(path,"rb");
    if(!file)return false;
    Bytes data(1024);
    auto n=fread(data.data(),1,data.size(),file);
    fclose(file);
    if(n<32||n>32+maxPlants*28)return false;
    uint32_t check;
    memcpy(&check,data.data()+n-4,4);
    data.resize(n-4);
    if(checksum(data)!=check)return false;
    size_t offset=0;
    auto get=[&](auto& v){
        memcpy(&v,data.data()+offset,sizeof(v));offset+=sizeof(v);
    };
    uint32_t id,count;
    World w;
    get(id);get(w.prior);get(w.time);get(w.counter);get(count);
    if(id!=magic||count>maxPlants||n!=32+28*count||w.prior<1||w.prior>4102444800LL||
       !(w.time>=0&&w.time<=1e10))return false;
    w.plants.resize(count);
    for(auto& p:w.plants){
        get(p.pos.x);get(p.pos.y);get(p.pos.z);get(p.species);get(p.seed);get(p.born);
        if(!(p.pos.len()<48)||p.species<0||p.species>2||!(p.born>=-12*day&&p.born<=w.time))return false;
    }
    w.advance(now,0);
    *this=std::move(w);
    return true;
}
