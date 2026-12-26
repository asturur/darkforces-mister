#pragma once
// Private implementation shared by the two mutually exclusive GPU builds.
// Include in exactly one renderer translation unit.
#include "PinedraGpu.h"
#ifdef TFE_GPU_3D
#include "PinedraVideo.h"
#endif
#include <SDL.h>
#include <SDL_opengl.h>
#if __has_include(<pinedra.h>)
#include <pinedra.h>
#else
// Collection's pinedra_gl.h replaces the GL header and conflicts with SDL's
// GL types. Only the screen-space vertex extension is needed here.
constexpr GLenum GL_WINDOW_VERTICES_PND = 0x1D105;
extern "C" void glWindowOriginPND(GLenum origin);
#endif
#include <TFE_Jedi/Level/rtexture.h>
#include <TFE_Settings/settings.h>
#include <algorithm>
#include <array>
#include <arm_neon.h>
#include <TFE_Jedi/Renderer/RClassic_Float/rlightingFloat.h>
#include <TFE_RenderShared/packIndexedCell.h>
#include <TFE_Jedi/Renderer/screenDraw.h>
#include <vector>
#include <cstring>

namespace PinedraGpu {
namespace {
enum class Layout { World, Weapon, Hud, Sign, Sky, Glyph, Hologram };

int padded(int n) {
    int p = 1;
    while (p < n) p *= 2;
    return p;
}

struct Material {
    const uint8_t* image;
    const uint8_t* light;
    int w, h;
    const WaxCell* cell = nullptr;
    bool masked = false;
    Layout layout = Layout::World;
#ifdef TFE_GPU_3D
    bool emissive = false;
    bool reflectance = false;
    const uint8_t* farLight = nullptr; // drawing state only
#endif
    bool sameTexture(const Material& b) const {
        return image == b.image && light == b.light && w == b.w && h == b.h &&
#ifdef TFE_GPU_3D
               emissive == b.emissive && reflectance == b.reflectance &&
#endif
               cell == b.cell && masked == b.masked && layout == b.layout;
    }
    bool operator==(const Material& b) const {
#ifdef TFE_GPU_3D
        return sameTexture(b) && farLight==b.farLight;
#else
        return sameTexture(b);
#endif
    }
};
struct Vertex {
    float x, y, z, rhw;
    uint32_t color;
    float s, t;
    Vertex(float x, float y, float s, float t)
        : x(x), y(y), z(0.5f), rhw(1), color(0xffffffff), s(s), t(t) {}
};
#ifndef TFE_GPU_3D
float scaleX = 1, scaleY = 1;
#endif
struct Batch {
    Material material;
    std::vector<Vertex> vertices;
    std::vector<GLushort> indices;
};
struct Texture {
    Material material;
    GLuint id;
    unsigned paletteVersion;
    std::vector<uint8_t> snapshot;
    int size;
    unsigned lastUse;
};
unsigned batchCount, quadCount, currentBatch;
std::vector<Batch> batches;
std::vector<Texture> textures;
unsigned paletteVersion;
PFNGLCOLORTABLEEXTPROC colorTable;
uint32_t lastPalette[256];
int texels, sprites, spriteUploads;
#ifndef TFE_GPU_3D
int walls, flats, panels, skyColumns;
unsigned modelStrips;
#endif
bool active;
const uint8_t* worldFrame;
int screenQuads;
unsigned modelFaces;
bool cpuModel;

bool supported(const TextureData* t) {
    return t && t->image && t->width && t->height && t->width <= 1024 && t->height <= 1024 &&
           !(t->width & (t->width-1)) && !(t->height & (t->height-1));
}

void clearCache() {
    for (auto& t : textures) glDeleteTextures(1, &t.id);
    textures.clear();
    texels = spriteUploads = 0;
}

// The SDK expands indexed textures on the driver thread. A change in the
// game's palette should not force another WAX decode or bitmap conversion.
void setTable(const Material& m, const uint32_t* palette) {
    uint32_t colors[256];
    for (int i = 0; i < 256; ++i) colors[i] = palette[m.light ? m.light[i] : i];
#ifdef TFE_GPU_3D
    // TFE's indexed getMaterialColor() makes palette entries 1..31 glow.
    // Black fragments still write depth and occlude more distant lights.
    // The entire hologram is emissive, including colours outside 1..31.
    if (m.reflectance) std::fill(colors, colors+32, 0xff000000);
    if (m.emissive && m.layout != Layout::Hologram) {
        colors[0] = 0xff000000;
        std::fill(colors + 32, colors + 256, 0xff000000);
    }
#endif
    if (m.masked) colors[0] = 0;
    colorTable(GL_TEXTURE_2D,GL_RGBA,256,GL_RGBA,GL_UNSIGNED_BYTE,colors);
}

#ifdef TFE_GPU_3D
GLint worldMin = GL_NEAREST, worldMag = GL_NEAREST;

bool filterWorld(const Material& m) {
    // Keep alpha-tested edges, screen art and the 256x1 model colour lookup exact.
    return (m.layout == Layout::World || m.layout == Layout::Sky) &&
           !m.masked && !m.cell && m.w > 1 && m.h > 1;
}

bool filterWeapon, filterHud;

bool filterOverlay(Layout layout) {
    return (layout==Layout::Weapon && filterWeapon) || (layout==Layout::Hud && filterHud);
}

void applyFilters(const Material& m) {
    const bool world=filterWorld(m);
    const GLint overlay=filterOverlay(m.layout) ? GL_LINEAR : GL_NEAREST;
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,world ? worldMin : overlay);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,world ? worldMag : overlay);
}

