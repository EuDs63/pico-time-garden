#include "flora.h"

namespace {
constexpr uint32_t gold=0xf8be70, pollen=0xffeb99;
V dir(float a){return {cosf(a),0,sinf(a)};}
void sphere(Mesh& m,V p,float r,uint32_t c,int n=5){
    m.ball(p,{r,r,r},c,n,n/2+1);
}
// Quads face each eye independently in the vertex shader. Their centre is
// attached to the same wind field as stems, leaf surfaces and flower filaments.
void halo(Mesh& m,V p,int millimeters,uint32_t tint,int8_t type=10){
    auto corner=[&](int x,int y){
        return Vertex{p,tint,int8_t(x*127),int8_t(y*127),int8_t(millimeters),type};
    };
    for(auto v:{corner(-1,-1),corner(1,-1),corner(1,1),corner(-1,-1),corner(1,1),corner(-1,1)})
        m.data.push_back(v);
}
struct Builder {
    Flower& f;
    Mesh& m;
    Mesh& glow;
    float stage,spin;
    int kind;
    uint32_t state;
    bool compact;
    float rnd(){
        state=1664525*state+1013904223;return (state>>8)/16777216.f;
    }
    void dew(V p,float r,uint32_t c){
        m.material=3;sphere(m,p,r,c,compact?4:6);m.material=0;
        halo(glow,p,std::clamp(int(6600*r),5,52),c);
    }
    void pot(){
        // Glazed shallow foot, brass rim, a ring of hour markings.
        m.material=2;
        m.tube(up*.002f,up*.005f,.026f,.028f,gold,16);
        m.material=1;
        m.tube(up*.005f,up*.015f,.028f,.041f,0x23685d,16);
        m.tube(up*.015f,up*.024f,.041f,.043f,0x135349,16);
        m.material=2;
        m.tube(up*.023f,up*.025f,.0435f,.044f,gold,16);
        m.material=0;
        m.tube(up*.0251f,up*.026f,.040f,.038f,0x143933,16);
        for(int i=0;i<32;i++){
            V q=dir(i*tau/32);
            m.tube(q*.0365f+up*.0264f,q*(i%4==0?.027f:.033f)+up*.0264f,.00085f,.0005f,gold,4);
            if(i%4==0)dew(q*.029f+up*.027f,.0014f,pollen);
        }
        for(int i=0;i<20;i++){
            float a=tau*rnd(),r=(.002f+.004f*rnd());
            V p=dir(a)*(.013f+.018f*rnd())+up*.026f;
            m.ball(p,{r,r*.8f,r*1.28f},i%2?0x408572:0x205b57,5,3);
        }
        dew(up*.036f,.010f,kind==0?0xffed94:kind==1?0xe1baff:0xff9572);
    }
    V curve(V a,V b,V bend,float t){
        return a+(b-a)*t+bend*(4*t*(1-t));
    }
    void stem(V a,V b,V bend,float width,uint32_t tint,int n=10){
        if(compact)n=std::max(3,n*2/3);
        V last=a;
        for(int j=1;j<=n;j++){
            float t=float(j)/n;
            V p=curve(a,b,bend,t);
            m.tube(last,p,width*(1-.6f*(t-1.f/n)),width*(1-.6f*t),tint,5);
            last=p;
        }
    }
    // Each leaf is a cupped, slightly twisted parametric sheet. Signed width
    // and distance along the midrib are packed alongside the material index.
    void sheet(V p,V reach,V bend,V side,float width,float cup,uint32_t tint,int8_t type,float twist=0){
        V face=unit(cross(side,reach));
        if(face.y<0)face=face*(-1);
        auto vertex=[&](float t,float w){
            float profile=powf(std::max(.0001f,sinf(3.14159265f*t)),type==6?.72f:.59f);
            if(type==8)profile=.23f+.86f*sinf(2.64f*t);
            if(type==9)profile*=1.45f-.85f*t;
            float ripple=(type==6?.01f:.055f)*sinf(21*t+2*w+spin);
            V q=curve(p,p+reach,bend,t)+side*(width*profile*w*(1+ripple));
            q=q+face*((cup*w*w+twist*w*(t-.35f)+width*ripple*w*w)*profile);
            return Vertex{q,tint,int8_t(w*127.f),int8_t(127.f*t),0,type};
        };
        Mesh& poly=f.leaves;
        size_t first=poly.data.size();
        int cols=compact?2:4,rows=compact?5:9;
        Vertex prev[5];
        for(int j=0;j<=rows;j++){
            Vertex left{},lower{};
            for(int i=0;i<=cols;i++){
                Vertex a=vertex(float(j)/rows,2.f*i/cols-1);
                if(j&&i){
                    for(auto v:{lower,prev[i],left,left,prev[i],a})poly.data.push_back(v);
                }
                left=a;
                if(j)lower=prev[i];
                prev[i]=a;
            }
        }
        f.pieces.push_back({curve(p,p+reach,bend,.5f),first,poly.data.size()-first,0});
    }
    void rosette(){
        constexpr uint32_t colors[][4]={
            {0x1caaa2,0x56d1a0,0x0e827d,0x57bd95},
            {0x487bb1,0x48c9d9,0x384695,0x7667c7},
            {0x64bc8a,0xeaa654,0x339a82,0xb9cb66}};
        for(int i=0;i<17;i++){
            float t=i/17.f,a=spin+i*2.39996f;
            float k=(.38f+stage*.74f)*smooth((stage-t*.73f)*6.5f);
            if(k<.02f)continue;
            float radius=(.123f-.032f*t+.039f*rnd())*k;
            V out=dir(a),side=cross(up,out);
            V p=up*(.034f+t*.018f)+out*.006f;
            float tilt=.31f+t*1.08f+rnd()*.27f;
            V reach=out*(radius*cosf(tilt))+up*(radius*sinf(tilt));
            float w=(kind==1?.018f:kind==2?.010f:.028f)*k;
            sheet(p,reach,up*(.032f*k)+side*(.019f*k*(rnd()-.5f)),side,w,.28f*w,colors[kind][i%4],6,w*(rnd()-.5f));
            if(i%3==0)dew(p+reach,.002f*k,0xd1ffde);
        }
    }
    void lotus(V center,float k,float a){
        if(k<=.01f)return;
        for(int row=0;row<3;row++){
            int n=10-row*2;
            float height=.018f+.019f*row;
            float radius=.079f-.024f*row;
            for(int i=0;i<n;i++){
                float t=i*tau/n+a+.38f*row;
                V d=dir(t),s=cross(up,d);
                V span=(d*radius+up*(height+.011f*rnd()))*k;
                V bow=(d*.011f-up*(.014f-row*.002f))*k;
                uint32_t tint=row==0?0x50d4b7:row==1?0xffce89:0xff9a68;
                sheet(center,span,bow,s,(.020f-.002f*row)*k,.008f*k,tint,7,.0015f*k);
                if(row==0&&i%2)dew(center+span,.0019f*k,pollen);
            }
        }
        for(int i=0;i<17;i++){
            V d=dir(i*tau/17);
            V q=center+(d*(.014f*rnd()+.009f)+up*(.034f+.013f*rnd()))*k;
            stem(center,q,d*(k*.003f),.00092f*k,gold,4);
            dew(q,k*.00186f,pollen);
        }
        dew(center+up*(.022f*k),.010f*k,0xffb53f);
    }
    void lilies(){
        for(int j=0;j<3;j++){
            float a=spin+2.27f*j;
            float k=smooth((stage-(j==0?.14f:j==1?.55f:.76f))/.22f);
            if(k<.02f)continue;
            V d=dir(a),s=cross(up,d),base=up*.035f;
            V reach=(up*(.085f+stage*(j?.076f:.133f))+d*(j?.093f:.022f))*k;
            V bow=s*((j?.018f:.029f)*k);
            V top=base+reach;
            stem(base,top,bow,.0038f*k,0x43ad88);
            float bud=smooth((stage-(j==0?.29f:j==1?.64f:.84f))/.15f);
            lotus(top,k*(j?.62f:1.f)*(.32f+.68f*bud),a);
            for(int i=0;i<3;i++){
                float t=.17f+.19f*i;
                V leaf=curve(base,top,bow,t);
                V out=dir(a+i*2.39996f);
                sheet(leaf,(out*.064f+up*.048f)*k,up*(.014f*k),cross(up,out),
                    .018f*k,.005f*k,0x39a88c,6,.006f*k);
            }
        }
    }
    void chimes(){
        for(int j=0;j<6;j++){
            float k=smooth((stage-j*.125f-.045f)/.22f);
            if(k<.012f)continue;
            V out=dir(spin+j*2.39996f),side=cross(up,out),base=up*.035f;
            float h=(.133f+stage*.145f-.019f*j)*k;
            V top=base+up*h+out*((j?.115f:.067f)*k);
            V bow=up*(.079f*k)+out*(-.031f*k);
            stem(base,top,bow,.0035f*k,0x689ac7);
            for(int i=0;i<2;i++){
                V leaf=curve(base,top,bow,.22f+.205f*i);
                V d=side*(i?1.f:-1.f);
                sheet(leaf,(up*.054f+d*.053f)*k,up*(.019f*k),cross(up,d),
                    .012f*k,.004f*k,0x609ed7,6,.002f*k);
            }
            for(int i=0;i<8;i++){
                V d=dir(i*tau/8);
                sheet(top,(d*.020f-up*.047f)*k,(d*.015f+up*.006f)*k,cross(up,d),.014f*k,
                    -.002f*k,i%2?0x6965d9:0x9463eb,8);
                if(i%2)dew(top+(d*.020f-up*.047f)*k,.0021f*k,0xf9d6ff);
            }
            V bell=top-up*(.057f*k);
            m.tube(top,bell,.0011f*k,.00074f*k,gold,5);
            dew(bell,.006f*k,0xffd191);
            dew(top-up*(.025f*k),.008f*k,0xd5a9ff);
        }
    }
    void feathers(){
        for(int j=0;j<7;j++){
            float k=smooth((stage-j*.112f-.025f)/.29f);
            if(k<.01f)continue;
            V out=dir(spin+j*2.4f),side=cross(up,out),base=up*.034f;
            V top=base+(up*(.103f+.164f*stage-.021f*j)+out*(.043f+.018f*j))*k;
            V bow=(side*.019f+up*.035f)*k;
            stem(base,top,bow,.0027f*k,0xdba95b);
            for(int i=0;i<19;i++){
                float t=.25f+i*.038f,sgn=i%2?1.f:-1.f;
                V p=curve(base,top,bow,t);
                float w=(.049f-.029f*t)*k;
                V d=side*sgn+out*.3f;
                V span=d*w+up*(.025f*k);
                uint32_t c=t<.48f?0xc94b56:t<.77f?0xff7045:0xffbf5c;
                sheet(p,span,(d*.008f-up*.011f)*k,cross(up,d),w*.274f,w*.035f,c,9);
                if(i%5==0)dew(p+span,.0016f*k,pollen);
            }
            dew(top,.0042f*k,pollen);
        }
    }
    void assemble(){
        pot();
        auto seed=state;
        rosette();
        state=seed;
        if(kind==0)lilies();
        if(kind==1)chimes();
        if(kind==2)feathers();
        for(int i=0;i<36;i++){
            V p=dir(rnd()*tau)*(.064f+.139f*rnd());
            p.y=.036f+.317f*rnd();
            halo(glow,p,4+int(10*rnd()),i%3?pollen:0x70ffce,11);
        }
    }
};
}
void Flower::build(const Plant& plant,float a,bool compact){
    pieces.clear();
    body.data.clear();leaves.data.clear();sparks.data.clear();
    Builder b{*this,body,sparks,a,plant.seed*2.39996f,plant.species,plant.seed*7919u+37,compact};
    b.assemble();
}
bool Flower::order(Mesh& out,V eye,bool force){
    if(!force&&(eye-sortedAt).len()<.038f)return false;
    sortedAt=eye;
    for(auto& x:pieces)x.dist=dot(eye-x.mid,eye-x.mid);
    std::sort(pieces.begin(),pieces.end(),[](const Piece& a,const Piece& b){return a.dist>b.dist;});
    out.data.clear();
    for(auto& x:pieces){
        auto first=leaves.data.begin()+x.first;
        out.data.insert(out.data.end(),first,first+x.count);
    }
    return true;
}
