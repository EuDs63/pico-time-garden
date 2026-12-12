#include "world.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <string>
#include <fstream>
int main(){
    constexpr int64_t epoch=1765195959;
    std::string path="build/garden-test";
    World w;
    w.advance(epoch,.34f);
    w.plants.push_back({{.1f,.2f,.3f},1,9482,w.time});
    w.advance(epoch+1,.09f);
    assert(w.time==1.);
    assert(w.save(path.c_str(),epoch+1));
    assert(w.save(path.c_str(),epoch+1));
    World read;
    assert(read.load(path.c_str(),epoch+86400));
    assert(read.time==86400&&read.plants.size()==2&&read.plants[1].pos.z==.3f);
    assert(growth(read.time-read.plants[1].born)>.48f);
    read.advance(epoch+90*86400,0);
    assert(growth(read.time-read.plants[1].born)>.98f);
    double top=read.time;
    read.advance(epoch,.5f);
    assert(read.time==top);
    assert(read.save(path.c_str(),epoch));
    World restored;
    assert(restored.load(path.c_str(),epoch+86400));
    assert(restored.time==top);
    float previous=-1;
    for(double t=.01;t<day*365;t*=1.01){
        float g=growth(t);
        assert(g>=previous && g<=1);
        previous=g;
    }
    assert(growth(-1)==0&&growth(9)>.24f&&growth(90)>.35f);
    assert(darkness(5)==1&&darkness(7)==0&&darkness(18)==0&&darkness(20)==1);
    assert(darkness(6)==.5f&&darkness(19)==.5f);
    std::puts("PASS real-time growth, pause, 90-day sleep, rollback and day/night");
    {
        std::fstream f(path,std::ios::in|std::ios::out|std::ios::binary);
        f.seekp(39);
        f.put(char(0x44));
    }
    assert(!restored.load(path.c_str(),epoch)&&restored.time==top);
    for(int i=0;i<98;i++){
        std::ofstream(path,std::ios::binary).write(std::string(i,'Q').data(),i);
        assert(!restored.load(path.c_str(),epoch)&&restored.time==top);
    }
    w.plants[0].pos.y=std::numeric_limits<float>::quiet_NaN();
    assert(w.save(path.c_str(),epoch));
    assert(!restored.load(path.c_str(),epoch));
    w.plants.assign(maxPlants,Plant{});
    assert(w.save(path.c_str(),epoch));
    assert(restored.load(path.c_str(),epoch));
    w.plants.push_back(Plant{});
    assert(w.save(path.c_str(),epoch));
    assert(!restored.load(path.c_str(),epoch));
    std::remove(path.c_str());
    std::puts("PASS atomic overwrite, corrupt CRC, truncation, NaN and count bounds");
}
