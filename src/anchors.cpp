#include "scene.h"
#include <openxr/openxr.h>
#include <android/log.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <string>
#include <unistd.h>
#include <vector>

void restoreSystem(Scene&, V, float);
void stopAnchors();

namespace {
constexpr char tag[] = "TimeGardenAnchor";
constexpr XrPosef identity = {{0,0,0,1},{0,0,0}};
struct Placement { V center; float yaw; };
bool valid(Placement p) {
    return fabsf(p.yaw)<=3.15f && p.center.len() < 50.f;
}
bool same(const XrUuidEXT& a, const XrUuidEXT& b) {
    return std::memcmp(&a, &b, sizeof a) == 0;
}
bool empty(const XrUuidEXT& a) { return same(a, {}); }

// A single worker owns every BD handle and does all storage and future waits.
// The scene thread only publishes the newest intentional placement and time.
struct Bridge {
    pthread_t thread{};
    bool active = false;
    std::atomic<bool> quit{false}, changed{false}, localized{false};
    std::atomic<XrSenseDataProviderBD> source{XR_NULL_HANDLE};
    std::atomic<XrTime> time{0};
    std::atomic<unsigned> serial{0};
    std::atomic<float> x{0}, y{0}, z{0}, yaw{0};
    Placement first{}; // written exactly once, published through localized
} bridge;

// The app-private index contains only anchor IDs and yaw. Keep any replaced
// IDs that were unavailable in this room until they can be unpersisted.
struct Index {
    uint32_t format = 0x31554c50;
    float yaw = 0;
    XrUuidEXT current{};
    XrUuidEXT retired[8]{};
};

struct Anchors {
    XrInstance instance{};
    XrSession session{};
    XrSpace local{};
    std::string path;
    Index index;
    XrSenseDataProviderBD provider{};
    XrAnchorBD active{};
    XrSpace space{};
    bool legacy = false;

#define ANCHOR_FUNCTIONS(F) \
    F(xrCreateSenseDataProviderBD) F(xrDestroySenseDataProviderBD) \
    F(xrStartSenseDataProviderAsyncBD) F(xrStartSenseDataProviderCompleteBD) \
    F(xrStopSenseDataProviderBD) F(xrQuerySenseDataAsyncBD) \
    F(xrQuerySenseDataCompleteBD) F(xrGetQueriedSenseDataBD) \
    F(xrDestroySenseDataSnapshotBD) F(xrCreateSpatialEntityAnchorBD) \
    F(xrCreateAnchorSpaceBD) F(xrDestroyAnchorBD) F(xrGetAnchorUuidBD) \
    F(xrCreateSpatialAnchorAsyncBD) F(xrCreateSpatialAnchorCompleteBD) \
    F(xrPersistSpatialAnchorAsyncBD) F(xrPersistSpatialAnchorCompleteBD) \
    F(xrUnpersistSpatialAnchorAsyncBD) F(xrUnpersistSpatialAnchorCompleteBD) \
    F(xrPollFutureEXT) F(xrCancelFutureEXT)
#define DECLARE(name) PFN_##name name = nullptr;
    ANCHOR_FUNCTIONS(DECLARE)
#undef DECLARE

    bool load() {
#define LOAD(name) if (XR_FAILED(xrGetInstanceProcAddr(instance, #name, \
        reinterpret_cast<PFN_xrVoidFunction*>(&name))) || !name) return false;
        ANCHOR_FUNCTIONS(LOAD)
