// Fixed-function consumer of TFE's RClassic_GPU portal traversal.
// Positions stay in world space through batching. OpenGL handles the view
// transform, perspective division, near clipping, depth and texturing.
#define GL_GLEXT_PROTOTYPES 1
#include "PinedraGL.h"
#include "PinedraLights.h"
#include "PinedraLasers.h"
#include <TFE_RenderBackend/renderBackend.h>
#include <TFE_Jedi/Level/levelData.h>
#include <TFE_DarkForces/darkForcesMain.h>
#include <TFE_Jedi/Renderer/jediRenderer.h>
#include <TFE_Jedi/Renderer/rcommon.h>
#include <TFE_Jedi/Renderer/RClassic_GPU/frustum.h>
#include <TFE_Jedi/Renderer/RClassic_GPU/sectorDisplayList.h>
#include <TFE_Jedi/Renderer/RClassic_GPU/spriteDisplayList.h>
#include <TFE_Jedi/Renderer/RClassic_GPU/modelGPU.h>
#include <TFE_Jedi/Renderer/RClassic_GPU/debug.h>
#include <TFE_Jedi/Level/rsector.h>
#include <TFE_Jedi/Level/rwall.h>
#include <TFE_Asset/modelAsset_jedi.h>
#include <TFE_Jedi/Level/level.h>
#include <cmath>
#include <strings.h>
#include <unordered_map>

namespace TFE_Jedi {
extern Mat3 s_cameraMtx;
extern Mat4 s_cameraProj;
extern Vec3f s_cameraPos, s_cameraDir, s_cameraRight;
void pinedra_traverseScene(RSector* sector);
}

namespace PinedraGpu {
using namespace TFE_Jedi;
namespace {
void flushRun() {} // No screen-space column span queue in this build.
unsigned worldBatches, triangles;
constexpr int maxPoints = FRUSTUM_PLANE_MAX + 40;

struct Point {
    Vec3f p;
    float s, t;
};

template<class Plane>
inline float planeDistance(const Plane& plane, const Vec3f& p) {
    return plane.x*p.x + plane.y*p.y + plane.z*p.z + plane.w;
}

// This renderer has a single geometry producer. Reuse its scratch space
// for the distances. Keep the original polygon when no vertex is clipped.
// Bands and shadow cuts need both halves, with identical seam vertices.
struct Cut { int inside, outside; };
template<bool split,class Plane>
Cut clipPlane(const Point*& in, int n, Point (&work)[2][maxPoints],
              const Plane& plane, Point* outside=nullptr) {
    static float dist[maxPoints];
    int negative=0;
    for (int i=0;i<n;++i) {
        dist[i]=planeDistance(plane,in[i].p);
        negative+=dist[i]<0;
    }
    if (!negative) return {n,0};
    if (negative==n) {
        if (split) std::copy_n(in,n,outside);
        return {0,split ? n : 0};
    }
    Point* out=work[in==work[0]];
    int kept=0,rejected=0;
    for (int i=0,j=n-1;i<n;j=i++) {
        const Point& a=in[j];
        const Point& b=in[i];
        const float da=dist[j], db=dist[i];
        if ((da<0 && db>0) || (da>0 && db<0)) {
            if (kept==maxPoints || (split && rejected==maxPoints)) return {0,0};
            const float t=da/(da-db);
            const Point edge={{a.p.x+t*(b.p.x-a.p.x),a.p.y+t*(b.p.y-a.p.y),a.p.z+t*(b.p.z-a.p.z)},
                              a.s+t*(b.s-a.s),a.t+t*(b.t-a.t)};
            out[kept++]=edge;
            if (split) outside[rejected++]=edge;
        }
        if (db>=0) {
            if (kept==maxPoints) return {0,0};
            out[kept++]=b;
        }
        if (split && db<=0) {
            if (rejected==maxPoints) return {0,0};
            outside[rejected++]=b;
        }
    }
    in=out;
    return {kept,rejected};
}

float depth(const Vec3f& v) {
    return (v.x-s_cameraPos.x)*s_cameraDir.x + (v.y-s_cameraPos.y)*s_cameraDir.y +
           (v.z-s_cameraPos.z)*s_cameraDir.z;
}

void ambient(int value) {
    s_sectorAmbient = s_flatLighting ? s_flatAmbient : value;
    s_scaledAmbient = (s_sectorAmbient>>1) + (s_sectorAmbient>>2) + (s_sectorAmbient>>3);
}

void appendPolygon(Batch& batch, const Point* points, int n) {
    const unsigned base = batch.vertices.size();
    for (int i=0;i<n;++i) {
        const Point& p = points[i];
        Vertex v(p.p.x,p.p.y,p.s,p.t);
        v.z = p.p.z;
        batch.vertices.push_back(v);
        if (i>=2) {
            batch.indices.push_back(GLushort(base));
            batch.indices.push_back(GLushort(base+i-1));
            batch.indices.push_back(GLushort(base+i));
        }
    }
}

using namespace PinedraLights;
std::unordered_map<const void*,int> lightProfiles;
unsigned geometryVersion=1;
bool rebuildNearby=true;
}

void invalidateLightGeometry(bool boundsChanged) {
    ++geometryVersion;
    if (boundsChanged) rebuildNearby=true;
}

void registerLightAsset(const void* asset,const char* name) {
    for (int i=0;i<profileCount;++i) {
        if (!strcasecmp(name,profiles[i].name)) {
            lightProfiles[asset]=i;
            return;
        }
    }
}

void releaseLightAsset(const void* asset) {
    lightProfiles.erase(asset);
}

namespace {
struct Light {
    Vec3f pos;
    RSector* sector;
    const void* owner;
    int profile;
    float intensity, score;
};
constexpr unsigned maxLights=12, maxLightSectors=16;
static_assert(maxLights<=16,"Each sector uses one 16-bit light mask");
Light lights[maxLights];
unsigned lightCount;
std::vector<uint16_t> sectorLights;
Batch illumination;
// For material-aware lights the first UV set addresses the light atlas,
// the second addresses the original surface, including its world offset.
struct LitSurface {
    Material material;
    unsigned first, count;
};
bool lightMaterials, lightShadows;
std::vector<Shadow> shadows[maxLights];
// The same sector mask and world-space shadow planes can be reused as
// the camera moves. Keep sector indices only, never pointers into a save.
struct LightReach {
    unsigned version, count;
    int sectors[maxLightSectors];
    Vec3f pos;
    float radius;
    bool shadowed;
};
LightReach reach[maxLights];
std::vector<std::array<float,2>> surfaceUV;
std::vector<LitSurface> litSurfaces;
GLuint lightAtlas;
std::vector<Batch> actorBatches;
unsigned actorCount, actorCurrent;
bool lightActors;
uint32_t weaponTint;

// Like TFE's handleLightingSprite, sample at the billboard centre. Use the
// unclipped centre so a sprite seen through two portals has one colour.
uint32_t actorTint(const RSector* sector, Vec3f pos, const void* owner) {
    if (!sector || unsigned(sector->index)>=sectorLights.size()) return 0;
    float rgb[3]={};
    unsigned bits=sectorLights[sector->index];
    while (bits) {
        const unsigned k=__builtin_ctz(bits);
        const Light& l=lights[k];
        bits&=bits-1;
        if (l.owner==owner) continue;
        const Profile& p=profiles[l.profile];
        const float dx=l.pos.x-pos.x, dy=l.pos.y-pos.y, dz=l.pos.z-pos.z;
        const float d2=dx*dx+dy*dy+dz*dz;
        if (d2>=p.radius*p.radius) continue;
        if (lightShadows && std::any_of(shadows[k].begin(),shadows[k].end(),
            [&](const Shadow& shadow){return shadow.contains(pos.x,pos.y,pos.z);})) continue;
        const float f=falloff(std::sqrt(d2),p.inner,p.radius);
        const float a=l.intensity*p.amp*attenuation(f);
        for (int c=0;c<3;++c) rgb[c]+=a*(p.center[c]+f*(p.edge[c]-p.center[c]));
    }
    return packTint(rgb);
}

// A depth-equal pass lights only visible texels. Keep transparent edges
// and fullbright palette entries out of the reflected colour.
void reflectLight(const Batch& batch, const uint32_t* palette, const Vertex* vertices) {
    Material m=batch.material;
    m.light=nullptr;
    m.reflectance=true;
    bindMaterial(m,palette);
    glDepthMask(GL_FALSE);
    glDepthFunc(GL_EQUAL);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE,GL_ONE);
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
    glColorPointer(4,GL_UNSIGNED_BYTE,sizeof(Vertex),&vertices->color);
    glVertexPointer(4,GL_FLOAT,sizeof(Vertex),&vertices->x);
    glTexCoordPointer(2,GL_FLOAT,sizeof(Vertex),&vertices->s);
    glDrawElements(GL_TRIANGLES,int(batch.indices.size()),GL_UNSIGNED_SHORT,batch.indices.data());
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_REPLACE);
    glDisable(GL_BLEND);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
}

