#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <EGL/egl.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <GLES3/gl3.h>
#include <android/log.h>
#include <algorithm>
#include <cmath>
#include <type_traits>
#include <vector>

void stopDepth();

namespace {
// Reproject the runtime's two D16 layers independently. There is no readback.
// Reconstruct positive axial metres from perspective depth, then rotate the
// negative-Z ray into local space with the *depth* pose, not the display pose.
constexpr char vertex[]=R"(#version 300 es
precision highp float;
precision highp int;
uniform highp sampler2DArray environment;
uniform int eye;
uniform ivec2 grid;
uniform vec4 fov;
uniform vec4 rotation;
uniform vec3 origin;
uniform vec2 inversePlanes;
uniform mat4 viewProj;
flat out float connected;

ivec2 source(ivec2 p,ivec2 size){
    return (max(p,ivec2(0))*(size-1)+(grid-1)/2)/(grid-1);
}
float metres(ivec2 coord){
    float d=texelFetch(environment,ivec3(coord,eye),0).r;
    if(d<=0.0 || d>=1.0) return 0.0;
    return 1.0/max(0.00001,mix(inversePlanes.x,inversePlanes.y,d));
}
void main(){
    ivec2 size=textureSize(environment,0).xy;
    ivec2 at=ivec2(gl_VertexID%grid.x,gl_VertexID/grid.x);
    ivec2 pixel=source(at,size);
    float z=metres(pixel);
    float left=metres(source(at-ivec2(1,0),size));
    float below=metres(source(at-ivec2(0,1),size));
    float other=metres(source(at-ivec2(1,1),size));
    float lo=min(min(z,left),min(below,other));
    float hi=max(max(z,left),max(below,other));
    // Both triangles end at this cell's upper right corner. Reject connections
    // between a foreground silhouette and its background instead of stretching
    // a thin occluding wall across the silhouette during head motion.
    connected=lo>0.04 && hi-lo<max(0.045,0.16*lo) ? 1.0 : 0.0;
    vec2 uv=(vec2(pixel)+0.5)/vec2(size);
    vec3 ray=vec3(mix(fov.xy,fov.zw,uv),-1.0);
    vec3 p=ray*(z+0.006);
    vec3 twice=2.0*cross(rotation.xyz,p);
    vec3 world=origin+p+rotation.w*twice+cross(rotation.xyz,twice);
    gl_Position=viewProj*vec4(world,1.0);
}
)";
constexpr char fragment[]=R"(#version 300 es
precision highp float;
flat in float connected;
out vec4 color;
void main(){
    if(connected<0.5) discard;
    color=vec4(0.0);
}
)";

template<class T> T info(XrStructureType type) {
    T value{};
    value.type=type;
    return value;
}

struct Depth {
    XrSpace local{};
    XrEnvironmentDepthProviderMETA provider{};
    XrEnvironmentDepthSwapchainMETA swap{};
    XrEnvironmentDepthImageMETA image{};
    PFN_xrCreateEnvironmentDepthProviderMETA create{};
    PFN_xrDestroyEnvironmentDepthProviderMETA destroy{};
    PFN_xrStartEnvironmentDepthProviderMETA start{};
    PFN_xrStopEnvironmentDepthProviderMETA stop{};
    PFN_xrCreateEnvironmentDepthSwapchainMETA makeSwap{};
    PFN_xrDestroyEnvironmentDepthSwapchainMETA dropSwap{};
    PFN_xrEnumerateEnvironmentDepthSwapchainImagesMETA enumerate{};
    PFN_xrGetEnvironmentDepthSwapchainStateMETA state{};
    PFN_xrAcquireEnvironmentDepthImageMETA acquire{};
    std::vector<XrSwapchainImageOpenGLESKHR> images;
    GLuint program=0, vao=0, indexBuffer=0, sampler=0;
    GLint vp=-1, fov=-1, origin=-1, rotation=-1, planes=-1, eye=-1;
    GLsizei count=0;
    bool started=false, available=false, logged=false, warned=false;

    bool resolve(XrInstance instance) {
        auto get=[instance](auto& fn,const char* name) {
            PFN_xrVoidFunction ptr=nullptr;
            if (XR_FAILED(xrGetInstanceProcAddr(instance,name,&ptr)) || !ptr) return false;
            fn=reinterpret_cast<std::remove_reference_t<decltype(fn)>>(ptr);
            return true;
        };
        return get(create,"xrCreateEnvironmentDepthProviderMETA") &&
               get(destroy,"xrDestroyEnvironmentDepthProviderMETA") &&
               get(start,"xrStartEnvironmentDepthProviderMETA") &&
               get(stop,"xrStopEnvironmentDepthProviderMETA") &&
               get(makeSwap,"xrCreateEnvironmentDepthSwapchainMETA") &&
               get(dropSwap,"xrDestroyEnvironmentDepthSwapchainMETA") &&
               get(enumerate,"xrEnumerateEnvironmentDepthSwapchainImagesMETA") &&
               get(state,"xrGetEnvironmentDepthSwapchainStateMETA") &&
               get(acquire,"xrAcquireEnvironmentDepthImageMETA");
    }

