#pragma once
#include <TFE_System/types.h>
#include <algorithm>
#include <cmath>

namespace PinedraLasers {
constexpr int width=64, height=32;
constexpr float nearPlane=.1f;

inline float saturate(float x) { return std::max(0.f,std::min(1.f,x)); }

// Two rows of streaks, red then green. Leave transparent borders for
// bilinear sampling. The hot centre stays white even over bright scenery.
inline u32 texel(int x, int y, bool green) {
    const float u=(x+.5f)/width, v=(2*y+1.f)/height-1;
    const float cap=std::max(0.f,(u-.76f)/.22f);
    const float side=v/(.48f+.52f*u);
    const float d=std::sqrt(side*side+cap*cap);
    const float core=saturate((.44f-d)*7)*saturate((u-.04f)*4);
    const float alpha=saturate((.96f-d)*2.1f)*saturate((u-.01f)*4);
    const u32 c=26+229*core, b=38+217*core;
    return (u32(255*alpha)<<24) | (b<<16) | (green ? 0xff00|c : (c<<8)|255);
}

struct Beam {
    Vec3f corner[4];
    u32 opacity;
};

// The two endpoints are already scaled by TFE's projectile transform.
// Expand along the projected axis as well as across it, so even a shot
// aimed directly at the eye has a visible end. Keep world coordinates
// for clipping to the current portal and testing against the depth buffer.
inline bool expand(Beam& beam, Vec3f a, Vec3f b, Vec3f eye, Vec3f right, Vec3f down,
                   float za, float zb, float focal) {
    if (std::max(za,zb)<=nearPlane) return false;
    if (std::min(za,zb)<nearPlane) {
        const float t=(nearPlane-za)/(zb-za);
        const Vec3f cut={a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t};
        if (za<nearPlane) { a=cut; za=nearPlane; }
        else { b=cut; zb=nearPlane; }
    }
    const float pixel=std::min(za,zb)/focal;
    constexpr float radius=.14f;
    beam.opacity=u32(255*saturate((radius/pixel-.1f)*2.5f));
    if (!beam.opacity) return false;
    const Vec3f axis={(b.x-eye.x)*za-(a.x-eye.x)*zb,
                      (b.y-eye.y)*za-(a.y-eye.y)*zb,
                      (b.z-eye.z)*za-(a.z-eye.z)*zb};
    const float dx=axis.x*right.x+axis.y*right.y+axis.z*right.z;
    const float dy=axis.x*down.x+axis.y*down.y+axis.z*down.z;
    const float len=std::sqrt(dx*dx+dy*dy);
    const float u=len>1e-6f ? dx/len : 1, v=len>1e-6f ? dy/len : 0;
    auto end=[&](Vec3f p, float z, int i, float sign) {
        // Keep a bright core at range and limit the width as a bolt passes the eye.
        const float r=sign*std::min(.06f*z,std::max(radius,1.85f*z/focal));
        for (int k=0;k<3;++k) {
            const float along=u*right.m[k]+v*down.m[k];
            const float across=u*down.m[k]-v*right.m[k];
            beam.corner[i].m[k]=p.m[k]+r*(along+across);
            beam.corner[(i+3)%4].m[k]=p.m[k]+r*(along-across);
        }
    };
    end(a,za,0,-1);
    end(b,zb,2,1);
    return true;
}
}
