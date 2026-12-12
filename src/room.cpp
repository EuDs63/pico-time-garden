#include <openxr/openxr.h>
#include <GLES3/gl3.h>
#include <android/log.h>
#include <vector>
#include <chrono>

void stopMesh();

// One provider per XR session. All calls, including the two depth passes, run
// on the render thread. No camera frames, semantic labels or persistent mesh.
namespace {
template<class T> T xrInfo(XrStructureType type) {
    T value{};
    value.type=type;
    return value;
}

struct MeshApi {
    PFN_xrCreateSenseDataProviderBD create{};
    PFN_xrStartSenseDataProviderAsyncBD start{};
    PFN_xrStartSenseDataProviderCompleteBD started{};
    PFN_xrQuerySenseDataAsyncBD query{};
    PFN_xrQuerySenseDataCompleteBD queried{};
    PFN_xrGetQueriedSenseDataBD read{};
    PFN_xrGetSpatialEntityComponentDataBD component{};
    PFN_xrDestroySenseDataSnapshotBD drop{};
    PFN_xrStopSenseDataProviderBD stop{};
    PFN_xrDestroySenseDataProviderBD destroy{};
    PFN_xrPollFutureEXT poll{};
    PFN_xrCancelFutureEXT cancel{};

    bool resolve(XrInstance instance) {
        auto get=[instance](auto& fn, const char* name) {
            return XR_SUCCEEDED(xrGetInstanceProcAddr(instance,name,
                    reinterpret_cast<PFN_xrVoidFunction*>(&fn))) && fn;
        };
        return get(create,"xrCreateSenseDataProviderBD") &&
               get(start,"xrStartSenseDataProviderAsyncBD") &&
               get(started,"xrStartSenseDataProviderCompleteBD") &&
               get(query,"xrQuerySenseDataAsyncBD") &&
               get(queried,"xrQuerySenseDataCompleteBD") &&
               get(read,"xrGetQueriedSenseDataBD") &&
               get(component,"xrGetSpatialEntityComponentDataBD") &&
               get(drop,"xrDestroySenseDataSnapshotBD") &&
               get(stop,"xrStopSenseDataProviderBD") &&
               get(destroy,"xrDestroySenseDataProviderBD") &&
               get(poll,"xrPollFutureEXT") && get(cancel,"xrCancelFutureEXT");
    }
};

struct Room {
    MeshApi api;
    XrInstance instance{};
    XrSession session{};
    XrSpace local{};
    XrSenseDataProviderBD provider{};
    XrFutureEXT future{};
    XrSenseDataSnapshotBD snapshot{};
    XrTime nextQuery=0, lastQuery=0;
    bool running=false, dirty=true, fresh=false, invalidated=false;
    size_t cursor=0;
    std::vector<XrSpatialEntityStateBD> entities;
    std::vector<XrVector3f> points;
    std::vector<uint32_t> indices;
    std::vector<uint16_t> scratch;
    GLuint program=0, vao=0, buffers[2]={};
    GLint vp=-1;
    GLsizei count=0;

    bool beginSnapshot() {
        auto info=xrInfo<XrQueriedSenseDataGetInfoBD>(XR_TYPE_QUERIED_SENSE_DATA_GET_INFO_BD);
        auto data=xrInfo<XrQueriedSenseDataBD>(XR_TYPE_QUERIED_SENSE_DATA_BD);
        if (XR_FAILED(api.read(snapshot,&info,&data)) || data.stateCountOutput>8192) return false;
        entities.assign(data.stateCountOutput,xrInfo<XrSpatialEntityStateBD>(XR_TYPE_SPATIAL_ENTITY_STATE_BD));
        if (!entities.empty()) {
            data.stateCapacityInput=data.stateCountOutput;
            data.states=entities.data();
            if (XR_FAILED(api.read(snapshot,&info,&data)) || data.stateCountOutput>entities.size())
                return false;
            entities.resize(data.stateCountOutput);
        }
        cursor=0;
        points.clear();
        indices.clear();
        return true;
    }