// Adapted from true_color_renderer lighting_traversePortals. Only cross
// actual open adjoins touched by the light sphere. Each sector is visited
// once per light, even when several portals lead to the same room.
void propagate(unsigned index) {
    const auto& light=lights[index];
    const auto& pos=light.pos;
    const float radius=profiles[light.profile].radius;
    const uint16_t bit=uint16_t(1u<<index);
    auto& cache=reach[index];
    if (cache.version==geometryVersion && cache.count &&
        cache.sectors[0]==light.sector->index && cache.shadowed==lightShadows &&
        cache.radius==radius && cache.pos.x==pos.x && cache.pos.y==pos.y && cache.pos.z==pos.z) {
        for (unsigned i=0;i<cache.count;++i) sectorLights[cache.sectors[i]]|=bit;
        return;
    }
    cache.version=geometryVersion;
    cache.pos=pos;
    cache.radius=radius;
    cache.shadowed=lightShadows;
    cache.sectors[0]=light.sector->index;
    sectorLights[light.sector->index] |= bit;
    unsigned& count=cache.count;
    count=1;
    if (lightShadows) shadows[index].clear();
    for (unsigned i=0;i<count;++i) {
        const auto* sector=&s_levelState.sectors[cache.sectors[i]];
        const float ceil=fixed16ToFloat(sector->ceilingHeight)-pos.y;
        const float floor=fixed16ToFloat(sector->floorHeight)-pos.y;
        for (int k=0;k<sector->wallCount;++k) {
            const RWall& w=sector->walls[k];
            const RSector* next=w.nextSector;
            if (lightShadows) {
                auto cast=[&](float lo,float hi) {
                    Shadow volume;
                    if (volume.build(fixed16ToFloat(w.w0->x)-pos.x,fixed16ToFloat(w.w0->z)-pos.z,
                                     fixed16ToFloat(w.w1->x)-pos.x,fixed16ToFloat(w.w1->z)-pos.z,
                                     lo,hi,radius)) {
                        volume.toWorld(pos.x,pos.y,pos.z);
                        shadows[index].push_back(volume);
                    }
                };
                if (!next || next->ceilingHeight>=next->floorHeight) cast(ceil,floor);
                else {
                    cast(ceil,std::min(floor,fixed16ToFloat(next->ceilingHeight)-pos.y));
                    cast(std::max(ceil,fixed16ToFloat(next->floorHeight)-pos.y),floor);
                }
            }
            if (count==maxLightSectors || !next || unsigned(next->index)>=sectorLights.size() ||
                (sectorLights[next->index]&bit)) continue;
            const float top=fixed16ToFloat(std::max(sector->ceilingHeight,next->ceilingHeight))-pos.y;
            const float bottom=fixed16ToFloat(std::min(sector->floorHeight,next->floorHeight))-pos.y;
            if (!reaches(fixed16ToFloat(w.w0->x)-pos.x,fixed16ToFloat(w.w0->z)-pos.z,
                         fixed16ToFloat(w.w1->x)-pos.x,fixed16ToFloat(w.w1->z)-pos.z,top,bottom,radius)) continue;
            sectorLights[next->index] |= bit;
            cache.sectors[count++]=next->index;
            if (!lightShadows && count==maxLightSectors) return;
        }
    }
}

// Read live object positions and animation frames. No extra light objects
// in the simulation or save format, including on quickloads and pickups.
void collectLights(bool enabled) {
    lightCount=0;
    illumination.vertices.clear();
    illumination.indices.clear();
    surfaceUV.clear();
    litSurfaces.clear();
    if (!enabled || lightProfiles.empty()) return;
    sectorLights.assign(s_levelState.sectorCount,0);
    constexpr float range=96, fadeStart=72;
    // Keep an extra border around the camera. Any sector which can enter
    // range before the next rebuild is in this list, even after a teleport.
    static std::vector<unsigned> nearby;
    static float anchorX,anchorZ;
    constexpr float border=24;
    if (rebuildNearby || std::abs(s_cameraPos.x-anchorX)>border || std::abs(s_cameraPos.z-anchorZ)>border) {
        nearby.clear();
        anchorX=s_cameraPos.x;
        anchorZ=s_cameraPos.z;
        for (unsigned i=0;i<s_levelState.sectorCount;++i) {
            const RSector& room=s_levelState.sectors[i];
            if (room.objectCapacity && fixed16ToFloat(room.boundsMin.x)<=anchorX+range+border &&
                fixed16ToFloat(room.boundsMax.x)>=anchorX-range-border &&
                fixed16ToFloat(room.boundsMin.z)<=anchorZ+range+border &&
                fixed16ToFloat(room.boundsMax.z)>=anchorZ-range-border) nearby.push_back(i);
        }
        rebuildNearby=false;
    }
    for (unsigned i : nearby) {
        RSector& sector=s_levelState.sectors[i];
        if (!sector.objectCount || unsigned(sector.index)>=sectorLights.size()) continue;
        if (fixed16ToFloat(sector.boundsMin.x)>s_cameraPos.x+range ||
            fixed16ToFloat(sector.boundsMax.x)<s_cameraPos.x-range ||
            fixed16ToFloat(sector.boundsMin.z)>s_cameraPos.z+range ||
            fixed16ToFloat(sector.boundsMax.z)<s_cameraPos.z-range) continue;
        int left=sector.objectCount;
        for (int j=0;left && j<sector.objectCapacity;++j) {
            const auto* obj=sector.objectList[j];
            if (!obj) continue;
            --left;
            if (!(obj->flags&OBJ_FLAG_NEEDS_TRANSFORM) || !obj->ptr) continue;
            auto asset=lightProfiles.find(obj->ptr);
            if (asset==lightProfiles.end()) continue;
            const auto& p=profiles[asset->second];
            if (!p.emits(obj->anim)) continue;
            const Vec3f pos={fixed16ToFloat(obj->posWS.x),fixed16ToFloat(obj->posWS.y)+p.offsetY,
                             fixed16ToFloat(obj->posWS.z)};
            if (depth(pos)<-p.radius) continue;
            const float x=pos.x-s_cameraPos.x,y=pos.y-s_cameraPos.y,z=pos.z-s_cameraPos.z;
            const float dist2=x*x+y*y+z*z;
            if (dist2>=range*range) continue;
            float intensity=std::min(1.f,(range*range-dist2)/(range*range-fadeStart*fadeStart));
            if (p.source==Source::Explosion && obj->type==OBJ_TYPE_SPRITE) {
                const auto* anim=WAX_AnimPtr(obj->wax,obj->anim&31);
                if (anim && anim->frameCount>0)
                    intensity*=std::max(0.f,1.f-float(obj->frame)/anim->frameCount);
            }
            if (intensity<=0) continue;
            // Keep short-lived moving lights competitive with large static lamps.
            const float weight=(p.source==Source::Explosion || (obj->entityFlags&ETFLAG_PROJECTILE)) ? 4.f : 1.f;
            const float score=weight*intensity*p.amp*p.radius*p.radius/(16+dist2);
            unsigned k=lightCount;
            while (k && score>lights[k-1].score) {
                if (k<maxLights) lights[k]=lights[k-1];
                --k;
            }
            if (k==maxLights) continue;
            lights[k]={pos,&sector,obj,asset->second,intensity,score};
            if (lightCount<maxLights) ++lightCount;
        }
    }
    for (unsigned i=0;i<lightCount;++i) propagate(i);
}


