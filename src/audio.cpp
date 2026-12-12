#ifndef TIMEGARDEN_AUDIO_TEST
#include <aaudio/AAudio.h>
#include <android/log.h>
#endif
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace {
std::atomic<uint32_t> events{0};
constexpr int rate=48000;
struct Voice {
    float phase=0,octave=0,step=0,gain=0,left=0,right=0;
    int delay=0;
    float attack=0;
};
struct Mix {
    Voice voices[24]{};
    int next=0;
    void note(float semitone,float gain,float pan,float delay){
        float phase=6.283185307f*293.6648f*exp2f(semitone/12.f)/rate;
        voices[next]={0,0,phase,gain,sqrtf(.5f-.5f*pan),sqrtf(.5f+.5f*pan),int(delay*rate),0};
        next=(next+1)%24;
    }
    void cue(int n){
        static constexpr float intervals[]={0,7,9,12,14,19};
        if(n<3)note(intervals[n],.135f,0,0);
        else if(n<6){
            for(int i=0;i<4;i++)note(intervals[n-3+i],.142f-.018f*i,(i-1.5f)*.31f,i*.154f);
        }else if(n==6||n==7){
            for(int i=0;i<6;i++)note(intervals[n==6?i:5-i]-5,.12f,(i-2.5f)*.28f,i*.167f);
        }else note(n==9?-12:14,.13f,0,0);
    }
    void render(float* out,int frames){
        uint32_t bits=events.exchange(0,std::memory_order_relaxed);
        for(int n=0;n<11;n++)if(bits&(1u<<n))cue(n);
        std::fill_n(out,frames*2,0.f);
        for(auto& v:voices){
            if(v.gain<.0001f)continue;
            int j=std::min(frames,v.delay);v.delay-=j;
            for(;j<frames;j++){
                v.attack+=.0037f*(1-v.attack);
                float sample=v.gain*v.attack*(sinf(v.phase)+.28f*sinf(v.octave));
                v.phase+=v.step;v.octave+=v.step*2.004f;
                if(v.phase>6.283185307f)v.phase-=6.283185307f;
                if(v.octave>6.283185307f)v.octave-=6.283185307f;
                v.gain*=.9999665f;
                out[2*j]+=sample*v.left;out[2*j+1]+=sample*v.right;
            }
        }
        for(int i=0;i<2*frames;i++)out[i]/=sqrtf(1+4*out[i]*out[i]);
    }
};
}
void sound(int n){
    if(n>=0&&n<11)events.fetch_or(1u<<n,std::memory_order_relaxed);
}

#ifndef TIMEGARDEN_AUDIO_TEST
namespace {
Mix mix;
AAudioStream* stream=nullptr;
aaudio_data_callback_result_t onData(AAudioStream*,void*,void* buffer,int32_t frames){
    mix.render(static_cast<float*>(buffer),frames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
}
void stopAudio(){
    if(!stream)return;
    AAudioStream_requestStop(stream);
    AAudioStream_close(stream);
    stream=nullptr;
}
void startAudio(){
    stopAudio();mix=Mix{};events.store(0);
    AAudioStreamBuilder* builder=nullptr;
    auto status=AAudio_createStreamBuilder(&builder);
    if(status==AAUDIO_OK){
        AAudioStreamBuilder_setDirection(builder,AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setUsage(builder,AAUDIO_USAGE_GAME);
        AAudioStreamBuilder_setPerformanceMode(builder,AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setFormat(builder,AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setChannelCount(builder,2);
        AAudioStreamBuilder_setSampleRate(builder,rate);
        AAudioStreamBuilder_setDataCallback(builder,onData,nullptr);
        status=AAudioStreamBuilder_openStream(builder,&stream);
        AAudioStreamBuilder_delete(builder);
    }
    if(status==AAUDIO_OK)status=AAudioStream_requestStart(stream);
    __android_log_print(status==AAUDIO_OK?ANDROID_LOG_INFO:ANDROID_LOG_WARN,
        "TimeGardenAudio","AAudio %s",AAudio_convertResultToText(status));
    if(status!=AAUDIO_OK)stopAudio();
}
#endif
