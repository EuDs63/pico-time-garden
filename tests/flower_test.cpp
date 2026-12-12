#include "flora.h"
#include <cassert>
#include <chrono>
#include <cstdio>

int main(){
    using Clock=std::chrono::steady_clock;
    for(bool compact:{false,true})for(int kind=0;kind<3;kind++){
        Flower flower;
        Mesh sorted;
        int total=0;
        auto start=Clock::now();
        for(int i=0;i<=100;i++){
            Plant p={{},kind,200u,0};
            flower.build(p,.01f*i,compact);
            assert(!flower.body.data.empty());
            assert(flower.order(sorted,{.23f,.16f,.4f},true));
            assert(!flower.order(sorted,{.231f,.16f,.4f},false));
            assert(sorted.data.size()==flower.leaves.data.size());
            if(i>=4)assert(!sorted.data.empty());
            for(auto* mesh:{&flower.body,&flower.leaves,&flower.sparks}){
                assert(mesh->data.size()%3==0);
                for(const auto& v:mesh->data)assert(v.p.len()<.55f);
            }
            total+=int((flower.body.data.size()+sorted.data.size()+flower.sparks.data.size())/3);
        }
        double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count()/101;
        std::printf("PASS species=%d compact=%d ages=101 mean build+check %.3f ms average tris %d mature tris %zu\n",
                    kind,compact,ms,total/101,(flower.body.data.size()+sorted.data.size()+flower.sparks.data.size())/3);
    }
}