// Subtract a shadow volume from a convex receiver. Each successive plane
// peels off a lit piece and passes the inside to the next plane. The final
// intersection stays unlit. Positions and both texture projections remain
// continuous at the cuts. Bound fragmentation in complex custom levels.
template<class Emit>
void clipShadows(unsigned lightIndex,const Point* polygon,int n,Emit emitPiece) {
    if (!lightShadows || shadows[lightIndex].empty()) return emitPiece(polygon,n);
    static std::array<std::vector<Point>,32> pieces;
    static Point work[2][maxPoints],outside[maxPoints];
    pieces[0].assign(polygon,polygon+n);
    unsigned used=1;
    for (const Shadow& shadow : shadows[lightIndex]) {
        const auto& planes=shadow.planes;
        // New pieces are outside this volume. Only visit the original set.
        for (int j=int(used)-1;j>=0;--j) {
            const auto& piece=pieces[j];
            bool disjoint=false;
            for (const auto& plane : planes) {
                bool inside=false;
                for (const auto& v : piece)
                    if (planeDistance(plane,v.p)>0) { inside=true; break; }
                if (!inside) { disjoint=true; break; }
            }
            if (disjoint) continue;
            const Point* in=piece.data();
            int count=int(piece.size());
            const unsigned start=used;
            for (int i=0;i<5 && count>=3;++i) {
                const auto& p=planes[i];
                const Cut cut=clipPlane<true>(in,count,work,p,outside);
                count=cut.inside;
                const int out=cut.outside;
                if (out>=3) {
                    if (used==pieces.size()) { count=0; break; }
                    pieces[used++].assign(outside,outside+out);
                }
            }
            if (count<3) {
                used=start; // no intersection or out of space, keep original
            } else {
                --used;
                if (unsigned(j)!=used) pieces[j].swap(pieces[used]);
            }
        }
        if (!used) return;
    }
    for (unsigned j=0;j<used;++j) emitPiece(pieces[j].data(),int(pieces[j].size()));
}

// Project the cross section of each light sphere onto the visible surface.
// Intersect it with the portal-clipped polygon before rasterization so a
// small light on a long wall costs only the pixels near the source.
void projectLights(const Material& material,const RSector& sector,const Point* polygon,int n,bool flat) {
    if (unsigned(sector.index)>=sectorLights.size()) return;
    unsigned bits=sectorLights[sector.index];
    if (!bits) return;
    const auto& origin=polygon[0].p;
    Vec3f u={1,0,0}, v={0,0,1}, normal={0,1,0};
    if (!flat) {
        float dx=0,dz=0,len=0;
        for (int i=1;i<n;++i) {
            dx=polygon[i].p.x-origin.x;
            dz=polygon[i].p.z-origin.z;
            len=dx*dx+dz*dz;
            if (len>1e-8f) break;
        }
        if (len<=1e-8f) return;
        const float inv=1/std::sqrt(len);
        u={dx*inv,0,dz*inv}; v={0,1,0}; normal={-u.z,0,u.x};
    }
    auto dot=[](Vec3f a,Vec3f b){return a.x*b.x+a.y*b.y+a.z*b.z;};
    const float plane=dot(normal,origin);
    const float sideSign=dot(normal,s_cameraPos)>=plane ? 1.f : -1.f;
    static Point work[2][maxPoints];
    while (bits) {
        const unsigned k=__builtin_ctz(bits);
        bits&=bits-1;
        const auto& light=lights[k];
        const auto& p=profiles[light.profile];
        const float h=(dot(normal,light.pos)-plane)*sideSign;
        if (h<-.05f || h>=p.radius) continue;
        const float strength=light.intensity*attenuation(falloff(h,p.inner,p.radius));
        // A mid-grey surface should reflect roughly the untextured intensity.
        const unsigned value=unsigned((lightMaterials ? 250 : 125)*strength+.5f);
        if (!value) continue;
        const float radius=std::sqrt(p.radius*p.radius-h*h);
        const float x=dot(light.pos,u),y=dot(light.pos,v);
        const Vec4f bounds[]={{u.x,u.y,u.z,radius-x},{-u.x,-u.y,-u.z,radius+x},
                              {v.x,v.y,v.z,radius-y},{-v.x,-v.y,-v.z,radius+y}};
        const Point* in=polygon;
        int count=n;
        for (int b=0;b<4 && count>=3;++b) {
            count=clipPlane<false>(in,count,work,bounds[b]).inside;
        }
        if (count<3) continue;
        const float s=(light.profile%columns+.5f)/columns;
        const float t=(light.profile/columns+.5f)/columns;
        const float scale=(tile-2)/(2.f*side*radius);
        clipShadows(k,in,count,[&](const Point* vertices,int vertexCount) {
            if (illumination.vertices.size()+vertexCount>65536) return;
            const unsigned first=illumination.vertices.size();
            if (lightMaterials) {
                if (litSurfaces.empty() || !(litSurfaces.back().material==material))
                    litSurfaces.push_back({material,unsigned(illumination.indices.size()),0});
                litSurfaces.back().count+=3*(vertexCount-2);
                for (int i=0;i<vertexCount;++i) surfaceUV.push_back({vertices[i].s,vertices[i].t});
            }
            appendPolygon(illumination,vertices,vertexCount);
            for (unsigned i=first;i<illumination.vertices.size();++i) {
                Vertex& a=illumination.vertices[i];
                const Vec3f pos={a.x,a.y,a.z};
                a.s=s+(dot(pos,u)-x)*scale;
                a.t=t+(dot(pos,v)-y)*scale;
                a.color=0xff000000u | (0x010101u*value);
            }
        });
    }
}

