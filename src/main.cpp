#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <jni.h>
#include <android_native_app_glue.h>
#include <android/log.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <vector>
#include <string>
#include <cstring>
#include <chrono>
#include <ctime>
#include <future>
#include "scene.h"

#define LOG(...) __android_log_print(ANDROID_LOG_INFO,"TimeGarden",__VA_ARGS__)
static void check(XrResult r,const char* what){
    if(XR_FAILED(r)){ LOG("OpenXR error %d: %s",r,what); throw r; }
}
#define XR(call) check((call),#call)
static XrInstance instance{};
template<class T> static T proc(const char* name){
    PFN_xrVoidFunction fn{};
    XR(xrGetInstanceProcAddr(instance,name,&fn));
    return reinterpret_cast<T>(fn);
}
#define FN(name) proc<PFN_##name>(#name)
static bool handExt,passExt,anchorExt,meshExt,depthExt;
static void createInstance(ANativeActivity* activity){
    auto init=FN(xrInitializeLoaderKHR);
    XrLoaderInitInfoAndroidKHR loader{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
    loader.applicationVM=activity->vm;
    loader.applicationContext=activity->clazz;
    XR(init((XrLoaderInitInfoBaseHeaderKHR*)&loader));
    uint32_t n=0;
    XR(xrEnumerateInstanceExtensionProperties(nullptr,0,&n,nullptr));
    std::vector<XrExtensionProperties> extensions(n,{XR_TYPE_EXTENSION_PROPERTIES});
    XR(xrEnumerateInstanceExtensionProperties(nullptr,n,&n,extensions.data()));
#ifdef PROBE
    std::string report;
    for(auto& ext:extensions){
        report+=std::string(ext.extensionName)+":"+std::to_string(ext.extensionVersion)+" ";
        if(report.size()>700){LOG("%s",report.c_str());report.clear();}
    }
    LOG("Extensions %u %s",n,report.c_str());
#endif
    auto has=[&](const char* name){
        for(auto& ext:extensions) if(!strcmp(ext.extensionName,name))return true;
        return false;
    };
    std::vector<const char*> enable={XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME,XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME};
    handExt=has("XR_EXT_hand_tracking");
    passExt=has("XR_FB_passthrough");
    if(handExt)enable.push_back("XR_EXT_hand_tracking");
    if(passExt)enable.push_back("XR_FB_passthrough");
    depthExt=has("XR_META_environment_depth");
    if(depthExt)enable.push_back("XR_META_environment_depth");
    bool sense=has("XR_BD_spatial_sensing") && has("XR_EXT_future");
    anchorExt=sense&&has("XR_BD_spatial_anchor");
    meshExt=sense&&has("XR_BD_spatial_mesh");
    if(anchorExt||meshExt){
        enable.push_back("XR_EXT_future");
        enable.push_back("XR_BD_spatial_sensing");
        if(anchorExt)enable.push_back("XR_BD_spatial_anchor");
        if(meshExt)enable.push_back("XR_BD_spatial_mesh");
    }
    XrInstanceCreateInfoAndroidKHR android{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
    android.applicationVM=activity->vm;
    android.applicationActivity=activity->clazz;
    XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
    info.next=&android;
    strcpy(info.applicationInfo.applicationName,"TimeGarden");
    strcpy(info.applicationInfo.engineName,"TimeGarden");
    info.applicationInfo.applicationVersion=1;
    info.applicationInfo.engineVersion=1;
    info.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,34);
    info.enabledExtensionCount=enable.size();
    info.enabledExtensionNames=enable.data();
    XR(xrCreateInstance(&info,&instance));
    XrInstanceProperties props{XR_TYPE_INSTANCE_PROPERTIES};
    XR(xrGetInstanceProperties(instance,&props));
    LOG("runtime %s hands %d passthrough %d anchor %d mesh %d",props.runtimeName,handExt,passExt,anchorExt,meshExt);
}

#ifndef PROBE
void startAudio();
void stopAudio();
void shutdownHands();
void initAnchors(XrInstance,XrSession,XrSpace,const char*);
void tickAnchors(Scene&,XrTime);
void anchorEvent(const XrEventDataBuffer&);
void stopAnchors();
void initMesh(XrInstance,XrSession,XrSpace);
void meshEvent(const XrEventDataBuffer&);
void tickMesh(XrTime);
void drawMesh(const float*);
void stopMesh();
void stopDepth();
bool initDepth(XrInstance,XrSession,XrSpace);
bool tickDepth(XrTime);
void drawDepth(const float*,int);
static bool hasDepthFrame=false;
static int eyeIndex=0;
void drawRoom(const float* vp){
    if(hasDepthFrame)drawDepth(vp,eyeIndex);
    else drawMesh(vp);
}
constexpr XrViewConfigurationType stereo=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
constexpr XrPosef identity={{0,0,0,1},{0,0,0}};
static V vec(XrVector3f p){return {p.x,p.y,p.z};}
static V rotate(XrQuaternionf q,V v){
    V u={q.x,q.y,q.z};
    return v+cross(u,cross(u,v)+v*q.w)*2;
}
static void matrix(float* m,const XrView& eye){
    XrQuaternionf q=eye.pose.orientation;
    V e=vec(eye.pose.position),x=rotate(q,{1,0,0}),y=rotate(q,{0,1,0}),z=rotate(q,{0,0,1});
    const float v[]={x.x,y.x,z.x,0, x.y,y.y,z.y,0, x.z,y.z,z.z,0, -dot(e,x),-dot(e,y),-dot(e,z),1};
    const auto& f=eye.fov;
    float l=tanf(f.angleLeft),r=tanf(f.angleRight),t=tanf(f.angleUp),b=tanf(f.angleDown);
    constexpr float n=.032f,far=100.f;
    for(int i=0;i<16;i+=4){
        m[i]=(2*v[i]+(r+l)*v[i+2])/(r-l);
        m[i+1]=(2*v[i+1]+(t+b)*v[i+2])/(t-b);
        m[i+2]=-((far+n)*v[i+2]+2*far*n*v[i+3])/(far-n);
        m[i+3]=-v[i+2];
    }
}

struct Eye {
    XrSwapchain chain{};
    uint32_t width{},height{};
    std::vector<XrSwapchainImageOpenGLESKHR> images;
    GLuint fb{},z{};
    void init(XrSession session,const XrViewConfigurationView& desc,int64_t format){
        width=desc.recommendedImageRectWidth;
        height=desc.recommendedImageRectHeight;
        XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT|XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        ci.format=format;ci.sampleCount=1;ci.width=width;ci.height=height;
        ci.faceCount=ci.arraySize=ci.mipCount=1;
        XR(xrCreateSwapchain(session,&ci,&chain));
        uint32_t n=0;
        XR(xrEnumerateSwapchainImages(chain,0,&n,nullptr));
        images.resize(n,{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR});
        XR(xrEnumerateSwapchainImages(chain,n,&n,(XrSwapchainImageBaseHeader*)images.data()));
        glGenFramebuffers(1,&fb);
        glBindFramebuffer(GL_FRAMEBUFFER,fb);
        glGenRenderbuffers(1,&z);
        glBindRenderbuffer(GL_RENDERBUFFER,z);
        glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,width,height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,z);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        LOG("eye %ux%u format %lld images %d",width,height,(long long)format,n);
    }
    void draw(const Scene& scene,const XrView& view,XrCompositionLayerProjectionView& layer){
        uint32_t i=0;
        XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        XR(xrAcquireSwapchainImage(chain,&acquire,&i));
        XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wait.timeout=XR_INFINITE_DURATION;
        XR(xrWaitSwapchainImage(chain,&wait));
        glBindFramebuffer(GL_FRAMEBUFFER,fb);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,images[i].image,0);
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){
            LOG("Incomplete eye framebuffer");
            throw XR_ERROR_GRAPHICS_DEVICE_INVALID;
        }
        glViewport(0,0,width,height);
        float vp[16];matrix(vp,view);
        render(scene,vp,vec(view.pose.position));
        GLenum discard=GL_DEPTH_ATTACHMENT;
        glInvalidateFramebuffer(GL_FRAMEBUFFER,1,&discard);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        XR(xrReleaseSwapchainImage(chain,&release));
        layer={XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        layer.pose=view.pose;layer.fov=view.fov;
        layer.subImage.swapchain=chain;
        layer.subImage.imageRect.extent={(int)width,(int)height};
    }
    void clear(){
        if(fb)glDeleteFramebuffers(1,&fb);
        if(z)glDeleteRenderbuffers(1,&z);
        if(chain)xrDestroySwapchain(chain);
    }
};

