// game_clips_source.h: a game_clips model's source is a GLB of named animations only.
#include "mods/game_clips_source.h"
#include <cassert>
#include <cstdio>
#include <cstring>

static std::vector<uint8_t> glb(const std::string& json) {
    std::string body = json;
    while (body.size() % 4) body.push_back(' ');
    std::vector<uint8_t> out(20 + body.size());
    auto put = [&](size_t o, uint32_t v) { std::memcpy(out.data() + o, &v, 4); };
    std::memcpy(out.data(), "glTF", 4); put(4, 2); put(8, uint32_t(out.size())); put(12, uint32_t(body.size())); put(16, 0x4E4F534A);
    std::memcpy(out.data() + 20, body.data(), body.size());
    return out;
}

int main() {
    std::string why;
    std::vector<std::string> names;
    assert(game_clips_source::check(glb(R"({"asset":{"version":"2.0"},"nodes":[{"name":"head"}],"animations":[{"name":"startle"},{"name":"hug"}]})"), why, &names));
    assert((names == std::vector<std::string>{"startle", "hug"}));
    assert(!game_clips_source::check(glb(R"({"animations":[{"name":"a"}],"meshes":[{}]})"), why) && why.find("only animations") != std::string::npos);
    assert(!game_clips_source::check(glb(R"({"animations":[{"name":"a"}],"images":[{}]})"), why));
    assert(!game_clips_source::check(glb(R"({"animations":[]})"), why) && why.find("1 to 64") != std::string::npos);
    assert(!game_clips_source::check(glb(R"({"animations":[{"name":"Big Wave"}]})"), why) && why.find("unique name") != std::string::npos);
    assert(!game_clips_source::check(glb(R"({"animations":[{"name":"a"},{"name":"a"}]})"), why));
    assert(!game_clips_source::check(std::vector<uint8_t>(32, 0), why) && why.find("GLB") != std::string::npos);
    std::puts("game clips source: ok");
    return 0;
}