void drawLights(const uint32_t* palette) {
    if (illumination.indices.empty()) return;
    if (!lightAtlas) {
        std::vector<uint32_t> pixels(side*side,0xff000000u);
        for (int i=0;i<profileCount;++i)
            for (int y=0;y<tile;++y)
                for (int x=0;x<tile;++x)
                    pixels[(i/columns*tile+y)*side+i%columns*tile+x]=texel(profiles[i],x,y);
        glGenTextures(1,&lightAtlas);
        glBindTexture(GL_TEXTURE_2D,lightAtlas);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,side,side,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    }
    glBindTexture(GL_TEXTURE_2D,lightAtlas);
    glDepthMask(GL_FALSE);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1,-1);
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE,GL_ONE);
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
    const auto& a=illumination.vertices.front();
    glColorPointer(4,GL_UNSIGNED_BYTE,sizeof(Vertex),&a.color);
    glVertexPointer(4,GL_FLOAT,sizeof(Vertex),&a.x);
    glTexCoordPointer(2,GL_FLOAT,sizeof(Vertex),&a.s);
    if (litSurfaces.empty()) {
        glDrawElements(GL_TRIANGLES,int(illumination.indices.size()),GL_UNSIGNED_SHORT,illumination.indices.data());
    } else {
        glActiveTexture(GL_TEXTURE1);
        glClientActiveTexture(GL_TEXTURE1);
        glEnable(GL_TEXTURE_2D);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexCoordPointer(2,GL_FLOAT,sizeof(surfaceUV[0]),surfaceUV.data());
        glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
        for (const auto& range : litSurfaces) {
            Material m=range.material;
            m.reflectance=true;
            bindMaterial(m,palette);
            glDrawElements(GL_TRIANGLES,range.count,GL_UNSIGNED_SHORT,illumination.indices.data()+range.first);
        }
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisable(GL_TEXTURE_2D);
        glClientActiveTexture(GL_TEXTURE0);
        glActiveTexture(GL_TEXTURE0);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_ALPHA_TEST);
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_REPLACE);
}

void emit(const Material& material, const Point* points, int n) {
    appendPolygon(batchFor(material,n),points,n);
    triangles += n-2;
}

struct MaskGeometry {
    std::vector<Batch> list;
    unsigned used = 0, current = 0;
    bool same(const MaskGeometry& other) const {
        if (used!=other.used) return false;
        for (unsigned i=0; i<used; ++i) {
            const Batch& a=list[i];
            const Batch& b=other.list[i];
            if (!(a.material==b.material) || a.vertices.size()!=b.vertices.size() ||
                a.indices.size()!=b.indices.size() ||
                memcmp(a.vertices.data(),b.vertices.data(),a.vertices.size()*sizeof(Vertex)) ||
                memcmp(a.indices.data(),b.indices.data(),a.indices.size()*sizeof(GLushort))) return false;
        }
        return true;
    }
};
// Keep the geometry that produced the current glow until a new mask is
// actually drawn. A paused or skipped frame must not overwrite that input.
MaskGeometry maskBuffers[2];
MaskGeometry *maskGeometry, *previousMask;
struct MaskView {
    Mat3 camera;
    Vec3f position;
    float focalX, focalY, spread, aspect;
    unsigned palette;
    GLint minFilter, magFilter;
};
MaskView previousView;

void emitMask(const Material& material, const Point* points, int n) {
    auto& g=*maskGeometry;
    appendPolygon(batchFor(material,n,g.list,g.used,g.current),points,n);
}

// Fixed-function GL has one palette per texture. Break long surfaces only
// where the Jedi distance ramp actually changes their colormap row. Adjacent
// floor triangles then agree on illumination at the shared edge.
float breaks[160];
int breakCount;
bool smoothLighting;
void lightBreaks(bool smooth) {
    smoothLighting=smooth;
    static bool lastSmooth=false, valid=false;
    static u8 lastRamp[128];
    if (valid && smooth==lastSmooth && (smooth ||
        (s_lightSourceRamp && !memcmp(lastRamp,s_lightSourceRamp,sizeof(lastRamp))))) return;
    valid=smooth || s_lightSourceRamp;
    lastSmooth=smooth;
    if (smooth) {
        // Sample the short headlamp ramp more densely than distant fog.
        breakCount=0;
        for (int i=1;i<=8;++i) breaks[breakCount++]=4.f*i;
        for (int i=3;i<=22;++i) breaks[breakCount++]=16.f*i;
        return;
    }
    if (s_lightSourceRamp) memcpy(lastRamp,s_lightSourceRamp,sizeof(lastRamp));
    breakCount=0;
    for (int i=1;i<128;++i) {
        if (i==64 || (s_lightSourceRamp && s_lightSourceRamp[i]!=s_lightSourceRamp[i-1]))
            breaks[breakCount++]=i*.25f;
    }
    for (int i=2;i<=22;++i) breaks[breakCount++]=16.f*i;
}

void emitGradient(Material m, const Point* points, int n, float nearZ, float farZ, const u8* farLight) {
    if (n<3) return;
    if (!farLight || m.light==farLight) return emit(m,points,n);
    m.farLight=farLight;
    auto& batch=batchFor(m,n);
    const auto first=batch.vertices.size();
    appendPolygon(batch,points,n);
    for (int i=0;i<n;++i)
        batch.vertices[first+i].color=gradientWeight(depth(points[i].p),nearZ,farZ);
    triangles+=n-2;
}

template<bool smooth>
void surface(Material material, const Point* points, int n, int light) {
    static Point sides[2][maxPoints], nearSide[maxPoints];
    float z0=depth(points[0].p), z1=z0;
    for (int i=1;i<n;++i) {
        float z=depth(points[i].p);
        z0=std::min(z,z0);
        z1=std::max(z,z1);
    }
    int start=0;
    while (start<breakCount && breaks[start]<=z0) ++start;
    float nearZ=start ? breaks[start-1] : 0;
    material.light=RClassic_Float::computeLighting(smooth ? nearZ : z0,light);
    const Vec3f d=s_cameraDir;
    const float eye=d.x*s_cameraPos.x+d.y*s_cameraPos.y+d.z*s_cameraPos.z;
    const u8* lookAhead=nullptr;
    bool cached=false;
    for (int i=start;i<breakCount;++i) {
        const float z=breaks[i];
        if (!smooth && z>=z1) break;
        const u8* next=(smooth && cached) ? lookAhead : RClassic_Float::computeLighting(z,light);
        if (smooth && z>=z1) return emitGradient(material,points,n,nearZ,z,next);
        cached=false;
        if (next==material.light) {
            if (!smooth || i+1==breakCount) continue;
            // Keep the start of a gradient at the last equal sample.
            // Null is a valid (full brightness) light row.
            lookAhead=RClassic_Float::computeLighting(breaks[i+1],light);
            cached=true;
            if (next==lookAhead) {
                nearZ=z;
                continue;
            }
        }
        const Cut cut=clipPlane<true>(points,n,sides,Vec4f{d.x,d.y,d.z,-eye-z},nearSide);
        if (smooth) emitGradient(material,nearSide,cut.outside,nearZ,z,next);
        else if (cut.outside>=3) emit(material,nearSide,cut.outside);
        nearZ=z;
        n=cut.inside;
        if (n<3) return;
        material.light=next;
    }
    emit(material,points,n);
}

int clipToPortal(const Point*& points, int n) {
    static Point work[2][maxPoints];
    const Frustum* f = frustum_getBack();
    for (unsigned i=0;i<f->planeCount;++i) {
        n=clipPlane<false>(points,n,work,f->planes[i]).inside;
        if (n<3) return 0;
    }
    return n;
}

bool polygon(Material material, const Point* points, int n, int light=0, bool full=false, bool distanceBands=false, const RSector* receiver=nullptr, bool horizontal=false, uint32_t tint=0) {
    if (n<3 || n>32) return false;
    n=clipToPortal(points,n);
    if (!n) return false;
    if (tint) {
        auto& batch=batchFor(material,n,actorBatches,actorCount,actorCurrent);
        const auto first=batch.vertices.size();
        appendPolygon(batch,points,n);
        for (auto i=first;i<batch.vertices.size();++i) batch.vertices[i].color=tint;
    }
    if (lightCount && receiver && !material.masked) projectLights(material,*receiver,points,n,horizontal);
    if (maskGeometry && material.layout!=Layout::Sky) emitMask(material,points,n);
    if (distanceBands && !full) {
        if (smoothLighting) surface<true>(material,points,n,light);
        else surface<false>(material,points,n,light);
        return true;
    }
    if (!full) {
        float z = 0;
        for (int i=0;i<n;++i) z += depth(points[i].p);
        material.light = RClassic_Float::computeLighting(z/n,light);
    }
    emit(material,points,n);
    return true;
}

