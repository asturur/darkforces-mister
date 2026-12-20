// Test-only SDL observer for the packaged ARM binary. The game loop runs
// unmodified, with synthetic keyboard input in the dummy video driver.
#define _GNU_SOURCE
#include <SDL.h>
#include <dlfcn.h>
#include <stdlib.h>

static void key(SDL_Scancode code, Uint32 type)
{
    SDL_Event event = {0};
    event.type = type;
    event.key.keysym.scancode = code;
    event.key.keysym.sym = SDL_GetKeyFromScancode(code);
    event.key.state = type == SDL_KEYDOWN ? SDL_PRESSED : SDL_RELEASED;
    if (SDL_PushEvent(&event) != 1) exit(2);
}

static void capture(SDL_Renderer *renderer, const char *path, int compare)
{
    int w, h;
    if (SDL_GetRendererOutputSize(renderer, &w, &h)) exit(2);
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!surface || SDL_RenderReadPixels(renderer, NULL, surface->format->format,
                                         surface->pixels, surface->pitch) || SDL_SaveBMP(surface, path)) {
        SDL_Log("Capture failed: %s", SDL_GetError());
        exit(2);
    }
    // Reject blank frames and loading screens with no life/shield indicators.
    int green = 0, red = 0;
    for (int y = h * 4 / 5; y < h; ++y) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);
        for (int x = 0; x < w / 4; ++x) {
            Uint8 r, g, b;
            SDL_GetRGB(row[x], surface->format, &r, &g, &b);
            green += g > 120 && g > 2 * r && g > 2 * b;
            red += r > 120 && r > 2 * g && r > 2 * b;
        }
    }
    if (green < 20 || red < 20) {
        SDL_Log("Missing SECBASE HUD in %s", path);
        exit(2);
    }
    // F10 draws the Classic Float message at virtual row 20. The 8-pixel
    // glyphs are doubled, including a blank baseline. Sampling one extra
    // row used to leave an orange stripe across the grey corridor.
    if (!SDL_strcmp(path, "/out/float.bmp")) {
        int ink = 0, spill = 0;
        const int baseline = 34 * h / 400;
        for (int y = 20 * h / 400; y < 37 * h / 400; ++y) {
            const Uint32 *row = (const Uint32 *)((const Uint8 *)surface->pixels + y * surface->pitch);
            for (int x = 0; x < w / 3; ++x) {
                Uint8 r, g, b;
                SDL_GetRGB(row[x], surface->format, &r, &g, &b);
                if (r > 140 && r > 2 * b) {
                    if (y < baseline) ++ink;
                    else ++spill;
                }
            }
        }
        SDL_Log("Float HUD message: %d ink pixels, %d below baseline", ink, spill);
        if (ink < 40 || spill) exit(2);
    }
    // Light flicker alone must not count as a successful walk. Sample the
    // corridor above the weapon and HUD, ignoring small palette shifts.
    static SDL_Surface *start;
    if (!compare) {
        SDL_FreeSurface(surface);
        return;
    }
    if (!start) {
        start = surface;
        return;
    }
    if (w != start->w || h != start->h) exit(2);
    int changed = 0, samples = 0;
    for (int y = h / 8; y < h * 5 / 8; y += 4) {
        Uint32 *before = (Uint32 *)((Uint8 *)start->pixels + y * start->pitch);
        Uint32 *after = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);
        for (int x = 0; x < w; x += 4) {
            int g0 = (before[x] >> 8) & 255;
            int g1 = (after[x] >> 8) & 255;
            changed += abs(g0 - g1) > 20;
            ++samples;
        }
    }
    SDL_Log("Corridor movement: %d/%d samples changed", changed, samples);
    if (changed < samples / 5) exit(2);
    SDL_FreeSurface(start);
    start = NULL;
    SDL_FreeSurface(surface);
}

void SDL_RenderPresent(SDL_Renderer *renderer)
{
    static void (*present)(SDL_Renderer *);
    static int frame;
    if (!present) present = dlsym(RTLD_NEXT, "SDL_RenderPresent");
    if (!present || SDL_strcmp(SDL_GetCurrentVideoDriver(), "dummy")) exit(2);
    // Keep the scripted key holds at their original duration even when
    // the uncapped dummy driver presents several times per Jedi tick.
    static Uint64 previous;
    Uint64 now = SDL_GetTicks64();
    if (previous && now - previous < 17) SDL_Delay(17 - (now - previous));
    previous = SDL_GetTicks64();
    switch (++frame) {
    case 160:
        capture(renderer, "/out/start.bmp", 1);
        key(SDL_SCANCODE_W, SDL_KEYDOWN);
        break;
    case 195:
        key(SDL_SCANCODE_W, SDL_KEYUP);
        break;
    case 210:
        capture(renderer, "/out/walk.bmp", 1);
        break;
    case 215:
    case 290:
        key(SDL_SCANCODE_F10, SDL_KEYDOWN);
        break;
    case 219:
    case 294:
        key(SDL_SCANCODE_F10, SDL_KEYUP);
        break;
    case 230:
        capture(renderer, "/out/float.bmp", 1);
        key(SDL_SCANCODE_W, SDL_KEYDOWN);
        break;
    case 265:
        key(SDL_SCANCODE_W, SDL_KEYUP);
        break;
    case 280:
        capture(renderer, "/out/float-walk.bmp", 1);
        break;
    case 305:
        capture(renderer, "/out/fixed-again.bmp", 0);
        break;
    case 310: {
        SDL_Event quit = {0};
        quit.type = SDL_QUIT;
        if (SDL_PushEvent(&quit) != 1) exit(2);
        break;
    }
    }
    present(renderer);
}
