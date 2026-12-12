#include "scene.h"
#include "flora.h"
#include "shaders.h"
#include <android/log.h>
#include <GLES3/gl3.h>
#include <stdexcept>

namespace {
#define LOG(...) __android_log_print(ANDROID_LOG_INFO,"TimeGarden",__VA_ARGS__)

struct Batch {
    GLuint vao{},vbo{};
    GLsizei count=0;
    Mesh cpu;
    void upload(bool dynamic=false){
        if(!vao){
            glGenVertexArrays(1,&vao);
            glGenBuffers(1,&vbo);
            glBindVertexArray(vao);
            glBindBuffer(GL_ARRAY_BUFFER,vbo);
            glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
            glVertexAttribPointer(1,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(Vertex),reinterpret_cast<void*>(12));
            glVertexAttribPointer(2,4,GL_BYTE,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(16));
            for(int i=0;i<3;i++)glEnableVertexAttribArray(i);
            glBindVertexArray(0);
        }
        count=GLsizei(cpu.data.size());
        glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glBufferData(GL_ARRAY_BUFFER,count*sizeof(Vertex),cpu.data.data(),dynamic?GL_STREAM_DRAW:GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER,0);
        cpu.data.clear();
    }
    void draw()const{if(count){glBindVertexArray(vao);glDrawArrays(GL_TRIANGLES,0,count);}}
    void drop(){glDeleteVertexArrays(1,&vao);glDeleteBuffers(1,&vbo);}
};
struct Program {
    GLuint id{};
    GLint uniform(const char* name)const{return glGetUniformLocation(id,name);}
    void set(const char* name,float f){glUniform1f(uniform(name),f);}
    void set(const char* name,V v){glUniform3f(uniform(name),v.x,v.y,v.z);}
    void compile(const char* a,const char* b){
        id=glCreateProgram();
        for(auto type:{GL_VERTEX_SHADER,GL_FRAGMENT_SHADER}){
            GLuint sh=glCreateShader(type);
            auto code=(type==GL_VERTEX_SHADER?a:b);
            glShaderSource(sh,1,&code,nullptr);glCompileShader(sh);
            GLint ok{};glGetShaderiv(sh,GL_COMPILE_STATUS,&ok);
            if(!ok){
                char msg[2048]{};glGetShaderInfoLog(sh,sizeof(msg),nullptr,msg);
                LOG("Shader: %s",msg);glDeleteShader(sh);throw std::runtime_error("compile");
            }
            glAttachShader(id,sh);glDeleteShader(sh);
        }
        glLinkProgram(id);
        GLint ok{};glGetProgramiv(id,GL_LINK_STATUS,&ok);
        if(!ok){
            char msg[2048]{};glGetProgramInfoLog(id,sizeof(msg),nullptr,msg);
            LOG("Shader link: %s",msg);throw std::runtime_error("link");
        }
    }
    void start(const Scene& s,const float* vp,V eye){
        glUseProgram(id);
        glUniformMatrix4fv(uniform("vp"),1,GL_FALSE,vp);
        set("eye",eye);set("night",s.night);set("clockSec",s.time);
    }
};
struct Specimen {
    Flower flower;
    Batch body,leaves,sparks;
    V pos;
    float stage=-1,pulse=0,dist=0;
    int kind=-1;
    uint32_t seed=0;
    bool compact=false;
    void update(const Plant& plant,V center,float age,float touch,V head,bool dense,bool scheduled){
        pos=center;pulse=touch;dist=(head-pos).len();
        bool changed=plant.species!=kind||seed!=plant.seed||
            (scheduled&&(dense!=compact||fabsf(age-stage)>.005f));
        if(changed){
            seed=plant.seed;kind=plant.species;stage=age;
            compact=dense;
            flower.build(plant,stage,compact);
            body.cpu.data.swap(flower.body.data);
            sparks.cpu.data.swap(flower.sparks.data);
            body.upload();sparks.upload();
            body.cpu.data.swap(flower.body.data);
            sparks.cpu.data.swap(flower.sparks.data);
        }
        if(flower.order(leaves.cpu,head-center,changed))leaves.upload();
    }
    void draw(const Program& p,int pass){
        glUniform3f(p.uniform("center"),pos.x,pos.y,pos.z);
        glUniform1f(p.uniform("phase"),seed*2.39996f);
        glUniform1f(p.uniform("stage"),stage);
        glUniform1f(p.uniform("pulse"),pulse);
        if(pass==0)body.draw();
        if(pass==1)leaves.draw();
        if(pass==2)sparks.draw();
    }
    void drop(){body.drop();leaves.drop();sparks.drop();}
};
struct Graphics {
    Program surface,sky;
    Specimen plants[maxPlants+1];
    std::vector<Specimen*> order;
    unsigned updateSlot=0;
    Batch ui;
    GLuint text{};
} g;
GLuint texture(){
    GLuint id{};glGenTextures(1,&id);glBindTexture(GL_TEXTURE_2D,id);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    return id;
}
}
void initGraphics(AAssetManager* assets){
    g.surface.compile(glsl::vertex,glsl::fragment);
    g.sky.compile(glsl::skyVS,glsl::skyFS);
    g.text=texture();
    std::vector<unsigned char> pixels(1024*1024);
    auto a=AAssetManager_open(assets,"glyphs.bin",AASSET_MODE_STREAMING);
    if(!a)throw std::runtime_error("atlas");
    int total=0;
    while(total<int(pixels.size())){
        int n=AAsset_read(a,pixels.data()+total,pixels.size()-total);
        if(n<=0)break;
        total+=n;
    }
    AAsset_close(a);
    if(total!=int(pixels.size()))throw std::runtime_error("glyph count");
    glTexImage2D(GL_TEXTURE_2D,0,GL_R8,1024,1024,0,GL_RED,GL_UNSIGNED_BYTE,pixels.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    LOG("Flower, glow and glyph shaders ready");
}
void prepare(const Scene& s){
    g.order.clear();
    // Limit growth rebuilds to one plant per frame. Fresh seeds and moves
    // stay responsive even while twelve flowers are opening together.
    int n=int(s.world.plants.size());
    int slot=int(g.updateSlot++%std::max(1,n));
    for(int i=0;i<int(s.world.plants.size());i++){
        auto& p=s.world.plants[i];
        auto& specimen=g.plants[i];
        V base=i==s.held?s.target:s.desk.map(p.pos);
        specimen.update(p,base,s.stage(p),i==s.touch?s.pulse:0,s.head,n>=5,slot==i);
        g.order.push_back(&specimen);
    }
    if(s.owner>=0&&s.held<0){
        auto& specimen=g.plants[maxPlants];
        specimen.update({{},s.seed,s.world.counter+1,s.world.time},s.target,.09f,0,s.head,false,true);
        g.order.push_back(&specimen);
    }
    std::sort(g.order.begin(),g.order.end(),[](const Specimen* a,const Specimen* b){return a->dist>b->dist;});
    instruments(g.ui.cpu,s);g.ui.upload(true);
}
void render(const Scene& s,const float* vp,V eye){
    glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    if(!s.mr){
        glDepthFunc(GL_LEQUAL);
        g.sky.start(s,vp,eye);
        glBindVertexArray(0);
        glDrawArrays(GL_TRIANGLES,0,3);
    }
    glDepthFunc(GL_LESS);
    drawHands(s,vp,eye);
    glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);
    auto& p=g.surface;
    p.start(s,vp,eye);
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,g.text);
    glUniform1i(p.uniform("letters"),0);
    for(auto* plant:g.order)plant->draw(p,0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
    p.set("center",V{});
    g.ui.draw();
    glDepthMask(GL_FALSE);
    for(auto* plant:g.order)plant->draw(p,1);
    for(auto* plant:g.order)plant->draw(p,2);
    glDepthMask(GL_TRUE);glDisable(GL_BLEND);
    glBindVertexArray(0);glUseProgram(0);
}
void shutdownGraphics(){
    for(auto& plant:g.plants)plant.drop();
    g.ui.drop();
    for(GLuint p:{g.surface.id,g.sky.id})glDeleteProgram(p);
    glDeleteTextures(1,&g.text);
    g=Graphics{};
}
