// Run only with SDL's dummy driver. Read back before present because the
// software renderer, unlike the board, exposes the current draw buffer.
#include <TFE_Jedi/Renderer/virtualFramebuffer.h>

static bool checkClassicFrame()
{
    using namespace TFE_Jedi;
    vfb_setResolution(320, 200);
    u32 colors[256] = {};
    auto* pixels = vfb_getCpuBuffer();
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 320; ++x)
            pixels[y * 320 + x] = (x >= 160) + 2 * (y >= 100);
    vfb_swap();
    std::vector<u32> result(output.width * output.height);
    for (int pass = 0; pass < 2; ++pass) {
        colors[0] = pass ? 0xff00ffff : 0xff0000ff;
        colors[1] = 0xff00ff00;
        colors[2] = 0xffff0000;
        colors[3] = 0xff123456;
        vfb_setPalette(colors);
        if (!draw() || SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ABGR8888,
                                            result.data(), output.width * 4) != 0) return false;
        for (u32 y = 0; y < output.height; ++y)
            for (u32 x = 0; x < output.width; ++x)
                if (result[y * output.width + x] != colors[(x >= output.width / 2) +
                                                           2 * (y >= output.height / 2)]) return false;
    }
    SDL_Log("Classic framebuffer verified at %ux%u", output.width, output.height);
    return true;
}