void updateFilters(const TFE_Settings_Graphics& g) {
    const GLint mag = g.useBilinear ? GL_LINEAR : GL_NEAREST;
    const GLint min = g.useMipmapping ? (g.useBilinear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST) : mag;
    const bool worldChanged = worldMin!=min || worldMag!=mag;
    const bool weaponChanged = filterWeapon!=g.weaponBilinear;
    const bool hudChanged = filterHud!=g.hudBilinear;
    if (!worldChanged && !weaponChanged && !hudChanged) return;
    worldMin = min;
    worldMag = mag;
    filterWeapon = g.weaponBilinear;
    filterHud = g.hudBilinear;
    // Update resident images too, including a paused weapon and its light pass.
    for (const auto& t : textures) {
        if (!(worldChanged && filterWorld(t.material)) &&
            !(weaponChanged && t.material.layout==Layout::Weapon) &&
            !(hudChanged && t.material.layout==Layout::Hud)) continue;
        glBindTexture(GL_TEXTURE_2D, t.id);
        applyFilters(t.material);
    }
}
#endif

// Light animations revisit the same small set of texture/colormap pairs.
// A hint is never authoritative: erasing a texture can move the others.
unsigned textureClock;
unsigned textureHints[1024];
unsigned& textureHint(const Material& m) {
    uintptr_t key = (uintptr_t(m.image)>>2) ^ (uintptr_t(m.cell)>>2) ^ (uintptr_t(m.light)>>8);
#ifdef TFE_GPU_3D
    if (m.emissive) key ^= 0x251;
    if (m.reflectance) key ^= 0x135;
#endif
    return textureHints[((key*2654435761u) >> 22) & 1023];
}

void evictTexture(Texture& t) {
    glDeleteTextures(1,&t.id);
    texels-=t.size;
    if (&t!=&textures.back()) std::swap(t,textures.back());
    textures.pop_back();
}