    // Vertices are relative to each spatial entity. Resolve that entity into
    // the same reference space as the eyes before merging draws.
    void append(XrSpatialEntityIdBD id) {
        auto base=xrInfo<XrSpatialEntityLocationGetInfoBD>(XR_TYPE_SPATIAL_ENTITY_LOCATION_GET_INFO_BD);
        base.baseSpace=local;
        auto info=xrInfo<XrSpatialEntityComponentGetInfoBD>(XR_TYPE_SPATIAL_ENTITY_COMPONENT_GET_INFO_BD);
        info.entityId=id;
        info.componentType=XR_SPATIAL_ENTITY_COMPONENT_TYPE_LOCATION_BD;
        info.next=&base;
        auto read=[&](auto& out) {
            return XR_SUCCEEDED(api.component(snapshot,&info,
                reinterpret_cast<XrSpatialEntityComponentDataBaseHeaderBD*>(&out)));
        };
        auto data=xrInfo<XrSpatialEntityComponentDataLocationBD>(XR_TYPE_SPATIAL_ENTITY_COMPONENT_DATA_LOCATION_BD);
        data.location.type=XR_TYPE_SPACE_LOCATION;
        constexpr auto valid=XR_SPACE_LOCATION_POSITION_VALID_BIT|XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
        if (!read(data) || (data.location.locationFlags&valid)!=valid) return;
        info.next=nullptr;
        info.componentType=XR_SPATIAL_ENTITY_COMPONENT_TYPE_TRIANGLE_MESH_BD;
        auto mesh=xrInfo<XrSpatialEntityComponentDataTriangleMeshBD>(
            XR_TYPE_SPATIAL_ENTITY_COMPONENT_DATA_TRIANGLE_MESH_BD);
        if (!read(mesh) || !mesh.vertexCountOutput || !mesh.indexCountOutput ||
            mesh.vertexCountOutput>65536 || points.size()+mesh.vertexCountOutput>240000 ||
            indices.size()+mesh.indexCountOutput>1080000) return;
        const size_t offset=points.size();
        points.resize(offset+mesh.vertexCountOutput);
        scratch.resize(mesh.indexCountOutput);
        mesh.vertexCapacityInput=mesh.vertexCountOutput;
        mesh.indexCapacityInput=mesh.indexCountOutput;
        mesh.vertices=points.data()+offset;
        mesh.indices=scratch.data();
        if (!read(mesh) || mesh.vertexCountOutput>mesh.vertexCapacityInput ||
            mesh.indexCountOutput>mesh.indexCapacityInput) {
            points.resize(offset);
            return;
        }
        points.resize(offset+mesh.vertexCountOutput);
        auto q=data.location.pose.orientation;
        auto t=data.location.pose.position;
        for (size_t i=offset;i<points.size();++i) {
            auto& v=points[i];
            float x=2*(q.y*v.z-q.z*v.y), y=2*(q.z*v.x-q.x*v.z), z=2*(q.x*v.y-q.y*v.x);
            v={v.x+t.x+q.w*x+q.y*z-q.z*y,
               v.y+t.y+q.w*y+q.z*x-q.x*z,
               v.z+t.z+q.w*z+q.x*y-q.y*x};
        }
        for (size_t n=0;n+2<mesh.indexCountOutput;n+=3) {
            if (scratch[n]>=mesh.vertexCountOutput || scratch[n+1]>=mesh.vertexCountOutput ||
                scratch[n+2]>=mesh.vertexCountOutput) continue;
            for (size_t j=n;j<n+3;++j) indices.push_back(uint32_t(offset)+scratch[j]);
        }
    }

