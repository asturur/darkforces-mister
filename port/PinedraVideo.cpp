#include "PinedraVideo.h"
#include "PinedraPointer.h"
#include <SDL.h>
#include <SDL_image.h>
#include <SDL_opengl.h>
#include <TFE_Game/reticle.h>
#include <TFE_Settings/settings.h>
#include <TFE_FrontEndUI/frontEndUi.h>
#include <TFE_Ui/imGUI/imgui.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace {
bool crt;
bool gameplay;
SDL_Texture* atlas;
constexpr int patterns = 18, tile = PinedraVideo::reticleTile, columns = 8;
uint8_t reticleAlpha[patterns][tile*tile];
SDL_Renderer* reticleRenderer;
SDL_Texture* thin;
int thinIndex = -1, thinSize;

// Build only the selected size and pattern. Colour and opacity remain
// texture modulation, so there is no image processing during gameplay.
SDL_Texture* thinTexture(int index, int size)
{
    if (thin && thinIndex == index && thinSize == size) return thin;
    if (thin && thinSize != size) {
        SDL_DestroyTexture(thin);
        thin = nullptr;
    }
    if (!thin) {
        thin = SDL_CreateTexture(reticleRenderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, size, size);
        if (!thin) return nullptr;
        SDL_SetTextureBlendMode(thin, SDL_BLENDMODE_BLEND);
    }
    std::vector<uint32_t> pixels(size*size);
    PinedraVideo::thinReticle(reticleAlpha[index], size, pixels.data());
    if (SDL_UpdateTexture(thin, nullptr, pixels.data(), size*4) < 0) {
        SDL_DestroyTexture(thin);
        thin = nullptr;
        return nullptr;
    }
    thinIndex = index;
    thinSize = size;
    return thin;
}

void choice(const char* label, bool& value, const char* off, const char* on)
{
    int selected = value;
    const char* options[] = {off, on};
    ImGui::SetNextItemWidth(152);
    if (ImGui::Combo(label, &selected, options, 2)) value = selected == 1;
}
int applied = -1;
GLint samples = 0;
int appliedMsaa = -1;
float bounded(float v, float low, float high)
{
    return std::isfinite(v) ? std::max(low, std::min(v, high)) : low;
}
}

// TFE already signals PDA, automap, escape menu and mission transitions.
void reticle_enable(bool enable) { gameplay = enable; }

