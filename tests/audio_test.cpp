#define TIMEGARDEN_AUDIO_TEST
#include "../src/audio.cpp"
#include <cassert>
#include <cstdio>
int main(){
    Mix mix;
    float buf[2*256];
    double energy=0,stereo=0;
    float peak=0;
    for(int block=0;block<2000;block++){
        if(block<360 && block%24==0)sound((block/24)%11);
        if(block==420)for(int n=0;n<11;n++)sound(n);
        mix.render(buf,256);
        for(int i=0;i<512;i+=2){
            assert(std::isfinite(buf[i])&&std::isfinite(buf[i+1]));
            peak=std::max({peak,fabsf(buf[i]),fabsf(buf[i+1])});
            energy+=buf[i]*buf[i]+buf[i+1]*buf[i+1];
            stereo+=std::abs(buf[i]-buf[i+1]);
        }
    }
    assert(peak>.1f&&peak<=.5f&&energy>5&&stereo>10);
    assert(buf[0]==0&&buf[1]==0);
    std::printf("PASS stereo cues peak %.3f and silence after decay\n",peak);
}
