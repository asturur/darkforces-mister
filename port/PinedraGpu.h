#pragma once
#include <stdint.h>

struct SDL_Renderer;
struct TextureData;
struct WaxCell;
struct RSector;

namespace TFE_Jedi {
struct vec2_float;
struct vec3_float;
struct DrawRect;
struct ScreenImage;
struct SectorCached;
struct EdgePairFloat;
struct RWallSegmentFloat;
}

namespace PinedraGpu {
#ifdef TFE_GPU_3D
bool drawingWorld();
void invalidateLightGeometry(bool boundsChanged);
void registerLightAsset(const void* asset, const char* name);
void releaseLightAsset(const void* asset);
bool drawWorld3D(RSector* sector);
#endif
void begin(uint8_t* frame, int width, int height);
void reset();
bool setFlash(int health, int shield, int pickup);
bool setFade(int brightness);
void drawFlash(SDL_Renderer* renderer);
bool glyph(const TextureData* texture, const TFE_Jedi::DrawRect* clip, int x, int y,
           int sx, int sy, const uint8_t* display);
bool render(SDL_Renderer* renderer, const uint32_t* palette);
bool weapon(const TextureData* texture, const TFE_Jedi::DrawRect* clip, int x, int y,
            int sx, int sy, const uint8_t* light, const uint8_t* display);
bool hud(const TFE_Jedi::ScreenImage* image, const TFE_Jedi::DrawRect* clip,
         int x, int y, int sx, int sy, const uint8_t* display);
#ifdef TFE_GPU_PROBE
bool model(const TFE_Jedi::vec3_float* pos, int count, int left, int right, int top, int bottom,
           const TextureData* texture, const TFE_Jedi::vec2_float* uv, const float* intensity, uint8_t color);
bool modelColumn(int x, int top, int height, const TextureData* texture, float u, float v,
                 float du, float dv, bool shaded, float light, float step, uint8_t color);
bool modelPlane(const TextureData* texture, const uint8_t* light, int x0, int x1, int y,
                bool masked, int64_t u, int64_t v, int64_t du, int64_t dv);
bool sky(const TextureData* texture, int x, int top, int length, float u, int64_t v, int64_t dv, const void* sector);
bool sprite(const uint8_t* base, const WaxCell* cell, const uint8_t* light,
            int x0, int x1, int y0, int y1, float z, float u, float du, float dv, bool flip, bool& visible);
bool wall(const TextureData* texture, const uint8_t* light, int x, int top,
          int length, float u, int64_t v, int64_t dv, const void* surface, float z, bool masked = false);
enum class Part { Solid, Upper, Lower };
struct Line {
    float start, slope;
    float at(float x) const { return start + x*slope; }
};
bool panel(const TFE_Jedi::RWallSegmentFloat* segment, const TextureData* texture,
           Part part, Line ceiling, Line floor, Line portal, float numerator, bool paired = false);
bool plane(const TextureData* texture, const TFE_Jedi::SectorCached* sector,
           const TFE_Jedi::EdgePairFloat* edges, int count, bool floor);
#endif
}
