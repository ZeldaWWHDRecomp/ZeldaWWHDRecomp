// A stand-in for libxcb (the calls platform/steam_overlay.cpp makes), for steam_overlay_xcb_test: two X
// displays as Steam's Gaming Mode has them. ":0" is gamescope's first Xwayland server (Steam's), its root
// window carries gamescope's focus properties; ":1" is the game's own server, whose root has none. Any other
// display does not exist. The test sets the properties (fake_xcb_set) and can break the connections
// (fake_xcb_break) as a gamescope restart would. Same ABI as libxcb's xcb.h / xproto.h for these calls.
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace {
struct Screen { uint32_t root; };
struct Iterator { Screen* data; int rem; int index; };
struct Cookie { unsigned int sequence; };
struct AtomReply { uint8_t response_type, pad0; uint16_t sequence; uint32_t length; uint32_t atom; };
struct PropertyReply {
    uint8_t response_type, format; uint16_t sequence; uint32_t length, type, bytes_after, value_len; uint8_t pad0[12];
};
struct Setup { Screen screen; };  // libxcb keeps the setup inside the connection too
struct Connection { std::string display; Setup setup; bool broken = false; int generation; unsigned next = 1; std::map<unsigned, uint32_t> pending; };
std::mutex g_mu;
std::map<std::string, std::vector<uint32_t>> g_props;  // ":0"'s root window
int g_generation = 0;
int g_connects = 0;
std::vector<std::string> g_atoms;  // atom n = g_atoms[n - 1]; gamescope interns its atoms on both servers
uint32_t atom_of(const std::string& name) {
    for (size_t i = 0; i < g_atoms.size(); i++) if (g_atoms[i] == name) return uint32_t(i + 1);
    return 0;
}
}  // namespace

extern "C" {
// ---- the test's controls ----
// present = 0 removes the property; otherwise it is set to n 32-bit CARDINAL items (n may be 0)
void fake_xcb_set(const char* name, const uint32_t* v, int n, int present) {
    std::lock_guard lk(g_mu);
    if (!atom_of(name)) g_atoms.push_back(name);  // gamescope interns its atoms on start
    if (!present) { g_props.erase(name); return; }
    g_props[name].assign(v, v + n);
}
void fake_xcb_break() { std::lock_guard lk(g_mu); g_generation++; }
int fake_xcb_connects() { std::lock_guard lk(g_mu); return g_connects; }

// ---- libxcb ----
Connection* xcb_connect(const char* display, int* screen) {
    std::lock_guard lk(g_mu);
    if (screen) *screen = 0;
    if (!display || (std::strcmp(display, ":0") != 0 && std::strcmp(display, ":1") != 0)) {
        auto* c = new Connection{display ? display : "", {0}, true, g_generation};  // libxcb: an errored connection
        return c;
    }
    g_connects++;
    return new Connection{display, {std::strcmp(display, ":0") == 0 ? 0x100u : 0x200u}, false, g_generation};
}
int xcb_connection_has_error(Connection* c) { std::lock_guard lk(g_mu); return c->broken || c->generation != g_generation; }
void xcb_disconnect(Connection* c) { delete c; }
const Setup* xcb_get_setup(Connection* c) { return &c->setup; }
Iterator xcb_setup_roots_iterator(const Setup* s) { return {const_cast<Screen*>(&s->screen), 1, 0}; }
void xcb_screen_next(Iterator* it) { if (it->rem) { it->rem--; it->index++; } }
Cookie xcb_intern_atom(Connection* c, uint8_t only_if_exists, uint16_t len, const char* name) {
    std::lock_guard lk(g_mu);
    const std::string n(name, len);
    uint32_t a = atom_of(n);
    if (!a && !only_if_exists) { g_atoms.push_back(n); a = (uint32_t)g_atoms.size(); }
    const unsigned seq = c->next++;
    c->pending[seq] = a;
    return {seq};
}
AtomReply* xcb_intern_atom_reply(Connection* c, Cookie cookie, void** error) {
    if (error) *error = nullptr;
    std::lock_guard lk(g_mu);
    if (c->broken || c->generation != g_generation) return nullptr;
    auto* r = static_cast<AtomReply*>(std::calloc(1, sizeof(AtomReply)));
    r->atom = c->pending[cookie.sequence];
    c->pending.erase(cookie.sequence);
    return r;
}
Cookie xcb_get_property(Connection* c, uint8_t, uint32_t window, uint32_t property, uint32_t, uint32_t, uint32_t) {
    std::lock_guard lk(g_mu);
    const unsigned seq = c->next++;
    // the property's atom, or 0 when it is not read from ":0"'s root window
    c->pending[seq] = (c->display == ":0" && window == 0x100u) ? property : 0;
    return {seq};
}
PropertyReply* xcb_get_property_reply(Connection* c, Cookie cookie, void** error) {
    if (error) *error = nullptr;
    std::lock_guard lk(g_mu);
    if (c->broken || c->generation != g_generation) return nullptr;
    const uint32_t atom = c->pending[cookie.sequence];
    c->pending.erase(cookie.sequence);
    const std::vector<uint32_t>* v = nullptr;
    if (atom && atom <= g_atoms.size())
        if (auto it = g_props.find(g_atoms[atom - 1]); it != g_props.end()) v = &it->second;
    const size_t n = v ? v->size() : 0;
    auto* r = static_cast<PropertyReply*>(std::calloc(1, sizeof(PropertyReply) + n * 4));
    if (v) {
        r->type = 6;  // CARDINAL
        r->format = 32;
        r->value_len = (uint32_t)n;
        if (n) std::memcpy(r + 1, v->data(), n * 4);
    }  // else type None: no such property
    return r;
}
void* xcb_get_property_value(const PropertyReply* r) { return const_cast<PropertyReply*>(r) + 1; }
}
