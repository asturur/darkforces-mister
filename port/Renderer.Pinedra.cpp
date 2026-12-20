#ifdef TFE_PINEDRA_GPU
#include "PinedraGpu.h"
#include <arm_neon.h>
#endif
// The Force Engine classic renderer -> Pinedra SDL2 streaming texture.
#include <SDL.h>
#ifdef TFE_GPU_3D
#include "PinedraVideo.h"
#endif
#include <TFE_RenderBackend/renderBackend.h>
#include <TFE_Ui/ui.h>
#include <vector>
#include <cstring>

namespace {
SDL_Window* window;
SDL_Renderer* renderer;
SDL_Texture* screen;
VirtualDisplayInfo display;
DisplayInfo output;
u32 palette[256];
std::vector<u8> indices;
bool dirty;
bool vsync;

bool upload(SDL_Texture* texture, const u8* src, u32 lines)
{
    if (!dirty) return true;
    void* buffer;
    int pitch;
    if (SDL_LockTexture(texture, nullptr, &buffer, &pitch) < 0) return false;
    for (u32 y = 0; y < lines; ++y) {
        auto row = reinterpret_cast<u32*>(static_cast<u8*>(buffer) + y * pitch);
        // The little-endian Cortex-A9 can fetch four indices together.
        // NEON has no indexed gather for a 256-entry RGBA palette.
        u32 x = 0;
        for (; x + 4 <= display.width; x += 4, src += 4) {
            u32 packed;
            memcpy(&packed, src, sizeof(packed));
            row[x]     = palette[packed & 255];
            row[x + 1] = palette[(packed >> 8) & 255];
            row[x + 2] = palette[(packed >> 16) & 255];
            row[x + 3] = palette[packed >> 24];
        }
        for (; x < display.width; ++x) row[x] = palette[*src++];
    }
    SDL_UnlockTexture(texture);
    dirty = false;
    return true;
}

#ifdef TFE_PINEDRA_GPU
// Keep a separate texture for a HUD confined to the bottom half. Partial
// updates of the full texture trigger a costly copy in this driver.
SDL_Texture* halfScreen;
bool uploadedOverlay;
bool uploadedHalf;
bool uploadedEmpty;
bool sameOverlay(const u8* pixels, const u8* previous)
{
    uint8x16_t a = vdupq_n_u8(0), b = a;
    for (int i = 0; i < 640 * 400; i += 32) {
        a = vorrq_u8(a, veorq_u8(vld1q_u8(pixels+i), vld1q_u8(previous+i)));
        b = vorrq_u8(b, veorq_u8(vld1q_u8(pixels+i+16), vld1q_u8(previous+i+16)));
    }
    const auto bits = vreinterpretq_u64_u8(vorrq_u8(a,b));
    return !(vgetq_lane_u64(bits,0) | vgetq_lane_u64(bits,1));
}
bool emptyHalf(const u8* pixels, int first)
{
    uint8x16_t a = vdupq_n_u8(0), b = a;
    for (int i = first; i < first + 200 * 640; i += 32) {
        a = vorrq_u8(a, vld1q_u8(pixels + i));
        b = vorrq_u8(b, vld1q_u8(pixels + i + 16));
    }
    const auto bits = vreinterpretq_u64_u8(vorrq_u8(a, b));
    return !(vgetq_lane_u64(bits, 0) | vgetq_lane_u64(bits, 1));
}

SDL_Rect canvas()
{
    const int h = int(output.height);
    return {(int(output.width) - h*4/3)/2, 0, h*4/3, h};
}

bool drawOverlay()
{
    // Most frames now contain only GL geometry. Keep the CPU layer for
    // messages, automap, menu overlays and unsupported surfaces.
    if (!uploadedOverlay) dirty = true;
    bool half = dirty ? emptyHalf(indices.data(),0) : uploadedHalf;
    uploadedEmpty = dirty ? half && emptyHalf(indices.data(),640*200) : uploadedEmpty;
    if (uploadedEmpty) {
        uploadedOverlay = true;
        uploadedHalf = true;
        dirty = false;
        return true;
    }
    if (half && !halfScreen) {
        halfScreen = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, 640, 200);
        if (!halfScreen) return false;
        SDL_SetTextureScaleMode(halfScreen, SDL_ScaleModeNearest);
    }
    SDL_Texture* layer = half ? halfScreen : screen;
    SDL_Rect dst = canvas();
    if (half) { dst.h /= 2; dst.y = dst.h; }
    SDL_SetTextureBlendMode(layer, SDL_BLENDMODE_BLEND);
    const u32 saved = palette[0];
    palette[0] = 0;
    bool ok = upload(layer, indices.data() + (half ? 640*200 : 0), half ? 200 : 400);
    palette[0] = saved;
    uploadedOverlay = ok;
    uploadedHalf = half;
    return ok && SDL_RenderCopy(renderer, layer, nullptr, &dst) == 0;
}
#endif

