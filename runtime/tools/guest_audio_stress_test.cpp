// Guest PCM streams under contention: service calls from game-side threads must never make the mixer skip
// a frame. A producer streams a known ramp, a second thread keeps calling the other service calls (the lock the
// old mixer try-locked), and the mixer runs both at the AX frame pace (144 frames per 3 ms) and flat out. Every
// mixed frame must be the next ramp sample: a dropped or zero-filled frame fails the test.
#include "mods/guest_audio.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>
#include <vector>
using namespace guestmods::pcm;
namespace {
int16_t ramp(uint64_t k) {return int16_t(1+k%30000);}  // never zero, so silence is visible
void fail(const char* what,uint64_t at,int got,int want) {
    std::fprintf(stderr,"guest_audio_stress: %s at frame %llu (got %d, want %d)\n",what,(unsigned long long)at,got,want);
    std::exit(1);
}
// paced: sleep to the next 3 ms tick between mixes; otherwise mix as fast as the producer allows.
void run(Store& s,bool paced,uint64_t total,uint32_t block) {
    s.reset();
    const auto h=s.open("stress",48000,1);if(h<=0)fail("open",0,h,1);
    std::atomic<uint64_t> submitted{0};std::atomic<bool> done{false};
    std::thread producer([&]{
        int16_t buf[kMaxSubmit];uint64_t next=0;
        while(next<total&&!done.load()) {
            const int32_t room=s.available("stress",h);
            if(room==kBusy){std::this_thread::yield();continue;}
            if(room<0)fail("available",next,room,0);
            const uint32_t n=uint32_t(std::min<uint64_t>({uint64_t(room),kMaxSubmit,total-next}));
            if(!n){std::this_thread::yield();continue;}
            for(uint32_t i=0;i<n;++i)buf[i]=ramp(next+i);
            const int32_t took=s.submit("stress",h,buf,n,1);
            if(took==kBusy)continue;
            if(took<0||uint32_t(took)>n)fail("submit",next,took,int(n));
            next+=uint32_t(took);submitted.store(next,std::memory_order_release);
        }
    });
    // Another mod hammering the service: queries, its own short-lived streams, epoch reads.
    std::thread noise([&]{
        int16_t two[4]={0,0,0,0};
        while(!done.load()) {
            const auto o=s.open("noise",48000,2);
            if(o>0){s.submit("noise",o,two,0,2);s.available("noise",o);s.close("noise",o);}
            s.available("stress",h);(void)s.epoch();
        }
    });
    std::vector<int16_t> out(size_t(block)*2);uint64_t mixed=0;
    auto tick=std::chrono::steady_clock::now();
    while(mixed<total) {
        const uint32_t n=uint32_t(std::min<uint64_t>(block,total-mixed));
        // Only mix once the samples are queued, so any silence below is the mixer's fault, not an underrun.
        while(submitted.load(std::memory_order_acquire)<mixed+n)std::this_thread::yield();
        std::fill(out.begin(),out.end(),int16_t(0));
        s.mix(out.data(),n);
        for(uint32_t i=0;i<n;++i) {
            const int want=ramp(mixed+i);
            if(out[i*2]==0)fail("zero-filled frame",mixed+i,0,want);
            if(out[i*2]!=want||out[i*2+1]!=want)fail("wrong sample",mixed+i,out[i*2],want);
        }
        mixed+=n;
        if(paced){tick+=std::chrono::milliseconds(3);std::this_thread::sleep_until(tick);}
    }
    done.store(true);producer.join();noise.join();
    if(s.available("stress",h)!=int32_t(kFrames))fail("queue not drained",mixed,s.available("stress",h),kFrames);
    std::printf("guest_audio_stress: %s %llu frames in blocks of %u, no gaps\n",paced?"paced":"flat-out",(unsigned long long)total,block);
}
}
int main(int argc,char** argv) {
    auto storage=std::make_unique<Store>();
    const double seconds=argc>1?std::atof(argv[1]):3.0;  // paced run length
    run(*storage,true,uint64_t(seconds*48000/144)*144,144);
    run(*storage,false,20'000'000,144);
    run(*storage,false,5'000'000,37);
    return 0;
}