#undef LOAD
#undef ANCHOR_FUNCTIONS
        uint32_t n = 0;
        if (XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr, 0, &n, nullptr))) return false;
        std::vector<XrExtensionProperties> exts(n, {XR_TYPE_EXTENSION_PROPERTIES, nullptr, {}, 0});
        if (XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr, n, &n, exts.data()))) return false;
        for (const auto& e : exts) {
            if (!strcmp(e.extensionName, XR_BD_SPATIAL_ANCHOR_EXTENSION_NAME)) {
                legacy = e.extensionVersion == 1;
                return true;
            }
        }
        return false;
    }

    void readIndex() {
        if (FILE* file = fopen(path.c_str(), "rb")) {
            Index saved;
            if (fread(&saved, sizeof saved, 1, file) == 1 && saved.format == index.format)
                index = saved;
            fclose(file);
        }
    }
    bool commit(const Index& next) {
        auto tmp = path + ".tmp";
        FILE* file = fopen(tmp.c_str(), "wb");
        if (!file) return false;
        bool ok = fwrite(&next, sizeof next, 1, file) == 1;
        if (fclose(file) || !ok || rename(tmp.c_str(), path.c_str())) {
            unlink(tmp.c_str());
            return false;
        }
        index = next;
        return true;
    }

    bool ready(XrFutureEXT future) {
        XrFuturePollInfoEXT info{XR_TYPE_FUTURE_POLL_INFO_EXT, nullptr, future};
        for (int i = 0; i < 1000 && !bridge.quit; ++i) {
            XrFuturePollResultEXT result{XR_TYPE_FUTURE_POLL_RESULT_EXT, nullptr, {}};
            if (XR_FAILED(xrPollFutureEXT(instance, &info, &result))) break;
            if (result.state == XR_FUTURE_STATE_READY_EXT) return true;
            usleep(10000);
        }
        XrFutureCancelInfoEXT cancel{XR_TYPE_FUTURE_CANCEL_INFO_EXT, nullptr, future};
        xrCancelFutureEXT(instance, &cancel);
        return false;
    }

    // Never enumerate arbitrary room anchors, even when a provider reports
    // changes. Check the UUID again before accepting a filtered response.
    XrAnchorBD find(const XrUuidEXT& id) {
        if (empty(id) || bridge.quit) return {};
        XrSenseDataFilterUuidBD filter{XR_TYPE_SENSE_DATA_FILTER_UUID_BD, nullptr, 1, &id};
        XrSenseDataQueryInfoBD query{XR_TYPE_SENSE_DATA_QUERY_INFO_BD, &filter};
        XrFutureEXT future{};
        if (XR_FAILED(xrQuerySenseDataAsyncBD(provider, &query, &future)) || !ready(future)) return {};
        XrSenseDataQueryCompletionBD done{XR_TYPE_SENSE_DATA_QUERY_COMPLETION_BD, nullptr, {}, {}};
        if (XR_FAILED(xrQuerySenseDataCompleteBD(provider, future, &done)) ||
            XR_FAILED(done.futureResult) || !done.snapshot) return {};
        XrQueriedSenseDataGetInfoBD get{XR_TYPE_QUERIED_SENSE_DATA_GET_INFO_BD, nullptr};
        XrSpatialEntityStateBD state{XR_TYPE_SPATIAL_ENTITY_STATE_BD, nullptr, {}, {}, {}};
        XrQueriedSenseDataBD data{XR_TYPE_QUERIED_SENSE_DATA_BD, nullptr, 1, 0, &state};
        XrAnchorBD result{};
        if (XR_SUCCEEDED(xrGetQueriedSenseDataBD(done.snapshot, &get, &data)) &&
            data.stateCountOutput == 1 && same(state.uuid, id)) {
            XrSpatialEntityAnchorCreateInfoBD create{XR_TYPE_SPATIAL_ENTITY_ANCHOR_CREATE_INFO_BD,
                                                      nullptr, done.snapshot, state.entityId};
            if (XR_FAILED(xrCreateSpatialEntityAnchorBD(provider, &create, &result))) result = {};
        }
        xrDestroySenseDataSnapshotBD(done.snapshot);
        return result;
    }

    bool unpersist(XrAnchorBD handle) {
        XrSpatialAnchorUnpersistInfoBD info{XR_TYPE_SPATIAL_ANCHOR_UNPERSIST_INFO_BD,
                                            nullptr, XR_PERSISTENCE_LOCATION_LOCAL_BD, handle};
        XrFutureEXT future{};
        if (XR_FAILED(xrUnpersistSpatialAnchorAsyncBD(provider, &info, &future)) || !ready(future))
            return false;
        XrFutureCompletionEXT done{XR_TYPE_FUTURE_COMPLETION_EXT, nullptr, {}};
        return XR_SUCCEEDED(xrUnpersistSpatialAnchorCompleteBD(provider, future, &done)) &&
            (XR_SUCCEEDED(done.futureResult) || done.futureResult == XR_ERROR_SPATIAL_ANCHOR_NOT_FOUND_BD);
    }

    void clean() {
        Index next = index;
        bool modified = false;
        for (auto& old : next.retired) {
            if (bridge.quit || empty(old) || same(old, next.current)) continue;
            if (auto handle = find(old)) {
                if (unpersist(handle)) { old = {}; modified = true; }
                xrDestroyAnchorBD(handle);
            }
        }
        if (modified) commit(next);
    }

    XrAnchorBD create(Placement p) {
        XrSpatialAnchorCreateInfoBD info{XR_TYPE_SPATIAL_ANCHOR_CREATE_INFO_BD,
                                          nullptr, local, identity, bridge.time.load()};
        info.pose.position = {p.center.x, p.center.y, p.center.z};
        info.pose.orientation = {0,sinf(p.yaw*.5f),0,cosf(p.yaw*.5f)};
        XrFutureEXT future{};
        if (XR_FAILED(xrCreateSpatialAnchorAsyncBD(provider, &info, &future)) || !ready(future)) return {};
        XrSpatialAnchorCreateCompletionBD result{XR_TYPE_SPATIAL_ANCHOR_CREATE_COMPLETION_BD,
                                                 nullptr, {}, {}, {}};
        if (XR_FAILED(xrCreateSpatialAnchorCompleteBD(provider, future, &result)) ||
            XR_FAILED(result.futureResult)) return {};
        if (!legacy) return result.anchor;
        // Revision one placed the handle before the UUID (Khronos rev. 2, June 2025).
        struct Rev1 { XrStructureType type; void* next; XrResult status; XrAnchorBD anchor; XrUuidEXT id; };
        static_assert(sizeof(Rev1) == sizeof(result));
        Rev1 old{};
        memcpy(&old, &result, sizeof old);
        return old.anchor;
    }

    bool save(XrAnchorBD handle, float yaw) {
        XrUuidEXT id{};
        if (XR_FAILED(xrGetAnchorUuidBD(handle, &id)) || empty(id) || same(index.current, id)) return false;
        Index next = index;
        XrUuidEXT* slot = nullptr;
        for (auto& entry : next.retired) if (empty(entry)) { slot = &entry; break; }
        if (!slot) return false;
        // Journal the candidate before persistence, so an interrupted swap can
        // be cleaned up when the provider next reports local anchors.
        *slot = id;
        if (!commit(next)) return false;
        XrSpatialAnchorPersistInfoBD info{XR_TYPE_SPATIAL_ANCHOR_PERSIST_INFO_BD,
                                          nullptr, XR_PERSISTENCE_LOCATION_LOCAL_BD, handle};
        XrFutureEXT future{};
        XrFutureCompletionEXT done{XR_TYPE_FUTURE_COMPLETION_EXT, nullptr, {}};
        if (XR_FAILED(xrPersistSpatialAnchorAsyncBD(provider, &info, &future))) {
            *slot = {};
            commit(next);
            return false;
        }
        if (!ready(future)) return false;
        if (XR_FAILED(xrPersistSpatialAnchorCompleteBD(provider, future, &done)) ||
            XR_FAILED(done.futureResult)) {
            *slot = {};
            commit(next);
            return false;
        }
        *slot = index.current;
        next.current = id;
        next.yaw = yaw;
        if (!commit(next)) {
            unpersist(handle);
            return false;
        }
        if (space) { xrDestroySpace(space); space = {}; }
        if (active) {
            if (unpersist(active)) { *slot = {}; commit(next); }
            xrDestroyAnchorBD(active);
        } else {
            clean();
        }
        active = handle;
        __android_log_print(ANDROID_LOG_INFO, tag, "Saved local placement");
        return true;
    }

    bool locate(XrTime time) {
        if (!active || bridge.serial.load() != 0) return false;
        if (!space) {
            XrAnchorSpaceCreateInfoBD info{XR_TYPE_ANCHOR_SPACE_CREATE_INFO_BD, nullptr, active, identity};
            if (XR_FAILED(xrCreateAnchorSpaceBD(session, &info, &space))) return false;
        }
        XrSpaceLocation location{XR_TYPE_SPACE_LOCATION, nullptr, {}, {}};
        if (XR_FAILED(xrLocateSpace(space, local, time, &location)) ||
            !(location.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) return false;
        auto p = location.pose.position;
        float yaw = index.yaw;
        if(location.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT){
            auto q=location.pose.orientation;
            yaw=atan2f(2*(q.x*q.z+q.y*q.w),1-2*(q.y*q.y+q.x*q.x));
        }
        Placement found{{p.x, p.y, p.z}, yaw};
        if (!valid(found)) return false;
        bridge.first = found;
        bridge.localized.store(true);
        xrDestroySpace(space);
        space = {};
        return true;
    }

    void loop() {
        readIndex();
        bool restored = false;
        unsigned handled = 0, pending = 0;
        int steady=0;
        bridge.changed.store(true);
        while (!bridge.quit) {
            auto t = bridge.time.load();
            if (t && bridge.changed.exchange(false)) {
                if (!active) active = find(index.current);
                clean();
            }
            auto n = bridge.serial.load();
            // Coalesce very brief pinch/release jitter before writing to disk.
            if(n!=pending){pending=n;steady=0;}
            if (t && !(n & 1) && n != handled && ++steady>=6) {
                Placement p{{bridge.x, bridge.y, bridge.z}, bridge.yaw};
                if (bridge.serial.load() != n) continue;
                handled = n;
                auto handle = create(p);
                if (!handle || !save(handle, p.yaw)) {
                    if (handle) xrDestroyAnchorBD(handle);
                    if (!bridge.quit) __android_log_print(ANDROID_LOG_WARN, tag, "Placement not saved");
                }
            }
            if (t && !restored && !n) restored = locate(t);
            usleep(25000);
        }
        if (space) xrDestroySpace(space);
        if (active) xrDestroyAnchorBD(active);
    }

    void run() {
        if (!load()) return;
        XrSenseDataProviderCreateInfoBD info{XR_TYPE_SENSE_DATA_PROVIDER_CREATE_INFO_BD,
                                             nullptr, XR_SENSE_DATA_PROVIDER_TYPE_ANCHOR_BD};
        if (XR_FAILED(xrCreateSenseDataProviderBD(session, &info, &provider))) return;
        bridge.source.store(provider);
        XrSenseDataProviderStartInfoBD start{XR_TYPE_SENSE_DATA_PROVIDER_START_INFO_BD, nullptr};
        XrFutureCompletionEXT done{XR_TYPE_FUTURE_COMPLETION_EXT, nullptr, {}};
        XrFutureEXT future{};
        if (XR_SUCCEEDED(xrStartSenseDataProviderAsyncBD(provider, &start, &future)) && ready(future) &&
            XR_SUCCEEDED(xrStartSenseDataProviderCompleteBD(session, future, &done)) &&
            XR_SUCCEEDED(done.futureResult)) {
            __android_log_print(ANDROID_LOG_INFO, tag, "Local anchor provider ready");
            loop();
            xrStopSenseDataProviderBD(provider);
        }
        bridge.source.store(XR_NULL_HANDLE);
        xrDestroySenseDataProviderBD(provider);
    }
} worker;
} // namespace