bool draw()
{
#ifdef TFE_PINEDRA_GPU
    if (!screen) return false;
    if (PinedraGpu::render(renderer, palette)) {
        if (!drawOverlay()) return false;
        PinedraGpu::drawFlash(renderer);
        return true;
    }
    if (uploadedOverlay) dirty = true;
    uploadedOverlay = false;
    SDL_SetTextureBlendMode(screen, SDL_BLENDMODE_NONE);
#endif
    if (!screen || !upload(screen, indices.data(), display.height)) return false;
#ifdef TFE_GPU_3D
    const SDL_Rect dst = canvas();
    return SDL_RenderCopy(renderer, screen, nullptr, &dst) == 0;
#else
    return SDL_RenderCopy(renderer, screen, nullptr, nullptr) == 0;
#endif
}

SDL_Texture* handle(u32 id)
{
    static_assert(sizeof(SDL_Texture*) == sizeof(id), "MiSTer requires ARM32 texture handles");
    return reinterpret_cast<SDL_Texture*>(id);
}
}

#include "test-frame.inc"

namespace TFE_RenderBackend {
bool init(const WindowState& state)
{
    window = SDL_CreateWindow(state.name, 0, 0, state.width, state.height, 0);
    if (!window) { SDL_Log("Window: %s", SDL_GetError()); return false; }
    vsync = state.flags & WINFLAG_VSYNC;
    const bool dummy = !strcmp(SDL_GetCurrentVideoDriver(), "dummy");
    renderer = SDL_CreateRenderer(window, -1, dummy ? SDL_RENDERER_SOFTWARE :
        SDL_RENDERER_ACCELERATED | (vsync ? SDL_RENDERER_PRESENTVSYNC : 0));
    if (!renderer) { SDL_Log("Renderer: %s", SDL_GetError()); SDL_DestroyWindow(window); return false; }
    output = {state.width, state.height, state.refreshRate};
    SDL_RendererInfo info = {};
    SDL_GetRendererInfo(renderer, &info);
    SDL_Log("Pinedra SDL2: %s %ux%u", info.name, output.width, output.height);
    if (dummy && SDL_getenv("TFE_SMOKE_TEST") && !checkClassicFrame()) {
        SDL_Log("Classic framebuffer test failed: %s", SDL_GetError());
        return false;
    }
#ifdef TFE_GPU_3D
    PinedraVideo::init(renderer);
#endif
    // The frontend positions its controls on a 1280-wide canvas.
    return TFE_Ui::init(window, renderer, state.width * 100 / 1280);
}

void destroy()
{
    TFE_Ui::shutdown();
#ifdef TFE_GPU_3D
    PinedraVideo::shutdown();
#endif
#ifdef TFE_PINEDRA_GPU
    PinedraGpu::reset();
    if (halfScreen) SDL_DestroyTexture(halfScreen);
    halfScreen = nullptr;
    uploadedOverlay = false;
#endif
    if (screen) SDL_DestroyTexture(screen);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
}

bool createVirtualDisplay(const VirtualDisplayInfo& next)
{
    if (next.flags & VDISP_RENDER_TARGET || !next.width || !next.height) return false;
    SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
        SDL_TEXTUREACCESS_STREAMING, next.width, next.height);
    if (!texture) { SDL_Log("Framebuffer: %s", SDL_GetError()); return false; }
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest);
#ifdef TFE_PINEDRA_GPU
    PinedraGpu::reset();
    if (halfScreen) SDL_DestroyTexture(halfScreen);
    halfScreen = nullptr;
    uploadedOverlay = false;
#endif
    if (screen) SDL_DestroyTexture(screen);
    screen = texture;
    display = next;
    indices.assign(next.width * next.height, 0);
    dirty = true;
    return true;
}

void updateVirtualDisplay(const void* data, size_t size)
{
    if (!screen || !data || size != indices.size()) return;
#ifdef TFE_PINEDRA_GPU
    if (uploadedOverlay && !dirty && size == 640*400) {
        const auto* pixels = static_cast<const u8*>(data);
        // The normal GL path only needs to know whether any overlay pixels
        // appeared. Avoid a full byte comparison with the previous frame.
        if (uploadedEmpty ? (emptyHalf(pixels,0) && emptyHalf(pixels,640*200))
                          : sameOverlay(pixels,indices.data())) return;
    }
#endif
    memcpy(indices.data(), data, size);
    dirty = true;
}

