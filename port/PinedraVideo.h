#pragma once
#include <stdint.h>
#include <algorithm>

struct SDL_Renderer;
struct SDL_Window;

namespace PinedraVideo {
// Original level colormaps leave the emissive range untouched. The glow
// pass can use the unsplit polygon and one texture for every light level.
// Keep the original per-band pass for custom maps that relight those colors.
inline bool fixedGlow(const uint8_t* map) {
    if (!map) return false;
    for (int row=0; row<32; ++row)
        for (int i=1; i<32; ++i)
            if (map[256*row+i]!=i) return false;
    return true;
}

// Bilinear taps can extend one texel beyond the right and bottom edges.
inline void padEdges(uint8_t* pixels, int w, int h, int stride, int rows) {
    if (w<stride)
        for (int y=0;y<h;++y) pixels[y*stride+w]=pixels[y*stride+w-1];
    if (h<rows) std::copy_n(pixels+(h-1)*stride,stride,pixels+h*stride);
}

// Shrink strokes by half a source pixel per edge without resizing the
// reticle. Work inside one atlas cell and keep single-pixel details visible.
constexpr int reticleTile = 32;
inline void thinReticle(const uint8_t* src, int size, uint32_t* dst) {
    constexpr int n = reticleTile, side = 2*n;
    uint8_t mask[side*side];
    for (int y=0;y<side;++y) for (int x=0;x<side;++x) {
        const int i=x/2, j=y/2;
        const int dx=(x&1) ? 1 : -1, dy=(y&1) ? 1 : -1;
        const auto alpha=[&](int a, int b) {
            return a<0 || a>=n || b<0 || b>=n ? 0 : int(src[b*n+a]);
        };
        const int a=alpha(i,j);
        const int inset=std::min(alpha(i+dx,j),alpha(i,j+dy));
        const bool hairline=(!alpha(i-1,j) && !alpha(i+1,j)) || (!alpha(i,j-1) && !alpha(i,j+1));
        mask[y*side+x]=std::min(a,std::max(inset,hairline ? a*3/4 : 0));
    }
    // Exact area coverage on a common integer grid. This keeps both arms
    // symmetric even when the reticle is smaller than the source cell.
    unsigned peak=0;
    for (int y=0;y<size;++y) for (int x=0;x<size;++x) {
        const int l=x*side, r=l+side, t=y*side, b=t+side;
        int sum=0;
        for (int j=t/size;j*size<b;++j) {
            const int h=std::min(b,(j+1)*size)-std::max(t,j*size);
            for (int i=l/size;i*size<r;++i) {
                const int w=std::min(r,(i+1)*size)-std::max(l,i*size);
                sum+=mask[j*side+i]*w*h;
            }
        }
        const unsigned a=(sum+side*side/2)/(side*side);
        peak=std::max(peak,a);
        dst[y*size+x]=0xffffffu | (a<<24);
    }
    // A subpixel stroke can miss every pixel centre. Keep its brightest
    // sample visible before applying the user's opacity in drawReticle().
    if (peak && peak<192) for (int i=0;i<size*size;++i) {
        const unsigned a=(dst[i]>>24)*192/peak;
        dst[i]=0xffffffu | (a<<24);
    }
}

struct Mode { int width, height; const char* label; };
constexpr Mode modes[] = {
    {640,480,"640 x 480"}, {720,540,"720 x 540"}, {800,600,"800 x 600"}, {960,720,"960 x 720"},
    {640,360,"640 x 360"}, {960,540,"960 x 540"}, {1280,720,"1280 x 720"}
};
constexpr int wideStart = 4;
constexpr int modeCount = sizeof(modes)/sizeof(modes[0]);
constexpr int defaultMode = 2;
constexpr int checkedMode(int mode) { return mode >= 0 && mode < modeCount ? mode : defaultMode; }
// Match height where possible, otherwise use the nearest supported mode.
constexpr int alternateMode(int mode) {
    constexpr int other[] = {4,5,5,6,0,1,3};
    return other[checkedMode(mode)];
}
constexpr int canvasWidth(int height) { return height * 4 / 3; }
constexpr int margin(int width, int height) { return (width - canvasWidth(height)) / 2; }
constexpr float projectionScale(int width, int height) { return float(canvasWidth(height)) / width; }
// Choose only whole copies of the original 320x200 canvas.
constexpr int maxHudScale(int w, int h) {
    return w >= 960 && h >= 600 ? 3 : w >= 640 && h >= 400 ? 2 : 1;
}
constexpr int hudScale(int request, int w, int h) {
    return request < 1 ? 1 : request > maxHudScale(w,h) ? maxHudScale(w,h) : request;
}
void hudSettings();
void settings();
void init(SDL_Renderer* renderer);
void shutdown();
void applyMsaa(SDL_Renderer* renderer);
void drawReticle(SDL_Renderer* renderer, int width, int height);
bool applyMode(SDL_Window* window, SDL_Renderer* renderer, int& w, int& h);
}
