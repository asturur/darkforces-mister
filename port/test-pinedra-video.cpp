#include "PinedraVideo.h"
#include "PinedraPointer.h"
#include <cassert>
#include <cstdio>

int main()
{
    using namespace PinedraVideo;
    uint8_t map[32*256] = {};
    assert(!fixedGlow(nullptr) && !fixedGlow(map));
    for (unsigned i=0; i<sizeof(map); ++i) map[i]=uint8_t(i);
    map[256+32]=9; // Non-emissive indices can change with distance.
    assert(fixedGlow(map));
    map[31*256+31]=0;
    assert(!fixedGlow(map));
    map[31*256+31]=31;
    map[1]=32;
    assert(!fixedGlow(map));
    constexpr int expectedMax[] = {2,2,2,3,1,2,3};
    static_assert(modeCount == sizeof(expectedMax)/sizeof(int), "Test every HDMI mode");
    assert(checkedMode(-1) == defaultMode && checkedMode(modeCount) == defaultMode);
    for (int i = 0; i < modeCount; ++i) {
        const auto& m = modes[i];
        const int w = m.width, h = m.height;
        using PinedraPad::Pointer;
        Pointer cursor;
        cursor.begin(Pointer::Frontend, w, h);
        assert(cursor.active && cursor.x == w/2 && cursor.y == h/2);
        cursor.update(.75f, 0, 1.f/60, w, h);
        assert(cursor.moved && cursor.x > w/2 && !cursor.pressed);
        const float lastX = cursor.x;
        cursor.begin(Pointer::Frontend, w, h);
        assert(cursor.x == lastX && !cursor.moved);
        cursor.click(true);
        assert(cursor.pressed && cursor.down);
        cursor.begin(Pointer::Native, w, h);
        assert(!cursor.active && !cursor.pressed && !cursor.down);
        cursor.begin(Pointer::Off, w, h);
        assert(!cursor.active);
        assert(checkedMode(i) == i);
        const int other = alternateMode(i);
        assert(other >= 0 && other < modeCount && (other >= wideStart) != (i >= wideStart));
        if (m.height == 540 || m.height == 720) assert(modes[other].height == m.height);
        assert(w == canvasWidth(h) + 2 * margin(w,h));
        assert(projectionScale(w,h) == (i >= wideStart ? .75f : 1.f));
        assert(maxHudScale(w,h) == expectedMax[i]);
        for (int requested = -1; requested <= 4; ++requested) {
            const int scale = hudScale(requested,w,h);
            assert(scale >= 1 && scale <= 3);
            assert(320*scale <= w && 200*scale <= h);
            if (requested >= 1 && requested <= expectedMax[i]) assert(scale == requested);
            if (requested > expectedMax[i]) assert(scale == expectedMax[i]);
        }
    }
    puts("Pinedra bloom colormaps, projection, canvas, menu pointer and integer HUD scales verified");
}
