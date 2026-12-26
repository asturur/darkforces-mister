#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// Fixed-function backport of TheForceEngine true_color_renderer, 92cbdc3e.
// Definitions/lights.txt has only vertical offsets and uses decay=1 throughout.
// Bake the profiles into the 3D build so the game needs no new data files.
namespace PinedraLights {
enum class Source { Steady, Lamp, Explosion, RedBolt, GreenBolt };
struct Profile {
    const char* name;
    float offsetY, inner, radius, amp;
    float center[3], edge[3];
    Source source = Source::Steady;

    // Dark Forces scenery reuses the lamp WAX for its wreck (ANIM_DEAD
    // maps to animation 1). The working animation can have several frames.
    bool emits(int animation) const {
        return source != Source::Lamp || animation != 1;
    }
};
constexpr Profile profiles[] = {
    {"IENERGY.FME", -2.0f, 0.0f, 5.0f, 1.0f, {0.25f,0.25f,1.0f}, {0.25f,0.25f,1.0f}},
    {"IKEYR.FME", -2.0f, 0.0f, 5.0f, 1.0f, {1.0f,0.0f,0.0f}, {1.0f,0.0f,0.0f}},
    {"IKEYY.FME", -2.0f, 0.0f, 5.0f, 1.0f, {1.0f,1.0f,0.0f}, {1.0f,1.0f,0.0f}},
    {"IKEYB.FME", -2.0f, 0.0f, 5.0f, 1.0f, {0.0f,0.0f,1.0f}, {0.0f,0.0f,1.0f}},
    {"DET_CODE.FME", -2.0f, 0.0f, 5.0f, 1.0f, {1.0f,0.0f,1.0f}, {1.0f,0.0f,1.0f}},
    {"IARMOR.WAX", -2.0f, 0.0f, 5.0f, 0.8f, {0.0f,1.0f,0.0f}, {0.0f,1.0f,0.0f}},
    {"ILIFE.WAX", -2.0f, 0.0f, 10.0f, 1.0f, {1.0f,0.0f,0.0f}, {1.0f,0.0f,0.0f}},
    {"IREVIVE.WAX", -2.0f, 0.0f, 10.0f, 1.0f, {0.9f,0.6f,0.1f}, {0.9f,0.6f,0.1f}},
    {"IINVINC.WAX", -2.0f, 0.0f, 10.0f, 1.0f, {0.6f,0.9f,0.1f}, {0.6f,0.9f,0.1f}},
    {"ICHARGE.FME", -0.5f, 0.0f, 4.0f, 0.2f, {0.9f,0.2f,0.1f}, {0.9f,0.2f,0.1f}},
    {"IDET.FME", -0.5f, 0.0f, 1.75f, 0.6f, {1.0f,0.0f,0.0f}, {1.0f,0.0f,0.0f}},
    {"IDPLANS.WAX", 0.0f, 2.0f, 10.0f, 1.0f, {1.0f,0.0f,0.0f}, {1.0f,0.5f,0.0f}},
    {"INAVA.WAX", 0.0f, 2.0f, 10.0f, 1.0f, {0.0f,0.0f,1.0f}, {0.0f,0.5f,1.0f}},
    {"REDLIT.WAX", 2.0f, 0.0f, 15.0f, 1.0f, {1.0f,0.0f,0.0f}, {1.0f,0.0f,0.0f}, Source::Lamp},
    {"ICEILIT2.WAX", 0.03f, 0.0f, 10.0f, 1.0f, {1.0f,1.0f,1.0f}, {1.0f,1.0f,1.0f}, Source::Lamp},
    {"TALLIT1.WAX", -11.0f, 0.0f, 20.0f, 1.0f, {1.0f,1.0f,1.0f}, {0.0f,1.0f,1.0f}, Source::Lamp},
    {"LIT1.WAX", -4.0f, 0.0f, 10.0f, 1.0f, {1.0f,1.0f,1.0f}, {0.5f,1.0f,1.0f}, Source::Lamp},
    {"LIT2.WAX", -4.0f, 0.0f, 10.0f, 1.0f, {1.0f,1.0f,1.0f}, {0.5f,1.0f,1.0f}, Source::Lamp},
    {"SMALITE1.FME", -2.0f, 0.0f, 5.0f, 0.1f, {1.0f,1.0f,1.0f}, {0.5f,1.0f,1.0f}},
    {"SMALITE2.FME", -2.0f, 0.0f, 5.0f, 0.1f, {1.0f,1.0f,1.0f}, {0.5f,1.0f,1.0f}},
    {"DEATH.3DO", 0.0f, 5.0f, 15.0f, 1.0f, {0.1f,1.0f,0.1f}, {0.1f,1.0f,0.1f}},
    // Additional moving sources from the current projectile and effect assets.
    {"WRBOLT.3DO", 0,0,9,1, {1,.15f,.04f}, {1,.01f,0}, Source::RedBolt},
    {"WGBOLT.3DO", 0,0,9,1, {.2f,1,.1f}, {0,1,.1f}, Source::GreenBolt},
    {"BULLET.FME", 0,0,7,.8f, {1,.9f,.3f}, {1,.35f,0}},
    {"WEMISS.WAX", 0,0,10,1, {.25f,1,.4f}, {0,1,.1f}},
    {"WPLASMA.WAX", 0,0,13,1, {.35f,.7f,1}, {.1f,.2f,1}},
    {"WMSL.WAX", 0,0,8,.8f, {1,.5f,.1f}, {1,.1f,0}},
    {"WDT3MSL.WAX", 0,0,9,1, {1,.5f,.1f}, {1,.1f,0}},
    {"WIDBALL.WAX", 0,0,9,1, {.2f,1,.2f}, {0,.8f,0}},
    {"BOBABALL.WAX", 0,0,9,1, {1,.4f,0}, {1,0,0}},
    {"BULLEXP.WAX", 0,0,8,1, {1,.6f,.2f}, {1,.04f,0}, Source::Explosion},
    {"EXPTINY.WAX", 0,0,8,1, {1,.45f,.2f}, {1,.05f,0}, Source::Explosion},
    {"CONCEXP.WAX", 0,2,18,1, {.7f,.8f,1}, {.2f,.4f,1}, Source::Explosion},
    {"DETEXP.WAX", 0,2,19,1, {1,.8f,.3f}, {1,.15f,0}, Source::Explosion},
    {"EMISEXP.WAX", 0,1,10,1, {.3f,1,.3f}, {0,1,0}, Source::Explosion},
    {"GENEXP.WAX", 0,2,18,1, {1,.8f,.3f}, {1,.15f,0}, Source::Explosion},
    {"MINEEXP.WAX", 0,2,18,1, {1,.8f,.3f}, {1,.15f,0}, Source::Explosion},
    {"MISSEXP.WAX", 0,2,20,1, {1,.8f,.3f}, {1,.15f,0}, Source::Explosion},
    {"MORTEXP.WAX", 0,2,18,1, {1,.8f,.3f}, {1,.15f,0}, Source::Explosion},
    {"PLASEXP.WAX", 0,1,14,1, {.6f,.8f,1}, {.2f,.3f,1}, Source::Explosion},
};
constexpr int profileCount=sizeof(profiles)/sizeof(Profile);
constexpr int tile=32, columns=8, side=columns*tile;
static_assert(profileCount<=columns*columns,"Light atlas overflow");

// Shaders/lighting.h computeAttenuationColor with the stock quadratic decay.
inline float falloff(float distance, float inner, float radius) {
    return std::max(0.f,std::min(1.f,(distance-inner)/(radius-inner)));
}
inline float attenuation(float s) {
    const float d=1-s*s;
    return d*d/(1+s*s);
}
inline uint32_t texel(const Profile& p, int x, int y) {
    const float dx=(2*x+1-tile)/float(tile-2), dy=(2*y+1-tile)/float(tile-2);
    const float s=falloff(std::sqrt(dx*dx+dy*dy)*p.radius,p.inner,p.radius);
    const float amount=attenuation(s)*p.amp*255;
    uint32_t rgb=0xff000000;
    for (int i=0;i<3;++i)
        rgb |= uint32_t(amount*(p.center[i]+(p.edge[i]-p.center[i])*s)+.5f) << (8*i);
    return rgb;
}

inline uint32_t gradientWeight(float depth, float nearZ, float farZ) {
    const float t=std::max(0.f,std::min(1.f,(depth-nearZ)/(farZ-nearZ)));
    return 0xff000000u | uint32_t(255*t+.5f)*0x010101u;
}

// Limit overlapping contributions without clipping the brightest channel.
inline uint32_t packTint(const float rgb[3]) {
    const float gain=190.f/(1.f+std::max(rgb[0],std::max(rgb[1],rgb[2])));
    uint32_t tint=0;
    for (int c=0;c<3;++c) tint|=uint32_t(rgb[c]*gain+.5f)<<(8*c);
    return tint ? tint|0xff000000u : 0;
}

// Distance to the open vertical rectangle of an adjoin. Coordinates are
// relative to the light, with Y increasing downwards.
inline bool reaches(float ax,float az,float bx,float bz,float top,float bottom,float radius) {
    if (top>=bottom || top>=radius || bottom<=-radius) return false;
    const float dx=bx-ax, dz=bz-az, len=dx*dx+dz*dz;
    if (len<=0) return false;
    const float s=std::max(0.f,std::min(1.f,-(ax*dx+az*dz)/len));
    const float x=ax+dx*s, z=az+dz*s, y=std::max(top,std::max(0.f,-bottom));
    return x*x+y*y+z*z<radius*radius;
}

// In light-relative coordinates the rays through a rectangular wall bound
// four planes. A fifth plane keeps the wall itself lit. Splitting at the
// opening's top and bottom also handles a door partway through its travel.
struct ShadowPlane {
    float x,y,z,w;
    float distance(float px,float py,float pz) const { return x*px+y*py+z*pz+w; }
};
struct Shadow {
    ShadowPlane planes[5];
    void toWorld(float x,float y,float z) {
        for (auto& p : planes) p.w-=p.x*x+p.y*y+p.z*z;
    }
    bool contains(float x,float y,float z) const {
        for (const auto& plane : planes) if (plane.distance(x,y,z)<0) return false;
        return true;
    }
    bool build(float ax,float az,float bx,float bz,float top,float bottom,float radius) {
        if (!reaches(ax,az,bx,bz,top,bottom,radius)) return false;
        float tx=bx-ax,tz=bz-az;
        const float len=std::sqrt(tx*tx+tz*tz);
        tx/=len;
        tz/=len;
        const float nx=-tz,nz=tx;
        const float d=nx*ax+nz*az;
        if (d<.01f) return false; // back-facing or coplanar
        const float a=tx*ax+tz*az,b=a+len;
        planes[0]={nx,0,nz,-d-.015625f};
        planes[1]={tx*d-a*nx,0,tz*d-a*nz,0};
        planes[2]={b*nx-tx*d,0,b*nz-tz*d,0};
        planes[3]={-top*nx,d,-top*nz,0};
        planes[4]={bottom*nx,-d,bottom*nz,0};
        return true;
    }
};
}