    bool setup(int w,int h) {
        program=glCreateProgram();
        auto compile=[&](GLenum type,const char* src) {
            GLuint shader=glCreateShader(type);
            glShaderSource(shader,1,&src,nullptr);
            glCompileShader(shader);
            glAttachShader(program,shader);
            glDeleteShader(shader);
        };
        compile(GL_VERTEX_SHADER,vertex);
        compile(GL_FRAGMENT_SHADER,fragment);
        glLinkProgram(program);
        GLint ok=0;
        glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if (!ok) {
            char log[768]{};
            glGetProgramInfoLog(program,sizeof(log),nullptr,log);
            __android_log_print(ANDROID_LOG_ERROR,"TimeGarden","Depth shader: %s",log);
            return false;
        }
        GLint oldProgram=0, oldVao=0;
        glGetIntegerv(GL_CURRENT_PROGRAM,&oldProgram);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&oldVao);
        glUseProgram(program);
        vp=glGetUniformLocation(program,"viewProj");
        rotation=glGetUniformLocation(program,"rotation");
        fov=glGetUniformLocation(program,"fov");
        origin=glGetUniformLocation(program,"origin");
        planes=glGetUniformLocation(program,"inversePlanes");
        eye=glGetUniformLocation(program,"eye");
        glUniform1i(glGetUniformLocation(program,"environment"),0);
        glUniform2i(glGetUniformLocation(program,"grid"),w,h);
        glUseProgram(oldProgram);

        // Independent triangles, last vertex supplies the flat validity flag.
        std::vector<uint16_t> indices;
        indices.reserve((w-1)*(h-1)*6);
        for (int y=1;y<h;y++) for (int x=1;x<w;x++) {
            int tr=y*w+x;
            for (int i:{tr-w-1,tr-w,tr,tr-1,tr-w-1,tr}) indices.push_back(uint16_t(i));
        }
        count=GLsizei(indices.size());
        glGenVertexArrays(1,&vao);
        glGenBuffers(1,&indexBuffer);
        glBindVertexArray(vao);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,indexBuffer);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size()*sizeof(uint16_t),indices.data(),GL_STATIC_DRAW);
        glBindVertexArray(oldVao);
        glGenSamplers(1,&sampler);
        glSamplerParameteri(sampler,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glSamplerParameteri(sampler,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glSamplerParameteri(sampler,GL_TEXTURE_COMPARE_MODE,GL_NONE);
        return vao && indexBuffer && sampler;
    }
};
Depth depth;

bool failDepth(const char* stage,XrResult result) {
    __android_log_print(ANDROID_LOG_WARN,"TimeGarden","Depth unavailable: %s (%d)",stage,int(result));
    stopDepth();
    return false;
}
}

bool initDepth(XrInstance instance,XrSession session,XrSpace local) {
    stopDepth();
    auto& d=depth;
    if (!instance || !session || !local || !d.resolve(instance)) return false;
    d.local=local;
    auto create=info<XrEnvironmentDepthProviderCreateInfoMETA>(XR_TYPE_ENVIRONMENT_DEPTH_PROVIDER_CREATE_INFO_META);
    XrResult r=d.create(session,&create,&d.provider);
    if (XR_FAILED(r)) return failDepth("create",r);
    auto swap=info<XrEnvironmentDepthSwapchainCreateInfoMETA>(XR_TYPE_ENVIRONMENT_DEPTH_SWAPCHAIN_CREATE_INFO_META);
    r=d.makeSwap(d.provider,&swap,&d.swap);
    if (XR_FAILED(r)) return failDepth("swapchain",r);
    auto size=info<XrEnvironmentDepthSwapchainStateMETA>(XR_TYPE_ENVIRONMENT_DEPTH_SWAPCHAIN_STATE_META);
    r=d.state(d.swap,&size);
    if (XR_FAILED(r) || size.width<2 || size.height<2) return failDepth("resolution",r);
    uint32_t n=0;
    r=d.enumerate(d.swap,0,&n,nullptr);
    if (XR_FAILED(r) || n==0 || n>128) return failDepth("count",r);
    d.images.assign(n,info<XrSwapchainImageOpenGLESKHR>(XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR));
    r=d.enumerate(d.swap,n,&n,reinterpret_cast<XrSwapchainImageBaseHeader*>(d.images.data()));
    if (XR_FAILED(r) || !n || n>d.images.size()) return failDepth("images",r);
    d.images.resize(n);
    if (!d.setup(std::min(size.width,240u),std::min(size.height,240u)))
        return failDepth("GL",XR_ERROR_RUNTIME_FAILURE);
    r=d.start(d.provider);
    if (XR_FAILED(r)) return failDepth("start",r);
    d.started=true;
    __android_log_print(ANDROID_LOG_INFO,"TimeGarden","Depth started %ux%u layers=2",size.width,size.height);
    return true;
}