    bool setupDepth() {
        program=glCreateProgram();
        auto attach=[&](GLenum kind,const char* src) {
            GLuint shader=glCreateShader(kind);
            glShaderSource(shader,1,&src,nullptr);
            glCompileShader(shader);
            glAttachShader(program,shader);
            glDeleteShader(shader);
        };
        attach(GL_VERTEX_SHADER,"#version 300 es\nlayout(location=0) in vec3 p; uniform mat4 vp;"
            "void main(){gl_Position=vp*vec4(p,1.0);}");
        attach(GL_FRAGMENT_SHADER,"#version 300 es\nprecision mediump float; out vec4 c;"
            "void main(){c=vec4(0.0);}");
        glLinkProgram(program);
        GLint ok=0;
        glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if (!ok) return false;
        vp=glGetUniformLocation(program,"vp");
        glGenVertexArrays(1,&vao);
        glGenBuffers(2,buffers);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER,buffers[0]);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(XrVector3f),nullptr);
        glEnableVertexAttribArray(0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,buffers[1]);
        glBindBuffer(GL_ARRAY_BUFFER,0);
        glBindVertexArray(0);
        return true;
    }
};
Room room;

void disableMesh(const char* reason, XrResult result) {
    __android_log_print(ANDROID_LOG_WARN,"TimeGarden","Depth mesh disabled: %s (%d)",reason,int(result));
    stopMesh();
}
}

void initMesh(XrInstance instance,XrSession session,XrSpace local) {
    stopMesh();
    auto& r=room;
    if (!instance || !session || !local || !r.api.resolve(instance)) return;
    r.instance=instance;
    r.session=session;
    r.local=local;
    auto options=xrInfo<XrSenseDataProviderCreateInfoSpatialMeshBD>(
        XR_TYPE_SENSE_DATA_PROVIDER_CREATE_INFO_SPATIAL_MESH_BD);
    options.lod=XR_SPATIAL_MESH_LOD_MEDIUM_BD;
    auto info=xrInfo<XrSenseDataProviderCreateInfoBD>(XR_TYPE_SENSE_DATA_PROVIDER_CREATE_INFO_BD);
    info.next=&options;
    info.providerType=XR_SENSE_DATA_PROVIDER_TYPE_MESH_BD;
    XrResult xr=r.api.create(session,&info,&r.provider);
    if (XR_FAILED(xr)) return disableMesh("create",xr);
    auto start=xrInfo<XrSenseDataProviderStartInfoBD>(XR_TYPE_SENSE_DATA_PROVIDER_START_INFO_BD);
    xr=r.api.start(r.provider,&start,&r.future);
    if (XR_FAILED(xr)) disableMesh("start",xr);
}

void meshEvent(const XrEventDataBuffer& event) {
    auto& r=room;
    if (!r.provider) return;
    if (event.type==XR_TYPE_EVENT_DATA_SENSE_DATA_UPDATED_BD) {
        if (reinterpret_cast<const XrEventDataSenseDataUpdatedBD&>(event).provider==r.provider)
            r.dirty=true;
    } else if (event.type==XR_TYPE_EVENT_DATA_SENSE_DATA_PROVIDER_STATE_CHANGED_BD) {
        const auto& e=reinterpret_cast<const XrEventDataSenseDataProviderStateChangedBD&>(event);
        if (e.provider==r.provider && e.newState==XR_SENSE_DATA_PROVIDER_STATE_STOPPED_BD)
            stopMesh();
    } else if (event.type==XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
        const auto& change=reinterpret_cast<const XrEventDataReferenceSpaceChangePending&>(event);
        if (change.session!=r.session) return;
        r.count=0;
        r.fresh=false;
        r.dirty=true;
        r.invalidated=r.snapshot || (r.running && r.future);
        r.nextQuery=change.changeTime;
    }
}