void bindMaterial(const Material& m, const uint32_t* palette) {
    const bool screen = m.layout == Layout::Weapon || m.layout == Layout::Hud || m.layout == Layout::Glyph;
    const bool hud = m.layout == Layout::Hud;
    const int w = screen ? padded(m.w) : m.w;
    const int h = screen ? padded(m.h) : m.h;
    const int n = w*h;
    ++textureClock;
    unsigned& hint = textureHint(m);
    if (hint>=textures.size() || !textures[hint].material.sameTexture(m)) {
        hint=0;
        while (hint<textures.size() && !textures[hint].material.sameTexture(m)) ++hint;
    }
    if (hint<textures.size()) {
        auto& t=textures[hint];
        // The HUD is composed into two persistent, mutable indexed buffers.
        if (!hud || !memcmp(t.snapshot.data(), m.image, m.w*m.h)) {
            t.lastUse=textureClock;
            glBindTexture(GL_TEXTURE_2D,t.id);
            if (t.paletteVersion != paletteVersion) {
                setTable(m,palette);
                t.paletteVersion = paletteVersion;
            }
            return;
        }
        evictTexture(t);
    }
    // Keep hot light levels resident when a new one crosses the old budget.
    // Unsigned ages also work across a clock wrap.
    while (texels+n>4194304 && !textures.empty()) {
        auto oldest=std::max_element(textures.begin(),textures.end(),[](const Texture& a,const Texture& b) {
            return textureClock-a.lastUse < textureClock-b.lastUse;
        });
        evictTexture(*oldest);
    }
    const auto* pixels = m.image;
    if (m.cell || screen) {
        static std::vector<uint8_t> indices;
        indices.assign(n, 0);
        if (m.cell) {
            TFE_Jedi::packIndexedCell(m.image, m.cell, indices.data(), m.w);
            ++spriteUploads;
        } else {
            for (int y = 0; y < m.h; ++y) {
                for (int x = 0; x < m.w; ++x) {
                    // Dark Forces BM textures are columns stored bottom up.
                    int offset = hud ? y*m.w+x : x*m.h+(m.h-1-y);
                    indices[y*w+x] = pixels[offset];
                }
            }
#ifdef TFE_GPU_3D
            // Clamp the visible bitmap, not the power-of-two padding. Prepare
            // the border even on nearest uploads so toggling needs no reload.
            if (hud || m.layout==Layout::Weapon)
                PinedraVideo::padEdges(indices.data(),m.w,m.h,w,h);
#endif
        }
        pixels = indices.data();
    }
    const bool rows = screen || m.cell;
    GLuint id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
#ifdef TFE_GPU_3D
    applyFilters(m);
#else
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
#endif
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, rows ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, rows ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    setTable(m,palette);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_COLOR_INDEX8_EXT, rows ? w : h, rows ? h : w,
                 0, GL_COLOR_INDEX, GL_UNSIGNED_BYTE, pixels);
    hint=textures.size();
    textures.push_back({m, id, paletteVersion, {}, n, textureClock});
    if (hud) textures.back().snapshot.assign(m.image,m.image + m.w*m.h);
    texels += n;
}

// Yamagi GL1 also batches indexed triangle fans. Keep interleaved vertices
// for Pinedra and split a material before the 16-bit indices wrap.
Batch& batchFor(const Material& m, unsigned count, std::vector<Batch>& list = batches,
                unsigned& used = batchCount, unsigned& current = currentBatch) {
    auto fits = [&](const Batch& b) {
        return b.material == m && b.vertices.size() + count <= 65536;
    };
    if (used && fits(list[current])) return list[current];
    current = 0;
    while (current < used && !fits(list[current])) ++current;
    if (current == used) {
        if (used == list.size()) list.emplace_back();
        auto& batch = list[used++];
        batch.material = m;
        batch.vertices.clear();
        batch.indices.clear();
    }
    return list[current];
}

// Depth order for the 2D layer and the legacy column renderer.
float orderDepth() {
    return 1.0f - (quadCount + modelFaces)*(1.0f/1048576.0f);
}

void quad(const Material& m, Vertex a, Vertex b, Vertex c, Vertex d) {
    auto& batch = batchFor(m,4);
    ++quadCount;
    a.z = b.z = c.z = d.z = orderDepth();
#ifndef TFE_GPU_3D
    a.x = d.x = a.x * scaleX;
    b.x = c.x = b.x * scaleX;
    a.y *= scaleY; b.y *= scaleY;
    c.y *= scaleY; d.y *= scaleY;
#endif
    unsigned base = batch.vertices.size();
    batch.vertices.insert(batch.vertices.end(), {a,b,c,d});
    batch.indices.insert(batch.indices.end(), {GLushort(base),GLushort(base+1),GLushort(base+2),
                                               GLushort(base),GLushort(base+2),GLushort(base+3)});
}

// World geometry and overlays share the indexed texture cache.
void submit(const Batch& b, const uint32_t* palette, bool emissive = false, const Vertex* vertices = nullptr) {
    const Vertex& v = vertices ? vertices[0] : b.vertices.front();
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vertex), &v.color);
    glVertexPointer(4, GL_FLOAT, sizeof(Vertex), &v.x);
    glTexCoordPointer(2, GL_FLOAT, sizeof(Vertex), &v.s);
