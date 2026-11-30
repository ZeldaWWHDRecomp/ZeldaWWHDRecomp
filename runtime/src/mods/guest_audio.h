// Bounded guest PCM queues. Only host-owned sample copies cross the service boundary.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

namespace guestmods::pcm {
constexpr uint32_t kStreams=32,kPerMod=4,kFrames=8192,kMaxSubmit=2048;
constexpr int32_t kInvalid=-1,kBusy=-2,kQuota=-3;
static_assert((kFrames&(kFrames-1))==0,"ring indices wrap at 2^32, so kFrames must be a power of two");
// Each stream is a single-producer/single-consumer ring. The service calls (producers) serialise on mutex_; the
// mixer never takes it, so a service call can no longer make the mixer skip a frame, and the mixer can no longer
// make a service call return kBusy. The mixer only reads `live`, `head` and the samples and only writes `tail`.
// A closed slot is reused only once no mix that might still read it is running (mix_seq_, see retire()).
class Store {
    struct Stream {
        std::string owner;                  // producer side (mutex_)
        uint32_t handle=0,channels=0;       // producer side (mutex_)
        uint64_t retired=0;                 // mix_seq_ when closed (mutex_)
        std::atomic<bool> live{false};      // published by open, cleared by close
        std::atomic<uint32_t> head{0};      // frames written (producer)
        std::atomic<uint32_t> tail{0};      // frames mixed (mixer; reset by open while not live)
        std::array<int16_t,kFrames*2> samples{};
    };
    std::array<Stream,kStreams> streams_{};
    std::mutex mutex_;
    std::atomic<uint64_t> mix_seq_{0};     // odd while mix() runs
    uint64_t epoch_=1;
    uint32_t next_=1;
    std::atomic<bool> active_{false};
    Stream* find(const std::string& owner,uint32_t handle) {
        if(!handle)return nullptr;
        for(auto& s:streams_)if(s.handle==handle&&s.owner==owner)return &s;
        return nullptr;
    }
    uint32_t queued(const Stream& s) const {return s.head.load(std::memory_order_relaxed)-s.tail.load(std::memory_order_acquire);}
    void retire(Stream& s) {
        // seq_cst store then load pairs with mix()'s seq_cst increment then load: either that mix sees live=false,
        // or this sees its odd sequence number and the slot waits until the mix has ended.
        s.live.store(false);s.retired=mix_seq_.load();s.handle=0;s.owner.clear();
    }
    bool reusable(const Stream& s) const {return !s.handle&&(!(s.retired&1)||mix_seq_.load()>s.retired);}
public:
    bool active() const {return active_.load(std::memory_order_relaxed);}
    uint64_t epoch() {std::lock_guard lock(mutex_);return epoch_;}
    int32_t open(const std::string& owner,uint32_t rate,uint32_t channels) {
        if(owner.empty()||rate!=48000||(channels!=1&&channels!=2))return kInvalid;
        std::unique_lock lock(mutex_,std::try_to_lock);if(!lock.owns_lock())return kBusy;
        uint32_t count=0;for(auto& s:streams_)count+=s.handle&&s.owner==owner;
        // Never recycle numeric handles: a restored guest cannot alias a later stream.
        if(count>=kPerMod||next_>0x7fffffff)return kQuota;
        bool closing=false;
        for(auto& s:streams_) {
            if(s.handle)continue;
            if(!reusable(s)){closing=true;continue;}
            s.owner=owner;s.handle=next_++;s.channels=channels;
            s.head.store(0,std::memory_order_relaxed);s.tail.store(0,std::memory_order_relaxed);
            s.live.store(true,std::memory_order_release);active_.store(true,std::memory_order_relaxed);return s.handle;
        }
        // A slot closed during the mix that is running now frees up within that mix (well under a millisecond).
        return closing?kBusy:kQuota;
    }
    int32_t available(const std::string& owner,uint32_t handle) {
        std::unique_lock lock(mutex_,std::try_to_lock);if(!lock.owns_lock())return kBusy;
        auto* s=find(owner,handle);return s?int32_t(kFrames-queued(*s)):kInvalid;
    }
    // Samples are native-endian on this internal interface; guest bridge decodes BE.
    int32_t submit(const std::string& owner,uint32_t handle,const int16_t* data,uint32_t frames,uint32_t channels) {
        if(frames>kMaxSubmit||(!data&&frames))return kInvalid;
        std::unique_lock lock(mutex_,std::try_to_lock);if(!lock.owns_lock())return kBusy;
        auto* s=find(owner,handle);if(!s||channels!=s->channels)return kInvalid;
        const uint32_t head=s->head.load(std::memory_order_relaxed);
        uint32_t n=std::min(frames,kFrames-queued(*s));
        for(uint32_t i=0;i<n;++i)for(uint32_t ch=0;ch<2;++ch)
            s->samples[((head+i)%kFrames)*2+ch]=data[i*channels+(channels==1?0:ch)];
        s->head.store(head+n,std::memory_order_release);return n;
    }
    int32_t close(const std::string& owner,uint32_t handle) {
        std::unique_lock lock(mutex_,std::try_to_lock);if(!lock.owns_lock())return kBusy;
        auto* s=find(owner,handle);if(!s)return kInvalid;retire(*s);return 0;
    }
    void drop(const std::string& owner) {
        std::lock_guard lock(mutex_);for(auto& s:streams_)if(s.handle&&s.owner==owner)retire(s);
    }
    void reset() {
        std::lock_guard lock(mutex_);for(auto& s:streams_)if(s.handle)retire(s);active_.store(false,std::memory_order_relaxed);++epoch_;
    }
    // Called by AX producer, not the device callback. No allocation, locking or waiting.
    // Missing input is silence; muted streams still drain without delayed playback.
    void mix(int16_t* stereo,uint32_t frames,bool muted=false,int channels=2) {
        if(!active())return;
        mix_seq_.fetch_add(1);  // odd: slots seen live below are not reused until the matching increment
        struct Take {Stream* s;uint32_t tail,count;};
        std::array<Take,kStreams> take;uint32_t n=0;
        for(auto& s:streams_)if(s.live.load()) {
            const uint32_t tail=s.tail.load(std::memory_order_relaxed);
            const uint32_t count=std::min(s.head.load(std::memory_order_acquire)-tail,frames);
            if(count)take[n++]={&s,tail,count};
        }
        if(!muted)for(uint32_t i=0;i<frames;++i) {
            int32_t left=stereo[i*channels],right=stereo[i*channels+1];
            for(uint32_t k=0;k<n;++k)if(i<take[k].count) {
                const auto* frame=&take[k].s->samples[((take[k].tail+i)%kFrames)*2];
                left+=frame[0];right+=frame[1];
            }
            stereo[i*channels]=int16_t(std::clamp(left,-32768,32767));
            stereo[i*channels+1]=int16_t(std::clamp(right,-32768,32767));
        }
        for(uint32_t k=0;k<n;++k)take[k].s->tail.store(take[k].tail+take[k].count,std::memory_order_release);
        mix_seq_.fetch_add(1,std::memory_order_release);
    }
};
inline Store& store(){static Store instance;return instance;}
}