void initAnchors(XrInstance instance, XrSession session, XrSpace local, const char* internalDataPath) {
    if (bridge.active || !internalDataPath || !*internalDataPath) return;
    worker = {};
    worker.instance = instance;
    worker.session = session;
    worker.local = local;
    worker.path = std::string(internalDataPath) + "/timegarden-anchor-v1";
    bridge.quit = false;
    bridge.serial = 0;
    bridge.localized = false;
    bridge.time = 0;
    bridge.active = pthread_create(&bridge.thread, nullptr, [](void*) -> void* {
        worker.run();
        return nullptr;
    }, nullptr) == 0;
}

void anchorEvent(const XrEventDataBuffer& event) {
    if (event.type != XR_TYPE_EVENT_DATA_SENSE_DATA_UPDATED_BD) return;
    auto& changed = reinterpret_cast<const XrEventDataSenseDataUpdatedBD&>(event);
    if (changed.provider == bridge.source.load()) bridge.changed.store(true);
}

void onPlaced(V center, float yaw) {
    if (!bridge.active || !valid({center, yaw})) return;
    ++bridge.serial;
    bridge.x = center.x;
    bridge.y = center.y;
    bridge.z = center.z;
    bridge.yaw = yaw;
    ++bridge.serial;
}

void tickAnchors(Scene& scene, XrTime time) {
    if (!bridge.active) return;
    bridge.time.store(time);
    if (bridge.localized.exchange(false) && bridge.serial.load() == 0)
        restoreSystem(scene, bridge.first.center, bridge.first.yaw);
}

void stopAnchors() {
    if (!bridge.active) return;
    bridge.quit = true;
    pthread_join(bridge.thread, nullptr);
    bridge.active = false;
}
