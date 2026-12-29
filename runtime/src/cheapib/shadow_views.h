// cheapib, the HD shadow prepass's camera on replayed in-betweens (cheapib_shadow.cpp, #745): which shadow layers a
// replayed in-between paints pass 2 again for. Per layer the view its prepass uniforms hold (noted after every painted
// pass 2, the logic pass's and the port's own) and the logic step of that paint. A replayed in-between redoes a layer
// painted in its step whose view differs from the one the pass now draws with; layers not painted in the step (their
// lists are not the ones replayed) and layers whose view is unchanged are left as they are. Pure bookkeeping (no guest
// memory): shadow_views_test.cpp.
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace cheapib::shadow {

constexpr uint32_t kViewWords = 12;  // hdLayerMatrix_c: a 3x4 view matrix (0x30 bytes)
using View = std::array<uint32_t, kViewWords>;

// drawShadowPass's view: the layer's own matrix (hdLayerBase_c +0x84) when both flag bits 0xC0 are set, else the one
// mpViewMatrix (+0x48) points to, else sLayerShadowDefaultView
constexpr uint32_t kViewPtr = 0x48, kFlags = 0x50, kOwnView = 0x84;
inline uint32_t layer_view(uint32_t layer, uint32_t flags, uint32_t view_ptr, uint32_t default_view) {
    if ((flags & 0xC0) == 0xC0) return layer + kOwnView;
    return view_ptr ? view_ptr : default_view;
}

struct Layer {
    uint32_t layer = 0;
    uint64_t step = ~0ull;  // the logic step of the paint that filled the prepass uniforms
    View view{};            // the view they hold
};

class Views {
public:
    static constexpr size_t kMaxLayers = 8;  // (TV and GamePad: 2; a full table is reset, never grows)
    // a painted pass 2 of LAYER in STEP with VIEW
    void note(uint32_t layer, uint64_t step, const View& view) {
        Layer* l = find(layer);
        if (!l) {
            if (layers_.size() >= kMaxLayers) layers_.clear();
            layers_.push_back({});
            l = &layers_.back();
            l->layer = layer;
        }
        l->step = step;
        l->view = view;
        noted++;
    }
    // a replayed in-between of STEP: the layers to paint pass 2 again for; VIEW_OF(layer) gives the view it draws with
    template <class F>
    std::vector<uint32_t> plan(uint64_t step, F&& view_of) {
        std::vector<uint32_t> out;
        passes++;
        for (const Layer& l : layers_) {
            if (l.step != step) { stale++; continue; }
            const View now = view_of(l.layer);
            if (now == l.view) { same++; continue; }
            out.push_back(l.layer);
        }
        return out;
    }
    const Layer* get(uint32_t layer) const {
        for (const Layer& l : layers_)
            if (l.layer == layer) return &l;
        return nullptr;
    }
    size_t size() const { return layers_.size(); }
    void reset_counters() { noted = passes = same = stale = 0; }
    uint64_t noted = 0, passes = 0, same = 0, stale = 0;

private:
    Layer* find(uint32_t layer) {
        for (Layer& l : layers_)
            if (l.layer == layer) return &l;
        return nullptr;
    }
    std::vector<Layer> layers_;
};

}  // namespace cheapib::shadow
