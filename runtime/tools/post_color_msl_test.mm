// Sharpening and colour saturation (#746): the Metal fragment function (gfx/post_color.h
// WWHD_POST_COLOR_MSL) compiles as gfx/display.mm compiles its presentation shader, and on a device draws
// what the C++ reference computes (a 4x4 picture: off, sharpened, vivid).
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include "gfx/post_color.h"

#include <cassert>
#include <cmath>
#include <cstdio>

static const char* kSource = R"(
#include <metal_stdlib>
using namespace metal;
struct VOut { float4 pos [[position]]; float2 uv; };
vertex VOut present_vs(uint vid [[vertex_id]]) {
    float2 p = float2((vid << 1) & 2, vid & 2);
    VOut o;
    o.uv = p * 0.5;
    o.pos = float4(p.x - 1.0, 1.0 - p.y, 0.0, 1.0);
    return o;
}
)" WWHD_POST_COLOR_MSL;

int main() {
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) {
            std::printf("no Metal device: skipped\n");
            return 0;
        }
        NSError* err = nil;
        id<MTLLibrary> lib = [device newLibraryWithSource:@(kSource) options:nil error:&err];
        if (!lib) {
            std::fprintf(stderr, "MSL: %s\n", err.localizedDescription.UTF8String);
            return 1;
        }
        MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = [lib newFunctionWithName:@"present_vs"];
        d.fragmentFunction = [lib newFunctionWithName:@"post_color_fs"];
        d.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA32Float;
        id<MTLRenderPipelineState> pipe = [device newRenderPipelineStateWithDescriptor:d error:&err];
        assert(pipe);
        // a 4x4 picture of varied colours
        const int W = 4, H = 4;
        float px[W * H * 4];
        for (int i = 0; i < W * H; i++) {
            px[i * 4 + 0] = 0.1f + 0.05f * i;
            px[i * 4 + 1] = (i % 3) * 0.3f + 0.1f;
            px[i * 4 + 2] = (i % 5) * 0.18f;
            px[i * 4 + 3] = 0.5f;
        }
        MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Float width:W height:H mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
        td.storageMode = MTLStorageModeShared;
        id<MTLTexture> src = [device newTextureWithDescriptor:td], dst = [device newTextureWithDescriptor:td];
        [src replaceRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0 withBytes:px bytesPerRow:W * 16];
        id<MTLCommandQueue> q = [device newCommandQueue];
        const float cases[3][2] = {{0.0f, 1.0f}, {0.5f, 1.0f}, {0.0f, post_color::kVivid}};
        for (const auto& k : cases) {
            id<MTLCommandBuffer> cb = [q commandBuffer];
            MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
            rp.colorAttachments[0].texture = dst;
            rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
            rp.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
            [e setRenderPipelineState:pipe];
            [e setFragmentTexture:src atIndex:0];
            [e setFragmentBytes:k length:sizeof k atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
            [e endEncoding];
            [cb commit];
            [cb waitUntilCompleted];
            float out[W * H * 4];
            [dst getBytes:out bytesPerRow:W * 16 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++) {
                    auto at = [&](int xx, int yy) {
                        xx = xx < 0 ? 0 : xx >= W ? W - 1 : xx;
                        yy = yy < 0 ? 0 : yy >= H ? H - 1 : yy;
                        const float* p = px + (yy * W + xx) * 4;
                        return post_color::RGB{p[0], p[1], p[2]};
                    };
                    post_color::RGB n[9];
                    for (int j = 0; j < 9; j++) n[j] = at(x + j % 3 - 1, y + j / 3 - 1);
                    post_color::RGB want = n[4];
                    if (k[0] > 0) want = post_color::sharpen(n, k[0]);
                    if (k[1] != 1.0f) want = post_color::vibrance(want, k[1]);
                    const float* got = out + (y * W + x) * 4;
                    assert(std::fabs(got[0] - want.r) < 1e-4f && std::fabs(got[1] - want.g) < 1e-4f && std::fabs(got[2] - want.b) < 1e-4f);
                    assert(got[3] == 0.5f);  // alpha as it was
                }
        }
        std::printf("MSL: post_color_fs compiles and matches the C++ reference (off, sharpen 50%%, vivid)\n");
    }
    return 0;
}
