#pragma once
namespace glsl {
constexpr auto vertex=R"(#version 300 es
layout(location=0) in vec3 p;
layout(location=1) in vec4 rgb;
layout(location=2) in vec4 nm;
uniform mat4 vp;
uniform vec3 center,eye;
uniform float clockSec,phase,pulse,stage;
out vec3 pos,norm,tint;
flat out float mode;
out float power;
void main(){
    mode=nm.w;
    norm=nm.xyz/127.;
    if(mode==5.)norm.xy=(nm.xy+128.)/256.;
    tint=rgb.bgr;
    vec3 q=p;
    float t=clockSec;
    power=1.;
    if(mode==11.){
        float a=phase+p.y*113.+p.x*218.;
        q+=vec3(.019*sin(t*.41+a),.024*sin(t*.8+a),.016*cos(t*.51+a));
        power=(.52+.48*cos(t*1.7+a))*stage;
    }
    if(mode!=4.&&mode!=5.){
        float w=clamp((p.y-.032)*4.,0.,1.);
        float a=phase+p.y*4.+p.x*3.;
        q.xz+=vec2(sin(t*.92+a),.67*cos(t*.717+a))*(w*w*.008+w*.021*pulse);
    }
    pos=center+q;
    if(mode>=10.){
        vec3 v=normalize(eye-pos);
        vec3 u=normalize(cross(vec3(.00001,1.,0.),v));
        pos+=(nm.z*.001)*(u*norm.x+cross(v,u)*norm.y+v*.22);
    }
    gl_Position=vp*vec4(pos,1.);
}
)";
constexpr auto fragment=R"(#version 300 es
precision highp float;
in vec3 pos,norm,tint;
in float power;
flat in float mode;
uniform vec3 center,eye;
uniform float clockSec,night,pulse,phase;
uniform sampler2D letters;
out vec4 color;
float pow2(float x){return x*x;}
float ink(float d,float width){
    float aa=max(fwidth(d)*.7,.001);
    return (1.-smoothstep(width,width+aa,abs(d)))*min(1.,width*2./aa);
}
void main(){
    if(mode==4.){color=vec4(tint,1.);return;}
    if(mode==5.){
        float a=texture(letters,norm.xy).r;
        if(a<.015)discard;
        color=vec4(tint*a,a);
        return;
    }
    if(mode>=10.){
        float r=length(norm.xy);
        float h=pow2(max(0.,1.-r));
        float core=mode==11.?exp(-r*17.)*3.:0.;
        float g=power*(h*(.27+night*.18+pulse*.37)+core);
        color=vec4(tint*g,min(1.,g*.77));
        return;
    }
    vec3 look=normalize(eye-pos);
    vec3 light=normalize(vec3(-.56,1.,.58));
    vec3 H=normalize(look+light);
    float t=clockSec;
    float h=pos.y-center.y;
    float ripple=sin(22.*h-2.8*t+phase);
    float wave=pow(max(0.,ripple),5.)+1.5*pulse;
    if(mode>=6.){
        vec3 N=normalize(cross(dFdx(pos),dFdy(pos)));
        float rim=pow2(1.-abs(dot(N,look)));
        float spec=pow(abs(dot(N,H)),16.);
        float x=abs(norm.x),y=norm.y;
        float border=ink(1.-x,.018);
        float rib=ink(x,.018);
        float a=y-.18*x-.083*x*x;
        float v=mode==6.?a*8.:a*5.;
        float small=abs(fract(v+.5)-.5);
        float veins=ink(small,.029)*(1.-.86*x);
        float flow=pow(max(0.,cos(8.*y-3.6*t+phase+16.*h)),5.);
        float striae=.04*sin(44.*norm.x+7.*y);
        vec3 nerve=mix(tint,vec3(.99,1.,.68),mode==6.?.45:.75);
        float sheen=dot(N,light);
        float bright=.5+.36*y+striae+.18*abs(sheen)+.16*rim;
        if(mode==6.)bright-=.14;
        vec3 base=tint*(bright*(1.-night*.36));
        if(mode!=6.)base+=tint*(.12*pow2(1.-x)+.064*y);
        if(mode==7.)base+=vec3(.35,.13,.021)*pow2(1.-y);
        if(mode==8.)base+=vec3(.37,.13,.05)*pow2(y);
        if(mode==9.)base+=vec3(.36,.32,.03)*y;
        float filament=(border*.82+rib*.88+veins*.55)*(.55+.42*night+.53*flow+.29*wave);
        vec3 c=base+nerve*filament+(.12*rim+.18*spec)*nerve+(.046*wave+.16*pulse)*tint;
        if(mode!=6.)c*=vec3(.84,.83,.89);
        float alpha=clamp((mode==6.?.75:.69)+.14*rim+.37*filament-.06*night,0.,.99);
        color=vec4(c*alpha,alpha);
        return;
    }
    vec3 N=normalize(norm);
    float lit=max(0.,dot(N,light));
    float shine=pow(max(0.,dot(N,H)),23.);
    vec3 c=tint*(.54+.45*lit)*(.98-.29*night)+.23*shine;
    if(mode==1.)c+=vec3(.09,.13,.14)*(1.-abs(dot(N,look)));
    if(mode==2.)c+=tint*(.33+shine);
    if(mode==3.)c=tint*(1.13+.31*wave)+vec3(.15+.26*shine);
    color=vec4(c,1.);
}
)";
constexpr auto skyVS=R"(#version 300 es
uniform mat4 vp;
uniform vec3 eye;
out vec3 ray;
void main(){
    vec2 a=gl_VertexID==0?vec2(-1.,-1.):gl_VertexID==1?vec2(3.,-1.):vec2(-1.,3.);
    gl_Position=vec4(a,1.,1.);
    vec4 w=inverse(vp)*vec4(a,.2,1.);
    ray=w.xyz/w.w-eye;
}
)";
constexpr auto skyFS=R"(#version 300 es
precision highp float;
in vec3 ray;
uniform float night;
out vec4 color;
float hash(vec2 p){
    vec3 p3=fract(vec3(p.xyx)*vec3(.1031,.103,.0973));
    p3+=dot(p3,p3.yzx+33.33);
    return fract((p3.x+p3.y)*p3.z);
}
void main(){
    vec3 d=normalize(ray);
    float haze=exp(-abs(d.y+.16)*3.1);
    vec3 c=mix(vec3(.045,.117,.146),vec3(.006,.013,.057),night);
    c+=haze*mix(vec3(.109,.165,.125),vec3(.046,.058,.103),night);
    float glow=pow(max(0.,dot(d,normalize(vec3(-.58,.06,-1.)))),9.);
    c+=mix(vec3(.32,.236,.12),vec3(.02,.057,.063),night)*glow;
    vec2 uv=vec2(atan(d.x,-d.z),asin(d.y))*26.;
    vec2 i=floor(uv);
    float value=hash(i);
    vec2 p=fract(uv)-(.35+.30*vec2(hash(i+21.),hash(i+9.)));
    float a=step(.82,value)*exp(-length(p)*(24.+value*14.));
    float b=step(.97,value)*exp(-length(p)*6.);
    c+=(a+.37*b)*(1.-smoothstep(.14,.35,length(p)))*vec3(.98,.85,.61)*(.39+night);
    color=vec4(c,1.);
}
)";
}