namespace PinedraVideo {
void init(SDL_Renderer* renderer)
{
    const char* profile = SDL_getenv("PND_MODE");
    crt = !SDL_getenv("TFE_COLLECTION_MODE") && profile && !SDL_strcmp(profile, "640x480");
    if (SDL_GL_GetCurrentContext()) glGetIntegerv(GL_SAMPLES, &samples);
    auto& g = *TFE_Settings::getGraphicsSettings();
    g.hdmiMode = checkedMode(g.hdmiMode);
    g.hudPixelScale = std::max(1, std::min(3, g.hudPixelScale));
    g.reticleIndex = std::max(0, std::min(g.reticleIndex, patterns - 1));
    g.reticleRed = bounded(g.reticleRed, 0, 1);
    g.reticleGreen = bounded(g.reticleGreen, 0, 1);
    g.reticleBlue = bounded(g.reticleBlue, 0, 1);
    g.reticleOpacity = bounded(g.reticleOpacity, 0, 1);
    g.reticleScale = bounded(g.reticleScale, .5f, 2.f);
    g.bloomStrength = bounded(g.bloomStrength, 0, 1);
    g.bloomSpread = bounded(g.bloomSpread, 0, 1);
    char path[TFE_MAX_PATH];
    TFE_Paths::appendPath(PATH_PROGRAM, "UI_Images/ReticleAtlas.png", path);
    reticleRenderer = renderer;
    SDL_Surface* image = IMG_Load(path);
    SDL_Surface* rgba = image ? SDL_ConvertSurfaceFormat(image, SDL_PIXELFORMAT_RGBA32, 0) : nullptr;
    SDL_FreeSurface(image);
    if (rgba && rgba->w == tile*columns && rgba->h == 4*tile) {
        const auto* pixels = static_cast<const uint8_t*>(rgba->pixels);
        for (int k=0;k<patterns;++k) for (int y=0;y<tile;++y) {
            const auto* row = pixels + (k/columns*tile+y)*rgba->pitch + (k%columns)*tile*4;
            for (int x=0;x<tile;++x) reticleAlpha[k][y*tile+x] = row[x*4+3];
        }
        atlas = SDL_CreateTextureFromSurface(renderer, rgba);
    }
    SDL_FreeSurface(rgba);
    if (atlas) SDL_SetTextureBlendMode(atlas, SDL_BLENDMODE_BLEND);
    else SDL_Log("Crosshair atlas unavailable: %s", IMG_GetError());
}

void shutdown()
{
    if (atlas) SDL_DestroyTexture(atlas);
    atlas = nullptr;
    if (thin) SDL_DestroyTexture(thin);
    thin = nullptr;
    reticleRenderer = nullptr;
    gameplay = false;
    applied = -1;
    appliedMsaa = -1;
    samples = 0;
}

void applyMsaa(SDL_Renderer* renderer)
{
    const auto& g = *TFE_Settings::getGraphicsSettings();
    const bool enable = g.pinedraGpu && g.msaa;
    if (samples < 2 || appliedMsaa == enable) return;
    // Pinedra latches the next framebuffer configuration at swap, outside
    // the scene's glPushAttrib/glPopAttrib pair.
    SDL_RenderFlush(renderer);
    if (enable) glEnable(GL_MULTISAMPLE);
    else glDisable(GL_MULTISAMPLE);
    appliedMsaa = enable;
    SDL_Log("Pinedra MSAA: %dx", enable ? samples : 1);
}

void drawReticle(SDL_Renderer* renderer, int width, int height)
{
    const auto& g = *TFE_Settings::getGraphicsSettings();
    if (!gameplay || !atlas || !g.reticleEnable || TFE_FrontEndUI::isConfigMenuOpen()) return;
    const int size = 2 * std::max(1, int(std::round(g.reticleScale * height / 30.f)));
    SDL_Rect src = {g.reticleIndex % columns * tile, g.reticleIndex / columns * tile, tile, tile};
    SDL_Rect dst = {(width-size)/2, (height-size)/2, size, size};
    SDL_Texture* texture = g.thinReticle ? thinTexture(g.reticleIndex, size) : nullptr;
    if (!texture) texture = atlas;
    SDL_SetTextureColorMod(texture, Uint8(g.reticleRed*255), Uint8(g.reticleGreen*255), Uint8(g.reticleBlue*255));
    SDL_SetTextureAlphaMod(texture, Uint8(g.reticleOpacity*255));
    SDL_RenderCopy(renderer, texture, texture == atlas ? &src : nullptr, &dst);
    SDL_SetTextureColorMod(texture, 255, 255, 255);
    SDL_SetTextureAlphaMod(texture, 255);
}

bool applyMode(SDL_Window* window, SDL_Renderer* renderer, int& w, int& h)
{
    auto& g = *TFE_Settings::getGraphicsSettings();
    if (crt || applied == g.hdmiMode) return false;
    const Mode& next = modes[checkedMode(g.hdmiMode)];
    const int previous = applied < 0 ? defaultMode : applied;
    applied = g.hdmiMode;
    if (w == next.width && h == next.height) return false;
    // Pinedra commits a resize on the next event pump. Switch after presenting
    // so the old frame, ImGui draw data and mouse events agree on their size.
    SDL_SetWindowSize(window, next.width, next.height);
    SDL_PumpEvents();
    int width = 0, height = 0;
    SDL_GetRendererOutputSize(renderer, &width, &height);
    if (width != next.width || height != next.height) {
        SDL_Log("Could not switch to %s, restoring %dx%d", next.label, w, h);
        SDL_SetWindowSize(window, w, h);
        SDL_PumpEvents();
        SDL_RenderSetViewport(renderer, nullptr);
        g.hdmiMode = applied = previous;
        return false;
    }
    SDL_RenderSetViewport(renderer, nullptr);
    auto& cursor = PinedraPad::pointer();
    cursor.x *= float(width) / w;
    cursor.y *= float(height) / h;
    w = width;
    h = height;
    SDL_Log("Pinedra switched to %dx%d", w, h);
    return true;
}

void hudSettings()
{
    auto& g = *TFE_Settings::getGraphicsSettings();
    if (!g.pinedraGpu) {
        ImGui::TextUnformatted("Select Pinedra 3D to scale the HUD independently.");
        return;
    }
    const auto& mode = modes[crt ? 0 : checkedMode(g.hdmiMode)];
    const int steps = maxHudScale(mode.width,mode.height);
    int current = hudScale(g.hudPixelScale,mode.width,mode.height) - 1;
    const char* labels[] = {"1x", "2x", "3x"};
    ImGui::SetNextItemWidth(152);
    if (ImGui::Combo("HUD scale", &current, labels, steps))
        g.hudPixelScale = current + 1;
}

void settings()
{
    auto& g = *TFE_Settings::getGraphicsSettings();
    ImGui::Separator();
    if (crt) ImGui::TextUnformatted("CRT   640 x 480   4:3");
    else {
        int aspect = g.hdmiMode >= wideStart;
        const char* aspects[] = {"4:3", "16:9"};
        ImGui::SetNextItemWidth(152);
        if (ImGui::Combo("HDMI aspect", &aspect, aspects, 2))
            g.hdmiMode = alternateMode(g.hdmiMode);
        ImGui::SetNextItemWidth(152);
        if (ImGui::BeginCombo("Resolution", modes[g.hdmiMode].label)) {
            const bool isWide = g.hdmiMode >= wideStart;
            for (int i = isWide ? wideStart : 0; i < (isWide ? modeCount : wideStart); ++i) {
                if (ImGui::Selectable(modes[i].label, g.hdmiMode == i)) g.hdmiMode = i;
                if (g.hdmiMode == i) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        if (!g.pinedraGpu) ImGui::TextUnformatted("Classic renderers use a centered 4:3 view.");
    }
    ImGui::Separator();
    if (g.pinedraGpu) {
        if (samples >= 2)
            ImGui::Checkbox(samples == 2 ? "2x MSAA" : "4x MSAA", &g.msaa);
        else
            ImGui::TextDisabled("MSAA unavailable");
        ImGui::Checkbox("Bilinear filtering", &g.useBilinear);
        ImGui::Checkbox("Mipmapping", &g.useMipmapping);
        choice("Weapon filtering", g.weaponBilinear, "Nearest", "Bilinear");
        choice("HUD filtering", g.hudBilinear, "Nearest", "Bilinear");
        choice("Lasers", g.coolLasers, "Normal", "Cool");
        ImGui::Separator();
        hudSettings();
    }
    ImGui::PushItemWidth(142);
    if (atlas) {
        ImGui::Checkbox("Crosshair", &g.reticleEnable);
        if (g.reticleEnable) {
            ImGui::SameLine();
            int pattern = g.reticleIndex + 1;
            if (ImGui::SliderInt("Pattern", &pattern, 1, patterns, "%d", ImGuiSliderFlags_AlwaysClamp))
                g.reticleIndex = pattern - 1;
            const int col = g.reticleIndex % columns, row = g.reticleIndex / columns;
            ImGui::SameLine();
            SDL_Texture* preview = g.thinReticle ? thinTexture(g.reticleIndex, tile) : nullptr;
            ImGui::Image(preview ? preview : atlas, ImVec2(32,32),
                         preview ? ImVec2(0,0) : ImVec2(col/8.f,row/4.f),
                         preview ? ImVec2(1,1) : ImVec2((col+1)/8.f,(row+1)/4.f),
                         ImVec4(g.reticleRed,g.reticleGreen,g.reticleBlue,g.reticleOpacity));
            choice("Thickness", g.thinReticle, "Normal", "Thin");
            ImGui::SliderFloat("Size", &g.reticleScale, .5f, 2.f, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
            float rgb[] = {g.reticleRed, g.reticleGreen, g.reticleBlue};
            if (ImGui::ColorEdit3("Colour", rgb, ImGuiColorEditFlags_NoInputs)) {
                g.reticleRed = rgb[0]; g.reticleGreen = rgb[1]; g.reticleBlue = rgb[2];
            }
            ImGui::SameLine();
            ImGui::SliderFloat("Opacity", &g.reticleOpacity, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        }
    }
    if (g.pinedraGpu) {
        ImGui::Separator();
        ImGui::TextDisabled("Lighting    [estimated FPS cost]");
        ImGui::Checkbox("Smooth distance lighting  [Med]", &g.smoothLighting);
        ImGui::Checkbox("Dynamic lighting  [Med]", &g.dynamicLighting);
        if (g.dynamicLighting) {
            ImGui::Indent();
            ImGui::Checkbox("Sprite & weapon lighting  [Low]", &g.lightActors);
            ImGui::Checkbox("Texture-aware lighting  [Med]", &g.lightMaterials);
            ImGui::Checkbox("Dynamic shadows  [Low]", &g.lightShadows);
            ImGui::Unindent();
        }
        ImGui::Checkbox("Bloom", &g.bloomEnabled);
        if (g.bloomEnabled) {
            ImGui::SliderFloat("Intensity", &g.bloomStrength, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SameLine();
            ImGui::SliderFloat("Spread", &g.bloomSpread, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        }
    }
    ImGui::PopItemWidth();
}
}