// Call once between xrBeginFrame and xrEndFrame. The runtime owns each image
// and a positive XR_ENVIRONMENT_DEPTH_NOT_AVAILABLE_META leaves it unchanged.
bool tickDepth(XrTime displayTime) {
    auto& d=depth;
    d.available=false;
    if (!d.started) return false;
    auto acquire=info<XrEnvironmentDepthImageAcquireInfoMETA>(XR_TYPE_ENVIRONMENT_DEPTH_IMAGE_ACQUIRE_INFO_META);
    acquire.space=d.local;
    acquire.displayTime=displayTime;
    d.image=info<XrEnvironmentDepthImageMETA>(XR_TYPE_ENVIRONMENT_DEPTH_IMAGE_META);
    for (auto& view:d.image.views) view.type=XR_TYPE_ENVIRONMENT_DEPTH_IMAGE_VIEW_META;
    XrResult r=d.acquire(d.provider,&acquire,&d.image);
    if (r!=XR_SUCCESS) {
        if (XR_FAILED(r) && !d.warned) {
            __android_log_print(ANDROID_LOG_WARN,"TimeGarden","Depth frame unavailable (%d)",int(r));
            d.warned=true;
        }
        return false;
    }
    auto& im=d.image;
    if (im.swapchainIndex>=d.images.size() || !d.images[im.swapchainIndex].image ||
        !(im.nearZ>0.f) || !std::isfinite(im.nearZ) || std::isnan(im.farZ)) return false;
    for (auto& v:im.views) {
        auto q=v.pose.orientation;
        if (!(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w>.8f) ||
            !(v.fov.angleRight>v.fov.angleLeft && v.fov.angleUp>v.fov.angleDown)) return false;
    }
    if (!d.logged) {
        __android_log_print(ANDROID_LOG_INFO,"TimeGarden","Depth active near=%g far=%g",im.nearZ,im.farZ);
        d.logged=true;
    }
    d.available=true;
    return true;
}

void drawDepth(const float* viewProj,int eye) {
    auto& d=depth;
    if (!d.available || eye<0 || eye>1) return;
    const auto& im=d.image;
    const auto& v=im.views[eye];
    const auto& q=v.pose.orientation;
    const auto& p=v.pose.position;
    const auto& f=v.fov;
    // The caller clears with depth writes enabled and GL_LESS. Leave that
    // depth state untouched, and restore the eye pass's colour and bindings.
    GLint active=0, texture=0, sampler=0, vao=0, program=0;
    GLboolean mask[4]{};
    glGetIntegerv(GL_CURRENT_PROGRAM,&program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);
    glGetBooleanv(GL_COLOR_WRITEMASK,mask);
    glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY,&texture);
    glGetIntegerv(GL_SAMPLER_BINDING,&sampler);
    glBindTexture(GL_TEXTURE_2D_ARRAY,d.images[im.swapchainIndex].image);
    glBindSampler(0,d.sampler);
    glBindVertexArray(d.vao);
    glUseProgram(d.program);
    glUniformMatrix4fv(d.vp,1,GL_FALSE,viewProj);
    glUniform1i(d.eye,eye);
    glUniform4f(d.rotation,q.x,q.y,q.z,q.w);
    glUniform3f(d.origin,p.x,p.y,p.z);
    glUniform4f(d.fov,tanf(f.angleLeft),tanf(f.angleDown),tanf(f.angleRight),tanf(f.angleUp));
    glUniform2f(d.planes,1.f/im.nearZ,im.farZ>im.nearZ ? 1.f/im.farZ : 0.f);
    glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
    glDrawElements(GL_TRIANGLES,d.count,GL_UNSIGNED_SHORT,nullptr);
    glColorMask(mask[0],mask[1],mask[2],mask[3]);
    glUseProgram(program);
    glBindVertexArray(vao);
    glBindSampler(0,sampler);
    glBindTexture(GL_TEXTURE_2D_ARRAY,texture);
    glActiveTexture(active);
}

void stopDepth() {
    auto& d=depth;
    if (d.started) d.stop(d.provider);
    if (d.swap) d.dropSwap(d.swap);
    if (d.provider) d.destroy(d.provider);
    if (d.program) glDeleteProgram(d.program);
    if (d.indexBuffer) glDeleteBuffers(1,&d.indexBuffer);
    if (d.vao) glDeleteVertexArrays(1,&d.vao);
    if (d.sampler) glDeleteSamplers(1,&d.sampler);
    d=Depth{};
}
