// Quit while frames are in flight (issue #849, gx2/render_gate.h): a game thread keeps sending frames (draws that
// use the render-pass cache, and fences it waits for) to a render thread that runs them under the execution lock,
// as gx2_core's does; quitting closes the gate and frees the cache under that lock. No command may use the freed
// cache, and the game's fence waits still end.
#include "gx2/render_gate.h"
#include <atomic>
#include <cassert>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>

namespace {
struct Cache { int passes = 0; };
Cache* cache = nullptr;  // the render-pass cache: freed at the shutdown (gfxvk::reset_pass_caches)
std::recursive_mutex exec;
std::mutex queue_mutex;
std::condition_variable queued, fenced;
std::deque<int> queue;  // 0: a draw, n > 0: fence n
int fence_done = 0, draws_after = 0;
bool stop = false;
void execute(int command) {  // gx2_core's execute_one
    if (!gx2::render_gate::runs(command > 0)) { ++draws_after; return; }
    if (command > 0) {
        std::lock_guard<std::mutex> lk(queue_mutex);
        fence_done = command;
        fenced.notify_all();
        return;
    }
    assert(cache && "a draw used the render-pass cache after the shutdown");
    ++cache->passes;
}
void render_thread() {
    for (;;) {
        std::deque<int> work;
        {
            std::unique_lock<std::mutex> lk(queue_mutex);
            queued.wait(lk, [] { return !queue.empty() || stop; });
            if (queue.empty()) return;
            work.swap(queue);
        }
        std::lock_guard<std::recursive_mutex> lk(exec);
        for (int command : work) execute(command);
    }
}
void send(int command) {
    std::lock_guard<std::mutex> lk(queue_mutex);
    queue.push_back(command);
    queued.notify_one();
}
}  // namespace

int main() {
    cache = new Cache;
    std::thread render(render_thread);
    int fences = 0, drawn = 0;
    std::atomic<bool> quit{false}, shut{false};
    std::thread game([&] {  // frames: 50 draws, then the swap's fence wait
        for (int frame = 0; frame < 400; ++frame) {
            for (int i = 0; i < 50; ++i) send(0);
            if (frame == 100) {  // the quit comes while this frame's draws are in flight (some may have run)
                quit = true;
                while (!shut) std::this_thread::yield();
            }
            send(++fences);
            std::unique_lock<std::mutex> lk(queue_mutex);
            const int id = fences;
            fenced.wait(lk, [&] { return fence_done >= id; });  // ends also after the shutdown
        }
    });
    while (!quit) std::this_thread::yield();
    {  // gx2::shutdown_vulkan_caches: under the execution lock
        std::lock_guard<std::recursive_mutex> lk(exec);
        gx2::render_gate::close();
        drawn = cache->passes;
        delete cache;
        cache = nullptr;
    }
    shut = true;
    game.join();
    {
        std::lock_guard<std::mutex> lk(queue_mutex);
        stop = true;
        queued.notify_one();
    }
    render.join();
    // every draw ran before the shutdown or was dropped after it; the 299 frames after it entirely dropped
    assert(gx2::render_gate::closed() && fence_done == 400 && drawn + draws_after == 400 * 50 && draws_after >= 299 * 50 && drawn >= 100 * 50);
    std::printf("render gate: %d draws dropped after the shutdown, every fence answered\n", draws_after);
    return 0;
}
