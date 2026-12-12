// Android arm64 offscreen test. Run next to glyphs.bin. Uses the production
// shaders, simulation and stereo draws. No XR session or sensor access.
#include "scene.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <chrono>
#include <cstdio>
#include <cstring>

static size_t glyphBytes;
extern "C" AAsset* __wrap_AAssetManager_open(AAssetManager*,const char* name,int) {
    if (std::strcmp(name,"glyphs.bin")) return nullptr;
    FILE* f=std::fopen("glyphs.bin","rb");
    if (!f) std::perror("glyphs.bin");
    return reinterpret_cast<AAsset*>(f);
}
extern "C" int __wrap_AAsset_read(AAsset* asset,void* data,size_t size) {
    size_t n=std::fread(data,1,size,reinterpret_cast<FILE*>(asset));
    glyphBytes+=n;
    return int(n);
}
extern "C" void __wrap_AAsset_close(AAsset* asset) {
    std::fclose(reinterpret_cast<FILE*>(asset));
}

void sound(int) {}

void onPlaced(V,float) {}
static bool mockDepth;
void drawRoom(const float*) {
    if (!mockDepth) return;
    // Put a near object in the centre of the depth buffer, leaving the
    // colour buffer transparent for the passthrough compositor.
    GLint bounds[4];
    glGetIntegerv(GL_VIEWPORT,bounds);
    glEnable(GL_SCISSOR_TEST);
    glScissor(bounds[2]*2/5,bounds[3]*2/5,bounds[2]/5,bounds[3]/5);
    glClearDepthf(0);
    glClear(GL_DEPTH_BUFFER_BIT);
    glClearDepthf(1);
    glDisable(GL_SCISSOR_TEST);
}