void flat(const RSector* sector,const TextureData* tex, Vec2f a, Vec2f b, float height, vec2_fixed offset) {
    if (!supported(tex)) return;
    auto vertex = [&](float x,float z) -> Point {
        return {{x,height,z}, (z-fixed16ToFloat(offset.z))*8/tex->height,
                (fixed16ToFloat(offset.x)-x)*8/tex->width};
    };
    // Each visible edge sweeps a triangle back to the eye's XZ. The
    // portal's near plane removes the part in the preceding sector.
    Point tri[] = {vertex(a.x,a.z), vertex(b.x,b.z), vertex(s_cameraPos.x,s_cameraPos.z)};
    polygon({tex->image,nullptr,tex->width,tex->height},tri,3,0,false,true,sector,true);
}

// Fixed-function equivalent of the desktop cylindrical sky lookup.
// The image is sampled on a camera-centred cylinder, with clamped poles.
const TextureData* skyTexture;
vec2_fixed skyOffset;
void skyCylinder() {
    if (!skyTexture) return;
    const auto& t=*skyTexture;
    fixed16_16 px,py;
    getSkyParallax(&px,&py);
    const float h=fixed16ToFloat(py);
    const float radius=512;
    const float slope=0.78539816f*(h<1024 ? 1.5f : 1.f);
    const float cap=1.f/slope;
    const float heights[]={-4.f,-cap,cap,4.f};
    constexpr int steps=64;
    static const auto ring=[](){
        std::array<Vec2f,steps+1> points{};
        for (int i=0;i<steps;++i) {
            float a=6.283185307f*i/steps;
            points[i]={sinf(a),cosf(a)};
        }
        points[steps]=points[0];
        return points;
    }();
    auto vertex=[&](int i,float y)->Point {
        float v=100.f+(100.f+h/8)*std::min(.9921875f,std::max(-.9921875f,slope*y));
        float u=fixed16ToFloat(px)*i/steps+fixed16ToFloat(skyOffset.x);
        return {{s_cameraPos.x+radius*ring[i].x,s_cameraPos.y+radius*y,s_cameraPos.z+radius*ring[i].z},
                -(v+fixed16ToFloat(skyOffset.z))/t.height,u/t.width};
    };
    for (int i=0;i<steps;++i) {
        for (int j=0;j<3;++j) {
            Point quad[]={vertex(i,heights[j]),vertex(i+1,heights[j]),vertex(i+1,heights[j+1]),vertex(i,heights[j+1])};
            polygon({t.image,nullptr,t.width,t.height,nullptr,false,Layout::Sky},quad,4,0,true);
        }
    }
}

void segment(RSector* sector, GPUCachedSector* cached, SegmentClipped* edge, bool solid) {
    RWall& w = sector->walls[edge->seg->id];
    w.seen = JTRUE;
    ambient(floor16(sector->ambient));
    const Vec2f a=edge->v0, b=edge->v1;
    const float top=cached->ceilingHeight, bottom=cached->floorHeight;
    if (!skyTexture && (sector->flags1 & SEC_FLAGS1_EXTERIOR) && sector->ceilTex && supported(*sector->ceilTex)) {
        skyTexture=*sector->ceilTex;
        skyOffset=sector->ceilOffset;
    }
    if (!skyTexture && (sector->flags1 & SEC_FLAGS1_PIT) && sector->floorTex && supported(*sector->floorTex)) {
        skyTexture=*sector->floorTex;
        skyOffset=sector->floorOffset;
    }
    if (sector->floorTex && bottom>s_cameraPos.y && !(sector->flags1 & SEC_FLAGS1_PIT))
        flat(sector,*sector->floorTex,a,b,bottom,sector->floorOffset);
    if (sector->ceilTex && top<s_cameraPos.y && !(sector->flags1 & SEC_FLAGS1_EXTERIOR))
        flat(sector,*sector->ceilTex,a,b,top,sector->ceilOffset);

    if (solid || ((sector->flags1 & SEC_FLAGS1_NOWALL_DRAW) &&
        (sector->flags1 & (SEC_FLAGS1_PIT|SEC_FLAGS1_EXTERIOR)))) return;
    const float x=fixed16ToFloat(w.w0->x), z=fixed16ToFloat(w.w0->z);
    const float dx=fixed16ToFloat(w.w1->x)-x, dz=fixed16ToFloat(w.w1->z)-z;
    const float len2=dx*dx+dz*dz;
    if (len2<1e-10f) return;
    const float scale=fixed16ToFloat(w.length)*8/len2;
    const float ua=((a.x-x)*dx+(a.z-z)*dz)*scale, ub=((b.x-x)*dx+(b.z-z)*dz)*scale;
    auto panel = [&](const TextureData* tex, vec2_fixed off, float y0, float y1, float base,
                     bool masked, bool sign) {
        if (y0>=y1) return;
        const int light = floor16(w.wallLight);
        auto face = [&](const TextureData* t, Vec2f l, Vec2f r, float hi, float lo,
                        float u0, float u1, float v0, float v1, bool decal) {
            Point quad[] = {{{l.x,hi,l.z},v0,u0},{{r.x,hi,r.z},v0,u1},
                            {{r.x,lo,r.z},v1,u1},{{l.x,lo,l.z},v1,u0}};
            polygon({t->image,nullptr,t->width,t->height,nullptr,masked || decal,
                    decal ? Layout::Sign : Layout::World},quad,4,light,decal && (w.flags1 & WF1_ILLUM_SIGN),true,sector);
        };
        float u0=ua+fixed16ToFloat(off.x), u1=ub+fixed16ToFloat(off.x);
        if (supported(tex)) {
            const float flip=(w.flags1 & WF1_FLIP_HORIZ) ? -1.0f : 1.0f;
            const float v=fixed16ToFloat(off.z);
            face(tex,a,b,y0,y1,flip*u0/tex->width,flip*u1/tex->width,
                ((base-y0)*8+v)/tex->height,((base-y1)*8+v)/tex->height,false);
        }
        if (!sign || !w.signTex || !supported(*w.signTex) || u1<=u0) return;
        const TextureData* t=*w.signTex;
        u0-=fixed16ToFloat(w.signOffset.x);
        u1-=fixed16ToFloat(w.signOffset.x);
        float start=std::max(0.f,u0), end=std::min(float(t->width),u1);
        float origin=base+fixed16ToFloat(w.signOffset.z)/8;
        float hi=std::max(y0,origin-t->height/8.f), lo=std::min(y1,origin);
        if (end<=start || hi>=lo) return;
        auto at=[&](float u)->Vec2f {
            const float f=(u-u0)/(u1-u0);
            return {a.x+f*(b.x-a.x),a.z+f*(b.z-a.z)};
        };
        face(t,at(start),at(end),hi,lo,start/t->width,end/t->width,
            (origin-hi)*8/t->height,(origin-lo)*8/t->height,true);
    };
    RSector* next=w.nextSector;
    if (!next) {
        panel(w.midTex,w.midOffset,top,bottom,bottom,false,true);
        return;
    }
    float nt=fixed16ToFloat(next->ceilingHeight), nb=fixed16ToFloat(next->floorHeight);
    if ((w.drawFlags&::WDF_TOP) && !(next->flags1 & SEC_FLAGS1_EXT_ADJ))
        panel(w.topTex,w.topOffset,top,std::min(bottom,nt),nt,false,!(w.drawFlags&::WDF_BOT));
    if ((w.drawFlags&::WDF_BOT) && !(next->flags1 & SEC_FLAGS1_EXT_FLOOR_ADJ))
        panel(w.botTex,w.botOffset,std::max(top,nb),bottom,bottom,false,true);
    if (w.flags1 & WF1_ADJ_MID_TEX)
        panel(w.midTex,w.midOffset,std::max(top,nt),std::min(bottom,nb),std::min(bottom,nb),true,false);
}