struct TimeGarden {
    android_app* app;
    JNIEnv* env;
    XrSystemId system{};
    XrSession session{};
    XrSpace local{};
    EGLDisplay display=EGL_NO_DISPLAY;
    EGLContext context=EGL_NO_CONTEXT;
    EGLSurface surface=EGL_NO_SURFACE;
    Eye eyes[2];
    XrEnvironmentBlendMode blend=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    XrPassthroughFB pass{};
    XrPassthroughLayerFB passthroughLayer{};
    PFN_xrDestroyPassthroughFB dropPass{};
    PFN_xrDestroyPassthroughLayerFB dropLayer{};
    XrHandTrackerEXT trackers[2]{};
    PFN_xrLocateHandJointsEXT locate{};
    PFN_xrDestroyHandTrackerEXT destroyHand{};
    bool live=false,closed=false,focused=false,graphics=false;
    bool spatial=false,depth=false,mesh=false,asked=false;
    int granted=-1,frames=0,rendered=0,missed=0,handStatus=-1,trackingStatus=-1;
    jmethodID permissions{},ask{};
    Scene scene{};
    std::string path;
    bool started=false;
    float lastWrite=0;
    int64_t checkedAt=0;
    std::future<bool> writing;
    bool flush(bool wait){
        if(writing.valid()){
            if(!wait && writing.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return false;
            if(!writing.get())LOG("Save failed");
        }
        return true;
    }
    void save(bool wait){
        if(!started||path.empty()||!flush(wait))return;
        const auto now=std::time(nullptr);
        if(wait){
            if(!scene.world.save(path.c_str(),now))LOG("Save failed");
        }else{
            writing=std::async(std::launch::async,[p=path,w=scene.world,now]{
                return w.save(p.c_str(),now);
            });
        }
        scene.pendingSave=false;
        lastWrite=scene.time;
    }
    XrTime prior=0;
    void init(){
        XrSystemGetInfo info{XR_TYPE_SYSTEM_GET_INFO};
        info.formFactor=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        XR(xrGetSystem(instance,&info,&system));
        XrGraphicsRequirementsOpenGLESKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};
        XR(FN(xrGetOpenGLESGraphicsRequirementsKHR)(instance,system,&requirements));
        display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if(!eglInitialize(display,nullptr,nullptr))throw XR_ERROR_GRAPHICS_DEVICE_INVALID;
        const EGLint attr[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_SURFACE_TYPE,EGL_PBUFFER_BIT|EGL_WINDOW_BIT,
            EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
        EGLConfig config=nullptr;EGLint count=0;
        if(!eglChooseConfig(display,attr,&config,1,&count)||!count)throw XR_ERROR_GRAPHICS_DEVICE_INVALID;
        const EGLint ctxAttr[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
        context=eglCreateContext(display,config,EGL_NO_CONTEXT,ctxAttr);
        const EGLint tiny[]={EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};
        surface=eglCreatePbufferSurface(display,config,tiny);
        if(!context||!surface||!eglMakeCurrent(display,surface,surface,context))throw XR_ERROR_GRAPHICS_DEVICE_INVALID;
        LOG("GLES %s, %s",glGetString(GL_VERSION),glGetString(GL_RENDERER));
        XrGraphicsBindingOpenGLESAndroidKHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
        binding.display=display;binding.config=config;binding.context=context;
        XrSessionCreateInfo sess{XR_TYPE_SESSION_CREATE_INFO};
        sess.next=&binding;sess.systemId=system;
        XR(xrCreateSession(instance,&sess,&session));
        XrReferenceSpaceCreateInfo ref{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        ref.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;ref.poseInReferenceSpace=identity;
        XR(xrCreateReferenceSpace(session,&ref,&local));
        uint32_t n=0;
        XR(xrEnumerateEnvironmentBlendModes(instance,system,stereo,0,&n,nullptr));
        std::vector<XrEnvironmentBlendMode> modes(n);
        XR(xrEnumerateEnvironmentBlendModes(instance,system,stereo,n,&n,modes.data()));
        if(std::find(modes.begin(),modes.end(),blend)==modes.end())blend=modes.at(0);
        XR(xrEnumerateSwapchainFormats(session,0,&n,nullptr));
        std::vector<int64_t> formats(n);
        XR(xrEnumerateSwapchainFormats(session,n,&n,formats.data()));
        int64_t color=std::find(formats.begin(),formats.end(),GL_RGBA8)!=formats.end()?GL_RGBA8:GL_SRGB8_ALPHA8;
        if(color==GL_SRGB8_ALPHA8 && strstr((const char*)glGetString(GL_EXTENSIONS),"GL_EXT_sRGB_write_control"))
            glDisable(0x8DB9); // GL_FRAMEBUFFER_SRGB_EXT
        XrViewConfigurationView views[2]={{XR_TYPE_VIEW_CONFIGURATION_VIEW},{XR_TYPE_VIEW_CONFIGURATION_VIEW}};
        XR(xrEnumerateViewConfigurationViews(instance,system,stereo,2,&n,views));
        if(n!=2)throw XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
        for(int i=0;i<2;i++)eyes[i].init(session,views[i],color);
        // Finish passthrough setup before the first shader compilation. A headset
        // taken off during a cold start can otherwise pause Android mid-setup.
        if(app->activity->internalDataPath){
            path=std::string(app->activity->internalDataPath)+"/garden-v1";
            bool restored=scene.world.load(path.c_str(),std::time(nullptr));
            started=restored;
            LOG("Garden restored=%d age=%.1f plants=%zu",restored,scene.world.time,scene.world.plants.size());
        }
        jclass cls=env->GetObjectClass(app->activity->clazz);
        ask=env->GetMethodID(cls,"askForTracking","(I)V");
        permissions=env->GetMethodID(cls,"permissions","()I");
        env->DeleteLocalRef(cls);
        if(passExt)try{
            dropPass=FN(xrDestroyPassthroughFB);
            dropLayer=FN(xrDestroyPassthroughLayerFB);
            XrPassthroughCreateInfoFB create{XR_TYPE_PASSTHROUGH_CREATE_INFO_FB};
            create.flags=XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB;
            XR(FN(xrCreatePassthroughFB)(session,&create,&pass));
            XrPassthroughLayerCreateInfoFB layer{XR_TYPE_PASSTHROUGH_LAYER_CREATE_INFO_FB};
            layer.passthrough=pass;
            layer.flags=XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB;
            layer.purpose=XR_PASSTHROUGH_LAYER_PURPOSE_RECONSTRUCTION_FB;
            XR(FN(xrCreatePassthroughLayerFB)(session,&layer,&passthroughLayer));
            scene.mr=true;
        }catch(...){ LOG("Passthrough unavailable, using studio"); }
        if(!scene.mr && std::find(modes.begin(),modes.end(),XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND)!=modes.end()){
            scene.mr=true;blend=XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
        }
        LOG("Scene ready MR=%d layer=%d blend=%d",scene.mr,!!passthroughLayer,blend);
        graphics=true;
        initGraphics(app->activity->assetManager);
    }

    void featureCheck(){
        if(!asked && app->activityState==APP_CMD_RESUME){
            int wanted=(handExt?1:0)|((anchorExt||(scene.mr&&(meshExt||depthExt)))?2:0);
            env->CallVoidMethod(app->activity->clazz,ask,(jint)wanted);
            asked=true;
        }
        int input=env->CallIntMethod(app->activity->clazz,permissions);
        scene.handAccess=handExt && (input&1);
        if(granted!=input){
            LOG("permissions hands=%d space=%d",input&1,(input>>1)&1);
            granted=input;
        }
        if(!live||!focused)return;
        if((input&1) && handExt && (!trackers[0]||!trackers[1])){
            try {
                locate=FN(xrLocateHandJointsEXT);
                destroyHand=FN(xrDestroyHandTrackerEXT);
                auto create=FN(xrCreateHandTrackerEXT);
                for(int i=0;i<2;i++)if(!trackers[i]){
                    XrHandTrackerCreateInfoEXT info{XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT};
                    info.hand=i?XR_HAND_RIGHT_EXT:XR_HAND_LEFT_EXT;
                    info.handJointSet=XR_HAND_JOINT_SET_DEFAULT_EXT;
                    XR(create(session,&info,&trackers[i]));
                    LOG("hand tracker %d ready",i);
                }
            }catch(...){LOG("Hand tracking pending");}
        }
        if((input&2)&&!spatial){
            spatial=true;
            if(anchorExt)initAnchors(instance,session,local,app->activity->internalDataPath);
            if(scene.mr&&depthExt)depth=initDepth(instance,session,local);
            if(scene.mr&&!depth&&meshExt){mesh=true;initMesh(instance,session,local);}
        }
    }
    void hands(XrTime time){
        int status=0;
        for(int i=0;i<2;i++){
            Hand& h=scene.hands[i];
            h.active=false;
            if(!focused||!trackers[i]||!(granted&1))continue;
            XrHandJointsLocateInfoEXT req{XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT};
            req.baseSpace=local;req.time=time;
            XrHandJointLocationEXT data[XR_HAND_JOINT_COUNT_EXT]{};
            XrHandJointLocationsEXT loc{XR_TYPE_HAND_JOINT_LOCATIONS_EXT};
            loc.jointCount=XR_HAND_JOINT_COUNT_EXT;
            loc.jointLocations=data;
            if(XR_FAILED(locate(trackers[i],&req,&loc))||!loc.isActive)continue;
            unsigned valid=0;
            for(int j=0;j<26;j++){
                auto& p=data[j];
                if(p.locationFlags&XR_SPACE_LOCATION_POSITION_VALID_BIT){
                    h.joints[j]=vec(p.pose.position);
                    h.radii[j]=p.radius;
                    valid|=1u<<j;
                }else{
                    h.joints[j]=j?h.joints[j-1]:V{};
                    h.radii[j]=0;
                }
            }
            constexpr unsigned key=3|(1<<5)|(1<<10)|(1<<15);
            if((valid&key)!=key)continue;
            h.active=true; status|=1<<i;
            if(data[0].locationFlags&XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)
                h.palmUp=rotate(data[0].pose.orientation,{0,-1,0});
            else h.palmUp=unit(cross(h.joints[7]-h.joints[1],h.joints[22]-h.joints[1]))*(i?1.f:-1.f);
        }
        if(status!=handStatus){handStatus=status; LOG("active hands mask=%d",status);}
    }
    void frame(){
        XrFrameState state{XR_TYPE_FRAME_STATE};
        XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
        XR(xrWaitFrame(session,&wait,&state));
        XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
        XR(xrBeginFrame(session,&begin));
        ++frames;
        XrTime now=state.predictedDisplayTime;
        XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
        end.displayTime=now;end.environmentBlendMode=blend;
        XrCompositionLayerProjectionView projections[2]{};
        XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        XrCompositionLayerPassthroughFB background{XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB};
        const XrCompositionLayerBaseHeader* layers[2]{};
        end.layers=layers;
        XrViewState viewState{XR_TYPE_VIEW_STATE};
        XrView view[2]={{XR_TYPE_VIEW},{XR_TYPE_VIEW}};
        uint32_t count=0;
        if(state.shouldRender){
            XrViewLocateInfo info{XR_TYPE_VIEW_LOCATE_INFO};
            info.viewConfigurationType=stereo;
            info.displayTime=now;
            info.space=local;
            XR(xrLocateViews(session,&info,&viewState,2,&count,view));
        }
        const XrViewStateFlags required=XR_VIEW_STATE_ORIENTATION_VALID_BIT|XR_VIEW_STATE_POSITION_VALID_BIT;
        if(count==2 && trackingStatus!=int(viewState.viewStateFlags)){
            trackingStatus=int(viewState.viewStateFlags);
            LOG("head pose valid=%d position tracked=%d",(viewState.viewStateFlags&required)==required,
                !!(viewState.viewStateFlags&XR_VIEW_STATE_POSITION_TRACKED_BIT));
        }
        if(count==2 && (viewState.viewStateFlags&required)==required){
            V head=(vec(view[0].pose.position)+vec(view[1].pose.position))*.5f;
            V forward=rotate(view[0].pose.orientation,{0,0,-1});
            float dt=prior?float(now-prior)*1e-9f:.013f;
            prior=now;
            hands(now);
            if(!(viewState.viewStateFlags&XR_VIEW_STATE_POSITION_TRACKED_BIT))
                for(auto& hand:scene.hands)hand.active=false;
            hasDepthFrame=false;
            if(spatial&&(granted&2)){
                tickAnchors(scene,now);
                if(depth){
                    hasDepthFrame=tickDepth(now);
                    if(hasDepthFrame)missed=0;
                    else if(focused&&++missed>180&&meshExt&&!mesh){
                        stopDepth();depth=false;
                        LOG("Depth frames missing; trying mesh");
                        initMesh(instance,session,local);mesh=true;
                    }
                }
                if(mesh)tickMesh(now);
            }
            auto wall=std::time(nullptr);
            if(focused)scene.world.advance(wall,dt);
            if(checkedAt!=wall){
                std::tm localTime{};
                if(localtime_r(&wall,&localTime))
                    scene.sunset=darkness(localTime.tm_hour+localTime.tm_min/60.f);
                checkedAt=wall;
            }
            step(scene,focused?dt:0.f,head,forward);
            // Don't age a new world overnight just from the permission dialog.
            if(focused && (scene.time>8.f || scene.owner>=0 || scene.userPlaced))started=true;
            if(focused && scene.time-lastWrite>(scene.pendingSave?.18f:60.f))save(false);
            prepare(scene);
            if(passthroughLayer){
                background.layerHandle=passthroughLayer;
                layers[end.layerCount++]=(const XrCompositionLayerBaseHeader*)&background;
            }
            layer.space=local;
            if(scene.mr)layer.layerFlags=XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
            for(int i=0;i<2;i++){
                eyeIndex=i;
                eyes[i].draw(scene,view[i],projections[i]);
            }
            layer.viewCount=2;layer.views=projections;
            layers[end.layerCount++]=(const XrCompositionLayerBaseHeader*)&layer;
            ++rendered;
        }else if(prior){
            prior=0;
            for(auto& h:scene.hands)h.active=false;
            step(scene,0,scene.head,scene.facing);
        }
        XR(xrEndFrame(session,&end));
        if(frames==1 || (end.layerCount && (rendered==1||rendered==120||rendered==450||rendered%900==0))){
            LOG("frames %d stereo %d layers %d GL=0x%x depth=%d plants=%zu",frames,rendered,end.layerCount,glGetError(),hasDepthFrame,scene.world.plants.size());
        }
    }
    void events(){
        for(;;){
            XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
            XrResult result=xrPollEvent(instance,&event);
            if(result==XR_EVENT_UNAVAILABLE)break;
            check(result,"xrPollEvent");
            if(event.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING){closed=true;break;}
            if(event.type==XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED){
                const auto& e=reinterpret_cast<const XrEventDataSessionStateChanged&>(event);
                LOG("session state %d",e.state);
                if(e.state==XR_SESSION_STATE_READY&&!live){
                    XrSessionBeginInfo b{XR_TYPE_SESSION_BEGIN_INFO};
                    b.primaryViewConfigurationType=stereo;
                    XR(xrBeginSession(session,&b));
                    live=true;
                }
                if(focused && e.state!=XR_SESSION_STATE_FOCUSED){
                    stopAudio();focused=false;prior=0;

                    save(true);
                    scene.waiting=true;
                    for(auto& h:scene.hands)h.active=false;
                    if(scene.ready)step(scene,0,scene.head,scene.facing);
                }
                if(!focused && e.state==XR_SESSION_STATE_FOCUSED){
                    focused=true;featureCheck();startAudio();
                    scene.world.advance(std::time(nullptr),0);
                }
                if(e.state==XR_SESSION_STATE_STOPPING&&live){XR(xrEndSession(session));live=false;}
                if(e.state==XR_SESSION_STATE_EXITING||e.state==XR_SESSION_STATE_LOSS_PENDING)closed=true;
            }
            if(spatial)anchorEvent(event);
            if(mesh)meshEvent(event);
        }
    }
    ~TimeGarden(){
        stopAudio();
        save(true);
        stopAnchors();
        if(depth)stopDepth();
        if(mesh)stopMesh();
        for(auto h:trackers)if(h)destroyHand(h);
        if(passthroughLayer)dropLayer(passthroughLayer);
        if(pass)dropPass(pass);
        if(graphics){shutdownHands();shutdownGraphics();}
        for(auto& eye:eyes)eye.clear();
        if(local)xrDestroySpace(local);
        if(session)xrDestroySession(session);
        if(display){
            eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
            if(surface)eglDestroySurface(display,surface);
            if(context)eglDestroyContext(display,context);
            eglTerminate(display);
        }
        LOG("Native shutdown");
    }
};
static void run(android_app* app,JNIEnv* env){
    TimeGarden game{app,env};
    int poll=0;
    while(!app->destroyRequested&&!game.closed){
        for(;;){
            android_poll_source* source=nullptr;
            int events=0;
            int id=ALooper_pollOnce(game.live?0:12,nullptr,&events,(void**)&source);
            if(id<0)break;
            if(source)source->process(app,source);
            if(app->destroyRequested)return;
        }
        if(!game.session){
            if(!app->window||app->activityState!=APP_CMD_RESUME)continue;
            game.init();
        }
        game.events();
        if(!game.asked||poll++%72==0)game.featureCheck();
        if(game.live&&!game.closed)game.frame();
    }
}
#endif
void android_main(android_app* app){
    JavaVM* vm=app->activity->vm;
    JNIEnv* env=nullptr;
    vm->AttachCurrentThread(&env,nullptr);
    LOG("NativeActivity started");
    try {
        createInstance(app->activity);
#ifndef PROBE
        run(app,env);
#endif
    } catch (...) {
        LOG("Stopped due to initialization or runtime error");
    }
    if(instance){xrDestroyInstance(instance);instance=XR_NULL_HANDLE;}
    if(!app->destroyRequested)ANativeActivity_finish(app->activity);
    while(!app->destroyRequested){
        android_poll_source* source=nullptr;int events=0;
        int id=ALooper_pollOnce(-1,nullptr,&events,(void**)&source);
        if(id>=0 && source)source->process(app,source);
    }
    vm->DetachCurrentThread();
}
