// Experimental world and sprite pass for Pinedra's fixed-function GL driver.
// Reuse Float's clipping, lighting and draw order.
#include "PinedraGL.h"
#include <TFE_Jedi/Renderer/RClassic_Float/rclassicFloatSharedState.h>
#include <TFE_Jedi/Renderer/RClassic_Float/rsectorFloat.h>
namespace PinedraGpu {
namespace {
// On a wall, 1/z, u/z and v/z vary linearly across screen space. Combine
// adjacent equal-height columns. Extrapolate half a pixel from
// Float's sample centers to get the texture coordinates at the quad edges.
struct Edge { float q, s0, t0, s1, t1; };
struct Run {
    Material material;
    const void* surface;
    int first, last, offset, length;
    Edge a, b;
};
Run run{};


void flushRun() {
    if (!pending) return;
    pending = false;
    auto& r = run;
    float start = r.first, end = r.last + 1;
    float lo = r.offset, hi = r.offset + r.length;
    float half = r.first == r.last ? 0 : 0.5f/(r.last-r.first);
    auto point = [half](float x, float y, Edge a, Edge b, bool second) {
        float f = a.q*(1+half), g = b.q*half;
        float q = f-g;
        float s = (f*(second ? a.s1 : a.s0)-g*(second ? b.s1 : b.s0))/q;
        float t = (f*(second ? a.t1 : a.t0)-g*(second ? b.t1 : b.t0))/q;
        Vertex v{x,y,s,t};
        v.rhw = q;
        return v;
    };
    quad(r.material, point(start,lo,r.a,r.b,false), point(end,lo,r.b,r.a,false),
         point(end,hi,r.b,r.a,true), point(start,hi,r.a,r.b,true));
}

void addColumn(Material m, const void* surface, int i, int offset, int length, Edge edge) {
    if (pending && run.surface == surface && run.material == m &&
        run.offset == offset && run.length == length && run.last+1 == i &&
        run.a.q < edge.q*2.5f && edge.q < run.a.q*2.5f) {
        run.last = i;
        run.b = edge;
        return;
    }
    flushRun();
    run = {m,surface,i,i,offset,length,edge,edge};
    pending = true;
}
}

static Material modelColor(bool shaded) {
    using namespace TFE_Jedi;
    // A one-row palette for a flat color, or the actual 32-row colormap
    // for a Gouraud face. Interpolating the row retains palette lighting.
    static const auto identity = [] {
        std::array<uint8_t,256> entries{};
        for (int i = 0; i < 256; ++i) entries[i] = uint8_t(i);
        return entries;
    }();
    return {shaded ? s_colorMap : identity.data(),nullptr,shaded ? 32 : 1,256};
}

// For faces crossing a portal, retain Float's edge intersections. A shaded
// texture uses a separate strip for each light level along the column.
bool modelColumn(int x, int top, int height, const TextureData* texture, float u, float v,
                 float du, float dv, bool shaded, float light, float step, uint8_t color) {
    using namespace TFE_Jedi;
    if (!active) return false;
    if (texture && !supported(texture)) { cpuModel = true; return false; }
    flushRun();
    float left = x, right = x+1;
    auto row = [&](float offset) {
        return shaded ? std::max(0.0f,std::min(31.99f,light + offset*step))/32 : 0.5f;
    };
    if (!texture) {
        float s = (color+0.5f)/256;
        float y = top, bottom = top+height;
        float t = row(height-0.5f), b = row(-0.5f);
        quad(modelColor(shaded),{left,y,s,t},{right,y,s,t},{right,bottom,s,b},{left,bottom,s,b});
        return true;
    }
    for (int i = 0; i < height; ) {
        int level = shaded ? int(row(i)*32) : std::min<int>(31,color);
        int end = height;
        if (shaded && step != 0) {
            end = i+1;
            while (end < height && int(row(end)*32) == level) ++end;
        }
        auto point = [&](float px, int n) {
            return Vertex(px,top+height-n,(v+(n-0.5f)*dv)/texture->height,
                          (u+(n-0.5f)*du)/texture->width);
        };
        quad({texture->image,s_colorMap+256*level,texture->width,texture->height},
             point(left,end),point(right,end),point(right,i),point(left,i));
        i = end;
    }
    return true;
}

bool modelPlane(const TextureData* texture, const uint8_t* light, int x0, int x1, int y,
                bool masked, int64_t u, int64_t v, int64_t du, int64_t dv) {
    if (!active) return false;
    if (!supported(texture)) { cpuModel = true; return false; }
    flushRun();
    // The engine samples the scanline from right to left at pixel centers.
    auto point = [&](int x, int py) {
        float dx = x1 + 0.5f - x;
        return Vertex(x,py,(v+dx*dv)/(1048576.0f*texture->height),
                      (u+dx*du)/(1048576.0f*texture->width));
    };
    quad({texture->image,light,texture->width,texture->height,nullptr,masked},
         point(x0,y),point(x1+1,y),point(x1+1,y+1),point(x0,y+1));
    return true;
}

// TFE supplies convex, near-clipped faces in back-to-front order. A face
// fully inside the portal can bypass the software edge walker. Keep Float
// for partial occlusion and textures requiring multiple light tables.
bool model(const TFE_Jedi::vec3_float* pos, int count, int left, int right, int top, int bottom,
           const TextureData* texture, const TFE_Jedi::vec2_float* uv, const float* intensity, uint8_t color) {
    using namespace TFE_Jedi;
    if (!active) return false;
    ++modelStrips;
    if (count < 3 || count > 32 || left < 0 || right >= 640 || top < s_windowMinY_Pixels ||
        bottom > s_windowMaxY_Pixels || !s_colorMap || (uv && !supported(texture))) return false;
    float farZ = 0;
    auto shade = [](float light) { return std::max(0,std::min(31,int(light))); };
    if (uv && intensity) color = shade(intensity[0]);
    for (int i = 0; i < count; ++i) {
        if (!(pos[i].z > 0) || (uv && intensity && shade(intensity[i]) != color)) return false;
        farZ = std::max(farZ,pos[i].z);
    }
    for (int x = left; x <= right; ++x) {
        if (farZ >= s_rcfltState.depth1d[x] || top < s_objWindowTop[x] || bottom > s_objWindowBot[x])
            return false;
    }
    flushRun();
    Material m = modelColor(intensity != nullptr);
    if (uv) m = {texture->image,s_colorMap + 256*std::min<int>(31,color),texture->width,texture->height};
    auto& batch = batchFor(m,count);
    const unsigned base = batch.vertices.size();
    --modelStrips;
    ++modelFaces;
    float depth = orderDepth();
    for (int i = 0; i < count; ++i) {
        float s = uv ? uv[i].z/texture->height : (color+0.5f)/256;
        float t = uv ? uv[i].x/texture->width :
                  intensity ? std::max(0.0f,std::min(31.99f,intensity[i]))/32 : 0.5f;
        Vertex v(pos[i].x*scaleX,pos[i].y*scaleY,s,t);
        v.z = depth;
        if (uv) v.rhw = 1.0f/pos[i].z;
        batch.vertices.push_back(v);
        if (i >= 2) {
            batch.indices.push_back(GLushort(base));
            batch.indices.push_back(GLushort(base+i-1));
            batch.indices.push_back(GLushort(base+i));
        }
    }
    return true;
}

bool sky(const TextureData* texture, int x, int top, int length, float u, int64_t v,
         int64_t dv, const void* sector) {
    if (!active || !supported(texture)) return false;
    // The panorama uses a nonlinear yaw table. Limit interpolation to short
    // runs and leave U unwrapped across the panorama seam.
    if (!(x & 7)) flushRun();
    if (!wall(texture,nullptr,x,top,length,u,v,dv,sector,1.0f)) return false;
    ++skyColumns;
    --walls;
    return true;
}

// Like the desktop sprite display list, clip a billboard and adjust U at
// both ends. Float already sorted the objects and built the portal windows.
bool sprite(const uint8_t* base, const WaxCell* cell, const uint8_t* light,
            int x0, int x1, int y0, int y1, float z, float u, float du, float dv, bool flip, bool& visible) {
    using namespace TFE_Jedi;
    if (!active || !cell || cell->sizeX < 1 || cell->sizeX > 1024 ||
        cell->sizeY < 1 || cell->sizeY > WAX_DECOMPRESS_SIZE || x0 < 0 || x1 >= 640) return false;
    const int w = padded(cell->sizeX), h = padded(cell->sizeY);
    const Material m{base,light,w,h,cell,true};
    flushRun();
    int left = x0, top = 0, end = 0;
    bool submitted = false;
    auto emit = [&](int right) {
        if (left >= right || top >= end) return;
        auto texU = [&](int x) {
            float t = u + (x-x0)*du;
            return (flip ? cell->sizeX-t : t)/w;
        };
        float a = texU(left), b = texU(right);
        float c = (y1+1-top)*dv/h, d = (y1+1-end)*dv/h;
        quad(m, {float(left),float(top),a,c}, {float(right),float(top),b,c},
                {float(right),float(end),b,d}, {float(left),float(end),a,d});
        if (end-top > 1) visible = true;
        submitted = true;
    };
    for (int x = x0; x <= x1; ++x) {
        int a = std::max(y0, s_objWindowTop[x]);
        int b = std::min(y1, s_objWindowBot[x])+1;
        if (z >= s_rcfltState.depth1d[x] || a >= b) a = b = 0;
        if (top == a && end == b) continue;
        emit(x);
        left = x;
        top = a;
        end = b;
    }
    emit(x1+1);
    if (submitted) ++sprites;
    return true;
}

bool wall(const TextureData* t, const uint8_t* light, int x, int top, int length,
          float u, int64_t v, int64_t dv, const void* surface, float z, bool masked) {
    if (!active || length <= 0 || !supported(t) || z <= 0.0f) return false;
    float s = u/t->width;
    // The software loop samples bottom to top at pixel centers.
    float scale = 1.0f / (1048576.0f*t->height);
    float v1 = (float(v)-0.5f*float(dv))*scale;
    float v0 = v1 + length*float(dv)*scale;
    addColumn({t->image,light,t->width,t->height,nullptr,masked}, surface, x, top, length, {1.0f/z,v0,s,v1,s});
    ++walls;
    return true;
}

// Project walls in screen space, using the same near-plane and portal cuts
// as Float. The sprite pass still needs depth and the edges at each column.
bool panel(const TFE_Jedi::RWallSegmentFloat* segment, const TextureData* texture,
           Part part, Line ceiling, Line floor, Line portal, float numerator, bool paired) {
    using namespace TFE_Jedi;
    if (!active || !supported(texture) || std::abs(numerator) < 1e-6f) return false;
    const auto& cam = s_rcfltState;
    const auto& wall = *segment->srcWall;
    const bool across = segment->orient == WORIENT_DZ_DX;
    const int first = segment->wallX0, last = segment->wallX1;
    const int lightOffset = floor16(wall.wall->wallLight);
    const bool flip = (wall.wall->flags1 & WF1_FLIP_HORIZ) != 0;
    const auto offset = part == Part::Upper ? wall.topOffset : part == Part::Lower ? wall.botOffset : wall.midOffset;
    const float texels = part == Part::Upper ? wall.topTexelHeight : part == Part::Lower ? wall.botTexelHeight : wall.midTexelHeight;
    const Line upper = part == Part::Lower ? portal : ceiling;
    const Line lower = part == Part::Upper ? portal : floor;
    auto ray = [&](float x) { return (x-cam.halfWidth)/cam.focalLength; };
    auto invZ = [&](float x) {
        return (across ? 1.0f-segment->slope*ray(x) : ray(x)-segment->slope)/numerator;
    };
    if (first < 0 || last >= 640 || first > last ||
        !(invZ(first-0.5f)>0 && invZ(last+0.5f)>0)) return false;
    flushRun();
    auto vertex = [&](float x, float y) {
        float q = invZ(x-0.5f);
        float dx = across ? ray(x-0.5f)/q-segment->x0View : 1.0f/q-segment->z0;
        float u = segment->uCoord0 + offset.x + dx*segment->uScale;
        float t = x-0.5f-first;
        float base = lower.at(t)+1;
        float v = offset.z + (base-y)*texels/std::max(1.0f,base-upper.at(t));
        Vertex result(x,y,v/texture->height,(flip ? -u : u)/texture->width);
        result.rhw = q;
        return result;
    };
    // Opaque planes and the next sector are drawn afterwards. Overlap the
    // rounded boundary by half a pixel, never leaving the parent portal.
    auto edge = [&](Line line, float x, bool top) {
        float pad = (1.0f+std::abs(line.slope))*0.5f;
        return line.at(x-first-0.5f) + (top ? -pad : 1.0f+pad);
    };
    int left = first, top = 0, end = 0, clip = -1;
    const uint8_t* light = nullptr;
    auto emit = [&](int right) {
        if (top >= end || left >= right) return;
        auto clamp = [&](float y){ return std::min(float(end),std::max(float(top),y)); };
        float a = clamp(edge(upper,left,true)), b = clamp(edge(upper,right,true));
        float c = clamp(edge(lower,right,false)), d = clamp(edge(lower,left,false));
        if (a < d || b < c)
            quad({texture->image,light,texture->width,texture->height},
                 vertex(left,a),vertex(right,b),vertex(right,c),vertex(left,d));
    };
    for (int x = first; x <= last; ++x) {
        float z = 1.0f/invZ(x);
        cam.depth1d[x] = z;
        if (!paired || part == Part::Upper) s_columnTop[x] = roundFloat(ceiling.at(x-first))-1;
        if (!paired || part == Part::Lower) s_columnBot[x] = roundFloat(floor.at(x-first))+1;
        int y0 = s_windowTop[x], y1 = s_windowBot[x]+1;
        auto shade = RClassic_Float::computeLighting(z,lightOffset);
        // Split where the projected edge crosses a portal boundary.
        float a = upper.at(x-first), b = lower.at(x-first)+1;
        int mask = (a < y0) | ((a >= y1)<<1) | ((b < y0)<<2) | ((b >= y1)<<3);
        if (shade != light || top != y0 || end != y1 || clip != mask) {
            clip = mask;
            emit(x);
            left = x;
            top = y0;
            end = y1;
            light = shade;
        }
    }
    emit(last+1);
    ++panels;
    return true;
}

// Project the sector plane directly, without running Float's scanline builder.
// Portal windows and wall edges use inclusive screen columns. Split only where
// their intersection changes or the level colormap selects a new light table.
bool plane(const TextureData* texture, const TFE_Jedi::SectorCached* sector,
           const TFE_Jedi::EdgePairFloat* edges, int count, bool floor) {
    using namespace TFE_Jedi;
    if (!active || !supported(texture)) return false;
    const auto& cam = s_rcfltState;
    const float relative = (floor ? sector->floorHeight : sector->ceilingHeight) - cam.eyeHeight;
    if (floor ? relative <= 0 : relative >= 0) return false;
    const auto offset = floor ? sector->floorOffset : sector->ceilOffset;
    const float height = relative * cam.focalLenAspect;
    const int horizon = s_screenYMidFlt;
    const int first = std::max(1, floor ? std::max(s_windowMinY_Pixels,horizon+1) : s_windowMinY_Pixels);
    const int last = std::min(398, floor ? s_windowMaxY_Pixels : std::min(horizon-1,s_windowMaxY_Pixels));
    if (first > last || count <= 0) return true;
    flushRun();

    auto vertex = [&](float x, float y) {
        float q = (y-0.5f-horizon)/height;
        float z = 1.0f/q;
        float side = (x-0.5f-s_screenXMid)*z/cam.focalLength;
        float u = (cam.sinYaw*z - cam.cosYaw*side - cam.cameraPos.x + offset.x)*8;
        float v = (cam.cosYaw*z + cam.sinYaw*side + cam.cameraPos.z - offset.z)*8;
        Vertex result(x,y,v/texture->height,u/texture->width);
        result.rhw = q;
        return result;
    };

    // Lighting on a horizontal plane depends on depth alone. Compute once
    // per visible row, even when multiple portals expose the same plane.
    // The render thread finishes each plane before descending into an
    // adjoin. Only [low,high] and [0,n) are read, and both are filled here.
    // Reuse storage to avoid zeroing 13 KiB for every plane.
    static const uint8_t* lights[400];
    static int bandEnd[400];
    int low = 400, high = 0;
    struct Patch { int left, right, top, bottom; };
    static Patch patches[640];
    int n = 0;
    int previous = std::max(0,s_windowMinX_Pixels) - 1;
    for (int i = 0; i < count; ++i) {
        int left = std::max(previous+1, edges[i].x0);
        int right = std::min({639,s_windowMaxX_Pixels,edges[i].x1});
        for (int x = left; x <= right; ++x) {
            int top = std::max(first, s_windowTop[x]);
            int bottom = std::min(last, s_windowBot[x]);
            if (floor) top = std::max(top,s_columnBot[x]);
            else bottom = std::min(bottom,s_columnTop[x]);
            if (bottom < top) continue;
            if (n && patches[n-1].right == x && patches[n-1].top == top && patches[n-1].bottom == bottom) {
                patches[n-1].right++;
            } else {
                patches[n++] = {x,x+1,top,bottom};
                low = std::min(low,top);
                high = std::max(high,bottom);
            }
        }
        previous = std::max(previous,right);
    }
    for (int y = high; y >= low; --y) {
        lights[y] = RClassic_Float::computeLighting(height/(y-horizon),0);
        bandEnd[y] = y == high || lights[y] != lights[y+1] ? y+1 : bandEnd[y+1];
    }
    // Submit each light band together. Merge adjacent patches whose
    // clipped edges coincide so each band needs only one material bind.
    for (int y = low; y <= high; y = bandEnd[y]) {
        for (int i = 0; i < n; ++i) {
            const auto& p = patches[i];
            int top = std::max(y,p.top), end = std::min(p.bottom+1,bandEnd[y]);
            if (top >= end) continue;
            int right = p.right;
            while (i+1 < n && patches[i+1].left == right &&
                   std::max(y,patches[i+1].top) == top &&
                   std::min(patches[i+1].bottom+1,bandEnd[y]) == end) {
                right = patches[++i].right;
            }
            quad({texture->image,lights[y],texture->width,texture->height},
                 vertex(p.left,top),vertex(right,top),vertex(right,end),vertex(p.left,end));
        }
    }
    ++flats;
    return true;
}

bool render(SDL_Renderer* renderer, const uint32_t* palette) {
    flushRun();
    if (!active || (!quadCount && !modelFaces)) return false;
    SDL_RenderFlush(renderer);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT | GL_CLIENT_PIXEL_STORE_BIT);
    // SDL leaves its streaming texture stride in GL_UNPACK_ROW_LENGTH.
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glEnable(GL_WINDOW_VERTICES_PND);
    glWindowOriginPND(GL_UPPER_LEFT);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glClearDepth(1);
    glDepthFunc(GL_LESS);
    glClear(GL_DEPTH_BUFFER_BIT);
    glDisable(GL_CULL_FACE);
    glDisable(GL_MULTISAMPLE);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_REPLACE);
    glEnableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    if (memcmp(lastPalette, palette, sizeof(lastPalette))) {
        ++paletteVersion;
        memcpy(lastPalette, palette, sizeof(lastPalette));
    }
    glDisable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    bool masked = false;
    for (unsigned i = 0; i < batchCount; ++i) {
        const auto& b = batches[i];
        if (masked != b.material.masked) {
            masked = b.material.masked;
            if (masked) glEnable(GL_ALPHA_TEST);
            else glDisable(GL_ALPHA_TEST);
        }
        submit(b,palette);
    }
    glDisable(GL_WINDOW_VERTICES_PND);
    glWindowOriginPND(GL_LOWER_LEFT);
    glPopClientAttrib();
    glPopAttrib();
    static unsigned frames;
    if ((frames++ % 120) == 0)
        SDL_Log("GPU probe: %d panels, %d fallback columns, %d sector planes, %d sky columns, %d screen quads, %u model faces (%u clipped or shaded separately), %d sprites (%d uploads since reset), %u quads, %u batches, %u textures, GL error %x",
            panels, walls, flats, skyColumns, screenQuads, modelFaces, modelStrips, sprites, spriteUploads, quadCount, batchCount, unsigned(textures.size()), glGetError());
    return true;
}
}