void tickMesh(XrTime now) {
    auto& r=room;
    if (!r.provider) return;
    if (r.future) {
        auto info=xrInfo<XrFuturePollInfoEXT>(XR_TYPE_FUTURE_POLL_INFO_EXT);
        info.future=r.future;
        auto poll=xrInfo<XrFuturePollResultEXT>(XR_TYPE_FUTURE_POLL_RESULT_EXT);
        XrResult xr=r.api.poll(r.instance,&info,&poll);
        if (XR_FAILED(xr)) return disableMesh("poll",xr);
        if (poll.state!=XR_FUTURE_STATE_READY_EXT) return;
        XrFutureEXT ready=r.future;
        r.future=XR_NULL_FUTURE_EXT;
        if (!r.running) {
            auto out=xrInfo<XrFutureCompletionEXT>(XR_TYPE_FUTURE_COMPLETION_EXT);
            xr=r.api.started(r.session,ready,&out);
            if (XR_FAILED(xr) || out.futureResult!=XR_SUCCESS)
                return disableMesh("provider",XR_FAILED(xr) ? xr : out.futureResult);
            r.running=true;
            __android_log_print(ANDROID_LOG_INFO,"TimeGarden","Depth mesh started");
        } else {
            auto out=xrInfo<XrSenseDataQueryCompletionBD>(XR_TYPE_SENSE_DATA_QUERY_COMPLETION_BD);
            xr=r.api.queried(r.provider,ready,&out);
            if (XR_FAILED(xr) || out.futureResult!=XR_SUCCESS)
                return disableMesh("snapshot",XR_FAILED(xr) ? xr : out.futureResult);
            r.snapshot=out.snapshot;
            if (!r.snapshot || !r.beginSnapshot())
                return disableMesh("read",XR_ERROR_RUNTIME_FAILURE);
        }
    }
    if (r.snapshot) {
        // Spread conversion across frames, drawing the previous complete mesh
        // until its replacement is ready for both eyes.
        using Clock=std::chrono::steady_clock;
        auto deadline=Clock::now()+std::chrono::microseconds(750);
        while (!r.invalidated && r.cursor<r.entities.size()) {
            r.append(r.entities[r.cursor++].entityId);
            if (Clock::now()>=deadline) return;
        }
        r.api.drop(r.snapshot);
        r.snapshot=XR_NULL_HANDLE;
        r.fresh=!r.invalidated;
        r.invalidated=false;
        return;
    }
    if (!r.running || now<r.nextQuery || (!r.dirty && now-r.lastQuery<3000000000LL)) return;
    r.lastQuery=now;
    r.nextQuery=now+450000000LL;
    r.dirty=false;
    auto info=xrInfo<XrSenseDataQueryInfoBD>(XR_TYPE_SENSE_DATA_QUERY_INFO_BD);
    XrResult xr=r.api.query(r.provider,&info,&r.future);
    if (XR_FAILED(xr)) disableMesh("query",xr);
}

void drawMesh(const float* viewProj) {
    auto& r=room;
    if (r.fresh) {
        r.fresh=false;
        r.count=GLsizei(r.indices.size());
        if (!r.count) return;
        if (!r.program) {
            if (!r.setupDepth()) return disableMesh("shader",XR_ERROR_RUNTIME_FAILURE);
            __android_log_print(ANDROID_LOG_INFO,"TimeGarden","Depth mesh active");
        }
        glBindVertexArray(r.vao);
        glBindBuffer(GL_ARRAY_BUFFER,r.buffers[0]);
        glBufferData(GL_ARRAY_BUFFER,r.points.size()*sizeof(XrVector3f),r.points.data(),GL_STREAM_DRAW);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,r.indices.size()*sizeof(uint32_t),r.indices.data(),GL_STREAM_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER,0);
    }
    if (!r.count) return;
    glBindVertexArray(r.vao);
    glUseProgram(r.program);
    glUniformMatrix4fv(r.vp,1,GL_FALSE,viewProj);
    glDepthMask(GL_TRUE);
    glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
    glDrawElements(GL_TRIANGLES,r.count,GL_UNSIGNED_INT,nullptr);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glBindVertexArray(0);
    glUseProgram(0);
}

void stopMesh() {
    auto& r=room;
    if (r.future) {
        auto cancel=xrInfo<XrFutureCancelInfoEXT>(XR_TYPE_FUTURE_CANCEL_INFO_EXT);
        cancel.future=r.future;
        r.api.cancel(r.instance,&cancel);
    }
    if (r.snapshot) r.api.drop(r.snapshot);
    if (r.running) r.api.stop(r.provider);
    if (r.provider) r.api.destroy(r.provider);
    if (r.vao) {
        glDeleteVertexArrays(1,&r.vao);
        glDeleteBuffers(2,r.buffers);
    }
    if (r.program) glDeleteProgram(r.program);
    r=Room{};
}