namespace {
constexpr V head{0,.36f,.70f};
constexpr float dt=1.f/90;
bool checkGL(const char* name) {
    GLenum error=glGetError();
    if (error==GL_NO_ERROR) return true;
    std::fprintf(stderr,"FAIL %s GL error 0x%x\n",name,error);
    return false;
}

struct Context {
    EGLDisplay display=EGL_NO_DISPLAY;
    EGLContext context=EGL_NO_CONTEXT;
    EGLSurface buffer=EGL_NO_SURFACE;
    bool open() {
        display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display==EGL_NO_DISPLAY || !eglInitialize(display,nullptr,nullptr) ||
            !eglBindAPI(EGL_OPENGL_ES_API)) return false;
        EGLint spec[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT_KHR,
            EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
        EGLConfig config;
        EGLint count=0;
        if (!eglChooseConfig(display,spec,&config,1,&count) || count!=1) return false;
        EGLint size[]={EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};
        buffer=eglCreatePbufferSurface(display,config,size);
        if (buffer==EGL_NO_SURFACE) return false;
        EGLint version[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
        context=eglCreateContext(display,config,EGL_NO_CONTEXT,version);
        return context!=EGL_NO_CONTEXT && eglMakeCurrent(display,buffer,buffer,context);
    }
    ~Context() {
        if (display==EGL_NO_DISPLAY) return;
        eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        if (context!=EGL_NO_CONTEXT) eglDestroyContext(display,context);
        if (buffer!=EGL_NO_SURFACE) eglDestroySurface(display,buffer);
        eglTerminate(display);
    }
};

struct Image {
    std::vector<uint8_t> pixels;
    int clear=0, opaque=0, peak=0, low=255;
    double luma=0,centreX=0;
    uint32_t hash=2166136261u;
    bool read(int width,int height,bool transparent) {
        pixels.resize(width*height*4);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        for (size_t i=0;i<pixels.size();i+=4) {
            const auto* p=&pixels[i];
            clear+=p[3]<8;
            if (p[3]==255) {
                ++opaque;
                int v=std::max({p[0],p[1],p[2]});
                peak=std::max(peak,v);
                low=std::min(low,v);
                luma+=.213*p[0]+.715*p[1]+.072*p[2];
                centreX+=(i/4)%width;
            }
            for (int k=0;k<4;++k) hash=(hash^p[k])*16777619u;
        }
        luma/=std::max(1,opaque);
        centreX/=std::max(1,opaque);
        return peak-low>35 && luma>3 && (transparent ? clear>1000 && opaque>1000 : opaque==width*height);
    }
    int hiddenBy(const Image& mask) const {
        int n=0;
        for (size_t i=3;i<pixels.size();i+=4) n+=pixels[i]>=96 && mask.pixels[i]<8;
        return n;
    }
    int changed(const Image& other) const {
        int count=0;
        for (size_t i=0;i<pixels.size();i+=4) {
            int diff=0;
            for (int k=0;k<3;++k) diff+=std::abs(int(pixels[i+k])-int(other.pixels[i+k]));
            count+=diff>42;
        }
        return count;
    }
};
struct Pair { Image eye[2]; };

struct Stereo {
    int w,h;
    GLuint fb[2]{},tex[2]{},depth[2]{};
    bool open() {
        glGenFramebuffers(2,fb);
        glGenTextures(2,tex);
        glGenRenderbuffers(2,depth);
        for (int i=0;i<2;++i) {
            glBindFramebuffer(GL_FRAMEBUFFER,fb[i]);
            glBindTexture(GL_TEXTURE_2D,tex[i]);
            glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA8,w,h);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex[i],0);
            glBindRenderbuffer(GL_RENDERBUFFER,depth[i]);
            glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,w,h);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth[i]);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) return false;
        }
        glBindTexture(GL_TEXTURE_2D,0);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        return checkGL("eye FBO");
    }
    ~Stereo() {
        glDeleteFramebuffers(2,fb);
        glDeleteTextures(2,tex);
        glDeleteRenderbuffers(2,depth);
    }
    bool frame(Scene& s,Pair* capture=nullptr) const {
        step(s,dt,head,{0,0,-1});
        prepare(s);
        V z=unit(head-s.desk.origin-up*.112f);
        V right=unit(cross(up,z));
        constexpr float n=.032f,f=100.f;
        constexpr float b=(n+f)/(n-f),d=2*n*f/(n-f);
        V x=right*(1.22f*h/w),y=cross(z,right)*1.22f;
        bool ok=true;
        for (int i=0;i<2;++i) {
            V eye=head+right*(i?.032f:-.032f);
            const float vp[]={x.x,y.x,b*z.x,-z.x,x.y,y.y,b*z.y,-z.y,x.z,y.z,b*z.z,-z.z,
                -dot(x,eye),-dot(y,eye),d-b*dot(z,eye),dot(z,eye)};
            glBindFramebuffer(GL_FRAMEBUFFER,fb[i]);
            glViewport(0,0,w,h);
            render(s,vp,eye);
            GLenum discard=GL_DEPTH_ATTACHMENT;
            glInvalidateFramebuffer(GL_FRAMEBUFFER,1,&discard);
            if (capture) ok=capture->eye[i].read(w,h,s.mr) && ok;
            glBindFramebuffer(GL_FRAMEBUFFER,0);
        }
        return ok;
    }
    bool inspect(Scene& s,const char* name,Pair& result,const Pair* behind=nullptr) const {
        bool ok=frame(s,&result);
        auto& l=result.eye[0];auto& r=result.eye[1];
        ok=checkGL(name) && l.hash!=r.hash && ok;
        int hidden=0;
        if (behind) {
            hidden=std::min(behind->eye[0].hiddenBy(l),behind->eye[1].hiddenBy(r));
            ok=ok && hidden>250;
        }
        std::printf("%s %-10s luma=%.1f/%.1f range=%d..%d opaque=%d clear=%d hidden=%d L/R=%08x/%08x\n",
            ok?"PASS":"FAIL",name,l.luma,r.luma,l.low,l.peak,l.opaque,l.clear,hidden,l.hash,r.hash);
        return ok;
    }
    bool benchmark(Scene& s) const {
        // Time full stereo frame completion, including simulation and GPU
        // work. No pixel readback, XR compositor, head tracking or vsync.
        constexpr int count=30;
        using Clock=std::chrono::steady_clock;
        for (int i=0;i<6;++i) frame(s);
        glFinish();
        auto start=Clock::now();
        for (int i=0;i<count;++i) {frame(s);glFinish();}
        double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count()/count;
        bool ok=checkGL("timing");
        std::printf("%s stereo %-6s plants=%zu %dx%d/eye %d frames mean=%.3f ms/pair (glFinish)\n",
                    ok?"PASS":"FAIL",s.mr?"MR":"studio",s.world.plants.size(),w,h,count,ms);
        return ok;
    }
};