#ifdef TFE_GPU_3D
    Material material = b.material;
    material.emissive = emissive;
    const auto* farLight=material.farLight;
    bindMaterial(material,palette);
    if (farLight) {
        // Interpolate actual colormap rows. The palette's fullbright and
        // transparent entries match at both ends, including custom maps.
        glActiveTexture(GL_TEXTURE1);
        glClientActiveTexture(GL_TEXTURE1);
        glEnable(GL_TEXTURE_2D);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexCoordPointer(2,GL_FLOAT,sizeof(Vertex),&v.s);
        material.light=farLight;
        bindMaterial(material,palette);
    }
#else
    bindMaterial(b.material,palette);
#endif
    glDrawElements(GL_TRIANGLES, int(b.indices.size()), GL_UNSIGNED_SHORT, b.indices.data());
#ifdef TFE_GPU_3D
    if (farLight) {
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisable(GL_TEXTURE_2D);
        glClientActiveTexture(GL_TEXTURE0);
        glActiveTexture(GL_TEXTURE0);
    }
#endif
}

void flushRun();
bool pending;
SDL_Color flash;
}

// The original 6-bit palette uses (63 - level) / 64 of the scene and
// the rest of one primary. Blend once, preserving health > shield > pickup.
bool setFlash(int health, int shield, int pickup) {
    if (!active) return false;
    int level = health ? health : shield ? shield : pickup;
    flash = {};
    if (!level) return true;
    if (health) flash.r = 255;
    else if (shield) flash.g = 255;
    else flash.b = 255;
    flash.a = ((1 + (level & 63)) * 255 + 32) / 64;
    return true;
}

// A uniform 16.16 brightness fade can use the same overlay as a flash.
// The scene, bloom and HUD all dim together, with one rounding to 8 bits.
bool setFade(int brightness) {
    if (!active) return false;
    const int level = std::max(0, std::min(65536, brightness));
    flash = {0, 0, 0, Uint8(255 - ((level * 255 + 32768) >> 16))};
    return true;
}

void drawFlash(SDL_Renderer* renderer) {
    if (!flash.a) return;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, flash.r, flash.g, flash.b, flash.a);
    SDL_RenderFillRect(renderer, nullptr);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
}

#ifdef TFE_GPU_3D
namespace { void releaseBloom(); }
#endif
void reset() {
#ifdef TFE_GPU_3D
    releaseBloom();
#endif
    flash = {};
    active = false;
    modelFaces = 0;
    pending = false;
    batchCount = quadCount = 0;
    clearCache();
}

void begin(uint8_t* frame, int width, int height) {
    bool enable = width == 640 && height == 400 && SDL_GL_GetCurrentContext() &&
                  TFE_Settings::getGraphicsSettings()->pinedraGpu;
    if (enable && !colorTable) {
        colorTable = reinterpret_cast<PFNGLCOLORTABLEEXTPROC>(SDL_GL_GetProcAddress("glColorTableEXT"));
        if (!colorTable) {
            SDL_Log("Pinedra GPU requires glColorTableEXT, switching to Classic Float");
            TFE_Settings::getGraphicsSettings()->pinedraGpu = false;
            enable = false;
        }
    }
    if (active && !enable) reset();
    active = enable;
    flash = {};
    pending = false;
    batchCount = quadCount = 0;
    sprites = screenQuads = 0;
#ifndef TFE_GPU_3D
    walls = flats = panels = skyColumns = 0;
#endif
    modelFaces = 0;
#ifndef TFE_GPU_3D
    modelStrips = 0;
#endif
    cpuModel = false;
    worldFrame = frame;
    // Index zero in the remaining CPU layer lets the world show through.
    if (active) {
#ifndef TFE_GPU_3D
        int w, h;
        SDL_GL_GetDrawableSize(SDL_GL_GetCurrentWindow(), &w, &h);
        scaleX = float(w) / width;
        scaleY = float(h) / height;
#endif
        // This build's generic memset uses a byte loop on ARM.
        const auto zero = vdupq_n_u8(0);
        for (int i = 0; i < 640*400; i += 64) {
            vst1q_u8(frame+i,zero);
            vst1q_u8(frame+i+16,zero);
            vst1q_u8(frame+i+32,zero);
            vst1q_u8(frame+i+48,zero);
        }
        // Count actual world draws, excluding swaps of a previous frame
        // when the simulation has not advanced a tick.
        static const bool measure = SDL_getenv("PND_STATS") != nullptr;
        if (measure) {
            static uint64_t start = 0;
            static unsigned draws = 0;
            uint64_t now = SDL_GetPerformanceCounter();
            if (!start) start = now;
            else if (++draws == 120) {
                const double frequency = double(SDL_GetPerformanceFrequency());
                SDL_Log("GPU world: 120 fresh frames in %.2f ms at %.6f s", (now-start)*1000.0/frequency, now/frequency);
                start = now;
                draws = 0;
            }
        }
    }
}

