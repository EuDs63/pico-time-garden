#include "mesh.h"
namespace {

struct Circle {
    V v[257];
    explicit Circle(int n){
        for(int i=0;i<n;i++)v[i]={cosf(tau*i/n),sinf(tau*i/n),0};
        v[n]=v[0];
    }
};
const V* ring(int i){
    static const Circle rings[]={Circle(3),Circle(4),Circle(5),Circle(6),Circle(7),Circle(8),
        Circle(9),Circle(10),Circle(11),Circle(12),Circle(13),Circle(14),Circle(15),Circle(16)};
    static const Circle full(256);
    return i==256?full.v:rings[i-3].v;
}
}
void Mesh::tri(V a,V b,V c,uint32_t color){
    V crossProduct=cross(b-a,c-a);
    float size=crossProduct.len();
    V n=crossProduct*(127.f/std::max(1.e-14f,size));
    Vertex p={a,color,int8_t(n.x),int8_t(n.y),int8_t(n.z),material};
    data.push_back(p);p.p=b;data.push_back(p);p.p=c;data.push_back(p);
}
void Mesh::quad(V a,V b,V c,V d,uint32_t color){
    tri(a,b,c,color);
    tri(a,c,d,color);
}
void Mesh::box(V c,V size,uint32_t color,float yaw){
    float co=cosf(yaw),si=sinf(yaw);
    V x=V{co,0,-si}*(.5f*size.x),z=V{si,0,co}*(.5f*size.z),y={0,.5f*size.y,0};
    V p[]={c-x-z,c-x+z,c+x+z,c+x-z};
    for(int i=0;i<4;i++){
        int j=(i+1)%4;
        quad(p[i]-y,p[j]-y,p[j]+y,p[i]+y,color);
    }
    quad(p[0]+y,p[1]+y,p[2]+y,p[3]+y,color);
    quad(p[3]-y,p[2]-y,p[1]-y,p[0]-y,color);
}
void Mesh::tube(V a,V b,float ra,float rb,uint32_t color,int n){
    n=n==256?n:std::clamp(n,3,16);
    auto r=ring(n);
    V axis=unit(b-a),x=unit(cross(axis,fabsf(axis.z)<.94f?V{0,0,1}:V{1,0,0})),y=cross(axis,x);
    V last=a+x*ra,top=b+x*rb;
    for(int i=1;i<=n;++i){
        V dir=x*r[i].x+y*r[i].y, l=a+dir*ra,t=b+dir*rb;
        if(ra>0){tri(last,l,top,color);tri(a,l,last,color);}
        if(rb>0){tri(l,t,top,color);tri(b,top,t,color);}
        last=l;top=t;
    }
}
void Mesh::ball(V center,V radius,uint32_t color,int n,int rows){
    n=std::clamp(n,3,16);
    const auto r=ring(n);
    V prev[17];
    std::fill_n(prev,n+1,center-V{0,radius.y,0});
    for(int j=1;j<=rows;j++){
        float ang=tau*(.5f*j/rows-.25f),c=cosf(ang),s=sinf(ang);
        V last{},lower{};
        for(int i=0;i<=n;i++){
            V p=center+V{radius.x*r[i].x*c,radius.y*s,radius.z*r[i].y*c};
            if(i && j>1)tri(lower,last,prev[i],color);
            if(i && j<rows)tri(prev[i],last,p,color);
            last=p;lower=prev[i];prev[i]=p;
        }
    }
}
