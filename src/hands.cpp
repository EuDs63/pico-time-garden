#include "scene.h"
#include <GLES3/gl3.h>
#include <android/log.h>
#include <vector>

void drawRoom(const float* viewProj);

namespace {
const char* vs=R"(#version 300 es
layout(location=0) in vec3 p;
layout(location=1) in vec3 n;
layout(location=2) in float heat;
uniform mat4 vp;
uniform vec3 eye;
out vec3 norm,viewDir;
out float pinch;
void main(){
  gl_Position=vp*vec4(p,1.);
  norm=n;
  viewDir=eye-p;
  pinch=heat;
}
)";
const char* fs=R"(#version 300 es
precision highp float;
in vec3 norm,viewDir;
in float pinch;
uniform bool halo;
out vec4 color;
void main(){
  vec3 c=mix(vec3(.66,1.,.89),vec3(1.,.70,.26),pinch);
  if(halo){
    float d=length(norm.xy);
    float k=exp(-abs(d-.62)*39.)*.86+exp(-abs(d-.62)*11.)*.22;
    float a=min(1.,k)*(.58+.42*pinch);
    if(a<.04)discard;
    color=vec4(c*a,a);
  }else{
    vec3 N=normalize(norm);
    float edge=1.-abs(dot(N,normalize(viewDir)));
    float rim=edge*edge;
    color=vec4(vec3(.016,.034,.081)+c*(.09+.06*N.y+.68*rim),1.);
  }
}
)";

struct Vertex { V p,n; float heat; };
struct HandRenderer {
    GLuint program=0,vao=0,vbo=0;
    GLint vp=-1,eye=-1,halo=-1;
    bool failed=false;
    std::vector<Vertex> vertices;
    void init(){
        program=glCreateProgram();
        for(GLenum stage:{GL_VERTEX_SHADER,GL_FRAGMENT_SHADER}){
            GLuint shader=glCreateShader(stage);
            glShaderSource(shader,1,stage==GL_VERTEX_SHADER?&vs:&fs,nullptr);
            glCompileShader(shader);
            glAttachShader(program,shader);
            glDeleteShader(shader);
        }
        glLinkProgram(program);
        GLint status=0;
        glGetProgramiv(program,GL_LINK_STATUS,&status);
        if(!status){
            char msg[1024]{};
            glGetProgramInfoLog(program,sizeof(msg),nullptr,msg);
            __android_log_print(ANDROID_LOG_ERROR,"TimeGarden","Hand shader %s",msg);
            failed=true;
            return;
        }
        vp=glGetUniformLocation(program,"vp");
        eye=glGetUniformLocation(program,"eye");
        halo=glGetUniformLocation(program,"halo");
        glGenVertexArrays(1,&vao);
        glBindVertexArray(vao);
        glGenBuffers(1,&vbo);
        glBindBuffer(GL_ARRAY_BUFFER,vbo);
        for(int i=0;i<3;++i){
            glEnableVertexAttribArray(i);
            glVertexAttribPointer(i,i==2?1:3,GL_FLOAT,GL_FALSE,sizeof(Vertex),
                reinterpret_cast<void*>(i*sizeof(V)));
        }
        vertices.reserve(24000);
    }
    void quad(Vertex a,Vertex b,Vertex c,Vertex d){
        vertices.push_back(a); vertices.push_back(b); vertices.push_back(c);
        vertices.push_back(c); vertices.push_back(b); vertices.push_back(d);
    }
    // Tapered cylinders with two bevelled hemispheres. Each hand shares
    // a single geometry batch, including the wider capsules across the palm.
    void capsule(V a,V b,float ra,float rb,float heat){
        if((a-b).len()<.001f || (a-b).len()>.18f)return;
        V z=unit(b-a);
        V x=unit(cross(z,fabsf(z.y)<.94f?V{0,1,0}:V{1,0,0})), y=cross(z,x);
        static constexpr int sides=10;
        static const auto directions=[](){
            struct Directions{V v[sides];} result;
            for(int i=0;i<sides;i++){
                float angle=6.2831853f*i/sides;
                result.v[i]={cosf(angle),sinf(angle),0};
            }
            return result;
        }();
        constexpr float radial[]={0,.7071f,1,1,.7071f,0};
        constexpr float axial[]={-1,-.7071f,0,0,.7071f,1};
        Vertex last[6];
        for(int i=0;i<=sides;i++){
            V d=directions.v[i%sides], normal=x*d.x+y*d.y;
            Vertex current[6];
            for(int j=0;j<6;j++){
                V n=normal*radial[j]+z*axial[j];
                current[j]={j<3?a+n*ra:b+n*rb,n,heat};
                if(i && j)quad(last[j-1],last[j],current[j-1],current[j]);
            }
            std::copy_n(current,6,last);
        }
    }
    static float squeeze(const Hand& h){
        return std::clamp((.057f-(h.joints[5]-h.joints[10]).len())/.031f,0.f,1.f);
    }
    void append(const Hand& h,bool mr){
        const V* j=h.joints;
        const float k=squeeze(h);
        const float scale=mr?.91f:.68f;
        // Fill the palm with overlapping knuckle-to-wrist volumes in MR.
        // Leave open space between the metacarpals for the VR skeleton.
        if(mr){
            V span=j[7]-j[22];
            for(int i=0;i<4;i++)
                capsule(j[1]+span*((1.5f-i)*.25f),j[7+5*i],.016f,.013f,0);
        } else capsule(j[1],j[0],.008f,.009f,k);
        for(int finger=0;finger<5;finger++){
            int tip=5+5*finger,base=finger?tip-4:2;
            float hot=finger<2?k:0;
            auto radius=[&](int i){
                float r=h.radii[i];
                if(!(r>.002f)) r=i==tip?.007f:.0095f;
                return std::clamp(r,.005f,.014f)*scale;
            };
            if(!mr) capsule(j[0],j[base],.005f,radius(base),hot);
            for(int i=base;i<tip;++i)
                capsule(j[i],j[i+1],radius(i),radius(i+1),hot);
        }
    }
    void indicator(const Hand& h,V viewer){
        const float k=squeeze(h);
        for(int joint:{5,10}){
            if(joint==5 && k<.1f)continue;
            V p=h.joints[joint],z=unit(viewer-p);
            V x=unit(cross(fabsf(z.y)<.94f?V{0,1,0}:V{1,0,0},z)),y=cross(z,x);
            float size=.019f-.003f*k;
            auto corner=[&](float a,float b)->Vertex{
                return {p+(x*a+y*b)*size,{a,b,0},k};
            };
            quad(corner(-1,-1),corner(1,-1),corner(-1,1),corner(1,1));
        }
    }
} hands;
}