// A bitmap becomes two clipped triangles. Pad the texture independently of
// the visible area so an animation can reuse it while bobbing off screen.
static bool bitmap(const Material& m, const TFE_Jedi::DrawRect* clip, int x, int y,
                   int sx, int sy, const uint8_t* display) {
    if (!active || cpuModel || display != worldFrame || !clip || !m.image || m.w < 1 || m.h < 1 ||
        m.w > 1024 || m.h > 1024 || sx <= 0 || sy <= 0) return false;
#ifdef TFE_GPU_3D
    if (m.layout == Layout::Hud || m.layout == Layout::Glyph) {
        // TFE passes positions in the doubled 640x400 virtual canvas.
        // Its status animation starts at native y=160 plus a one-row inset.
        const bool panel = m.layout == Layout::Hud;
        // A negative left edge denotes the right panel. Y is relative
        // to the bottom of the window, including the slide animation.
        const float l = panel ? (x < 320 ? 0 : -m.w) : x/2;
        const float t = panel ? y/2 - 161 - m.h : y/2;
        const float r = l + m.w, b = t + m.h;
        const float u = float(m.w)/padded(m.w), v = float(m.h)/padded(m.h);
        quad(m,{l,t,0,0},{r,t,u,0},{r,b,u,v},{l,b,0,v});
        ++screenQuads;
        return true;
    }
#endif
    // Fonts scale the full cell. Weapons and panels scale the distance
    // between the first and last texel centers.
    const int inset = m.layout == Layout::Glyph ? 0 : 1;
    const int width = inset + int((int64_t(m.w - inset)*sx)>>16);
    const int height = inset + int((int64_t(m.h - inset)*sy)>>16);
    float l = std::max(x,clip->x0), r = std::min(x+width,clip->x1+1);
    float t = std::max(y,clip->y0), b = std::min(y+height,clip->y1+1);
    if (r <= l || b <= t) return true;
    const float du = float(m.w)/(padded(m.w)*width), dv = float(m.h)/(padded(m.h)*height);
    flushRun();
    quad(m,{l,t,(l-x)*du,(t-y)*dv},{r,t,(r-x)*du,(t-y)*dv},
           {r,b,(r-x)*du,(b-y)*dv},{l,b,(l-x)*du,(b-y)*dv});
    ++screenQuads;
    return true;
}

bool glyph(const TextureData* t, const TFE_Jedi::DrawRect* clip, int x, int y,
           int sx, int sy, const uint8_t* display) {
    return active && t && bitmap({t->image,nullptr,t->width,t->height,nullptr,true,Layout::Glyph},
                                 clip,x,y,sx,sy,display);
}

bool weapon(const TextureData* t, const TFE_Jedi::DrawRect* clip, int x, int y,
            int sx, int sy, const uint8_t* light, const uint8_t* display) {
    return active && t && bitmap({t->image,light,t->width,t->height,nullptr,true,Layout::Weapon},
                                 clip,x,y,sx,sy,display);
}

bool hud(const TFE_Jedi::ScreenImage* image, const TFE_Jedi::DrawRect* clip,
         int x, int y, int sx, int sy, const uint8_t* display) {
    return active && bitmap({image->image,nullptr,image->width,image->height,nullptr,
                             image->trans != 0,Layout::Hud},clip,x,y,sx,sy,display);
}

}