void target(void* obj) {
    for (int i=0;i<s_drawnObjCount;++i) if (s_drawnObj[i]==obj) return;
    if (s_drawnObjCount<MAX_DRAWN_OBJ_STORE) s_drawnObj[s_drawnObjCount++]=static_cast<SecObject*>(obj);
}

Batch lasers;
GLuint laserTexture;
float laserFocal;

bool queueLaser(void* obj, const JediModel* mesh, const std::vector<Vec3f>& verts) {
    // Both stock 3DOs are diamonds, from vertex 0 to vertex 2 along local Z.
    // Leave replacement meshes and unrelated projectiles on the model path.
    if (verts.size()!=4 || mesh->vertices[0].z!=0 || mesh->vertices[2].z<=0) return false;
    const auto asset=lightProfiles.find(mesh);
    if (asset==lightProfiles.end()) return false;
    const Source source=profiles[asset->second].source;
    if (source!=Source::RedBolt && source!=Source::GreenBolt) return false;

    PinedraLasers::Beam beam;
    if (!PinedraLasers::expand(beam,verts[0],verts[2],s_cameraPos,s_cameraRight,s_cameraMtx.m1,
                              depth(verts[0]),depth(verts[2]),laserFocal)) return true;
    const float t=source==Source::GreenBolt ? .5f : 0;
    const Point quad[]={{beam.corner[0],0,t},{beam.corner[1],1,t},
                        {beam.corner[2],1,t+.5f},{beam.corner[3],0,t+.5f}};
    const Point* points=quad;
    const int n=clipToPortal(points,4);
    if (!n) return true;
    const auto first=lasers.vertices.size();
    if (first+n>65536) return false;
    appendPolygon(lasers,points,n);
    for (auto k=first;k<lasers.vertices.size();++k)
        lasers.vertices[k].color=0xffffffu | (beam.opacity<<24);
    triangles+=n-2;
    target(obj);
    return true;
}

// One blended pass after opaque geometry, cutouts and lighting. Keep depth
// testing on, but don't let the transparent fringe occlude another shot.
void drawLasers() {
    if (lasers.indices.empty()) return;
    if (!laserTexture) {
        using namespace PinedraLasers;
        u32 pixels[2*width*height];
        for (int y=0;y<2*height;++y)
            for (int x=0;x<width;++x)
                pixels[y*width+x]=PinedraLasers::texel(x,y%height,y>=height);
        glGenTextures(1,&laserTexture);
        glBindTexture(GL_TEXTURE_2D,laserTexture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,width,2*height,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    } else glBindTexture(GL_TEXTURE_2D,laserTexture);
    glDepthMask(GL_FALSE);
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
    const auto& a=lasers.vertices.front();
    glColorPointer(4,GL_UNSIGNED_BYTE,sizeof(Vertex),&a.color);
    glVertexPointer(4,GL_FLOAT,sizeof(Vertex),&a.x);
    glTexCoordPointer(2,GL_FLOAT,sizeof(Vertex),&a.s);
    glDrawElements(GL_TRIANGLES,int(lasers.indices.size()),GL_UNSIGNED_SHORT,lasers.indices.data());
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_REPLACE);
    glDisable(GL_BLEND);
    glEnable(GL_ALPHA_TEST);
    glDepthMask(GL_TRUE);
}

// Material indices and UVs come directly from the loaded 3DO. Transform
// once per object so the portal planes can clip faces in world space.
void drawMesh(void* obj, JediModel* mesh, Vec3f pos, fixed16_16* transform, int light,
           Vec2f floorOffset, Vec2f ceilOffset) {
    if (!mesh || !mesh->vertices || mesh->vertexCount<=0 ||
        !frustum_sphereInside(pos,fixed16ToFloat(mesh->radius))) return;
    static std::vector<Vec3f> verts;
    verts.resize(mesh->vertexCount);
    float m[9];
    for (int i=0;i<9;++i) m[i]=fixed16ToFloat(transform[i]);
    for (int i=0;i<mesh->vertexCount;++i) {
        const auto& v=mesh->vertices[i];
        float x=fixed16ToFloat(v.x), y=fixed16ToFloat(v.y), z=fixed16ToFloat(v.z);
        verts[i]={pos.x+x*m[0]+y*m[1]+z*m[2],pos.y+x*m[3]+y*m[4]+z*m[5],pos.z+x*m[6]+y*m[7]+z*m[8]};
    }
    if (laserFocal>0 && queueLaser(obj,mesh,verts)) return;
    static const auto colors=[](){
        std::array<u8,256> entries{};
        for (int i=0;i<256;++i) entries[i]=u8(i);
        return entries;
    }();
    if (mesh->flags & MFLAG_DRAW_VERTICES) {
        // TFE's hologram shader expands each vertex along camera right and
        // world up. Scale by view depth to keep each dot the same screen size.
        if (!mesh->polygons || mesh->polygonCount < 1) return;
        const float t = (mesh->polygons[0].color + .5f) / 256.f;
        const Material dot{colors.data(), nullptr, 256, 1, nullptr, false, Layout::Hologram};
        const Frustum& frustum = *frustum_getBack();
        bool visible = false;
        for (const Vec3f& v : verts) {
            const float size = depth(v) * (.5f / 200.f);
            if (size <= 0) continue;
            const float x = s_cameraRight.x * size, z = s_cameraRight.z * size;
            const Point q[] = {
                {{v.x-x, v.y-size, v.z-z}, .5f, t}, {{v.x+x, v.y-size, v.z+z}, .5f, t},
                {{v.x+x, v.y+size, v.z+z}, .5f, t}, {{v.x-x, v.y+size, v.z-z}, .5f, t}
            };
            // Most dots fit entirely inside the portal. Bound the square by
            // its half diagonal and only clip quads near a plane.
            unsigned i = 0;
            while (i < frustum.planeCount && frustum_planeDist(&frustum.planes[i], &v) > 1.415f*size) ++i;
            if (i == frustum.planeCount) {
                if (maskGeometry) emitMask(dot,q,4);
                emit(dot, q, 4);
                visible = true;
            } else {
                visible |= polygon(dot, q, 4, 0, true);
            }
        }
        if (visible) target(obj);
        return;
    }
    ambient(light);
    const unsigned before=modelFaces;
    for (int i=0;i<mesh->polygonCount;++i) {
        const auto& face=mesh->polygons[i];
        if (!face.indices || face.vertexCount<3 || face.vertexCount>4) continue;
        const TextureData* tex=supported(face.texture) ? face.texture : nullptr;
        bool plane=face.shading==PSHADE_PLANE;
        if (!(plane || ((face.shading&PSHADE_TEXTURE) && face.uv))) tex=nullptr;
        Point q[4];
        int j=0;
        for (;j<face.vertexCount;++j) {
            int index=face.indices[j];
            if (index<0 || index>=mesh->vertexCount) break;
            Vec3f v=verts[index];
            if (tex && plane) {
                Vec2f off=v.y>s_cameraPos.y ? floorOffset : ceilOffset;
                q[j]={v,(v.z-off.z)*8/tex->height,(off.x-v.x)*8/tex->width};
            } else if (tex) {
                q[j]={v,fixed16ToFloat(face.uv[j].y)/tex->height,fixed16ToFloat(face.uv[j].x)/tex->width};
            } else {
                q[j]={v,.5f,(face.color+.5f)/256};
            }
        }
        if (j!=face.vertexCount) continue;
        Material mat=tex ? Material{tex->image,nullptr,tex->width,tex->height} :
                           Material{colors.data(),nullptr,256,1};
        if (polygon(mat,q,j)) ++modelFaces;
    }
    if (modelFaces>before) target(obj);
}