void drawHands(const Scene& s,const float* viewProj,V eye){
    if(s.mr)drawRoom(viewProj);
    if(!s.hands[0].active && !s.hands[1].active)return;
    if(!hands.program)hands.init();
    if(hands.failed)return;

    hands.vertices.clear();
    for(auto& h:s.hands)if(h.active)hands.append(h,s.mr);

    GLsizei opaque=hands.vertices.size();
    for(auto& h:s.hands)if(h.active)hands.indicator(h,eye);

    glUseProgram(hands.program);
    glBindVertexArray(hands.vao);
    glBindBuffer(GL_ARRAY_BUFFER,hands.vbo);
    glBufferData(GL_ARRAY_BUFFER,hands.vertices.size()*sizeof(Vertex),
        hands.vertices.data(),GL_STREAM_DRAW);
    glUniformMatrix4fv(hands.vp,1,GL_FALSE,viewProj);
    glUniform3f(hands.eye,eye.x,eye.y,eye.z);
    glUniform1i(hands.halo,0);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glColorMask(!s.mr,!s.mr,!s.mr,!s.mr);
    glDrawArrays(GL_TRIANGLES,0,opaque);

    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glUniform1i(hands.halo,1);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES,opaque,hands.vertices.size()-opaque);
    glDisable(GL_BLEND);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    glBindVertexArray(0);
    glUseProgram(0);
}

void shutdownHands(){
    glDeleteBuffers(1,&hands.vbo);
    glDeleteVertexArrays(1,&hands.vao);
    glDeleteProgram(hands.program);
    hands={};
}
