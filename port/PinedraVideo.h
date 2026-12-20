#pragma once

struct SDL_Renderer;
struct SDL_Window;

namespace PinedraVideo {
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
