#include "PinedraVideo.h"
#include "PinedraPointer.h"
#include "PinedraLights.h"
#include "PinedraLasers.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <cstring>

static void testLights()
{
    using namespace PinedraLights;
    assert(gradientWeight(3,4,8)==0xff000000u);
    assert(gradientWeight(6,4,8)==0xff808080u);
    assert(gradientWeight(10,4,8)==0xffffffffu);
    const float none[]={0,0,0}, red[]={1,0,0}, overlap[]={4,2,0};
    assert(!packTint(none) && packTint(red)==0xff00005fu);
    assert(packTint(overlap)==0xff004c98u);
    assert(attenuation(0)==1 && attenuation(1)==0);
    assert(std::abs(attenuation(.5f)-.45f)<1e-6f);
    assert(falloff(3,5,15)==0 && falloff(10,5,15)==.5f && falloff(20,5,15)==1);
    for (const auto& p : profiles) {
        const bool lamp=!std::strcmp(p.name,"REDLIT.WAX") || !std::strcmp(p.name,"ICEILIT2.WAX") ||
                        !std::strcmp(p.name,"TALLIT1.WAX") || !std::strcmp(p.name,"LIT1.WAX") ||
                        !std::strcmp(p.name,"LIT2.WAX");
        assert(p.emits(0) && p.emits(1)==!lamp);
        assert(p.radius>p.inner && p.inner>=0 && p.amp>0 && p.amp<=1);
        assert(texel(p,tile/2,tile/2)!=0xff000000u);
        // Keep bilinear samples at the edge from picking up adjacent lights.
        for (int i=0;i<tile;++i) {
            assert(texel(p,i,0)==0xff000000u && texel(p,i,tile-1)==0xff000000u);
            assert(texel(p,0,i)==0xff000000u && texel(p,tile-1,i)==0xff000000u);
        }
    }
    Shadow wall;
    assert(wall.build(-2,3,2,3,-2,2,8));
    assert(wall.contains(0,0,4) && wall.contains(3,0,6));
    assert(!wall.contains(0,0,3) && !wall.contains(0,0,2)); // receiver and near side
    assert(!wall.contains(5,0,6) && !wall.contains(0,5,6));
    wall.toWorld(12,5,-10);
    assert(wall.contains(12,5,-6) && !wall.contains(12,5,-7));
    assert(!wall.build(2,3,-2,3,-2,2,8)); // back face
    assert(wall.build(-2,3,2,3,-2,-1,8)); // raised door
    assert(!wall.contains(0,0,6) && wall.contains(0,-3,6));
    assert(wall.build(3,2,3,-2,-2,2,8) && wall.contains(6,0,0));
    assert(reaches(-8,3,8,3,-2,2,4));
    assert(reaches(8,3,-8,3,-2,2,4));
    assert(!reaches(-8,3,8,3,0,0,4));   // closed door
    assert(!reaches(-8,3,8,3,3,5,4));   // above opening
    assert(!reaches(-8,3,8,3,-5,-3,4)); // below opening
    assert(!reaches(3,3,8,3,-2,2,4));   // beyond endpoint
    assert(!reaches(0,0,0,0,-2,2,4));   // degenerate wall
}

static void testLasers()
{
    using namespace PinedraLasers;
    for (bool green : {false,true}) {
        assert(texel(width/2,height/2,green)==0xffffffffu);
        for (int x=0;x<width;++x) {
            assert(!(texel(x,0,green)>>24) && !(texel(x,height-1,green)>>24));
        }
        for (int y=0;y<height;++y) {
            assert(!(texel(0,y,green)>>24) && !(texel(width-1,y,green)>>24));
        }
        const u32 edge=texel(width/2,22,green);
        assert((edge>>24)>0 && (edge>>24)<255);
        assert(((edge&255)<((edge>>8)&255))==green);
    }
    const Vec3f eye={}, right={1,0,0}, down={0,1,0};
    Beam beam;
    auto shot=[&](Vec3f a, Vec3f b) {
        return expand(beam,a,b,eye,right,down,a.z,b.z,480);
    };
    assert(!shot({0,0,-1},{0,0,0}));
    assert(shot({0,0,4},{0,0,-1})); // incoming, crosses the eye
    assert(std::abs(beam.corner[1].z-nearPlane)<1e-6f && beam.corner[1].x>0 && beam.corner[1].x<=.06f*nearPlane);
    assert(beam.corner[0].x<0 && beam.corner[0].y<0 && beam.corner[2].y>0);
    assert(shot({0,0,0},{0,0,4}) && std::abs(beam.corner[0].z-nearPlane)<1e-6f);
    assert(shot({-2,0,12},{2,0,12}) && beam.opacity==255);
    assert(beam.corner[0].x<-2 && beam.corner[1].x>2 && beam.corner[0].y<0);
    assert(shot({0,-2,200},{0,2,200}) && beam.opacity<255);
    assert(std::abs(beam.corner[0].x*480/200-1.85f)<1e-5f);
    assert(!shot({0,0,1000},{0,0,1004}));
}

static void testOverlays()
{
    using namespace PinedraVideo;
    uint8_t padded[16]={1,2,3,0,4,5,6,0,7,8,9,0};
    padEdges(padded,3,3,4,4);
    const uint8_t expected[16]={1,2,3,3,4,5,6,6,7,8,9,9,7,8,9,9};
    assert(!std::memcmp(padded,expected,sizeof(padded)));
    padEdges(padded,4,4,4,4);
    assert(!std::memcmp(padded,expected,sizeof(padded)));

    uint8_t mask[reticleTile*reticleTile]={};
    for (int i=1;i<31;++i) for (int j : {15,16}) {
        mask[i*reticleTile+j]=255;
        mask[j*reticleTile+i]=255;
    }
    for (int size=12;size<=96;size+=2) {
        std::vector<uint32_t> pixels(size*size);
        thinReticle(mask,size,pixels.data());
        auto alpha=[&](int x,int y) { return pixels[y*size+x]>>24; };
        assert(alpha(size/2,size/2)>=192 && !alpha(0,0));
        for (int y=0;y<size;++y) for (int x=0;x<size;++x) {
            assert(alpha(x,y)==alpha(y,x));
            assert(alpha(x,y)==alpha(size-1-x,y));
        }
        if (size==48) {
            assert(alpha(23,6) && alpha(24,6));
            assert(!alpha(22,6) && !alpha(25,6));
        }
    }
}

int main()
{
    testOverlays();
    testLasers();
    testLights();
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
    puts("Pinedra overlay borders, thin reticles, lasers, dynamic lights, bloom colormaps, projection, canvas, menu pointer and integer HUD scales verified");
}
