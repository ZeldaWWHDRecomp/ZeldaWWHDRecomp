// SPDX-License-Identifier: MPL-2.0
#include "native_texture_refresh.h"
#include "runtime.h"
#include "guest_addr.h"
#include <array>
namespace native_texture_refresh {
namespace {
void (*original)(Cpu*, uint32_t) = nullptr;
std::array<Observer, 4> observers{};
unsigned count = 0;
bool hooked = false;
void hook(Cpu* c) {
    const uint32_t model = c->r[3];
    original(c, address());
    const Cpu returned = *c;
    for (unsigned i = 0; i < count; ++i) observers[i](c, model);
    *c = returned;
}
}  // namespace
uint32_t address() { return GC(0x027F50F8); }
void configure(void (*o)(Cpu*, uint32_t)) {
    if (!original) original = o;
}
bool add(Observer o) {
    if (!o) return false;
    for (unsigned i = 0; i < count; ++i)
        if (observers[i] == o) return true;
    if (count == observers.size()) return false;
    observers[count++] = o;
    return true;
}
bool available(const std::function<std::string(uint32_t)>& owner) { return hooked || owner(address()).empty(); }
bool install(const std::function<std::string(uint32_t)>& owner, const std::function<void(uint32_t, void (*)(Cpu*))>& replace) {
    if (hooked) return true;
    if (!original || !count || !owner(address()).empty()) return false;
    replace(address(), hook);
    hooked = true;
    return true;
}
bool installed() { return hooked; }
}  // namespace native_texture_refresh