void billboard(const SpriteDrawFrame& f) {
    auto* cell=WAX_CellPtr(f.basePtr,f.frame);
    if (!cell || cell->sizeX<1 || cell->sizeX>1024 || cell->sizeY<1 || cell->sizeY>WAX_DECOMPRESS_SIZE) return;
    int w=padded(cell->sizeX), h=padded(cell->sizeY);
    float dx=f.v1.x-f.v0.x, dz=f.v1.z-f.v0.z;
    float len2=dx*dx+dz*dz;
    if (len2<=0) return;
    auto u = [&](Vec2f p) {
        float t=((p.x-f.v0.x)*dx+(p.z-f.v0.z)*dz)/len2;
        return (f.frame->flip?1-t:t)*cell->sizeX/w;
    };
    float bot=f.posY+fixed16ToFloat(f.frame->offsetY), top=bot-fixed16ToFloat(f.frame->heightWS);
    float v=float(cell->sizeY)/h;
    Point q[]={{{f.c0.x,top,f.c0.z},u(f.c0),v},{{f.c1.x,top,f.c1.z},u(f.c1),v},
               {{f.c1.x,bot,f.c1.z},u(f.c1),0},{{f.c0.x,bot,f.c0.z},u(f.c0),0}};
    ambient(floor16(f.curSector->ambient));
    uint32_t tint=0;
    if (lightActors && !f.fullbright) {
        const Vec3f centre={(f.v0.x+f.v1.x)*.5f,(top+bot)*.5f,(f.v0.z+f.v1.z)*.5f};
        tint=actorTint(f.curSector,centre,f.objPtr);
    }
    if (polygon({static_cast<const u8*>(f.basePtr),nullptr,w,h,cell,true},q,4,0,f.fullbright,false,nullptr,false,tint)) {
        ++sprites;
        target(f.objPtr);
    }
}
}

bool drawWorld3D(RSector* sector) {
    if (!active) return false;
    triangles=0;
    skyTexture=nullptr;
    const auto& g=*TFE_Settings::getGraphicsSettings();
    maskGeometry=nullptr;
    if (g.bloomEnabled && g.bloomStrength>0 && PinedraVideo::fixedGlow(s_colorMap)) {
        maskGeometry=previousMask==&maskBuffers[0] ? &maskBuffers[1] : &maskBuffers[0];
        maskGeometry->used=0;
    }
    lightShadows=g.dynamicLighting && g.lightShadows;
    collectLights(g.dynamicLighting);
    actorCount=0;
    lightActors=lightCount && g.lightActors;
    lightMaterials=lightCount && g.lightMaterials;
    weaponTint=lightActors ? actorTint(sector,s_cameraPos,nullptr) : 0;
    lightBreaks(g.smoothLighting);
    lasers.vertices.clear();
    lasers.indices.clear();
    laserFocal=0;
    if (g.coolLasers) {
        DisplayInfo output;
        TFE_RenderBackend::getDisplayInfo(&output);
        laserFocal=.5f*output.width*s_cameraProj.m0.x;
    }
    pinedra_traverseScene(sector);
    if (skyTexture) {
        frustum_push(*frustum_getFront());
        skyCylinder();
        frustum_pop();
    }
    worldBatches=batchCount;
    return true;
}

namespace {
void drawScene(const uint32_t* palette, bool emissive)
{
    const bool grouped=emissive && maskGeometry;
    const auto& scene=grouped ? maskGeometry->list : batches;
    const unsigned count=grouped ? maskGeometry->used : worldBatches;
    glDisable(GL_ALPHA_TEST);
    if (!emissive && skyTexture) {
        glDepthMask(GL_FALSE);
        for (unsigned i=0;i<count;++i)
            if (scene[i].material.layout==Layout::Sky) submit(scene[i],palette,emissive);
        glDepthMask(GL_TRUE);
    }
    for (unsigned i=0;i<count;++i)
        if (!scene[i].material.masked && scene[i].material.layout!=Layout::Sky) submit(scene[i],palette,emissive);
    glEnable(GL_ALPHA_TEST);
    for (unsigned i=0;i<count;++i) {
        const Batch& b=scene[i];
        if (!b.material.masked) continue;
        if (b.material.layout==Layout::Sign) {
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(-1,-2);
        }
        submit(b,palette,emissive);
        if (b.material.layout==Layout::Sign) glDisable(GL_POLYGON_OFFSET_FILL);
    }
}

// Fixed-function equivalent of TFE's material, downsample and merge passes.
// Draw directly into small textures. No window readback or CPU pixel filter.
struct Target {
    GLuint texture = 0, fbo = 0;
    int width, height;

    void bind() const {
        glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fbo);
        glViewport(0, 0, width, height);
    }
    bool create() {
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffersEXT(1, &fbo);
        glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fbo);
        glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, texture, 0);
        return fbo && texture && glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT) == GL_FRAMEBUFFER_COMPLETE_EXT;
    }
    void destroy() {
        if (fbo) glDeleteFramebuffersEXT(1, &fbo);
        if (texture) glDeleteTextures(1, &texture);
        fbo = texture = 0;
    }
};
Target mask{0,0,256,128}, glow{0,0,128,64};
bool unavailable;
void releaseBloom() {
    invalidateLightGeometry(true);
    maskGeometry=previousMask=nullptr;
    for (auto& g : maskBuffers) g=MaskGeometry{};
    if (lightAtlas) glDeleteTextures(1,&lightAtlas);
    lightAtlas=0;
    if (laserTexture) glDeleteTextures(1,&laserTexture);
    laserTexture=0;
    lasers=Batch{};
    mask.destroy();
    glow.destroy();
    unavailable = false;
}

bool prepareBloom() {
    if (unavailable) return false;
    if (glow.fbo) return true;
    const bool ok = mask.create() && glow.create();
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    if (!ok) {
        SDL_Log("Pinedra bloom targets unavailable");
        releaseBloom();
        unavailable = true;
    }
    return ok;
}

// Draw a filtered sample or the final additive layer in normalized coordinates.
void composite(const Target& source, float weight, float u, float v) {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_ALPHA_TEST);
    glDisableClientState(GL_COLOR_ARRAY);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glBindTexture(GL_TEXTURE_2D, source.texture);
    glColor4f(weight,weight,weight,1);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glBegin(GL_TRIANGLE_STRIP);
    glTexCoord2f(u,v); glVertex2f(-1,-1);
    glTexCoord2f(1+u,v); glVertex2f(1,-1);
    glTexCoord2f(u,1+v); glVertex2f(-1,1);
    glTexCoord2f(1+u,1+v); glVertex2f(1,1);
    glEnd();
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
}

void restoreWorldState() {
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_ALPHA_TEST);
    glEnableClientState(GL_COLOR_ARRAY);
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_REPLACE);
}

