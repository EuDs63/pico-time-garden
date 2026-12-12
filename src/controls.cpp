#include "scene.h"
#include "mesh.h"
#include <string>
#include <cwchar>
#include <cstdio>

namespace {
constexpr uint32_t pearl=0xfffae4,amber=0xffce84,ink=0x102827;
constexpr uint32_t hues[]={0x69e8bb,0xd2b7ff,0xff9e70,amber,pearl,pearl};
#include "letters.h"
struct Board {
    Mesh& m;
    V u,v,n,p;
    V at(float x,float y,float z=0)const{return p+u*x+v*y+n*z;}
    void plaque(float x,float y,float w,float h,float z,float r,uint32_t c){
        V center=at(x,y,z), first{},last{};
        for(int j=0;j<4;j++){
            float dx=(j==0||j==3)?w*.5f-r:-w*.5f+r,dy=j<2?h*.5f-r:-h*.5f+r;
            for(int k=0;k<=6;k++){
                float a=(j*6+k)*tau/24;
                V next=at(x+dx+r*cosf(a),y+dy+r*sinf(a),z);
                if(j+k>0)m.tri(center,last,next,c);else first=next;
                last=next;
            }
        }
        m.tri(center,last,first,c);
    }
    void text(const std::wstring& line,float x,float y,float size,uint32_t c,float z=.003f){
        auto width=[&](wchar_t l){return size*(l<128?.51f:.91f);};
        for(auto l:line)x-=.5f*width(l);
        for(auto l:line){
            float mid=x+.5f*width(l);x+=width(l);
            auto t=std::wcschr(glyphs,l);
            if(!t||l==L' ')continue;
            int idx=int(t-glyphs);
            auto corner=[&](int a,int b){
                int tx=(idx%16+a)*16-128,ty=(idx/16+b)*16-128;
                return Vertex{at(mid+(a-.5f)*size,y+(.5f-b)*size,z),c,
                    int8_t(std::min(127,tx)),int8_t(std::min(127,ty)),0,5};
            };
            for(auto pt:{corner(0,0),corner(0,1),corner(1,1),corner(0,0),corner(1,1),corner(1,0)})
                m.data.push_back(pt);
        }
    }
    void dash(float a,float b,float x,float y,float w,uint32_t c){
        V pt=at(a,b,.003f),q=at(x,y,.003f),d=unit(cross(n,q-pt))*w;
        m.quad(pt-d,q-d,q+d,pt+d,c);
    }
    void icon(int k,float x,uint32_t c){
        auto line=[&](float a,float b,float d,float e){
            dash(x+a*.001f,.002f+b*.001f,x+d*.001f,.002f+e*.001f,.00096f,c);
        };
        switch(k){
        case Lotus:
            line(0,-8,-11,-2);line(-11,-2,-12,5);line(-12,5,-5,2);
            line(0,-8,11,-2);line(11,-2,12,5);line(12,5,5,2);
            line(-5,2,0,10);line(0,10,5,2);line(5,2,0,-8);line(-5,2,0,-8);break;
        case Chime:
            line(-7,-4,-5,6);line(-5,6,0,9);line(0,9,5,6);line(5,6,7,-4);
            line(-10,-5,10,-5);line(0,-5,0,-9);line(-2,-9,2,-9);break;
        case Feather:
            line(-7,-9,6,10);
            for(int i=-2;i<2;i++){
                float u=2.9f*i;
                line(u,u*1.4f,u-3,u*1.4f+6);line(u,u*1.4f,u+7,u*1.4f-.3f);
            }break;
        case Future:
            for(int i=0;i<24;i++){
                float a=i*tau/24,b=(i+1)*tau/24;
                line(9*cosf(a),9*sinf(a),9*cosf(b),9*sinf(b));
            }
            line(0,0,0,6);line(0,0,5,-2);break;
        case Undo:
            line(-10,3,5,3);line(5,3,10,-1);line(10,-1,10,-6);line(10,-6,0,-6);
            line(-10,3,-4,9);line(-10,3,-4,-3);break;
        case Hide:
            line(-10,3,0,-5);line(0,-5,10,3);break;
        }
    }
};
constexpr const wchar_t* names[]={L"月莲",L"风铃",L"朱羽",L"盛放",L"撤回",L"收起"};
std::wstring instructions(const Scene& s){
    if(!s.handAccess)return L"请在系统中允许手部追踪";
    if(s.recall>.4f&&s.recall<3.f)return L"双掌继续向上  召回全部花盆";
    if(s.owner>=0){
        if(s.held>=0&&s.compost>0)return s.compost>=.85f?L"松手收回花盆":L"继续捏住  将花盆收回";
        if(s.occupied())return L"太近了  再分开一些";
        return s.held>=0?L"移到新位置松手  放回面板可收回":L"移开种子  在金环处松手种下";
    }
    for(auto& f:s.fingers)if(f.valid&&f.key>=0){
        if(f.key<3)return L"捏住种子  从面板取出";
        if(f.key==Future)return s.future?L"回到花园此刻的样子":L"预览月下盛放  不改变花龄";
        if(f.key==Hide)return L"双掌朝上可重新唤出面板";
        return L"撤回上一次种植或移动";
    }
    for(auto& f:s.fingers)if(f.valid&&f.root>=0&&f.root<int(s.world.plants.size())){
        auto& p=s.world.plants[f.root];
        int hours=int((s.world.time-p.born)/3600);
        return std::wstring(names[p.species])+L"  "+
            (hours==0?L"新芽":hours<24?std::to_wstring(hours)+L" 小时":std::to_wstring(hours/24)+L" 天")
            +L"   捏住花盆移动";
    }
    if(s.hint>0)switch(s.notice){
    case Planted:return L"已种下  离开后也会继续长大";
    case Moved:return L"移栽完成";
    case Removed:return L"已收回花盆  可撤回";
    case Recalled:return L"花盆已召回面前";
    case Undone:return L"已撤回";
    case NoUndo:return L"暂无可撤回的操作";
    case Full:return L"花园已满  捏住花盆放回面板";
    case Crowded:return L"花盆太近  请换个位置";
    case Cancelled:return L"已取消  请在面板外松手";
    case Returned:return L"已找回房间里的花园";
    default:break;
    }
    if(s.future)return L"月下盛放预览  花龄不变";
    if(s.time<11||s.world.plants.empty())return L"捏住左侧种子  移开后松手种下";
    int tip=int(s.time/8)%4;
    if(tip==0)return L"捏住花盆移动  放回面板可收回";
    if(tip==1)return L"轻触枝叶  听花开的声音";
    if(tip==2)return L"双掌向上唤出面板  三秒召回花盆";
    return L"捏住左侧种子  移开后松手种下";
}
void ring(Mesh& m,V p,float r,uint32_t c){
    for(int i=0;i<56;i++){
        auto pt=[&](int k,float a){return p+V{cosf(tau*k/56),0,sinf(tau*k/56)}*a;};
        if(i%7==6)continue;
        m.quad(pt(i,r),pt(i+1,r),pt(i+1,r+.002f),pt(i,r+.002f),c);
    }
}
}
void instruments(Mesh& m,const Scene& s){
    m.material=4;
    for(auto& f:s.fingers)if(f.valid&&f.root>=0&&s.owner<0&&f.root<int(s.world.plants.size())){
        ring(m,s.desk.map(s.world.plants[f.root].pos)+up*.013f,.051f,amber);
    }
    if(s.owner>=0){
        ring(m,s.target+up*.004f,.049f,s.occupied()?0xff5139:amber);
    }
    if(!s.showUI)return;
    Board b{m,s.bar.right,up*.83f-s.bar.back*.558f,s.bar.back*.83f+up*.558f,s.bar.origin};
    b.plaque(0,0,.388f,.110f,-.002f,.024f,0xc59253);
    b.plaque(0,0,.385f,.107f,-.001f,.023f,ink);
    b.text(L"时间花园",-.140f,.033f,.016f,amber);
    b.text(instructions(s),.038f,.033f,.015f,pearl);
    for(int i=0;i<6;i++){
        float x=keyX(i);
        bool active=s.future&&i==Future,hover=s.fingers[0].key==i||s.fingers[1].key==i;
        if(hover)b.plaque(x,-.013f,.059f,.067f,0,.014f,hues[i]);
        uint32_t tint=active?hues[i]:hover?0x335552:(i<3?0x204340:0x193331);
        b.plaque(x,-.013f,.056f,.064f,.001f,.012f,tint);
        b.icon(i,x,active?ink:hues[i]);
        b.text(active?L"此刻":names[i],x,-.027f,.017f,active?ink:pearl);
    }
    if(s.compost>0)b.dash(-.159f,-.049f,-.159f+.318f*sat(s.compost/.85f),-.049f,.0014f,0xff8866);
}