void setPalette(const u32* colors)
{
    if (!colors) return;
#ifdef TFE_PINEDRA_GPU
    if (uploadedOverlay && !memcmp(palette, colors, sizeof(palette))) return;
#endif
    memcpy(palette, colors, sizeof(palette));
    dirty = true; // Fades can change the palette without a new frame.
}
const u32* getPalette() { return palette; }

void clearWindow()
{
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
}

void swap(bool blit)
{
#ifdef TFE_GPU_3D
    if (!blit || !PinedraGpu::drawingWorld())
#endif
        clearWindow();
    if (blit && screen && !draw()) SDL_Log("Frame: %s", SDL_GetError());
#ifdef TFE_GPU_3D
    if (blit && screen) PinedraVideo::drawReticle(renderer, output.width, output.height);
#endif
    TFE_Ui::render();
#ifdef TFE_GPU_3D
    PinedraVideo::applyMsaa(renderer);
#endif
    SDL_RenderPresent(renderer);
#ifdef TFE_GPU_3D
    int w = output.width, h = output.height;
    if (PinedraVideo::applyMode(window, renderer, w, h)) {
        output.width = w;
        output.height = h;
    }
#endif
}

void captureScreenToMemory(u32* pixels)
{
    if (SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ABGR8888, pixels, output.width * 4) < 0)
        memset(pixels, 0, output.width * output.height * 4);
}

void getDisplayInfo(DisplayInfo* info) { *info = output; }
s32 getDisplayCount() { return 1; }
s32 getDisplayIndex(s32, s32) { return 0; }
bool getDisplayMonitorInfo(s32 index, MonitorInfo* info)
{
    if (index) return false;
    SDL_DisplayMode mode = {};
    if (SDL_GetDesktopDisplayMode(0, &mode) != 0) return false;
    *info = {0, 0, mode.w, mode.h};
    return true;
}
void getCurrentMonitorInfo(MonitorInfo* info) { getDisplayMonitorInfo(0, info); }
f32 getDisplayRefreshRate() { return output.refreshRate; }
bool getVsyncEnabled() { return vsync; }
void enableVsync(bool value) { if (!SDL_RenderSetVSync(renderer, value)) vsync = value; }
bool isWindowMinimized() { return false; }
void resize(s32, s32) {}
void updateSettings() {}
bool getWidescreen() { return false; }
bool getFrameBufferAsync() { return false; }
bool getGPUColorConvert() { return false; }
u32 getVirtualDisplayWidth2D() { return display.widthUi; }
u32 getVirtualDisplayWidth3D() { return display.width3d; }
u32 getVirtualDisplayHeight() { return display.height; }
u32 getVirtualDisplayOffset2D() { return 0; }
u32 getVirtualDisplayOffset3D() { return 0; }
void* getVirtualDisplayGpuPtr() { return screen; }

TextureGpu* createTexture(u32 w, u32 h, const u32* pixels, MagFilter filter)
{
    auto* texture = new TextureGpu();
    if (texture->createWithData(w, h, pixels, filter)) return texture;
    delete texture;
    return nullptr;
}
TextureGpu* createTexture(u32 w, u32 h, TexFormat format)
{
    auto* texture = new TextureGpu();
    if (texture->create(w, h, format)) return texture;
    delete texture;
    return nullptr;
}
void freeTexture(TextureGpu* texture) { delete texture; }
void* getGpuPtr(const TextureGpu* texture) { return texture ? handle(texture->getHandle()) : nullptr; }
void getTextureDim(TextureGpu* texture, u32* w, u32* h)
{
    *w = texture->getWidth();
    *h = texture->getHeight();
}

// Desktop features outside the classic framebuffer path.
void bindVirtualDisplay() {}
void clearVirtualDisplay(f32*, bool) {}
void unbindRenderTarget() {}
}

TextureGpu::~TextureGpu() { if (m_gpuHandle) SDL_DestroyTexture(handle(m_gpuHandle)); }

bool TextureGpu::create(u32 w, u32 h, TexFormat format, bool, MagFilter filter)
{
    if (format != TEX_RGBA8) return false;
    auto* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!texture) return false;
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(texture, filter == MAG_FILTER_LINEAR ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    m_gpuHandle = reinterpret_cast<u32>(texture);
    m_width = w;
    m_height = h;
    return true;
}
bool TextureGpu::createWithData(u32 w, u32 h, const void* pixels, MagFilter filter)
{
    return create(w, h, TEX_RGBA8, false, filter) && update(pixels, w * h * 4);
}
bool TextureGpu::update(const void* pixels, size_t bytes, s32, s32)
{
    return bytes >= m_width * m_height * 4 &&
        SDL_UpdateTexture(handle(m_gpuHandle), nullptr, pixels, m_width * 4) == 0;
}