void drawBloomMask(const uint32_t* palette, float spread, int outputWidth, int outputHeight) {
    // Frozen frames can also be presented after changing graphics options.
    // Strength only affects the final composite. All other inputs must match.
    const MaskView view{s_cameraMtx,s_cameraPos,s_cameraProj.m0.x,s_cameraProj.m1.y,
                        spread,float(outputHeight)/outputWidth,paletteVersion,worldMin,worldMag};
    if (maskGeometry && previousMask && !memcmp(&view,&previousView,sizeof(view)) &&
        (maskGeometry==previousMask || maskGeometry->same(*previousMask))) return;
    mask.bind();
    glClearColor(0,0,0,1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    drawScene(palette, true);
    glow.bind();
    glClear(GL_COLOR_BUFFER_BIT);
    const float dy = (0.25f + 1.5f * spread) / mask.height;
    const float dx = dy * outputHeight / outputWidth;
    for (float x : {-dx,dx})
        for (float y : {-dy,dy})
            composite(mask, .25f, x, y);
    previousView=view;
    previousMask=maskGeometry;
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    glViewport(0,0,outputWidth,outputHeight);
    restoreWorldState();
}
}

// Native menus replace the 4:3 canvas. Don't leave pieces of the frozen
// widescreen HUD visible in the margins.
bool drawingWorld() { return active && !TFE_DarkForces::hasMenuCursor(); }

bool render(SDL_Renderer* renderer, const uint32_t* palette) {
    if (!drawingWorld()) return false;
    SDL_RenderFlush(renderer);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT | GL_CLIENT_PIXEL_STORE_BIT);
    glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glClearDepth(1);
    glDepthFunc(GL_LESS);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_REPLACE);
    glEnableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glAlphaFunc(GL_GREATER,0.5f);
    if (memcmp(lastPalette,palette,sizeof(lastPalette))) {
        ++paletteVersion;
        memcpy(lastPalette,palette,sizeof(lastPalette));
    }
    // TFE's positive Y points down. Its rows become the GL camera axes.
    const auto& m=s_cameraMtx;
    const GLfloat view[]={m.m0.x,-m.m1.x,m.m2.x,0, m.m0.y,-m.m1.y,m.m2.y,0,
                          m.m0.z,-m.m1.z,m.m2.z,0, 0,0,0,1};
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    const float nearZ=PinedraLasers::nearPlane, x=nearZ/s_cameraProj.m0.x, y=nearZ/s_cameraProj.m1.y;
    glFrustum(-x,x,-y,y,nearZ,4096.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadMatrixf(view);
    glTranslatef(-s_cameraPos.x,-s_cameraPos.y,-s_cameraPos.z);
    int w, h;
    SDL_GL_GetDrawableSize(SDL_GL_GetCurrentWindow(), &w, &h);
    const auto& graphics = *TFE_Settings::getGraphicsSettings();
    updateFilters(graphics);
    // All gradient batches share the same combiner, including the bloom pass.
    if (smoothLighting) {
        glActiveTexture(GL_TEXTURE1);
        glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_COMBINE);
        glTexEnvi(GL_TEXTURE_ENV,GL_COMBINE_RGB,GL_INTERPOLATE);
        glTexEnvi(GL_TEXTURE_ENV,GL_SOURCE0_RGB,GL_TEXTURE);
        glTexEnvi(GL_TEXTURE_ENV,GL_SOURCE1_RGB,GL_PREVIOUS);
        glTexEnvi(GL_TEXTURE_ENV,GL_SOURCE2_RGB,GL_PRIMARY_COLOR);
        glTexEnvi(GL_TEXTURE_ENV,GL_OPERAND2_RGB,GL_SRC_COLOR);
        glTexEnvi(GL_TEXTURE_ENV,GL_COMBINE_ALPHA,GL_REPLACE);
        glActiveTexture(GL_TEXTURE0);
    }
    const bool bloom = graphics.bloomEnabled && graphics.bloomStrength > 0 && prepareBloom();
    if (bloom) drawBloomMask(palette, graphics.bloomSpread, w, h);
    // Clearing the window before a target switch would force the GPU to
    // store and reload an otherwise empty full-resolution framebuffer.
    glClearColor(0,0,0,1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    drawScene(palette, false);
    if (graphics.dynamicLighting) drawLights(palette);
    const bool actors=graphics.dynamicLighting && graphics.lightActors;
    if (actors) for (unsigned i=0;i<actorCount;++i)
        reflectLight(actorBatches[i],palette,actorBatches[i].vertices.data());
    drawLasers();
    if (bloom) {
        composite(glow, graphics.bloomStrength, 0, 0);
        restoreWorldState();
    }
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glEnable(GL_WINDOW_VERTICES_PND);
    glWindowOriginPND(GL_UPPER_LEFT);
    glClear(GL_DEPTH_BUFFER_BIT);
    // TFE reuses the last scene while paused. Position its screen quads
    // at presentation time so menu changes also update the frozen HUD.
    const int scale = PinedraVideo::hudScale(graphics.hudPixelScale,w,h);
    static std::vector<Vertex> screen;
    for (unsigned i=worldBatches;i<batchCount;++i) {
        const Batch& batch = batches[i];
        screen.assign(batch.vertices.begin(),batch.vertices.end());
        const Layout layout = batch.material.layout;
        const bool panel = layout == Layout::Hud;
        const int originX = panel && screen.front().x < 0 ? w : 0;
        for (auto& vertex : screen) {
            if (layout == Layout::Weapon) {
                vertex.x = PinedraVideo::margin(w,h) + vertex.x * (PinedraVideo::canvasWidth(h)/640.f);
                vertex.y *= h/400.f;
            } else {
                vertex.x = originX + vertex.x * scale;
                vertex.y = (panel ? h : 0) + vertex.y * scale;
            }
        }
        // Transparent index 0 is RGBA zero. Linear interpolation therefore
        // produces premultiplied edges. Multiplying by alpha again darkens them.
        const bool blend = batch.material.masked && filterOverlay(layout);
        if (blend) {
            glAlphaFunc(GL_GREATER,0);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
        }
        submit(batch,palette,false,screen.data());
        if (actors && layout==Layout::Weapon && weaponTint) {
            for (auto& vertex : screen) vertex.color=weaponTint;
            reflectLight(batch,palette,screen.data());
        }
        if (blend) {
            glDisable(GL_BLEND);
            glAlphaFunc(GL_GREATER,.5f);
        }
    }
    glDisable(GL_WINDOW_VERTICES_PND);
    glWindowOriginPND(GL_LOWER_LEFT);
    glPopClientAttrib();
    glPopAttrib();
    static unsigned frames;
    if (graphics.dynamicLighting && frames%120==0 && SDL_getenv("PND_STATS")) {
        unsigned volumes=0;
        if (lightShadows) for (unsigned i=0;i<lightCount;++i) volumes+=shadows[i].size();
        SDL_Log("Lights: %u sources, %u triangles, %u volumes, %u actor batches, weapon %08x, first %s",
                lightCount,unsigned(illumination.indices.size()/3),volumes,actorCount,weaponTint,
                lightCount?profiles[lights[0].profile].name:"none");
    }
    if ((frames++ % 120)==0)
        SDL_Log("Pinedra 3D: %d portals, %d segments, %d sprites, %u model faces, %u triangles, %u batches, pitch %.3f, GL error %x",
            s_portalsTraversed,s_wallSegGenerated,sprites,modelFaces,triangles,batchCount,s_cameraDir.y,glGetError());
    return true;
}
}

namespace TFE_Jedi {
void sdisplayList_addSegment(RSector* sector, GPUCachedSector* cached, SegmentClipped* edge, bool solid) {
    PinedraGpu::segment(sector,cached,edge,solid);
}
void sprdisplayList_addFrame(const SpriteDrawFrame* f) {
    PinedraGpu::billboard(*f);
}
void model_add(void* obj, JediModel* mesh, Vec3f pos, fixed16_16* transform, f32 light,
               Vec2f floorOffset, Vec2f ceilOffset, u32) {
    PinedraGpu::drawMesh(obj,mesh,pos,transform,int(light),floorOffset,ceilOffset);
}
}