void addHand(Scene& s) {
    Hand& h=s.hands[0];
    h.active=true;
    V z=unit(head-s.desk.origin-up*.112f), x=unit(cross(up,z)), y=cross(z,x);
    V palm=head-z*.36f;
    h.joints[0]=palm;h.joints[1]=palm-y*.045f;
    for (int j=2;j<=5;++j) h.joints[j]=palm-x*(.015f*j)+y*(.02f*(j-3));
    for (int i=0;i<4;++i) for (int j=0;j<5;++j)
        h.joints[6+i*5+j]=palm+x*(.021f*(i-1.5f))+y*(.024f*j);
}
bool validate(Scene& s) {
    Stereo test{648,600};
    if (!test.open()) return false;
    Pair initial,hand,room,seed,grown,night,studio,wind;
    s.mr=true;
    bool ok=test.inspect(s,"lotus",initial);
    if (initial.eye[0].centreX-initial.eye[1].centreX<2) {
        std::puts("FAIL expected positive stereo disparity");
        ok=false;
    }
    addHand(s);
    ok=test.inspect(s,"hand",hand,&initial) && ok;
    s.hands[0]=Hand{};
    mockDepth=true;
    ok=test.inspect(s,"room-depth",room,&initial) && ok;
    mockDepth=false;
    s.world.plants.push_back({{-.25f,0,-.04f},1,48,s.world.time});
    s.world.plants.push_back({{ .25f,0,-.04f},2,42,s.world.time});
    ok=test.inspect(s,"seeds",seed) && ok;
    s.world.time+=day*56;
    for(int j=0;j<3;j++)test.frame(s);
    ok=test.inspect(s,"full-grown",grown) && ok;
    s.sunset=1;
    ok=test.inspect(s,"night",night) && ok;
    s.time+=1;
    ok=test.inspect(s,"wind",wind) && ok;
    auto changed=[](const char* label,Pair& a,Pair& b,int threshold){
        int n=std::min(a.eye[0].changed(b.eye[0]),a.eye[1].changed(b.eye[1]));
        std::printf("%s %s changed pixels >=%d per eye\n",n>threshold?"PASS":"FAIL",label,n);
        return n>threshold;
    };
    ok=changed("growth",seed,grown,1400)&&ok;
    ok=changed("dusk",grown,night,900)&&ok;
    ok=changed("wind",night,wind,450)&&ok;
    s.mr=false;
    ok=test.inspect(s,"studio",studio)&&ok;
    s.mr=true;
    return ok;
}
} // namespace

int main() {
    std::setvbuf(stdout,nullptr,_IONBF,0);
    Context ctx;
    if (!ctx.open()) {
        std::fprintf(stderr,"FAIL EGL initialization 0x%x\n",eglGetError());
        return 1;
    }
    std::printf("%s | %s\n",glGetString(GL_RENDERER),glGetString(GL_VERSION));
    initGraphics(nullptr);
    Scene s;
    bool ok=checkGL("init") && validate(s);
    bool atlas=glyphBytes==1024*1024;
    std::printf("%s glyphs.bin bytes=%zu\n",atlas?"PASS":"FAIL",glyphBytes);
    if (ok) for (int scale : {2,4}) {
        Stereo target{648*scale,600*scale};
        if (!target.open()) {std::puts("FAIL eye allocation");ok=false;break;}
        Scene studio=s;
        studio.mr=false;
        ok=target.benchmark(s) && ok;
        ok=target.benchmark(studio) && ok;
        if(scale==4){
            Scene full=s;
            full.world.plants.clear();
            for(int i=0;i<maxPlants;i++)
                full.world.plants.push_back({{((i%4)-1.5f)*.23f,.04f*(i/4),-.24f*(i/4)},i%3,200u+i,-12*day});
            ok=target.benchmark(full) && ok;
        }
    }
    shutdownHands();
    shutdownGraphics();
    ok=checkGL("shutdown") && atlas && ok;
    std::puts(ok?"PASS all checks":"FAIL renderer test");
    return ok?0:1;
}
