// The Force Engine classic renderer -> Pinedra SDL2 streaming texture.
#include <SDL.h>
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

bool upload()
{
    if (!dirty) return true;
    void* buffer;
    int pitch;
    if (SDL_LockTexture(screen, nullptr, &buffer, &pitch) < 0) return false;
    const u8* src = indices.data();
    for (u32 y = 0; y < display.height; ++y) {
        auto row = reinterpret_cast<u32*>(static_cast<u8*>(buffer) + y * pitch);
        for (u32 x = 0; x < display.width; ++x) row[x] = palette[*src++];
    }
    SDL_UnlockTexture(screen);
    dirty = false;
    return true;
}

bool draw()
{
    return screen && upload() && SDL_RenderCopy(renderer, screen, nullptr, nullptr) == 0;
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
    // The frontend positions its controls on a 1280-wide canvas.
    return TFE_Ui::init(window, renderer, state.width * 100 / 1280);
}

void destroy()
{
    TFE_Ui::shutdown();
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
    memcpy(indices.data(), data, size);
    dirty = true;
}

void setPalette(const u32* colors)
{
    if (!colors) return;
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
    clearWindow();
    if (blit && screen && !draw()) SDL_Log("Frame: %s", SDL_GetError());
    TFE_Ui::render();
    SDL_RenderPresent(renderer);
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
void enableFullscreen(bool) {}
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
void queueScreenshot(const char*) {}
void startGifRecording(const char*, bool) {}
void stopGifRecording() {}
void setColorCorrection(bool, const ColorCorrection*, bool) {}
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

// These are referenced by the upstream GPU renderer, never selected on MiSTer.
namespace TFE_RenderBackend {
void drawIndexedTriangles(u32, u32, u32) {}
void drawLines(u32) {}
void bindGlobalVAO() {}
void bloomPostEnable(bool) {}
void bindRenderTarget(RenderTargetHandle) {}
void freeRenderTarget(RenderTargetHandle) {}
void copyBackbufferToRenderTarget(RenderTargetHandle) {}
void getRenderTargetDim(RenderTargetHandle, u32* w, u32* h) { *w = *h = 0; }
RenderTargetHandle createRenderTarget(u32, u32, bool) { return nullptr; }
const TextureGpu* getRenderTargetTexture(RenderTargetHandle) { return nullptr; }
const TextureGpu* getPaletteTexture() { return nullptr; }
TextureGpu* createTextureArray(u32, u32, u32, u32, u32) { return nullptr; }
}
void TextureGpu::bind(u32) const {}
void TextureGpu::setFilter(MagFilter, MinFilter, bool) const {}
void TextureGpu::clearSlots(u32, u32) {}
void TextureGpu::clear(u32) {}
