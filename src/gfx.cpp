#include "gfx.h"
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include "relight.h"
#include "map.h"
#include "art.h"
#include "art2.h"
#include "artb.h"
#include "terrain.h"
#include "icons.h"
#include "m3d_reg.h"
#include <filesystem>
static std::string modelCacheFile(const char* name);   // (below: where the rendered models are kept between runs)

Gfx g_gfx;

const Color PLAYER_COLOR[MAX_PLAYERS] = { rgb(70, 170, 255), rgb(235, 70, 60), rgb(240, 205, 60), rgb(90, 215, 95), rgb(186, 92, 214) };   // (the last: the riot crowd's violet armbands)
int g_colorSlot[MAX_PLAYERS] = { 0, 1, 2, 3, 4 };

// 5x7 bitmap font, column-major, LSB = top row (ASCII 32..126)
static const u8 FONT5x7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},{0x24,0x2A,0x7F,0x2A,0x12},
    {0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},{0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},
    {0x14,0x08,0x3E,0x08,0x14},{0x08,0x08,0x3E,0x08,0x08},{0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},
    {0x20,0x10,0x08,0x04,0x02},{0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},{0x36,0x49,0x49,0x49,0x36},
    {0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},{0x00,0x08,0x14,0x22,0x41},{0x14,0x14,0x14,0x14,0x14},
    {0x41,0x22,0x14,0x08,0x00},{0x02,0x01,0x51,0x09,0x06},{0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},
    {0x3E,0x41,0x41,0x41,0x22},{0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x01,0x01},{0x3E,0x41,0x41,0x51,0x32},
    {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},{0x7F,0x40,0x40,0x40,0x40},
    {0x7F,0x02,0x04,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},{0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},
    {0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},{0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},
    {0x7F,0x20,0x18,0x20,0x7F},{0x63,0x14,0x08,0x14,0x63},{0x03,0x04,0x78,0x04,0x03},{0x61,0x51,0x49,0x45,0x43},{0x00,0x00,0x7F,0x41,0x41},
    {0x02,0x04,0x08,0x10,0x20},{0x41,0x41,0x7F,0x00,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},{0x00,0x01,0x02,0x04,0x00},
    {0x20,0x54,0x54,0x54,0x78},{0x7F,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x20},{0x38,0x44,0x44,0x48,0x7F},{0x38,0x54,0x54,0x54,0x18},
    {0x08,0x7E,0x09,0x01,0x02},{0x08,0x14,0x54,0x54,0x3C},{0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x20,0x40,0x44,0x3D,0x00},
    {0x00,0x7F,0x10,0x28,0x44},{0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
    {0x7C,0x14,0x14,0x14,0x08},{0x08,0x14,0x14,0x18,0x7C},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},{0x04,0x3F,0x44,0x40,0x20},
    {0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},{0x44,0x28,0x10,0x28,0x44},{0x0C,0x50,0x50,0x50,0x3C},
    {0x44,0x64,0x54,0x4C,0x44},{0x00,0x08,0x36,0x41,0x00},{0x00,0x00,0x7F,0x00,0x00},{0x00,0x41,0x36,0x08,0x00},{0x08,0x08,0x2A,0x1C,0x08},
};

// ------------------------------------------------------------ init
// Logical size = window size / UI scale. The scale grows in big windows so the HUD stays readable
// and the visible area never exceeds the map.
void Gfx::onResize() {
    if (!win || !ren) return;
    int w = 0, h = 0;
    SDL_GetWindowSize(win, &w, &h);
    if (w <= 0 || h <= 0) return;
    int s = userScale > 0 ? userScale : 1;
    while (s < 8 && (w / s > 2200 || h / s > 1400 || (userScale <= 0 && w >= 2560 && h >= 1500 && s < 2))) s++;
    while (s > 1 && (w / s < MIN_SCREEN_W || h / s < MIN_SCREEN_H)) s--;
    setScreenSize(std::max(MIN_SCREEN_W, w / s), std::max(MIN_SCREEN_H, h / s));
    SDL_RenderSetLogicalSize(ren, SCREEN_W, SCREEN_H);
    if (bloomTex) SDL_DestroyTexture(bloomTex);
    bloomTex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, std::max(1, SCREEN_W / 4), std::max(1, VIEW_H / 4));
    if (bloomTex) { SDL_SetTextureBlendMode(bloomTex, SDL_BLENDMODE_ADD); SDL_SetTextureScaleMode(bloomTex, SDL_ScaleModeLinear); }
    bloomQueue.clear();
}

bool Gfx::init(int scale, bool software, int reqW, int reqH) {
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "video: %s\n", SDL_GetError()); return false; }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_SetHint(SDL_HINT_RENDER_BATCHING, "1");
    userScale = scale;
    // default window: most of the desktop, capped so the map stays the focus
    int ww = reqW, wh = reqH;
    if (ww <= 0 || wh <= 0) {
        SDL_Rect ub = { 0, 0, 0, 0 };
        if (SDL_GetDisplayUsableBounds(0, &ub) != 0 || ub.w < 640) { ub.w = 1280; ub.h = 800; }
        int s = std::max(1, scale);
        ww = clampi((int)(ub.w * 0.92f), MIN_SCREEN_W * s, 1800 * s);
        wh = clampi((int)(ub.h * 0.92f), MIN_SCREEN_H * s, 1100 * s);
    }
    win = SDL_CreateWindow("One Hour", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    if (!win) { fprintf(stderr, "window: %s\n", SDL_GetError()); return false; }
    SDL_SetWindowMinimumSize(win, MIN_SCREEN_W, MIN_SCREEN_H);
    u32 flags = software ? SDL_RENDERER_SOFTWARE : (SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    ren = SDL_CreateRenderer(win, -1, flags);
    if (!ren && !software) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!ren) { fprintf(stderr, "renderer: %s\n", SDL_GetError()); return false; }
    { SDL_RendererInfo ri; if (SDL_GetRendererInfo(ren, &ri) == 0) softwareRenderer = (ri.flags & SDL_RENDERER_SOFTWARE) != 0; }
    { SDL_DisplayMode dm; if (SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(win), &dm) == 0 && dm.refresh_rate >= 30) refreshHz = std::min(dm.refresh_rate, 240); }
    bloomQueue.reserve(240);
    onResize();
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    {   // the atlas: GPU renderers only (the CPU renderer turns and caches sprites per texture, see rotCached)
        SDL_RendererInfo ri;
        useAtlas = !softwareRenderer && !getenv("ONEHOUR_NOATLAS");
        if (SDL_GetRendererInfo(ren, &ri) == 0 && ri.max_texture_width > 0 && ri.max_texture_height > 0) atlasSize = std::min(4096, std::min(ri.max_texture_width, ri.max_texture_height));
        if (atlasSize < 1024) useAtlas = false;
    }
    { Canvas c(2, 2); c.fillRect(0, 0, 2, 2, rgb(255, 255, 255)); white = fromCanvasSolo(c, 0, 0, false).tex; }
    if (useAtlas) { Canvas c(4, 4); c.fillRect(0, 0, 4, 4, rgb(255, 255, 255)); whiteBlock = fromCanvas(c, 2, 2); whiteBlock.src = whiteBlock.sub(1, 1, 2, 2); whiteBlock.w = whiteBlock.h = 2; whiteBlock.ox = whiteBlock.oy = 1; }
    {   // (ONEHOUR_INITPROF=1: how long each part of the startup bake takes)
        static const bool prof = getenv("ONEHOUR_INITPROF") != nullptr;
        u64 t0 = SDL_GetPerformanceCounter();
        auto lap = [&](const char* what) {
            if (!prof) return;
            u64 t1 = SDL_GetPerformanceCounter();
            long pages = 0, rss = 0; if (FILE* f = fopen("/proc/self/statm", "r")) { if (fscanf(f, "%ld %ld", &pages, &rss) != 2) rss = 0; fclose(f); }
            fprintf(stderr, "[init] %-14s %7.0f ms, resident %4.0f MB\n", what, (t1 - t0) * 1000.0 / SDL_GetPerformanceFrequency(), rss * 4096.0 / 1048576.0); t0 = t1;
        };
        // The start-up screen. The first start renders every model once (afterwards they come from the cache), and the window must not sit blank through it.
        const bool cold = [&] { FILE* f = fopen(modelCacheFile("structures.bin").c_str(), "rb"); if (f) fclose(f); return f == nullptr; }();
        auto note = [&](const char* what, int step) {
            SDL_SetRenderDrawColor(ren, 14, 44, 62, 255); SDL_RenderClear(ren);
            const char* title = "ONE HOUR";
            text(SCREEN_W / 2 - textW(title, 4) / 2, SCREEN_H / 2 - 70, title, rgb(238, 226, 190), 4);
            text(SCREEN_W / 2 - textW(what) / 2, SCREEN_H / 2 - 16, what, rgb(150, 204, 214));
            const int bw = 260, bx = SCREEN_W / 2 - bw / 2, by = SCREEN_H / 2 + 4;
            SDL_Rect back = { bx, by, bw, 6 }, bar = { bx, by, bw * step / 4, 6 };
            SDL_SetRenderDrawColor(ren, 24, 70, 92, 255); SDL_RenderFillRect(ren, &back);
            SDL_SetRenderDrawColor(ren, 238, 196, 96, 255); SDL_RenderFillRect(ren, &bar);
            if (cold) { const char* once = "First start: every model is rendered once. About half a minute."; text(SCREEN_W / 2 - textW(once) / 2, by + 22, once, rgb(120, 160, 172)); }
            SDL_RenderPresent(ren); SDL_PumpEvents();
        };
        buildFont(); lap("font"); note("Shaping the land", 0); bakeTerrain(); lap("terrain"); note("Mustering the armies", 1); buildUnits(); lap("units");
        note("Raising the structures", 2); buildBuildings(); lap("buildings"); note("Last touches", 3);
        buildMisc(); lap("misc"); buildEffects(); lap("effects"); buildMinimap();
#ifdef __GLIBC__
        malloc_trim(0); lap("trim");   // the bakes' scratch memory (thousands of canvases, the cache files) goes back to the system instead of sitting in the heap
#endif
    }
    iconsInit(*this);
    if (getenv("ONEHOUR_ATLASDBG")) {
        int top = 0; for (auto& pg : atlas) for (auto& p : pg.sky) top = std::max(top, (int)p.y);
        double area = 0; for (auto& pg : atlas) area += (double)atlasSize * pg.h;
        fprintf(stderr, "[atlas] %s: %zu page(s) %d px wide (%.0f MB), %.1f Mtexels of sprites (%.0f%% of the pages), skyline top %d\n", useAtlas ? "on" : "off", atlas.size(), atlasSize, area * 4 / 1048576.0, atlasPixels / 1e6, area > 0 ? 100.0 * atlasPixels / area : 0.0, top);
    }
    return true;
}

// Skyline bottom-left packing: each page keeps the top edge of what is placed along its width; a rectangle goes where its bottom ends highest,
// leftmost on a tie. Pages are made as they fill (at most eight).
// The first page is only as tall as the game's art needs (its skyline tops out near 2700 px: a full 4096 square would leave a quarter of 64 MB
// empty); anything that does not fit goes to a further, shorter page.
static int pageHeight(int page, int size) { return std::min(size, page == 0 ? 2816 : 1024); }
bool Gfx::atlasPlace(int w, int h, SDL_Texture*& tex, SDL_Rect& at) {
    if (w > atlasSize || h > atlasSize) return false;
    for (size_t pi = 0; ; pi++) {
        if (pi == atlas.size()) {
            if (atlas.size() >= 8) return false;
            AtlasPage p;
            p.h = h > pageHeight((int)pi, atlasSize) ? atlasSize : pageHeight((int)pi, atlasSize);   // (a sprite taller than a short page gets a full one)
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
            p.tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, atlasSize, p.h);
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
            if (!p.tex) return false;
            SDL_SetTextureBlendMode(p.tex, SDL_BLENDMODE_BLEND);
            p.sky.push_back(SDL_Point{ 0, 0 });
            atlas.push_back(p);
        }
        std::vector<SDL_Point>& sky = atlas[pi].sky;
        const int ph = atlas[pi].h;
        int bi = -1, bx = 0, by = 0, bTop = ph + 1;
        for (size_t i = 0; i < sky.size(); i++) {
            const int x = sky[i].x, right = x + w;
            if (right > atlasSize) break;
            int y = 0;
            for (size_t j = i; j < sky.size() && sky[j].x < right; j++) y = std::max(y, (int)sky[j].y);
            if (y + h > ph) continue;
            if (y + h < bTop) { bTop = y + h; bi = (int)i; bx = x; by = y; }
        }
        if (bi < 0) continue;
        const int right = bx + w;
        std::vector<SDL_Point> ns(sky.begin(), sky.begin() + bi);
        ns.push_back(SDL_Point{ bx, by + h });
        size_t j = (size_t)bi;
        while (j < sky.size() && sky[j].x < right) j++;
        const int endPrev = j < sky.size() ? sky[j].x : atlasSize;
        if (endPrev > right) ns.push_back(SDL_Point{ right, sky[j - 1].y });
        for (; j < sky.size(); j++) ns.push_back(sky[j]);
        sky.clear();
        for (const SDL_Point& p : ns) if (sky.empty() || sky.back().y != p.y) sky.push_back(p);   // (neighbours at one height merge)
        tex = atlas[pi].tex; at = SDL_Rect{ bx, by, w, h };
        atlas[pi].used += (long)w * h;
        return true;
    }
}

// A sprite from a canvas: into the atlas when it can (with a 1 px clear border uploaded round it, so bilinear filtering at its edge reads
// nothing of a neighbour), else a texture of its own as before.
Sprite Gfx::makeSprite(Canvas& c, float ox, float oy, bool smooth, SDL_BlendMode mode) {
    Sprite s; s.w = c.w; s.h = c.h; s.ox = ox; s.oy = oy; s.blend = (u8)mode;
    SDL_Texture* page = nullptr; SDL_Rect at;
    if (useAtlas && atlasPlace(c.w + 3, c.h + 3, page, at)) {
        const int bw = c.w + 2, bh = c.h + 2;
        std::vector<u32> buf((size_t)bw * bh, 0u);
        for (int y = 0; y < c.h; y++) std::memcpy(&buf[(size_t)(y + 1) * bw + 1], &c.px[(size_t)y * c.w], (size_t)c.w * 4);
        SDL_Rect up = { at.x, at.y, bw, bh };
        SDL_UpdateTexture(page, &up, buf.data(), bw * 4);
        s.tex = page; s.src = SDL_Rect{ at.x + 1, at.y + 1, c.w, c.h };
        atlasPixels += (long)c.w * c.h;
        return s;
    }
    if (smooth) SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    s.tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, c.w, c.h);
    if (smooth) SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_UpdateTexture(s.tex, nullptr, c.px.data(), c.w * 4);
    SDL_SetTextureBlendMode(s.tex, mode);
    return s;
}

Sprite Gfx::fromCanvasSolo(Canvas& c, float ox, float oy, bool smooth, SDL_BlendMode mode) {
    const bool was = useAtlas;
    useAtlas = false;
    Sprite s = makeSprite(c, ox, oy, smooth, mode);
    useAtlas = was;
    return s;
}

void Gfx::shutdown() {
    if (bloomTex) { SDL_DestroyTexture(bloomTex); bloomTex = nullptr; }
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
}

Sprite Gfx::fromCanvas(Canvas& c, float ox, float oy) { return makeSprite(c, ox, oy, false, SDL_BLENDMODE_BLEND); }
Sprite Gfx::fromCanvasAdd(Canvas& c, float ox, float oy) { return makeSprite(c, ox, oy, true, SDL_BLENDMODE_ADD); }
Sprite Gfx::fromCanvasSmooth(Canvas& c, float ox, float oy) { return makeSprite(c, ox, oy, true, SDL_BLENDMODE_BLEND); }

// ------------------------------------------------------------ primitives
// The pixels of a texture, read back once through a target texture (the software renderer keeps no copy of them we could read), and filtered
// half- and quarter-size copies of them (2x2 box filter, alpha-weighted so edges keep their colour)
const Gfx::Pix* Gfx::pixelsOf(SDL_Texture* t, int level) {
    auto it = pixCache.find(t);
    if (it == pixCache.end()) {
        Pix p;
        int w = 0, h = 0;
        if (SDL_QueryTexture(t, nullptr, nullptr, &w, &h) == 0 && w >= 1 && h >= 1 && w <= 2048 && h <= 2048) {
            if (SDL_Texture* tmp = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w, h)) {
                SDL_BlendMode bm = SDL_BLENDMODE_BLEND; SDL_GetTextureBlendMode(t, &bm);
                SDL_Texture* prev = SDL_GetRenderTarget(ren);
                SDL_SetRenderTarget(ren, tmp);
                SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE); SDL_SetTextureColorMod(t, 255, 255, 255); SDL_SetTextureAlphaMod(t, 255);
                SDL_RenderCopy(ren, t, nullptr, nullptr);
                p.px.resize((size_t)w * h);
                if (SDL_RenderReadPixels(ren, nullptr, SDL_PIXELFORMAT_ABGR8888, p.px.data(), w * 4) == 0) { p.w = w; p.h = h; }
                else p.px.clear();
                SDL_SetRenderTarget(ren, prev);
                SDL_SetTextureBlendMode(t, bm);
                SDL_DestroyTexture(tmp);
            }
        }
        it = pixCache.emplace(t, std::vector<Pix>{ p }).first;
    }
    std::vector<Pix>& lv = it->second;
    while ((int)lv.size() <= level) {
        const Pix& s = lv.back();
        Pix d;
        if (s.w >= 4 && s.h >= 4) {
            d.w = s.w / 2; d.h = s.h / 2; d.px.resize((size_t)d.w * d.h);
            for (int y = 0; y < d.h; y++) for (int x = 0; x < d.w; x++) {
                const u32 q[4] = { s.px[(size_t)(2 * y) * s.w + 2 * x], s.px[(size_t)(2 * y) * s.w + 2 * x + 1], s.px[(size_t)(2 * y + 1) * s.w + 2 * x], s.px[(size_t)(2 * y + 1) * s.w + 2 * x + 1] };
                u32 r = 0, g = 0, b = 0, a = 0;
                for (u32 v : q) { u32 va = v >> 24; a += va; r += (v & 255) * va; g += (v >> 8 & 255) * va; b += (v >> 16 & 255) * va; }
                d.px[(size_t)y * d.w + x] = a == 0 ? 0u : ((a / 4) << 24 | (b / a) << 16 | (g / a) << 8 | (r / a));
            }
        }
        lv.push_back(std::move(d));
    }
    return lv[level].w > 0 ? &lv[level] : nullptr;
}

// A small sprite drawn turned (a unit, its turret, a wreck, a track mark): drawn from a copy turned once with bilinear filtering, kept for that
// texture, size and one of 128 headings (64 for bigger sprites), so a battle costs plain blits. The oldest copies go past ROT_BUDGET bytes.
static const size_t ROT_BUDGET = 40u << 20;
bool Gfx::rotCached(SDL_Texture* t, float x, float y, float w, float h, float px, float py, float angle, bool flipV, Color mod, u8 alpha) {
    if (!t || w < 1 || h < 1 || w > 160 || h > 160) return false;
    const int steps = (w > 96 || h > 96) ? 64 : 128;
    float turns = angle / 6.2831853f; turns -= std::floor(turns);
    int bucket = (int)std::lround(turns * steps) % steps;
    const int iw = (int)std::lround(w), ih = (int)std::lround(h);
    const u64 key = (u64)(uintptr_t)t * 0x9E3779B97F4A7C15ull ^ ((u64)bucket << 1 | (u64)flipV) ^ ((u64)iw << 24) ^ ((u64)ih << 40);
    RotEntry* e = nullptr;
    auto it = rotCache.find(key);
    if (it != rotCache.end() && it->second.src == t && it->second.bucket == bucket && it->second.w == iw && it->second.h == ih && it->second.flip == flipV) e = &it->second;
    else {
        int tw = 0, th = 0;
        if (SDL_QueryTexture(t, nullptr, nullptr, &tw, &th) != 0 || tw < 1 || th < 1) return false;
        int level = 0;
        while (level < 2 && iw <= tw * 0.6f / (1 << level) && ih <= th * 0.6f / (1 << level)) level++;   // (sample a box-filtered smaller copy when shrinking)
        const Pix* p = pixelsOf(t, level);
        if (!p) { p = pixelsOf(t, 0); if (!p) return false; }
        const float a = bucket * 6.2831853f / steps, c = std::cos(a), sn = std::sin(a);
        const int S = (int)std::ceil(std::sqrt((float)iw * iw + (float)ih * ih)) + 2;
        std::vector<u32> out((size_t)S * S, 0u);
        const float sx = p->w / (float)iw, sy = p->h / (float)ih, half = S * 0.5f;
        for (int oy = 0; oy < S; oy++) for (int ox = 0; ox < S; ox++) {
            // back from the turned square onto the unturned sprite (centred), then into the texture
            float dx = ox + 0.5f - half, dy = oy + 0.5f - half;
            float lx = dx * c + dy * sn + iw * 0.5f, ly = -dx * sn + dy * c + ih * 0.5f;
            if (flipV) ly = ih - ly;
            float u = lx * sx - 0.5f, v = ly * sy - 0.5f;
            if (u < -1.0f || v < -1.0f || u > p->w || v > p->h) continue;
            int x0 = (int)std::floor(u), y0 = (int)std::floor(v);
            float fu = u - x0, fv = v - y0;
            float acc[4] = { 0, 0, 0, 0 };
            const float wt[4] = { (1 - fu) * (1 - fv), fu * (1 - fv), (1 - fu) * fv, fu * fv };
            for (int k = 0; k < 4; k++) {
                int xx = x0 + (k & 1), yy = y0 + (k >> 1);
                if (xx < 0 || yy < 0 || xx >= p->w || yy >= p->h) continue;
                u32 px2 = p->px[(size_t)yy * p->w + xx];
                float pa = (px2 >> 24) * wt[k];
                acc[0] += (px2 & 255) * pa; acc[1] += (px2 >> 8 & 255) * pa; acc[2] += (px2 >> 16 & 255) * pa; acc[3] += pa;
            }
            if (acc[3] < 0.5f) continue;
            u32 r = (u32)std::min(255.0f, acc[0] / acc[3] + 0.5f), g = (u32)std::min(255.0f, acc[1] / acc[3] + 0.5f), b = (u32)std::min(255.0f, acc[2] / acc[3] + 0.5f), al = (u32)std::min(255.0f, acc[3] + 0.5f);
            out[(size_t)oy * S + ox] = al << 24 | b << 16 | g << 8 | r;
        }
        SDL_Texture* rt = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, S, S);
        if (!rt) return false;
        SDL_UpdateTexture(rt, nullptr, out.data(), S * 4);
        SDL_BlendMode bm = SDL_BLENDMODE_BLEND; SDL_GetTextureBlendMode(t, &bm); SDL_SetTextureBlendMode(rt, bm);
        if (it != rotCache.end()) { rotBytes -= it->second.bytes; SDL_DestroyTexture(it->second.tex); rotCache.erase(it); }   // (a hash collision: the slot is taken over)
        while (rotBytes + (size_t)S * S * 4 > ROT_BUDGET && !rotCache.empty()) {   // over budget: drop the least recently used half
            std::vector<u32> uses; uses.reserve(rotCache.size());
            for (auto& kv : rotCache) uses.push_back(kv.second.used);
            std::nth_element(uses.begin(), uses.begin() + uses.size() / 2, uses.end());
            u32 cut = uses[uses.size() / 2];
            for (auto i2 = rotCache.begin(); i2 != rotCache.end();) {
                if (i2->second.used <= cut) { rotBytes -= i2->second.bytes; SDL_DestroyTexture(i2->second.tex); i2 = rotCache.erase(i2); } else ++i2;
            }
        }
        RotEntry ne; ne.tex = rt; ne.src = t; ne.bucket = bucket; ne.w = iw; ne.h = ih; ne.flip = flipV; ne.size = S; ne.bytes = (size_t)S * S * 4;
        rotBytes += ne.bytes;
        e = &(rotCache[key] = ne);
    }
    e->used = ++rotClock;
    // where the sprite's centre lands once turned about the pivot
    const float c = std::cos(angle), sn = std::sin(angle), cx = w * 0.5f - px, cy = h * 0.5f - py;
    const float mx = x + px + cx * c - cy * sn, my = y + py + cx * sn + cy * c;
    SDL_FRect dst = { mx - e->size * 0.5f, my - e->size * 0.5f, (float)e->size, (float)e->size };
    if (dst.x > SCREEN_W || dst.y > SCREEN_H || dst.x + dst.w < 0 || dst.y + dst.h < 0) return true;
    SDL_SetTextureColorMod(e->tex, mod.r, mod.g, mod.b);
    SDL_SetTextureAlphaMod(e->tex, alpha);
    SDL_RenderCopyF(ren, e->tex, nullptr, &dst);
    return true;
}

// The CPU renderer scales a sprite that sticks out past the edge of the screen by first scaling ALL of it into a temporary surface (to keep its
// proportions) and only then blitting the part that shows: a nuke's shock ring, a fallout haze or a big scorch thousands of pixels wide cost
// tens of milliseconds a draw, and the fog of war, a little wider than the view, a few every frame. On that renderer a scaled draw is cut to the
// screen here first (the source rectangle follows to within half a texel, which nothing upscaled that far shows).
void Gfx::copyScaled(SDL_Texture* t, const SDL_Rect* srcIn, const SDL_FRect& dst) {
    const float W = (float)SCREEN_W, H = (float)SCREEN_H;
    if (!softwareRenderer || (dst.x >= 0 && dst.y >= 0 && dst.x + dst.w <= W && dst.y + dst.h <= H)) { SDL_RenderCopyF(ren, t, srcIn, &dst); return; }
    if (dst.w <= 0 || dst.h <= 0) return;
    const float x0 = std::max(0.0f, std::floor(dst.x)), y0 = std::max(0.0f, std::floor(dst.y)), x1 = std::min(W, std::ceil(dst.x + dst.w)), y1 = std::min(H, std::ceil(dst.y + dst.h));
    if (x1 <= x0 || y1 <= y0) return;
    SDL_Rect src;
    if (srcIn) src = *srcIn; else { src.x = src.y = 0; if (SDL_QueryTexture(t, nullptr, nullptr, &src.w, &src.h) != 0) return; }
    if (src.w == (int)dst.w && src.h == (int)dst.h) { SDL_RenderCopyF(ren, t, srcIn, &dst); return; }   // (not scaled: SDL clips that itself)
    const float sx = src.w / dst.w, sy = src.h / dst.h;
    const int u0 = clampi((int)std::floor(src.x + (x0 - dst.x) * sx + 0.5f), src.x, src.x + src.w - 1), u1 = clampi((int)std::floor(src.x + (x1 - dst.x) * sx + 0.5f), u0 + 1, src.x + src.w);
    const int v0 = clampi((int)std::floor(src.y + (y0 - dst.y) * sy + 0.5f), src.y, src.y + src.h - 1), v1 = clampi((int)std::floor(src.y + (y1 - dst.y) * sy + 0.5f), v0 + 1, src.y + src.h);
    SDL_Rect s2 = { u0, v0, u1 - u0, v1 - v0 }, d2 = { (int)x0, (int)y0, (int)(x1 - x0), (int)(y1 - y0) };
    SDL_RenderCopy(ren, t, &s2, &d2);
}

void Gfx::drawSet(const Sprite& s, float x, float y, float angle, float scale, Color mod, u8 alpha) {
    const SpriteSet& v = *s.set;
    int k = (int)std::lround(angle * ((float)v.n / 6.2831853f)) % v.n;
    if (k < 0) k += v.n;
    draw(v.base[k], x, y, 0, scale, mod, alpha);
    if (v.mask[k].tex) {
        const Color tc = s.team < MAX_PLAYERS ? PLAYER_COLOR[s.team] : rgb(206, 200, 180);
        draw(v.mask[k], x, y, 0, scale, Color{ (u8)(mod.r * tc.r / 255), (u8)(mod.g * tc.g / 255), (u8)(mod.b * tc.b / 255), 255 }, alpha);
    }
}
void Gfx::draw(const Sprite& s, float x, float y, float angle, float scale, Color mod, u8 alpha) {
    if (!s.tex) return;
    if (s.set) { drawSet(s, x, y, angle, scale, mod, alpha); return; }
    scale *= s.dscale;
    SDL_Rect dst = { (int)std::lround(x - s.ox * scale), (int)std::lround(y - s.oy * scale), (int)std::lround(s.w * scale), (int)std::lround(s.h * scale) };
    SDL_Point c = { (int)std::lround(s.ox * scale), (int)std::lround(s.oy * scale) };
    fillPx += std::max(0, std::min(dst.x + dst.w, SCREEN_W) - std::max(dst.x, 0)) * (double)std::max(0, std::min(dst.y + dst.h, SCREEN_H) - std::max(dst.y, 0));
    if (s.radial && dst.w >= 64 && dst.h >= 64 && !softwareRenderer && std::abs(s.ox * 2 - s.w) < 1.5f && std::abs(s.oy * 2 - s.h) < 1.5f) {   // (a big round one: a mesh, see drawRadial)
        drawRadial(s, dst.x + dst.w * 0.5f, dst.y + dst.h * 0.5f, dst.w * 0.5f, dst.h * 0.5f, s.radial == 2 ? 0.3f : 0.0f, mod, alpha, angle);
        return;
    }
    if (deferAdd && s.blend == SDL_BLENDMODE_ADD) {
        if (dst.x > SCREEN_W || dst.y > SCREEN_H || dst.x + dst.w < -dst.h || dst.y + dst.h < -dst.w) return;   // (off the screen even turned)
        addQueue.push_back(AddDraw{ s.tex, s.src, SDL_FRect{ (float)dst.x, (float)dst.y, (float)dst.w, (float)dst.h }, angle * 57.29578f, SDL_FPoint{ (float)c.x, (float)c.y }, true, mod, alpha });
        return;
    }
    bind(s, mod, alpha);
    if (angle == 0) { SDL_FRect fd = { (float)dst.x, (float)dst.y, (float)dst.w, (float)dst.h }; copyScaled(s.tex, s.srcRect(), fd); }
    else {
        static const bool slowDbg = getenv("ONEHOUR_SLOWDRAW") != nullptr;
        u64 t0 = slowDbg ? SDL_GetPerformanceCounter() : 0;
        if (softwareRenderer) {
            if (rotCached(s.tex, (float)dst.x, (float)dst.y, (float)dst.w, (float)dst.h, (float)c.x, (float)c.y, angle, false, mod, alpha)) return;
            // too big to keep turned copies of: SDL turns a copy of the whole quad, so at least never one that is off the screen
            float r = std::sqrt((float)dst.w * dst.w + (float)dst.h * dst.h);
            if (dst.x + c.x + r < 0 || dst.y + c.y + r < 0 || dst.x + c.x - r > SCREEN_W || dst.y + c.y - r > SCREEN_H) return;
        }
        SDL_RenderCopyEx(ren, s.tex, s.srcRect(), &dst, angle * 57.29578f, &c, SDL_FLIP_NONE);
        if (slowDbg) { double ms = (SDL_GetPerformanceCounter() - t0) * 1000.0 / SDL_GetPerformanceFrequency(); if (ms > 20) fprintf(stderr, "[slowdraw] draw rot %.0f ms: sprite %dx%d dst %d,%d %dx%d\n", ms, s.w, s.h, dst.x, dst.y, dst.w, dst.h); }
    }
}
void Gfx::flushAdd() {
    deferAdd = false;
    for (const AddDraw& d : addQueue) {
        SDL_SetTextureColorMod(d.tex, d.mod.r, d.mod.g, d.mod.b); SDL_SetTextureAlphaMod(d.tex, d.alpha); SDL_SetTextureBlendMode(d.tex, SDL_BLENDMODE_ADD);
        const SDL_Rect* src = d.src.w > 0 ? &d.src : nullptr;
        if (d.inner >= 0) radialNow(d.tex, d.src, d.dst.x, d.dst.y, d.dst.w, d.dst.h, d.inner, d.mod, d.alpha, d.angleDeg);
        else if (d.angleDeg == 0) SDL_RenderCopyF(ren, d.tex, src, &d.dst);
        else SDL_RenderCopyExF(ren, d.tex, src, &d.dst, d.angleDeg, d.hasC ? &d.c : nullptr, SDL_FLIP_NONE);
    }
    addQueue.clear();
}
void Gfx::drawRolled(const Sprite& s, float x, float y, float angle, float roll, float scale, Color mod, u8 alpha) {
    if (!s.tex) return;
    float c = std::cos(roll), k = std::max(0.22f, std::abs(c));
    if (s.set) {   // (a modelled aircraft is a solid already: it only darkens while it shows its belly)
        const float sh = c < 0 ? 0.72f : 1.0f;
        drawSet(s, x, y, angle, scale * s.dscale, Color{ (u8)(mod.r * sh), (u8)(mod.g * sh), (u8)(mod.b * sh), 255 }, alpha);
        return;
    }
    scale *= s.dscale;
    SDL_FRect dst = { x - s.ox * scale, y - s.oy * scale * k, s.w * scale, s.h * scale * k };
    SDL_FPoint pc = { s.ox * scale, s.oy * scale * k };
    float shade = c < 0 ? 0.72f : 1.0f;   // (the belly is in its own shadow)
    Color tint{ (u8)(mod.r * shade), (u8)(mod.g * shade), (u8)(mod.b * shade), 255 };
    bind(s, tint, alpha);
    if (softwareRenderer && rotCached(s.tex, dst.x, dst.y, dst.w, dst.h, pc.x, pc.y, angle, c < 0, tint, alpha)) return;
    SDL_RenderCopyExF(ren, s.tex, s.srcRect(), &dst, angle * 57.29578f, &pc, c < 0 ? SDL_FLIP_VERTICAL : SDL_FLIP_NONE);
}
void Gfx::drawRect(const Sprite& s, int x, int y, int w, int h, u8 alpha) {
    SDL_FRect dst = { (float)x, (float)y, (float)w, (float)h };
    bind(s, rgb(255, 255, 255), alpha);
    copyScaled(s.tex, s.srcRect(), dst);
}
void Gfx::fill(int x, int y, int w, int h, Color c) {
    if (w <= 0 || h <= 0) return;
    SDL_Rect r = { x, y, w, h };
    if (whiteBlock.tex) {   // (through the atlas: a fill between two sprites does not cut the batch)
        SDL_BlendMode bm = SDL_BLENDMODE_BLEND; SDL_GetRenderDrawBlendMode(ren, &bm);
        SDL_SetTextureColorMod(whiteBlock.tex, c.r, c.g, c.b); SDL_SetTextureAlphaMod(whiteBlock.tex, c.a); SDL_SetTextureBlendMode(whiteBlock.tex, bm);
        SDL_RenderCopy(ren, whiteBlock.tex, &whiteBlock.src, &r);
        return;
    }
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(ren, &r);
}
void Gfx::box(int x, int y, int w, int h, Color c) {
    if (whiteBlock.tex) {
        if (w <= 0 || h <= 0) return;
        fill(x, y, w, 1, c);
        if (h > 1) fill(x, y + h - 1, w, 1, c);
        if (h > 2) { fill(x, y + 1, 1, h - 2, c); if (w > 1) fill(x + w - 1, y + 1, 1, h - 2, c); }
        return;
    }
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    SDL_Rect r = { x, y, w, h };
    SDL_RenderDrawRect(ren, &r);
}
void Gfx::line(float x0, float y0, float x1, float y1, Color c) {
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    SDL_RenderDrawLineF(ren, x0, y0, x1, y1);
}
void Gfx::thickLine(float x0, float y0, float x1, float y1, Color c, float thick) {
    if (whiteBlock.tex && thick >= 1.8f) {   // one turned quad from the atlas instead of a line per pixel of width
        float len = std::sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
        if (len < 0.5f) return;
        drawSized(whiteBlock, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, len, std::max(1.0f, (float)(int)thick), std::atan2(y1 - y0, x1 - x0), c, c.a);
        return;
    }
    Vec2 d = Vec2(x1 - x0, y1 - y0).norm();
    Vec2 n(-d.y, d.x);
    int k = std::max(1, (int)thick);
    for (int i = 0; i < k; i++) {
        float off = (i - (k - 1) * 0.5f);
        line(x0 + n.x * off, y0 + n.y * off, x1 + n.x * off, y1 + n.y * off, c);
    }
}
void Gfx::circle(float cx, float cy, float r, Color c, int segs) {
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    SDL_FPoint pts[64];
    segs = std::min(segs, 63);
    for (int i = 0; i <= segs; i++) { float a = i * 6.2831853f / segs; pts[i] = { cx + std::cos(a) * r, cy + std::sin(a) * r }; }
    SDL_RenderDrawLinesF(ren, pts, segs + 1);
}
void Gfx::fillCircle(float cx, float cy, float r, Color c) {
    // draw as a scaled blob sprite (cheap)
    draw(blob, cx, cy, 0, r / 16.0f, c, c.a);
}
void Gfx::glowAdd(float cx, float cy, float r, Color c) {
    if (!blobAdd.tex) return;
    draw(blobAdd, cx, cy, 0, r / 16.0f, c, c.a);
}
void Gfx::addBloom(float sx, float sy, float radius, Color c, u8 alpha) {
    if (!bloomTex || !alpha || !(radius > 0) || !std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(radius) || bloomQueue.size() >= 240) return;
    if (sx + radius < 0 || sy + radius < 0 || sx - radius > SCREEN_W || sy - radius > VIEW_H) return;
    bloomQueue.push_back(BloomSpot{sx, sy, radius, c.r, c.g, c.b, alpha});
}

void Gfx::flushBloom() {
    if (bloomQueue.empty() || !bloomTex || !blobAdd.tex) { bloomQueue.clear(); return; }
    SDL_Texture* prev = SDL_GetRenderTarget(ren);
    if (SDL_SetRenderTarget(ren, bloomTex) != 0) { bloomQueue.clear(); return; }
    // ADD preserves destination alpha, so opaque black is required for the final ADD copy.
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_SetTextureBlendMode(blobAdd.tex, SDL_BLENDMODE_ADD);
    const float sx = (SCREEN_W / 4) / (float)SCREEN_W, sy = (VIEW_H / 4) / (float)VIEW_H;
    for (const BloomSpot& p : bloomQueue) {
        SDL_SetTextureColorMod(blobAdd.tex, p.cr, p.cg, p.cb);
        SDL_SetTextureAlphaMod(blobAdd.tex, p.a);
        SDL_FRect d{(p.x - p.r) * sx, (p.y - p.r) * sy, 2 * p.r * sx, 2 * p.r * sy};
        SDL_RenderCopyF(ren, blobAdd.tex, blobAdd.srcRect(), &d);
    }
    SDL_SetRenderTarget(ren, prev);
    SDL_SetTextureColorMod(bloomTex, 255, 255, 255);
    SDL_SetTextureAlphaMod(bloomTex, 255);
    SDL_Rect dst{0, 0, SCREEN_W, VIEW_H};
    SDL_RenderCopy(ren, bloomTex, nullptr, &dst);
    bloomQueue.clear();
}
void Gfx::drawRadial(const Sprite& s, float cx, float cy, float rx, float ry, float inner, Color mod, u8 alpha, float angle) {
    if (!s.tex || rx <= 0 || ry <= 0) return;
    if (softwareRenderer || rx < 32.0f || ry < 32.0f) { Sprite q = s; q.radial = 0; drawSized(q, cx, cy, rx * 2, ry * 2, angle, mod, alpha); return; }
    if (cx + rx < 0 || cy + ry < 0 || cx - rx > SCREEN_W || cy - ry > SCREEN_H) return;
    fillPx += 3.3 * rx * ry * (1.0 - inner * inner);
    SDL_Rect src = s.src.w > 0 ? s.src : SDL_Rect{ 0, 0, s.w, s.h };
    if (deferAdd && s.blend == SDL_BLENDMODE_ADD) {
        AddDraw d{ s.tex, src, SDL_FRect{ cx, cy, rx, ry }, angle, SDL_FPoint{ 0, 0 }, false, mod, alpha };
        d.inner = inner;
        addQueue.push_back(d);
        return;
    }
    SDL_SetTextureBlendMode(s.tex, (SDL_BlendMode)s.blend);
    radialNow(s.tex, src, cx, cy, rx, ry, inner, mod, alpha, angle);
}
void Gfx::radialNow(SDL_Texture* tex, const SDL_Rect& src, float cx, float cy, float rx, float ry, float inner, Color mod, u8 alpha, float angle) {
    int tw = 0, th = 0;
    if (SDL_QueryTexture(tex, nullptr, nullptr, &tw, &th) != 0 || tw <= 0 || th <= 0) return;
    const int N = std::max(rx, ry) > 220.0f ? 32 : 20;
    const float out = 1.0f / std::cos(3.14159265f / N);   // (the polygon's edges just outside the circle)
    const float u0 = (src.x + src.w * 0.5f) / tw, v0 = (src.y + src.h * 0.5f) / th, su = src.w * 0.5f / tw, sv = src.h * 0.5f / th;
    static std::vector<SDL_Vertex> vs; static std::vector<int> ix;
    vs.clear(); ix.clear();
    const SDL_Color col = { mod.r, mod.g, mod.b, alpha };
    const float ca = std::cos(angle), sa = std::sin(angle);   // (a turned sprite: the texture turns under the fixed polygon)
    auto vert = [&](float k, float c, float sn) { vs.push_back(SDL_Vertex{ SDL_FPoint{ cx + c * rx * k, cy + sn * ry * k }, col, SDL_FPoint{ u0 + (c * ca + sn * sa) * su * k, v0 + (sn * ca - c * sa) * sv * k } }); };
    if (inner <= 0) {
        vert(0, 0, 0);
        for (int i = 0; i < N; i++) { float a = i * 6.2831853f / N; vert(out, std::cos(a), std::sin(a)); }
        for (int i = 0; i < N; i++) { ix.push_back(0); ix.push_back(1 + i); ix.push_back(1 + (i + 1) % N); }
    } else {
        for (int i = 0; i < N; i++) { float a = i * 6.2831853f / N, c = std::cos(a), sn = std::sin(a); vert(inner, c, sn); vert(out, c, sn); }
        for (int i = 0; i < N; i++) { int a = 2 * i, b = 2 * ((i + 1) % N); ix.push_back(a); ix.push_back(a + 1); ix.push_back(b + 1); ix.push_back(a); ix.push_back(b + 1); ix.push_back(b); }
    }
    SDL_RenderGeometry(ren, tex, vs.data(), (int)vs.size(), ix.data(), (int)ix.size());
}
void Gfx::drawSized(const Sprite& s, float cx, float cy, float w, float h, float angle, Color mod, u8 alpha) {
    if (!s.tex) return;
    if (angle != 0 && w > 600 && w >= 4 * h) {
        // a long beam (a laser to a warhead high over the map, a rail shot across the screen): only the part over the view is drawn. Rotating the
        // whole of a 3000 px quad cost the CPU renderer 20-30 ms a beam - seconds a frame during a nuclear exchange - and a GPU nothing it shows
        Vec2 d(std::cos(angle), std::sin(angle));
        float t0 = -w * 0.5f, t1 = w * 0.5f;
        const float m = h + 8.0f, lo[2] = { -m, -m }, hi[2] = { SCREEN_W + m, SCREEN_H + m }, p0[2] = { cx, cy }, dv[2] = { d.x, d.y };
        for (int k = 0; k < 2; k++) {   // Liang-Barsky against the view, one axis at a time
            if (std::fabs(dv[k]) < 1e-6f) { if (p0[k] < lo[k] || p0[k] > hi[k]) return; continue; }
            float a = (lo[k] - p0[k]) / dv[k], b = (hi[k] - p0[k]) / dv[k];
            if (a > b) std::swap(a, b);
            t0 = std::max(t0, a); t1 = std::min(t1, b);
            if (t0 >= t1) return;
        }
        cx += d.x * (t0 + t1) * 0.5f; cy += d.y * (t0 + t1) * 0.5f; w = t1 - t0;
    }
    SDL_FRect dst = { cx - w * 0.5f, cy - h * 0.5f, w, h };
    fillPx += std::max(0.0f, std::min(dst.x + dst.w, (float)SCREEN_W) - std::max(dst.x, 0.0f)) * (double)std::max(0.0f, std::min(dst.y + dst.h, (float)SCREEN_H) - std::max(dst.y, 0.0f));
    if (s.radial && w >= 64 && h >= 64 && !softwareRenderer) { drawRadial(s, cx, cy, w * 0.5f, h * 0.5f, s.radial == 2 ? 0.3f : 0.0f, mod, alpha, angle); return; }   // (a big round one: a mesh)
    if (deferAdd && s.blend == SDL_BLENDMODE_ADD) {
        if (dst.x > SCREEN_W + dst.h || dst.y > SCREEN_H + dst.w || dst.x + dst.w < -dst.h || dst.y + dst.h < -dst.w) return;
        addQueue.push_back(AddDraw{ s.tex, s.src, dst, angle * 57.29578f, SDL_FPoint{ 0, 0 }, false, mod, alpha });
        return;
    }
    bind(s, mod, alpha);
    if (angle == 0) { copyScaled(s.tex, s.srcRect(), dst); return; }
    if (softwareRenderer) {
        // The CPU renderer rotates a texture by building a rotated copy for every call: with a battle's smoke, sparks, tracers and laser beams that
        // was most of the frame. Effects do not need it: a streak or a beam becomes a few lines along its heading (a soft band round a bright core,
        // as wide as the texture would be), anything rounder (smoke, dust, debris) is drawn upright, which reads the same.
        if (w >= 2.2f * h) {
            Vec2 d(std::cos(angle) * w * 0.5f, std::sin(angle) * w * 0.5f), n(-std::sin(angle), std::cos(angle));
            line(cx - d.x, cy - d.y, cx + d.x, cy + d.y, Color{ mod.r, mod.g, mod.b, alpha });
            const int k = clampi((int)(h / 3.0f), h >= 3.0f ? 1 : 0, 4);
            for (int i = 1; i <= k; i++) {
                float o = h * 0.38f * i / k, sh = 0.8f + 0.2f * (1.0f - (float)i / (k + 1));
                Color c{ mod.r, mod.g, mod.b, (u8)(alpha * 0.5f * (1.0f - (i - 1.0f) / (k + 0.5f))) };
                line(cx - d.x * sh + n.x * o, cy - d.y * sh + n.y * o, cx + d.x * sh + n.x * o, cy + d.y * sh + n.y * o, c);
                line(cx - d.x * sh - n.x * o, cy - d.y * sh - n.y * o, cx + d.x * sh - n.x * o, cy + d.y * sh - n.y * o, c);
            }
        } else copyScaled(s.tex, s.srcRect(), dst);
        return;
    }
    static const bool slowDbg = getenv("ONEHOUR_SLOWDRAW") != nullptr;
    u64 t0 = slowDbg ? SDL_GetPerformanceCounter() : 0;
    SDL_RenderCopyExF(ren, s.tex, s.srcRect(), &dst, angle * 57.29578f, nullptr, SDL_FLIP_NONE);
    if (slowDbg) { double ms = (SDL_GetPerformanceCounter() - t0) * 1000.0 / SDL_GetPerformanceFrequency(); if (ms > 20) fprintf(stderr, "[slowdraw] drawSized rot %.0f ms: sprite %dx%d dst %.0f,%.0f %.0fx%.0f\n", ms, s.w, s.h, dst.x, dst.y, dst.w, dst.h); }
}
void Gfx::discFill(float cx, float cy, float r, Color c) {
    if (!disc.tex || r < 1) return;
    if (r >= 32.0f && !softwareRenderer) { drawRadial(disc, cx, cy, r, r, 0, c, c.a); return; }
    SDL_FRect dst = { cx - r, cy - r, r * 2, r * 2 };
    bind(disc, c, c.a);
    copyScaled(disc.tex, disc.srcRect(), dst);
}
void Gfx::dashedCircle(float cx, float cy, float r, Color c, float phase, float dash, float gap) {
    if (r < 2) return;
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    float circ = 6.2831853f * r;
    int n = clampi((int)(circ / 3.0f), 24, 900);
    float step = circ / n, period = dash + gap;
    SDL_FPoint pts[3];
    for (int i = 0; i < n; i++) {
        float s = i * step + phase;
        if (std::fmod(s < 0 ? s + period * 1000 : s, period) > dash) continue;
        float a0 = i * 6.2831853f / n, a1 = (i + 1) * 6.2831853f / n;
        pts[0] = { cx + std::cos(a0) * r, cy + std::sin(a0) * r };
        pts[1] = { cx + std::cos(a1) * r, cy + std::sin(a1) * r };
        SDL_RenderDrawLinesF(ren, pts, 2);
    }
}
void Gfx::bevelPanel(int x, int y, int w, int h, Color base, bool raised) {
    fill(x, y, w, h, base);
    Color hi = shade(base, raised ? 1.35f : 0.65f), lo = shade(base, raised ? 0.6f : 1.3f);
    fill(x, y, w, 1, hi); fill(x, y, 1, h, hi);
    fill(x, y + h - 1, w, 1, lo); fill(x + w - 1, y, 1, h, lo);
}
// Characters past ASCII. Symbols get a glyph of their own (rows of five dots, '#' lit); superscripts and subscripts reuse an ASCII glyph
// drawn at half size, raised or lowered, so x² and m₁ read as they are printed in a book.
struct ExtraGlyph { u32 cp; const char* rows[7]; };
static const ExtraGlyph EXTRA_GLYPHS[] = {
    { 0x00D7, { ".....", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", "....." } },   // multiplication sign
    { 0x00F7, { ".....", "..#..", ".....", "#####", ".....", "..#..", "....." } },   // division sign
    { 0x221A, { "...##", "...#.", "...#.", "#..#.", ".#.#.", "..#..", "....." } },   // square root
    { 0x03C0, { ".....", "#####", ".#.#.", ".#.#.", ".#.#.", ".#..#", "....." } },   // pi
    { 0x2248, { ".....", ".#..#", "#.##.", ".....", ".#..#", "#.##.", "....." } },   // approximately equal
    { 0x00B1, { "..#..", "..#..", "#####", "..#..", "..#..", ".....", "#####" } },   // plus or minus
    { 0x00B0, { ".##..", "#..#.", "#..#.", ".##..", ".....", ".....", "....." } },   // degree
    { 0x2192, { ".....", "..#..", "...#.", "#####", "...#.", "..#..", "....." } },   // arrow
    { 0x2261, { ".....", "#####", ".....", "#####", ".....", "#####", "....." } },   // identical to
    { 0x00B7, { ".....", ".....", ".....", "..#..", ".....", ".....", "....." } },   // middle dot
    { 0x03B3, { ".....", "#...#", ".#.#.", "..#..", "..#..", ".#.#.", "..#.." } },   // gamma
    { 0x03C8, { "..#..", "#.#.#", "#.#.#", "#.#.#", ".###.", "..#..", "..#.." } },   // psi
    { 0x00F6, { ".#.#.", ".....", ".###.", "#...#", "#...#", "#...#", ".###." } },   // o with two dots
};
static const int EXTRA_N = (int)(sizeof(EXTRA_GLYPHS) / sizeof(EXTRA_GLYPHS[0]));
struct SmallGlyph { u32 cp; char ch; bool sup; };
static const SmallGlyph SMALL_GLYPHS[] = {
    { 0x2070, '0', true }, { 0x00B9, '1', true }, { 0x00B2, '2', true }, { 0x00B3, '3', true }, { 0x2074, '4', true }, { 0x2075, '5', true },
    { 0x2076, '6', true }, { 0x2077, '7', true }, { 0x2078, '8', true }, { 0x2079, '9', true }, { 0x207B, '-', true }, { 0x207F, 'n', true },
    { 0x02E3, 'x', true }, { 0x1D4F, 'k', true }, { 0x1D57, 't', true },
    { 0x2080, '0', false }, { 0x2081, '1', false }, { 0x2082, '2', false }, { 0x2083, '3', false }, { 0x2084, '4', false },
};
// The next character of a UTF-8 string (a broken sequence reads as '?' and moves on by one byte)
static u32 nextCodepoint(const char*& p) {
    const u8* q = (const u8*)p;
    u32 c = q[0];
    int n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
    if (n < 0) { p++; return '?'; }
    if (n > 0) c &= 0x3F >> n;
    for (int i = 1; i <= n; i++) {
        if ((q[i] & 0xC0) != 0x80) { p++; return '?'; }
        c = c << 6 | (q[i] & 0x3F);
    }
    p += n + 1;
    return c;
}
// A character's cell in the font texture, and how it sits: 0 on the line, 1 raised small, 2 lowered small
static int glyphOf(u32 cp, int& mode) {
    mode = 0;
    if (cp >= 32 && cp <= 126) return (int)cp - 32;
    for (int i = 0; i < EXTRA_N; i++) if (EXTRA_GLYPHS[i].cp == cp) return 95 + i;
    for (const SmallGlyph& s : SMALL_GLYPHS) if (s.cp == cp) { mode = s.sup ? 1 : 2; return s.ch - 32; }
    return '?' - 32;
}
static int glyphScale(int mode, int scale) { return mode && scale >= 2 ? scale / 2 : scale; }
int Gfx::textW(const char* s, int scale) {
    int w = 0, mode;
    if (s) for (const char* p = s; *p; ) { glyphOf(nextCodepoint(p), mode); w += 6 * glyphScale(mode, scale); }
    return w;
}
void Gfx::text(int x, int y, const char* s, Color c, int scale, bool shadow) {
    if (!s) return;
    for (int pass = shadow ? 0 : 1; pass < 2; pass++) {
        int cx = x + (pass == 0 ? scale : 0), cy = y + (pass == 0 ? scale : 0);
        if (pass == 0) SDL_SetTextureColorMod(font, 0, 0, 0); else SDL_SetTextureColorMod(font, c.r, c.g, c.b);
        SDL_SetTextureAlphaMod(font, pass == 0 ? (u8)(c.a * 0.7f) : c.a);
        for (const char* p = s; *p; ) {
            int mode, gi = glyphOf(nextCodepoint(p), mode), sc = glyphScale(mode, scale);
            int dy = mode == 0 ? 0 : sc < scale ? (mode == 1 ? -scale / 2 : 4 * scale) : (mode == 1 ? -2 : 2);   // (at scale 1 the small glyph cannot shrink: it only moves)
            SDL_Rect src = { gi * 6, 0, 6, 8 };
            SDL_Rect dst = { cx, cy + dy, 6 * sc, 8 * sc };
            SDL_RenderCopy(ren, font, &src, &dst);
            cx += 6 * sc;
        }
    }
}
void Gfx::beginFrame(Color clear) {
    bloomQueue.clear();
    for (auto* t : worldRetired) SDL_DestroyTexture(t);   // textures given up last frame: its draws were flushed at present, so they are free now
    worldRetired.clear();
    SDL_SetRenderDrawColor(ren, clear.r, clear.g, clear.b, 255);
    SDL_RenderClear(ren);
}
void Gfx::present() { SDL_RenderPresent(ren); }

// ------------------------------------------------------------ font
void Gfx::buildFont() {
    Canvas c((95 + EXTRA_N) * 6, 8);
    for (int g = 0; g < 95; g++) for (int col = 0; col < 5; col++) for (int row = 0; row < 7; row++)
        if (FONT5x7[g][col] >> row & 1) c.set(g * 6 + col, row, rgb(255, 255, 255));
    for (int g = 0; g < EXTRA_N; g++) for (int row = 0; row < 7; row++) for (int col = 0; col < 5; col++)
        if (EXTRA_GLYPHS[g].rows[row][col] == '#') c.set((95 + g) * 6 + col, row, rgb(255, 255, 255));
    font = fromCanvasSolo(c, 0, 0, false).tex;   // (its own texture: text cuts glyphs out of it by position, nearest-filtered at every scale)
}

// ------------------------------------------------------------ baked world terrain (see terrain.cpp)
// One baked world pixel as RGB565, dithered by the 4x4 Bayer table on world coordinates, so the ground patterns line up across chunks and patches.
static u16 dithered565(u32 argb, int wx, int wy) {
    static const int BAYER[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    Color col = Canvas::unpack(argb);
    const float u = (BAYER[(wy & 3) * 4 + (wx & 3)] + 0.5f) / 16.0f;   // a full-step ordered threshold: smooth gradients (sea depth, dusk light) show no bands
    int r = std::min(31, (int)(col.r * (31.0f / 255.0f) + u)), gg = std::min(63, (int)(col.g * (63.0f / 255.0f) + u)), b = std::min(31, (int)(col.b * (31.0f / 255.0f) + u));
    return (u16)((r << 11) | (gg << 5) | b);
}
// The colour grade every baked ground pixel gets, and every repainted patch with it: a touch more colour and depth than the painter's own palette,
// and broad patches of warmer and cooler light drifting over the land (sun and high cloud on a summer field), so a wide meadow or a sweep of
// desert never reads as one flat colour. Baked once: it costs nothing a frame.
static float groundLight(int wx, int wy) {
    static std::vector<float> grid; static const int CELLPX = 900, GW = WORLD_W / CELLPX + 3;
    if (grid.empty()) { Rng r(4242); grid.resize((size_t)GW * GW); for (auto& v : grid) v = r.f(); }
    float fx = wx / (float)CELLPX, fy = wy / (float)CELLPX; int ix = (int)fx, iy = (int)fy; float tx = fx - ix, ty = fy - iy;
    tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
    const float* g = &grid[(size_t)iy * GW + ix];
    return (g[0] + (g[1] - g[0]) * tx) * (1 - ty) + (g[GW] + (g[GW + 1] - g[GW]) * tx) * ty;
}
static u32 gradeGround(u32 argb, int wx, int wy) {
    static const bool off = getenv("ONEHOUR_NOGRADE") != nullptr;
    if (off) return argb;
    Color c = Canvas::unpack(argb);
    float r = c.r, g = c.g, b = c.b, l = 0.299f * r + 0.587f * g + 0.114f * b;
    const float S = 1.13f, C = 1.07f, MID = 108.0f;
    r = l + (r - l) * S; g = l + (g - l) * S; b = l + (b - l) * S;   // richer colour
    r = MID + (r - MID) * C; g = MID + (g - MID) * C; b = MID + (b - MID) * C;   // a little more depth
    float w = (groundLight(wx, wy) - 0.5f) * 0.14f;   // +-7%: warm sunlit patches, cooler shaded ones
    r *= 1.0f + w; g *= 1.0f + w * 0.55f; b *= 1.0f - w * 0.7f;
    // daylight exposure: the painter's palette sat low (a sunny field averaged a third of full brightness); lift the darks and mids, keep the
    // highlights where they are, so the ground reads as sunlit and the shadows of things on it have room to show
    auto lift = [](float v) { float x = clampf(v / 255.0f, 0, 1); x = x + 0.42f * x * (1.0f - x) * (1.0f - 0.35f * x); return x * 255.0f * 1.04f; };
    r = lift(r); g = lift(g); b = lift(b);
    return Canvas::pack(Color{ (u8)clampf(r, 0, 255), (u8)clampf(g, 0, 255), (u8)clampf(b, 0, 255), c.a });
}

// RGB565 back to the 32-bit ABGR8888 layout of the software renderer's textures; the high bits repeat into the low bits so full colours stay full.
static u32 expand565(u16 p) {
    int r = p >> 11, g = p >> 5 & 63, b = p & 31;
    return Canvas::pack(Color{ (u8)(r << 3 | r >> 2), (u8)(g << 2 | g >> 4), (u8)(b << 3 | b >> 2), 255 });
}

bool Gfx::openSeaBlock(int px0, int py0, int size) const {
    for (int ty = py0 / TILE - 1; ty <= (py0 + size) / TILE; ty++) for (int tx = px0 / TILE - 1; tx <= (px0 + size) / TILE; tx++) {
        if (!inMap(tx, ty)) continue;
        if (g_map.tiles[ty * MAP_W + tx] != T_WATER || g_map.shoreDist[(size_t)ty * MAP_W + tx] < 8) return false;   // (8 tiles out the baked sea is open water: waves and depth only, see SEA_OPEN in terrain.cpp)
    }
    return true;
}

// A 2x bilinear step has fixed weights: every output pixel is 9/16 of its own half pixel, 3/16 of each of the two nearest along the rows and the columns,
// 1/16 of the diagonal one (integer arithmetic: a float version per sample cost a tenth of a second per chunk)
static void upscale565(const u16* in, int hw, int hh, u16* out) {
    // 2x bilinear (weights 9:3:3:1, the source pixel nearest first): 9A + 3A' + 3B + B' = 3V(x) + V(x'), with V = 3A + B worked out once per
    // source pixel for each output row, so each output pixel is two adds and a shift per channel (the same numbers, a third of the time)
    static thread_local std::vector<u8> rgb; rgb.resize((size_t)hw * hh * 3);
    static thread_local std::vector<int> V; V.resize((size_t)hw * 3);
    for (int i = 0; i < hw * hh; i++) { u16 p = in[i]; int r = p >> 11, g = p >> 5 & 63, b2 = p & 31; rgb[i * 3] = (u8)(r << 3 | r >> 2); rgb[i * 3 + 1] = (u8)(g << 2 | g >> 4); rgb[i * 3 + 2] = (u8)(b2 << 3 | b2 >> 2); }
    const int W = hw * 2, H = hh * 2;
    auto pack = [](int r, int g, int b) { return (u16)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); };   // (each channel is at most 255 after >> 4)
    for (int j = 0; j < H; j++) {
        const int ky = j >> 1, oy = (j & 1) ? std::min(hh - 1, ky + 1) : std::max(0, ky - 1);
        const u8* A = &rgb[(size_t)ky * hw * 3]; const u8* B = &rgb[(size_t)oy * hw * 3];
        for (int x = 0; x < hw * 3; x++) V[x] = 3 * A[x] + B[x];
        u16* o = &out[(size_t)j * W];
        for (int kx = 0; kx < hw; kx++) {
            const int* c = &V[kx * 3];
            const int* l = &V[std::max(0, kx - 1) * 3];
            const int* r = &V[std::min(hw - 1, kx + 1) * 3];
            o[2 * kx] = pack((3 * c[0] + l[0] + 8) >> 4, (3 * c[1] + l[1] + 8) >> 4, (3 * c[2] + l[2] + 8) >> 4);
            o[2 * kx + 1] = pack((3 * c[0] + r[0] + 8) >> 4, (3 * c[1] + r[1] + 8) >> 4, (3 * c[2] + r[2] + 8) >> 4);
        }
    }
}

void Gfx::subTexels(const WorldChunk& ch, int k, std::vector<u16>& out) const {
    const int S = WORLD_SUB;
    out.resize((size_t)S * S);
    if (!ch.blkHalf[k]) { std::copy(ch.blk[k].begin(), ch.blk[k].end(), out.begin()); return; }
    upscale565(ch.blk[k].data(), S / 2, S / 2, out.data());
}

void Gfx::bakeTerrain() {
    static_assert(TERRAIN_BAND == WORLD_CHUNK, "a baked band is one row of chunks");
    static_assert(WORLD_SUB * WORLD_SUBS == WORLD_CHUNK, "a chunk is a square of sub-blocks");
    // The bake paints the world one band (a row of chunks) at a time; each band is graded and dithered into the chunks' RGB565 pixels as it comes
    // out, so neither a 32-bit copy of the whole world nor of a whole chunk row outlives its band. No texture is made here: makeChunkTexture
    // gives one to a chunk when drawWorld first shows it.
    worldCols = (WORLD_W + WORLD_CHUNK - 1) / WORLD_CHUNK; worldRows = (WORLD_H + WORLD_CHUNK - 1) / WORLD_CHUNK;
    worldChunks.assign((size_t)worldCols * worldRows, WorldChunk());
    worldResident = 0;
    const bool fullSea = getenv("ONEHOUR_FULLSEA") != nullptr;
    for (int cy = 0; cy < worldRows; cy++) for (int cx = 0; cx < worldCols; cx++) {
        WorldChunk& ch = worldChunks[(size_t)cy * worldCols + cx];
        int x0 = cx * WORLD_CHUNK, y0 = cy * WORLD_CHUNK;
        ch.w = std::min(WORLD_CHUNK, WORLD_W - x0); ch.h = std::min(WORLD_CHUNK, WORLD_H - y0);
        bool all = true;
        for (int k = 0; k < WORLD_SUBS * WORLD_SUBS; k++) {
            int bx = x0 + (k % WORLD_SUBS) * WORLD_SUB, by = y0 + (k / WORLD_SUBS) * WORLD_SUB;
            ch.blkHalf[k] = !fullSea && openSeaBlock(bx, by, WORLD_SUB);
            all = all && ch.blkHalf[k];
            ch.blk[k].assign(ch.blkHalf[k] ? (size_t)(WORLD_SUB / 2) * (WORLD_SUB / 2) : (size_t)WORLD_SUB * WORLD_SUB, 0);
        }
        ch.half = all;
    }
    groundLight(0, 0);   // (its noise grid made before the threads read it)
    const char* wp = getenv("ONEHOUR_WORLDBMP");   // debugging: dump the baked ground (ONEHOUR_WORLDBMP=file.bmp) - only then is the whole world held at once
    const char* op = getenv("ONEHOUR_OVERVIEW");   // debugging: the whole baked map shrunk to 960x960 (ONEHOUR_OVERVIEW=file.bmp)
    std::vector<u32> full; if (wp) full.assign((size_t)WORLD_W * WORLD_H, 0);
    TerrainOverview mini, big;
    terrainOverviewBegin(mini, 232, 232);
    if (op) terrainOverviewBegin(big, 960, 960);
    terrainBake([&](const Canvas& band, int oy) {
        if (wp) std::copy(band.px.begin(), band.px.end(), full.begin() + (size_t)oy * WORLD_W);
        terrainOverviewAdd(mini, band, oy);
        if (op) terrainOverviewAdd(big, band, oy);
        const int cy = oy / WORLD_CHUNK;
        bakeRows(band.h, [&](int ya, int yb) {   // graded and dithered on every core
            for (int yl = ya; yl < yb; yl++) {
                const int wy = oy + yl;
                for (int cx = 0; cx < worldCols; cx++) {
                    WorldChunk& ch = worldChunks[(size_t)cy * worldCols + cx];
                    const int x0 = cx * WORLD_CHUNK, y = wy - cy * WORLD_CHUNK, by = y / WORLD_SUB, ly = y % WORLD_SUB;
                    const u32* src = &band.px[(size_t)yl * band.w + x0];
                    for (int bx = 0; bx < WORLD_SUBS; bx++) {
                        const int k = by * WORLD_SUBS + bx, sx0 = bx * WORLD_SUB;
                        std::vector<u16>& blk = ch.blk[k];
                        if (!ch.blkHalf[k]) { for (int x = 0; x < WORLD_SUB; x++) blk[(size_t)ly * WORLD_SUB + x] = dithered565(gradeGround(src[sx0 + x], x0 + sx0 + x, wy), x0 + sx0 + x, wy); continue; }
                        if (ly & 1) continue;   // a half sub-block: each pixel averages the graded 2x2 block it stands for (rows pair up: the band is a whole chunk row)
                        const u32* src2 = src + band.w;
                        const int hw = WORLD_SUB / 2;
                        for (int hx = 0; hx < hw; hx++) {
                            int r = 0, g = 0, b = 0;
                            for (int q = 0; q < 4; q++) {
                                int ix = sx0 + hx * 2 + (q & 1);
                                Color c = Canvas::unpack(gradeGround((q < 2 ? src : src2)[ix], x0 + ix, wy + (q >> 1)));
                                r += c.r; g += c.g; b += c.b;
                            }
                            blk[(size_t)(ly / 2) * hw + hx] = dithered565(Canvas::pack(Color{ (u8)((r + 2) / 4), (u8)((g + 2) / 4), (u8)((b + 2) / 4), 255 }), (x0 + sx0) / 2 + hx, wy / 2);
                        }
                    }
                }
            }
        });
    });
    if (wp) {
        if (SDL_Surface* sf = SDL_CreateRGBSurfaceWithFormatFrom(full.data(), WORLD_W, WORLD_H, 32, WORLD_W * 4, SDL_PIXELFORMAT_ABGR8888)) { SDL_SaveBMP(sf, wp); SDL_FreeSurface(sf); }
        std::vector<u32>().swap(full);
    }
    if (op) {
        Canvas bigC(960, 960);
        terrainOverviewEnd(big, bigC);
        if (SDL_Surface* sf = SDL_CreateRGBSurfaceWithFormatFrom(bigC.px.data(), bigC.w, bigC.h, 32, bigC.w * 4, SDL_PIXELFORMAT_ABGR8888)) { SDL_SaveBMP(sf, op); SDL_FreeSurface(sf); }
    }
    Canvas miniC(232, 232);
    terrainOverviewEnd(mini, miniC);
    minimapTerrain = fromCanvasSolo(miniC, 0, 0, true);
    if (getenv("ONEHOUR_BAKESTAT")) {   // how the baked ground is stored (half: open-sea chunks kept at half resolution)
        size_t bytes = 0; int halves = 0, halfBlocks = 0;
        for (auto& ch : worldChunks) { for (int k = 0; k < WORLD_SUBS * WORLD_SUBS; k++) { bytes += ch.blk[k].size() * 2; halfBlocks += ch.blkHalf[k]; } halves += ch.half; }
        printf("bake: %d chunks (%d all open sea), %d of %d sub-blocks at half resolution, %.1f MB of RGB565\n", (int)worldChunks.size(), halves, halfBlocks, (int)worldChunks.size() * WORLD_SUBS * WORLD_SUBS, bytes / 1048576.0);
    }
    // fog mask, filtered bilinearly at creation time (hint is read when the texture is created)
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    shroudTex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, MAP_W * SHROUD_SS, MAP_H * SHROUD_SS);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    if (shroudTex) SDL_SetTextureBlendMode(shroudTex, SDL_BLENDMODE_BLEND);
}

void Gfx::rebakeTerrain() {
    for (auto& ch : worldChunks) if (ch.tex) worldRetired.push_back(ch.tex);
    worldChunks.clear(); worldResident = 0;
    if (minimapTerrain.tex) SDL_DestroyTexture(minimapTerrain.tex);
    if (shroudTex) SDL_DestroyTexture(shroudTex);
    minimapTerrain = Sprite(); shroudTex = nullptr;
    bakeTerrain();
    terrainEdited = false;
}

void Gfx::refreshTerrain(int vx0, int vy0, int vx1, int vy1, double budgetMs) {
    if (g_map.cleared.empty()) return;
    // one structure's footprint at a time (Map::clearForStructure ends each with -1): structures placed far apart must not merge into one huge rectangle
    const u64 t0 = SDL_GetPerformanceCounter(), freq = SDL_GetPerformanceFrequency();
    std::vector<int> group, left;
    for (size_t i = 0; i <= g_map.cleared.size(); i++) {
        if (i < g_map.cleared.size() && g_map.cleared[i] >= 0) { group.push_back(g_map.cleared[i]); continue; }
        if (group.empty()) continue;
        bool inView = false;
        for (int t : group) { int tile = t & 0xFFFFFF, x = tile % MAP_W, y = tile / MAP_W; if (x >= vx0 - 2 && x <= vx1 + 2 && y >= vy0 - 2 && y <= vy1 + 2) { inView = true; break; } }
        if (inView || (SDL_GetPerformanceCounter() - t0) * 1000.0 / freq < budgetMs) uploadTerrainPatch(group);
        else { left.insert(left.end(), group.begin(), group.end()); left.push_back(-1); }   // (next frame)
        group.clear();
    }
    g_map.cleared.swap(left);
}

void Gfx::uploadTerrainPatch(const std::vector<int>& group) {
    int x = 0, y = 0, w = 0, h = 0; std::vector<u32> px;
    bool ok = terrainRepaint(group, x, y, w, h, px);
    if (!ok || worldChunks.empty()) return;
    terrainEdited = true;
    // the patch goes into the CPU copy of every chunk it touches (dithered as the bake does), and into their textures where they have one
    for (int cy = y / WORLD_CHUNK; cy <= (y + h - 1) / WORLD_CHUNK && cy < worldRows; cy++) for (int cx = x / WORLD_CHUNK; cx <= (x + w - 1) / WORLD_CHUNK && cx < worldCols; cx++) {
        WorldChunk& ch = worldChunks[(size_t)cy * worldCols + cx];
        if (ch.half) continue;   // (open sea: nothing is ever cleared there)
        int ax = std::max(x, cx * WORLD_CHUNK), ay = std::max(y, cy * WORLD_CHUNK);   // the part of the patch in this chunk (world px)
        int bx = std::min(x + w, (cx + 1) * WORLD_CHUNK), by = std::min(y + h, (cy + 1) * WORLD_CHUNK);
        if (bx <= ax || by <= ay) continue;
        int lx = ax - cx * WORLD_CHUNK, ly = ay - cy * WORLD_CHUNK, rw = bx - ax, rh = by - ay;   // the same part in chunk px
        for (int j = 0; j < rh; j++) for (int i = 0; i < rw; i++) {
            u32 v = px[(size_t)(ay - y + j) * w + (ax - x + i)];
            if ((v >> 24) == 0) continue;   // (clear: nothing grew or was quarried there, the ground stays as it is)
            const int cxp = lx + i, cyp = ly + j, k = (cyp / WORLD_SUB) * WORLD_SUBS + cxp / WORLD_SUB;
            if (ch.blkHalf[k]) continue;   // (open sea: nothing is ever cleared there)
            ch.blk[k][(size_t)(cyp % WORLD_SUB) * WORLD_SUB + cxp % WORLD_SUB] = dithered565(gradeGround(v, ax + i, ay + j), ax + i, ay + j);
        }
        uploadChunkRect(ch, lx, ly, rw, rh);
    }
}

// Gives a chunk its texture (RGB565 on a GPU, ABGR8888 on the software renderer) and fills it from the chunk's CPU pixels. When the cap is
// reached, the least recently drawn texture goes first, but never one this draw still needs (a window spanning more chunks than the cap keeps them all).
void Gfx::makeChunkTexture(WorldChunk& ch, u32 stamp) {
    static const bool prof = getenv("ONEHOUR_CHUNKPROF") != nullptr;
    u64 t0 = prof ? SDL_GetPerformanceCounter() : 0;
    struct Done { bool on; u64 t0; const WorldChunk& c; ~Done() { if (on) fprintf(stderr, "[chunk] %s %dx%d %.1f ms\n", c.half ? "half" : "full", c.w, c.h, (SDL_GetPerformanceCounter() - t0) * 1000.0 / SDL_GetPerformanceFrequency()); } } done{ prof, t0, ch };
    while (worldResident >= WORLD_RESIDENT) {
        WorldChunk* old = nullptr;
        for (auto& o : worldChunks) if (o.tex && o.used != stamp && (!old || o.used < old->used)) old = &o;
        if (!old) break;
        worldRetired.push_back(old->tex); old->tex = nullptr; worldResident--;
    }
    // a half-resolution sea chunk: on a GPU a texture of its own size drawn scaled up (bilinear); the software renderer gets it scaled up on the CPU
    const bool gpuHalf = ch.half && !softwareRenderer;
    ch.tex = SDL_CreateTexture(ren, softwareRenderer ? SDL_PIXELFORMAT_ABGR8888 : SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STATIC, gpuHalf ? ch.w / 2 : ch.w, gpuHalf ? ch.h / 2 : ch.h);
    if (!ch.tex) return;
    SDL_SetTextureBlendMode(ch.tex, SDL_BLENDMODE_NONE);
    if (gpuHalf) SDL_SetTextureScaleMode(ch.tex, SDL_ScaleModeLinear);
    worldResident++;
    uploadChunkRect(ch, 0, 0, ch.w, ch.h);
}

void Gfx::uploadChunkRect(WorldChunk& ch, int x, int y, int w, int h) {
    if (!ch.tex) return;
    const int S = WORLD_SUB, NS = WORLD_SUBS;
    if (ch.half && !softwareRenderer) {   // all open sea on a GPU: the half-size texture, assembled from the half sub-blocks as they are
        const int hs = S / 2, hw = ch.w / 2;
        std::vector<u16> all((size_t)hw * (ch.h / 2));
        for (int k = 0; k < NS * NS; k++) for (int j = 0; j < hs; j++) std::copy(&ch.blk[k][(size_t)j * hs], &ch.blk[k][(size_t)j * hs] + hs, &all[(size_t)((k / NS) * hs + j) * hw + (k % NS) * hs]);
        SDL_UpdateTexture(ch.tex, nullptr, all.data(), hw * 2);
        return;
    }
    // every sub-block the rectangle touches: its part of the rectangle (a half one scaled up first)
    std::vector<u16> tex;
    std::vector<u32> px;
    for (int by = y / S; by <= (y + h - 1) / S && by < NS; by++) for (int bx = x / S; bx <= (x + w - 1) / S && bx < NS; bx++) {
        const int k = by * NS + bx;
        const int ax = std::max(x, bx * S), ay = std::max(y, by * S), ex = std::min(x + w, (bx + 1) * S), ey = std::min(y + h, (by + 1) * S);
        if (ex <= ax || ey <= ay) continue;
        const u16* src; int pitch;
        if (ch.blkHalf[k]) { subTexels(ch, k, tex); src = tex.data(); } else src = ch.blk[k].data();
        pitch = S;
        SDL_Rect r = { ax, ay, ex - ax, ey - ay };
        const u16* first = src + (size_t)(ay - by * S) * pitch + (ax - bx * S);
        if (!softwareRenderer) { SDL_UpdateTexture(ch.tex, &r, first, pitch * 2); continue; }
        px.resize((size_t)r.w * r.h);
        for (int j = 0; j < r.h; j++) for (int i = 0; i < r.w; i++) px[(size_t)j * r.w + i] = expand565(first[(size_t)j * pitch + i]);
        SDL_UpdateTexture(ch.tex, &r, px.data(), r.w * 4);
    }
}

void Gfx::drawWorld(int wx, int wy, int w, int h, int dx, int dy) {
    if (worldChunks.empty() || w <= 0 || h <= 0) return;
    int x1 = std::min(WORLD_W, wx + w), y1 = std::min(WORLD_H, wy + h);
    dx += std::max(0, wx) - wx; dy += std::max(0, wy) - wy;
    wx = std::max(0, wx); wy = std::max(0, wy);
    u32 stamp = ++worldStamp;   // (marks the chunks this draw uses, so making room for one never frees another this draw needs)
    for (int cy = wy / WORLD_CHUNK; cy < worldRows && cy * WORLD_CHUNK < y1; cy++) for (int cx = wx / WORLD_CHUNK; cx < worldCols && cx * WORLD_CHUNK < x1; cx++) {
        WorldChunk& ch = worldChunks[(size_t)cy * worldCols + cx];
        if (!ch.tex) makeChunkTexture(ch, stamp);
        if (!ch.tex) continue;
        ch.used = stamp;
        int ax = std::max(wx, cx * WORLD_CHUNK), ay = std::max(wy, cy * WORLD_CHUNK), bx = std::min(x1, (cx + 1) * WORLD_CHUNK), by = std::min(y1, (cy + 1) * WORLD_CHUNK);
        if (ch.half && !softwareRenderer) {   // a half-resolution sea chunk: whole half texels, so the scaled copy lines up (it may reach a pixel past the window)
            int lx0 = (ax - cx * WORLD_CHUNK) / 2, ly0 = (ay - cy * WORLD_CHUNK) / 2, lx1 = (bx - cx * WORLD_CHUNK + 1) / 2, ly1 = (by - cy * WORLD_CHUNK + 1) / 2;
            SDL_Rect src = { lx0, ly0, lx1 - lx0, ly1 - ly0 }, dst = { dx + (cx * WORLD_CHUNK + lx0 * 2 - wx), dy + (cy * WORLD_CHUNK + ly0 * 2 - wy), (lx1 - lx0) * 2, (ly1 - ly0) * 2 };
            SDL_RenderCopy(ren, ch.tex, &src, &dst);
            continue;
        }
        SDL_Rect src = { ax - cx * WORLD_CHUNK, ay - cy * WORLD_CHUNK, bx - ax, by - ay }, dst = { dx + (ax - wx), dy + (ay - wy), bx - ax, by - ay };
        SDL_RenderCopy(ren, ch.tex, &src, &dst);
    }
}

void Gfx::updateShroud(const std::vector<u8>& fog, bool force) {
    if (!shroudTex) return;
    // Three levels: ground never seen is covered completely (a mottled near-black, fully opaque: nothing shows through it), remembered ground lies
    // under a cool grey veil (its terrain and structures show, its people do not), ground in sight is clear. The tile levels are upsampled with
    // bilinear weights and the boundaries pushed around by value noise, so they are ragged, cloudy fringes instead of a staircase of tiles.
    const int SS = SHROUD_SS, W2 = MAP_W * SS, H2 = MAP_H * SS;
    static std::vector<u32> buf; static std::vector<float> noise;
    static std::vector<u8> mottle, edgeN, bakedT;   // the mottling and the fringe displacement (edgeN / 255) are fixed per pixel: baked per tile the first
                                                    // time a tile needs them (bakedT bit 0: mottle, bit 1: fringe), looked up after that
    if (noise.empty()) { Rng r(99); noise.resize(64 * 64); for (auto& v : noise) v = r.f(); }
    auto vn = [&](float x, float y) {
        int ix = (int)std::floor(x), iy = (int)std::floor(y); float fx = x - ix, fy = y - iy; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
        auto at = [&](int a, int b) { return noise[(b & 63) * 64 + (a & 63)]; };
        return lerpf(lerpf(at(ix, iy), at(ix + 1, iy), fx), lerpf(at(ix, iy + 1), at(ix + 1, iy + 1), fx), fy);
    };
    if ((int)mottle.size() != W2 * H2) { mottle.assign((size_t)W2 * H2, 0); edgeN.assign((size_t)W2 * H2, 0); bakedT.assign((size_t)MAP_W * MAP_H, 0); }
    auto needMottle = [&](int tx, int ty) {
        u8& b = bakedT[(size_t)ty * MAP_W + tx]; if (b & 1) return; b |= 1;
        for (int y = ty * SS; y < ty * SS + SS; y++) for (int x = tx * SS; x < tx * SS + SS; x++) mottle[(size_t)y * W2 + x] = (u8)(vn(x * 0.35f, y * 0.35f) * 10);
    };
    auto needEdge = [&](int tx, int ty) {
        u8& b = bakedT[(size_t)ty * MAP_W + tx]; if (b & 2) return; b |= 2;
        for (int y = ty * SS; y < ty * SS + SS; y++) for (int x = tx * SS; x < tx * SS + SS; x++)
            edgeN[(size_t)y * W2 + x] = (u8)clampi((int)std::lround((vn(x * 0.55f + 11, y * 0.55f + 5) * 0.65f + vn(x * 1.4f, y * 1.4f) * 0.35f) * 255.0f), 0, 255);
    };
    // Only the tiles whose fog changed, and the ring of tiles round them (the bilinear fringe of a tile reaches one tile into its neighbours), are
    // rebuilt, and the texture is updated band by band (BLK tile rows at a time, the span of what changed in it). The old scheme rebuilt whole
    // 8 x 8-tile blocks and all eight neighbours of each for every tile that changed: in a late battle that was most of the frame's CPU time.
    // A new texture (a rebaked map) or a new match starts from nothing: the whole mask is rebuilt. (Patching only what changed since the last
    // refresh left the previous match's explored ground clear in the new texture, so the map showed through the fog.)
    static std::vector<u8> last;
    static SDL_Texture* lastTex = nullptr;
    static std::vector<u8> dirty;   // per tile
    const int BLK = 8, BH = (MAP_H + BLK - 1) / BLK;
    bool full = force || shroudTex != lastTex || (int)buf.size() != W2 * H2 || last.size() != fog.size();
    lastTex = shroudTex;
    if (full) { buf.assign((size_t)W2 * H2, 0); dirty.assign((size_t)MAP_W * MAP_H, 1); }
    else {
        bool any = false;
        for (int i = 0; i < MAP_W * MAP_H; i++) if (fog[i] != last[i]) {
            if (!any) { dirty.assign((size_t)MAP_W * MAP_H, 0); any = true; }
            int x = i % MAP_W, y = i / MAP_W;
            for (int j = std::max(0, y - 1); j <= std::min(MAP_H - 1, y + 1); j++) for (int k = std::max(0, x - 1); k <= std::min(MAP_W - 1, x + 1); k++) dirty[(size_t)j * MAP_W + k] = 1;
        }
        if (!any) return;
    }
    last = fog;
    static const float LV[3] = { 0.0f, 0.5f, 1.0f };
    const float DIM = 118.0f;   // the remembered veil's opacity
    auto E = [&](int a, int b) { return LV[fog[clampi(b, 0, MAP_H - 1) * MAP_W + clampi(a, 0, MAP_W - 1)]]; };
    auto pack = [](float a, int r, int g, int b) { return (u32)clampi((int)a, 0, 255) << 24 | (u32)b << 16 | (u32)g << 8 | (u32)r; };
    auto F = [&](int a, int b) { return fog[clampi(b, 0, MAP_H - 1) * MAP_W + clampi(a, 0, MAP_W - 1)]; };
    for (int band = 0; band < BH; band++) {
        int bx0 = MAP_W, bx1 = -1;
        const int ty0 = band * BLK, ty1 = std::min(MAP_H, ty0 + BLK);
        for (int ty = ty0; ty < ty1; ty++) for (int tx = 0; tx < MAP_W; tx++) {
            if (!dirty[(size_t)ty * MAP_W + tx]) continue;
            bx0 = std::min(bx0, tx); bx1 = std::max(bx1, tx);
            const int px0 = tx * SS, py0 = ty * SS;
            // one level all round (the tile and its eight neighbours): no fringe, a plain fill
            const u8 l0 = F(tx, ty);
            bool flat = true;
            for (int j = -1; j <= 1 && flat; j++) for (int k = -1; k <= 1; k++) if (F(tx + k, ty + j) != l0) { flat = false; break; }
            if (flat) {
                if (l0 == 0) needMottle(tx, ty);
                for (int y = py0; y < py0 + SS; y++) for (int x = px0; x < px0 + SS; x++) {
                    u32& o = buf[(size_t)y * W2 + x];
                    if (l0 == 2) o = 0;
                    else if (l0 == 1) o = pack(DIM, 14, 20, 30);
                    else { int m = mottle[(size_t)y * W2 + x]; o = pack(255, 5 + m / 3, 8 + m / 3, 12 + m / 2); }
                }
                continue;
            }
            needMottle(tx, ty); needEdge(tx, ty);
            for (int y = py0; y < py0 + SS; y++) for (int x = px0; x < px0 + SS; x++) {
                float fx = (x + 0.5f) / SS - 0.5f, fy = (y + 0.5f) / SS - 0.5f;
                int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy); float tx2 = fx - x0, ty2 = fy - y0;
                float a00 = E(x0, y0), a10 = E(x0 + 1, y0), a01 = E(x0, y0 + 1), a11 = E(x0 + 1, y0 + 1);
                float v = lerpf(lerpf(a00, a10, tx2), lerpf(a01, a11, tx2), ty2);
                u32& o = buf[(size_t)y * W2 + x];
                int m = mottle[(size_t)y * W2 + x];
                bool pflat = a00 == a10 && a00 == a01 && a00 == a11;   // inside one level: no fringe to displace
                if (!pflat) v = clampf(v + (edgeN[(size_t)y * W2 + x] * (1.0f / 255.0f) - 0.5f) * 0.34f, 0.0f, 1.0f);
                if (v <= 0.0f) { o = pack(255, 5 + m / 3, 8 + m / 3, 12 + m / 2); continue; }   // never seen: opaque, faintly mottled
                if (v >= 1.0f) { o = 0; continue; }                                               // in sight: clear
                if (v < 0.5f) {   // the edge of the unknown: from opaque to the veil
                    float k = v / 0.5f; k = k * k * (3 - 2 * k);
                    o = pack(lerpf(255.0f, DIM, k), (int)lerpf(5, 14, k), (int)lerpf(8, 20, k), (int)lerpf(12, 30, k));
                } else {          // the edge of sight: from the veil to clear
                    float k = (v - 0.5f) / 0.5f; k = k * k * (3 - 2 * k);
                    o = pack(lerpf(DIM, 0.0f, k), 14, 20, 30);
                }
            }
        }
        if (!full && bx1 >= bx0) { SDL_Rect r = { bx0 * SS, ty0 * SS, (bx1 - bx0 + 1) * SS, (ty1 - ty0) * SS }; SDL_UpdateTexture(shroudTex, &r, &buf[(size_t)r.y * W2 + r.x], W2 * 4); }
        // which blocks of this band are all clear now (the ones that changed; a full rebuild does them all)
        static_assert(BLK == SHROUD_BLK, "a shroud band is one row of blocks");
        const int BW = (MAP_W + BLK - 1) / BLK;
        if ((int)shroudClear.size() != BW * BH) shroudClear.assign((size_t)BW * BH, 0);
        const int c0 = full ? 0 : (bx1 >= bx0 ? bx0 / BLK : 1), c1 = full ? BW - 1 : (bx1 >= bx0 ? bx1 / BLK : 0);
        for (int bc = c0; bc <= c1; bc++) {
            bool clear = true;
            const int x0 = bc * BLK * SS, x1 = std::min(MAP_W, (bc + 1) * BLK) * SS;
            for (int y = ty0 * SS; y < ty1 * SS && clear; y++) for (int x = x0; x < x1; x++) if (buf[(size_t)y * W2 + x] >> 24) { clear = false; break; }
            shroudClear[(size_t)band * BW + bc] = clear;
        }
    }
    if (full) SDL_UpdateTexture(shroudTex, nullptr, buf.data(), W2 * 4);
}

static Sprite cropToSprite(Gfx& g, Canvas& c, float cx, float cy, float dscale);   // defined with the buildings below; unit sprites are cropped to their painted area too


// ------------------------------------------------------------ units
// Unit art lives in art.cpp: 2x supersampled sprites (drawn at 0.5 scale, bilinear filtered), with two extra
// animation frames for anything that walks or rolls, turrets per player, and a spinning rotor for helicopters.
// The realism grade every unit and structure sprite gets once it is painted: colour pulled a little toward grey (field paint, not toy plastic) and a
// fine grime of darker and lighter flecks (dust, wear, chipped paint) that follows the sprite's own pixels, so it costs nothing after startup.
// The pattern is seeded by the art, not the animation frame, so walk / track frames never flicker. Bright emitter pixels keep their colour.
static void gradeArt(Canvas& c, u32 seed, float desat, float grime) {
    for (int y = 0; y < c.h; y++) for (int x = 0; x < c.w; x++) {
        u32& px = c.px[y * c.w + x];
        Color o = Canvas::unpack(px);
        if (o.a == 0) continue;
        float r = o.r, g = o.g, b = o.b, lum = 0.299f * r + 0.587f * g + 0.114f * b;
        float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b)), sat = mx > 0 ? (mx - mn) / mx : 0;
        float d = desat * (mx > 225 && sat > 0.35f ? 0.25f : 1.0f);   // (lights and emitters stay vivid)
        r += (lum - r) * d; g += (lum - g) * d; b += (lum - b) * d;
        u32 h = (u32)((x >> 1) * 73856093u) ^ (u32)((y >> 1) * 19349663u) ^ (seed * 83492791u);
        h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
        float n = ((h & 1023) / 1023.0f - 0.5f) * 2.0f, k = 1.0f + grime * n * (0.6f + 0.4f * (lum / 255.0f));
        auto lift = [](float v) { float x = clampf(v / 255.0f, 0, 1); return (x + 0.30f * x * (1.0f - x)) * 255.0f; };   // (daylight on the hardware: matches the lifted ground)
        o.r = (u8)clampf(lift(r * k), 0, 255); o.g = (u8)clampf(lift(g * k), 0, 255); o.b = (u8)clampf(lift(b * k), 0, 255);
        px = Canvas::pack(o);
    }
}

// ------------------------------------------------------------ modelled sprites (m3d.h)
// Where the rendered views are kept between runs (ONEHOUR_CACHE names another directory; ONEHOUR_NOCACHE: render everything on every start)
static std::string modelCacheFile(const char* name) {
    if (getenv("ONEHOUR_NOCACHE")) return "";
    std::string dir;
    if (const char* e = getenv("ONEHOUR_CACHE")) dir = e;
    else if (const char* x = getenv("XDG_CACHE_HOME")) dir = std::string(x) + "/onehour";
    else if (const char* h = getenv("HOME")) dir = std::string(h) + "/.cache/onehour";
    else return "";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return ec ? "" : dir + "/" + name;
}
static bool use3d() { static const bool off = getenv("ONEHOUR_OLDART") != nullptr; return !off; }   // (ONEHOUR_OLDART: the painted 2D art, for comparison)
// A set of headings out of baked shots [first, first + n)
static const SpriteSet* makeSet(Gfx& g, std::vector<m3d::Shot>& shots, int first, int n) {
    g.sets.emplace_back();
    SpriteSet& v = g.sets.back();
    v.n = n; v.base.resize(n); v.mask.resize(n);
    for (int k = 0; k < n; k++) {
        m3d::Baked& b = shots[first + k].out;
        v.base[k] = g.fromCanvasSmooth(b.color, b.ox, b.oy);
        if (b.hasMask) v.mask[k] = g.fromCanvasSmooth(b.mask, b.mox, b.moy);
    }
    return &v;
}
// The lowest point of a model (a turret head stands on its pedestal: that is how high)
static float modelFloor(const m3d::Model& m) {
    float z = 1e9f;
    for (const m3d::Prim& p : m.prims) {
        if (p.flags & m3d::F_SHADOWONLY) continue;
        const float e = p.kind == 3 ? 0.0f : std::abs(p.R[2]) * p.h.x + std::abs(p.R[5]) * p.h.y + std::abs(p.R[8]) * p.h.z;   // (its half sizes along its own axes, seen along z)
        z = std::min(z, p.c.z - e);
    }
    return z > 1e8f ? 0.0f : std::max(0.0f, z);
}

void Gfx::buildUnits() {
    const m3d::Registry& R = m3d::reg();
    m3d::bakeOpen(modelCacheFile("units.bin"));
    for (int t = 0; t < U_COUNT && use3d(); t++) {
        if (!R.unit[t]) continue;
        const UnitType& u = UNITS[t];
        const float sc = UNIT_SCALE * artScale(t) * ART_SIZE / (float)artCanvas(t);
        m3d::Model body[3], tur[3];
        for (int f = 0; f < 3; f++) R.unit[t](body[f], tur[f], f);
        if (body[0].prims.empty()) continue;
        const bool walks = m3d::modelKey(body[0]) != m3d::modelKey(body[1]);          // (a model that ignores the frame is one sprite set, not three)
        const bool big = artCanvas(t) != ART_SIZE && artScale(t) >= 2.5f;                // carriers, cargo ships, battleships: a view is 150+ px
        const int n = u.kind == UK_INF ? 16 : (big ? 24 : 32), frames = walks ? 3 : 1;
        const int nt = tur[0].prims.empty() ? 0 : 32;
        std::vector<m3d::Shot> shots;
        shots.reserve((size_t)n * frames + nt);
        const int ss = u.kind == UK_INF ? 3 : 2;   // (samples per pixel along each axis: the tiny figures need the most)
        for (int f = 0; f < frames; f++) for (int k = 0; k < n; k++) { m3d::RenderOpt o; o.scale = sc; o.heading = k * 6.2831853f / n; o.ss = ss; shots.push_back(m3d::Shot{ &body[f], o, {} }); }
        for (int k = 0; k < nt; k++) { m3d::RenderOpt o; o.scale = sc; o.heading = k * 6.2831853f / nt; o.ss = ss; shots.push_back(m3d::Shot{ &tur[0], o, {} }); }
        m3d::bake(shots);
        if (getenv("ONEHOUR_INITPROF")) {   // (what each unit's views weigh as textures)
            size_t px = 0; int mw = 0, mh = 0;
            for (auto& sh : shots) { px += sh.out.color.px.size() + (sh.out.hasMask ? sh.out.mask.px.size() : 0); mw = std::max(mw, sh.out.color.w); mh = std::max(mh, sh.out.color.h); }
            if (px * 4 > 0) fprintf(stderr, "[init] %-22s %3zu views up to %3dx%3d, %5.2f MB\n", u.name, shots.size(), mw, mh, px * 4 / 1048576.0);
        }
        const SpriteSet* fs[3];
        for (int f = 0; f < 3; f++) fs[f] = f < frames ? makeSet(*this, shots, f * n, n) : fs[0];
        const SpriteSet* ts = nt ? makeSet(*this, shots, frames * n, nt) : nullptr;
        for (int p = 0; p < MAX_PLAYERS; p++) {
            unitBody[t][p] = setSprite(fs[0], p);
            unitAnim[t][p][0] = setSprite(fs[walks ? 1 : 0], p); unitAnim[t][p][1] = setSprite(fs[walks ? 2 : 0], p);
            if (ts) unitTurret[t][p] = setSprite(ts, p);
        }
        unit3d[t] = true;
        unitHub[t] = body[0].hub * sc * m3d::OBL_K;
    }
    m3d::bakeClose();
    for (int p = 0; p < MAX_PLAYERS; p++) {
        Color team = PLAYER_COLOR[p];
        for (int t = 0; t < U_COUNT; t++) {
            const UnitType& u = UNITS[t];
            if (unit3d[t]) {   // (modelled: only a submarine's shadow under the water is still painted)
                if (subType(t)) { Canvas c(ART_BIG, ART_BIG); artSubBody(c, team, u.faction == F_CYBER, 1); subArt[u.faction == F_CYBER ? 0 : 1][p][0] = cropToSprite(*this, c, ART_BIG / 2, ART_BIG / 2, UNIT_SCALE * artScale(t) * ART_SIZE / (float)ART_BIG); }
                continue;
            }
            if ((p == RIOT_PLAYER) != (t == U_RIOTER || t == U_FIREBOMBER) && p == RIOT_PLAYER) continue;   // (the riot crowd's colour only ever paints rioters: a fifth less art to bake and keep)
            for (int f = 0; f < 3; f++) {
                if (f > 0 && u.kind == UK_AIR) break;   // aircraft have a single frame
                const int cs = artCanvas(t);   // (the big ships are painted at twice the detail on a bigger canvas)
                Canvas c(cs, cs);
                studioPaint(c, rigUnit(), nullptr, [&] { artUnitBody(c, t, team, f); });
                gradeArt(c, 977u + (u32)t, 0.10f, 0.07f);
                Sprite s = cropToSprite(*this, c, cs / 2, cs / 2, UNIT_SCALE * artScale(t) * ART_SIZE / (float)cs);
                if (f == 0) unitBody[t][p] = s; else unitAnim[t][p][f - 1] = s;
            }
            if (u.kind == UK_AIR) { unitAnim[t][p][0] = unitBody[t][p]; unitAnim[t][p][1] = unitBody[t][p]; }
            if (subType(t)) for (int st = 1; st <= 2; st++) {   // the dived shadow and the open missile hatch
                Canvas c(ART_BIG, ART_BIG);
                artSubBody(c, team, u.faction == F_CYBER, st);
                if (st == 2) gradeArt(c, 977u + (u32)t, 0.10f, 0.07f);
                subArt[u.faction == F_CYBER ? 0 : 1][p][st - 1] = cropToSprite(*this, c, ART_BIG / 2, ART_BIG / 2, UNIT_SCALE * artScale(t) * ART_SIZE / (float)ART_BIG);
            }
            Canvas tc(ART_SIZE, ART_SIZE);
            bool hasTurret = false;
            studioPaint(tc, rigUnit(), nullptr, [&] { hasTurret = artUnitTurret(tc, t, team); });
            if (hasTurret) { gradeArt(tc, 1913u + (u32)t, 0.10f, 0.07f); unitTurret[t][p] = cropToSprite(*this, tc, ART_SIZE / 2, ART_SIZE / 2, UNIT_SCALE * artScale(t)); }
        }
    }
    for (int p = 0; p < MAX_PLAYERS; p++) {
        for (int f = 0; f < F_COUNT; f++) { Canvas c(ART_SIZE, ART_SIZE); artCargoPlane(c, PLAYER_COLOR[p], f == F_CYBER); cargoPlane[p][f] = cropToSprite(*this, c, ART_SIZE / 2, ART_SIZE / 2, UNIT_SCALE); }
        Canvas c(ART_SIZE, ART_SIZE); artChute(c, PLAYER_COLOR[p]); chute[p] = cropToSprite(*this, c, ART_SIZE / 2, ART_SIZE / 2, UNIT_SCALE);
    }
    { Canvas c(ART_SIZE, ART_SIZE); artAidPlane(c); aidPlane = cropToSprite(*this, c, ART_SIZE / 2, ART_SIZE / 2, UNIT_SCALE); }
    { Canvas c(ART_SIZE, ART_SIZE); artChute(c, rgb(110, 180, 240)); aidChute = cropToSprite(*this, c, ART_SIZE / 2, ART_SIZE / 2, UNIT_SCALE); }
    { Canvas c(ART_SIZE, ART_SIZE); artCrate(c, false); crate = cropToSprite(*this, c, ART_SIZE / 2, ART_SIZE / 2, UNIT_SCALE); }
    { Canvas c(ART_SIZE, ART_SIZE); artCrate(c, true); crateOpen = cropToSprite(*this, c, ART_SIZE / 2, ART_SIZE / 2, UNIT_SCALE); }
    for (int f = 0; f < F_COUNT; f++) for (int p = 0; p < MAX_PLAYERS; p++) {
        Canvas c(ART_SIZE, ART_SIZE); artGuardDrone(c, PLAYER_COLOR[p], f == F_CYBER);
        guardDrone[f][p] = cropToSprite(*this, c, ART_SIZE / 2, ART_SIZE / 2, UNIT_SCALE);
    }
    { Canvas c(ART_SIZE, ART_SIZE); artRotor(c, false); rotorDisc = fromCanvasSmooth(c, 32, 32); rotorDisc.dscale = UNIT_SCALE; }
    { Canvas c(ART_SIZE, ART_SIZE); artRotor(c, true); rotorBlades = fromCanvasSmooth(c, 32, 32); rotorBlades.dscale = UNIT_SCALE; }
}

// ------------------------------------------------------------ buildings
// Structure art lives in artb.cpp. Each type is painted once (no owner baked in); the owner's colour comes from a white team mask
// tinted at draw time, and the owner's flag on the roof. Sprites are cropped to their used area to keep texture memory small.
static Sprite cropToSprite(Gfx& g, Canvas& c, float cx, float cy, float dscale) {
    int x0 = c.w, y0 = c.h, x1 = -1, y1 = -1;
    for (int y = 0; y < c.h; y++) for (int x = 0; x < c.w; x++) if (Canvas::unpack(c.px[y * c.w + x]).a > 0) { x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x); y1 = std::max(y1, y); }
    if (x1 < 0) return Sprite();
    Canvas sub(x1 - x0 + 1, y1 - y0 + 1);
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) sub.px[(y - y0) * sub.w + (x - x0)] = c.px[y * c.w + x];
    Sprite s = g.fromCanvasSmooth(sub, cx - x0, cy - y0);
    s.dscale = dscale;
    return s;
}

void Gfx::buildBuildings() {
    const m3d::Registry& R = m3d::reg();
    m3d::bakeOpen(modelCacheFile("structures.bin"));
    {   // the modelled structures: every one rendered in one go (they are the slow ones: a big hall is a hundred solids over 20000 pixels)
        std::vector<m3d::Model> mdl((size_t)B_COUNT * 2);
        std::vector<m3d::Shot> shots;
        std::vector<int> at(B_COUNT, -1), atArmed(B_COUNT, -1);
        for (int t = 0; t < B_COUNT && use3d(); t++) {
            const BuildType& bt = BUILDS[t];
            if (!R.build[t] || bt.role == BR_BRIDGE) continue;
            R.build[t](mdl[t * 2], 0);
            if (mdl[t * 2].prims.empty()) continue;
            m3d::RenderOpt o; o.scale = 1.0f; o.ss = 2;
            at[t] = (int)shots.size(); shots.push_back(m3d::Shot{ &mdl[t * 2], o, {} });
            if (bt.role == BR_NUKE || bt.role == BR_UNUKE || bt.role == BR_RELICSILO || bt.role == BR_HQ) {
                R.build[t](mdl[t * 2 + 1], 1);
                if (m3d::modelKey(mdl[t * 2 + 1]) != m3d::modelKey(mdl[t * 2])) { atArmed[t] = (int)shots.size(); shots.push_back(m3d::Shot{ &mdl[t * 2 + 1], o, {} }); }
            }
        }
        m3d::bake(shots);
        for (int t = 0; t < B_COUNT; t++) {
            if (at[t] < 0) continue;
            const BuildType& bt = BUILDS[t];
            const float cx = bt.w * TILE * 0.5f, cy = bt.h * TILE * 0.5f;   // (sprites are anchored on the middle of the footprint; the model's origin is its north-west corner)
            m3d::Baked& b = shots[at[t]].out;
            building[t] = fromCanvasSmooth(b.color, b.ox + cx, b.oy + cy);
            if (b.hasMask) buildingTeam[t] = fromCanvasSmooth(b.mask, b.mox + cx, b.moy + cy);
            if (atArmed[t] >= 0) {   // the armed look: only what differs from the plain one (the missile on its ramp, the open doors), laid over it
                m3d::Baked& a = shots[atArmed[t]].out;
                const int dx = (int)std::lround(a.ox - b.ox), dy = (int)std::lround(a.oy - b.oy);
                Canvas d(a.color.w, a.color.h);
                bool any = false;
                for (int y = 0; y < a.color.h; y++) for (int x = 0; x < a.color.w; x++) {
                    const u32 pa = a.color.px[(size_t)y * a.color.w + x];
                    const int bx = x - dx, by = y - dy;
                    const u32 pb = bx >= 0 && by >= 0 && bx < b.color.w && by < b.color.h ? b.color.px[(size_t)by * b.color.w + bx] : 0u;
                    if (pa == pb || (pa >> 24) == 0) continue;
                    const Color ca = Canvas::unpack(pa), cb = Canvas::unpack(pb);
                    if (std::abs(ca.r - cb.r) + std::abs(ca.g - cb.g) + std::abs(ca.b - cb.b) + std::abs(ca.a - cb.a) < 14) continue;
                    d.px[(size_t)y * d.w + x] = pa; any = true;
                }
                if (any) armed[t] = cropToSprite(*this, d, a.ox + cx, a.oy + cy, 1.0f);
            }
            bld3d[t] = true;
        }
    }
    // a bunker's upgrade parts: each painted alone and drawn over its body at the same anchor (the body is modelled or painted)
    auto bunkerUpgrades = [&](int t, BArtSize sz) {
        for (int u = 0; u < BU_COUNT; u++) {
            Canvas a(sz.w, sz.h);
            studioPaint(a, rigBuilding(), nullptr, [&] { artBunkerUpgrade(a, t, u); });
            finishBuilding(a, t, 3401u + (u32)(t * 8 + u), true);
            gradeArt(a, 3401u + (u32)(t * 8 + u), 0.08f, 0.05f);
            bunkerUpg[BUILDS[t].faction][u] = cropToSprite(*this, a, sz.cx, sz.cy, 1.0f / BART_K);
        }
    };
    for (int t = 0; t < B_COUNT; t++) {
        BArtSize sz = artBuildingSize(t);
        if (bld3d[t]) {   // (modelled: only its building site is still painted, and a bunker's upgrade parts)
            Canvas s(sz.w, sz.h);
            artSite(s, t);
            site[t] = cropToSprite(*this, s, sz.cx, sz.cy, 1.0f / BART_K);
            if (BUILDS[t].role == BR_BUNKER) bunkerUpgrades(t, sz);
            continue;
        }
        Canvas c(sz.w, sz.h), m(sz.w, sz.h);
        studioPaint(c, rigBuilding(), &m, [&] { artBuilding(c, m, t); });
        finishBuilding(c, t, 3201u + (u32)t);
        gradeArt(c, 3301u + (u32)t, BUILDS[t].role == BR_CIVIC ? 0.04f : 0.08f, BUILDS[t].faction == F_CYBER ? 0.03f : 0.05f);   // (Cyber's ceramic and glass are cleaner than Clanker's field metal)
        // cropped to the painted area like the team masks: the padding round a footprint is mostly empty sky, and the
        // saved texture memory (a third or more of every structure sprite) pays for the bigger world texture
        building[t] = cropToSprite(*this, c, sz.cx, sz.cy, 1.0f / BART_K);
        buildingTeam[t] = cropToSprite(*this, m, sz.cx, sz.cy, 1.0f / BART_K);
        Canvas s(sz.w, sz.h);
        artSite(s, t);
        site[t] = cropToSprite(*this, s, sz.cx, sz.cy, 1.0f / BART_K);
        if (BUILDS[t].role == BR_NUKE || BUILDS[t].role == BR_UNUKE) { Canvas a(sz.w, sz.h); artArmed(a, t); armed[t] = cropToSprite(*this, a, sz.cx, sz.cy, 1.0f / BART_K); }
        if (BUILDS[t].role == BR_RELICSILO) { Canvas a(sz.w, sz.h); artRelicSiloArmed(a, BUILDS[t].w, BUILDS[t].h); armed[t] = cropToSprite(*this, a, sz.cx, sz.cy, 1.0f / BART_K); }
        if (BUILDS[t].role == BR_BUNKER) bunkerUpgrades(t, sz);
    }
    static const int RW[7] = { 1, 2, 3, 3, 4, 4, 5 }, RH[7] = { 1, 2, 2, 3, 3, 4, 3 };
    for (int i = 0; i < 7; i++) {
        int dw = RW[i] * TILE + BART_PAD_L + BART_PAD_R, dh = RH[i] * TILE + BART_PAD_T + BART_PAD_B;
        Canvas c(dw * BART_K, dh * BART_K);
        artRubble(c, RW[i], RH[i], 3000u + i);
        rubble[i] = fromCanvasSmooth(c, (BART_PAD_L + RW[i] * TILE * 0.5f) * BART_K, (BART_PAD_T + RH[i] * TILE * 0.5f) * BART_K);
        rubble[i].dscale = 1.0f / BART_K;
    }
    for (int i = 0; i < 4; i++) { Canvas c(64, 64); artProp(c, i); prop[i] = fromCanvasSmooth(c, 32, 32); prop[i].dscale = 0.5f; }
    // rotating heads of the defensive structures
    for (int i = 0; i < 4; i++) { Canvas tc(ART_SIZE, ART_SIZE); artTurretHead(tc, i); turretHead[i] = fromCanvasSmooth(tc, 32, 32); turretHead[i].dscale = 0.5f; }
    for (int i = 0; i < 3; i++) { Canvas tc(ART_SIZE, ART_SIZE); artRelicTurretHead(tc, i); relicHead[i] = fromCanvasSmooth(tc, 32, 32); relicHead[i].dscale = 0.5f; }
    {   // the modelled heads: a heading set each, standing at the height of the pedestal in their structure's model
        static const char* const HEAD[7] = { "head.c_laser", "head.k_mg", "head.c_patriot", "head.k_rocket", "head.r_flak", "head.r_laser", "head.r_cannon" };
        static const int OF[7] = { B_C_LASER, B_K_MG, B_C_PATRIOT, B_K_ROCKET, B_R_FLAK, B_R_LASER, B_R_CANNON };
        for (int i = 0; i < 7 && use3d(); i++) {
            m3d::PropFn fn = R.prop(HEAD[i]);
            if (!fn || !bld3d[OF[i]]) continue;
            m3d::Model hm; fn(hm, 0);
            if (hm.prims.empty()) continue;
            hm.ground = false;
            std::vector<m3d::Shot> shots;
            for (int k = 0; k < 32; k++) { m3d::RenderOpt o; o.scale = 1.0f; o.heading = k * 6.2831853f / 32; shots.push_back(m3d::Shot{ &hm, o, {} }); }
            m3d::bake(shots);
            Sprite hs = setSprite(makeSet(*this, shots, 0, 32), Sprite::TEAM_NEUTRAL);
            const float lift = modelFloor(hm) * m3d::OBL_K;
            if (i < 4) { turretHead[i] = hs; headLift[i] = lift; } else { relicHead[i - 4] = hs; relicLift[i - 4] = lift; }
        }
    }
    if (use3d()) {
        static const char* const HEAD[2][4] = {
            { "head.c_hqaa", "head.c_hqat", "head.c_hqai", "head.c_hqsea" },
            { "head.k_hqaa", "head.k_hqat", "head.k_hqai", "head.k_hqsea" },
        };
        for (int a = 0; a < 2; a++) for (int i = 0; i < 4; i++) {
            m3d::PropFn fn = R.prop(HEAD[a][i]);
            if (!fn) continue;
            m3d::Model hm; fn(hm, 0);
            if (hm.prims.empty()) continue;
            hm.ground = false;
            std::vector<m3d::Shot> shots;
            for (int k = 0; k < 32; k++) { m3d::RenderOpt o; o.heading = k * 6.2831853f / 32; shots.push_back(m3d::Shot{ &hm, o, {} }); }
            m3d::bake(shots);
            hqHead[a][i] = setSprite(makeSet(*this, shots, 0, 32), Sprite::TEAM_NEUTRAL);
            hqHeadLift[a][i] = modelFloor(hm) * m3d::OBL_K;
        }
    }
    // the bridge decks: 3 x 12 tiles with 8 design px round them, at the 2x art scale (centre of the canvas = centre of the footprint)
    for (int i = 0; i < 3; i++) { Canvas bc((BRIDGE_W * TILE + 16) * 2, (BRIDGE_L * TILE + 16) * 2); m3dBridge(bc, i); bridgeArt[i] = fromCanvasSmooth(bc, bc.w * 0.5f, bc.h * 0.5f); bridgeArt[i].dscale = 0.5f; }
    m3d::bakeClose();   // (the bridge decks are kept in the same cache)
}

// ------------------------------------------------------------ misc
// ------------------------------------------------------------ flags
// One flag per player, unique by silhouette and emblem as well as by colour: 0 rectangle with a chevron, 1 swallowtail
// with a roundel, 2 pennant with a diagonal bar, 3 burgee with a cross.
static void paintFlag(Canvas& c, int player, Color team) {
    const int W = Gfx::FLAG_W, H = Gfx::FLAG_H;
    Color edge = shade(team, 0.55f), hi = shade(team, 1.22f);
    Color mark = player == 2 ? rgb(38, 40, 44) : rgb(246, 248, 250);
    auto inside = [&](int x, int y) -> bool {
        float fx = (x + 0.5f) / W, fy = (y + 0.5f) / H;
        switch (player) {
        case 0: return true;                                                   // rectangle
        case 1: return !(fx > 0.72f && std::abs(fy - 0.5f) < (fx - 0.72f) * 1.7f);   // swallowtail
        case 2: return std::abs(fy - 0.5f) < 0.5f * (1.0f - fx);               // pennant
        default: return std::abs(fy - 0.5f) < 0.5f - 0.14f * fx;               // burgee: narrows toward the fly
        }
    };
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        if (!inside(x, y)) continue;
        Color k = team;
        if (y < 2) k = hi;                    // lit top edge
        else if (y >= H - 2) k = shade(team, 0.78f);
        if (x == 0) k = edge;                 // hoist
        c.set(x, y, k);
    }
    switch (player) {
    case 0: for (int i = 0; i < 6; i++) { c.set(6 + i, 3 + i, mark); c.set(7 + i, 3 + i, mark); c.set(6 + i, H - 4 - i, mark); c.set(7 + i, H - 4 - i, mark); } break;   // chevron >
    case 1: c.ring(11.5f, H / 2.0f, 4.6f, 1.6f, mark); c.fillCircle(11.5f, H / 2.0f, 1.4f, mark); break;
    case 2: for (int x = 3; x < 15; x++) { int y = H / 2 + (x - 9) / 2; c.set(x, y - 1, mark); c.set(x, y, mark); } break;
    default: c.fillRect(8, 5, 8, 2, mark); c.fillRect(11, 2, 2, 11, mark); break;   // cross
    }
    // outline only around the cloth, so the mast gap stays clean
    c.outline(rgb(10, 12, 14, 200));
}

void Gfx::drawFlag(float px, float py, int player, float scale, float phase) {
    if (player < 0 || player >= MAX_PLAYERS) return;
    player = slotOf(player);
    if (!flag[player].tex) return;
    float mastH = 27 * scale;
    // mast: dark shaft with a lit edge, a small base plate and a finial
    fill((int)std::lround(px) - 1, (int)std::lround(py - mastH), 2, (int)std::lround(mastH) + 1, rgb(28, 30, 34));
    fill((int)std::lround(px), (int)std::lround(py - mastH), 1, (int)std::lround(mastH), rgb(150, 156, 166));
    fill((int)std::lround(px) - 3, (int)std::lround(py) - 1, 6, 3, rgb(40, 42, 48));
    fillCircle(px, py - mastH - 1, 1.9f * std::max(scale, 0.8f), rgb(226, 200, 110));
    // cloth in 2px slices, each displaced by a travelling wave; the free end swings more than the hoist
    const Sprite& s = flag[player];
    float cw = s.w * scale, ch = s.h * scale;
    float x0 = px + 1.0f, y0 = py - mastH + 1.0f;
    bind(s, rgb(255, 255, 255), 255);
    const int step = 2;
    for (int sx = 0; sx < s.w; sx += step) {
        float k = (float)sx / s.w;
        float dy = std::sin(phase - sx * 0.42f) * 1.7f * k * scale;
        float dxs = -std::sin(phase - sx * 0.42f + 0.6f) * 0.6f * k * scale;
        SDL_Rect src = s.sub(sx, 0, std::min(step, s.w - sx), s.h);
        SDL_FRect dst = { x0 + sx * scale + dxs, y0 + dy, src.w * scale + 0.6f, ch };
        SDL_RenderCopyF(ren, s.tex, &src, &dst);
    }
    (void)cw;
}

void Gfx::buildMisc() {
    Rng r(31337);
    for (int p = 0; p < MAX_PLAYERS; p++) { Canvas c(FLAG_W, FLAG_H); paintFlag(c, p, PLAYER_COLOR[p]); flag[p] = fromCanvas(c, 0, 0); }
    for (int v = 0; v < 3; v++) {
        Canvas c(40, 40);
        // supply crates stacked
        int n = 6 - v;
        for (int k = 0; k < n; k++) {
            int x = 6 + (k % 3) * 10 + r.range(-1, 1), y = 8 + (k / 3) * 12 + r.range(-1, 1);
            c.fillRect(x + 2, y + 2, 10, 10, rgb(20, 20, 20, 90));
            c.panel(x, y, 10, 10, rgb(150, 120, 70), 1);
            c.fillRect(x + 4, y + 1, 2, 8, rgb(90, 140, 60));
        }
        c.outline(rgb(10, 12, 14, 180));
        pile[v] = fromCanvas(c, 20, 20);
    }
    { Canvas c(256, 256); for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) { float d = std::sqrt((x + 0.5f - 128) * (x + 0.5f - 128) + (y + 0.5f - 128) * (y + 0.5f - 128)); float a = clampf(128 - d, 0, 1); if (a > 0) c.px[y * 256 + x] = Canvas::pack(Color{255, 255, 255, (u8)(a * 255)}); } disc = fromCanvasSmooth(c, 128, 128); disc.radial = 1; }
    { Canvas c(256, 256); for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) { float dx = (x + 0.5f - 128) / 128.0f, dy = (y + 0.5f - 128) / 128.0f; float d = std::sqrt(dx * dx + dy * dy); float a = clampf((d - 0.62f) / 0.75f, 0, 1); a = a * a * (3 - 2 * a); if (a > 0) c.px[y * 256 + x] = Canvas::pack(Color{4, 6, 10, (u8)(a * 105)}); } vignette = fromCanvasSolo(c, 0, 0, true); }
    { Canvas c(32, 32); c.glow(16, 16, 16, rgb(255, 255, 255, 255)); for (auto& px : c.px) { Color k = Canvas::unpack(px); k.r = k.g = k.b = 255; px = Canvas::pack(k); } blob = fromCanvas(c, 16, 16); blob.radial = 1; }
    { Canvas c(24, 16); for (int y = 0; y < 16; y++) for (int x = 0; x < 24; x++) { float dx = (x - 12) / 12.0f, dy = (y - 8) / 8.0f; float d = dx * dx + dy * dy; if (d < 1) c.set(x, y, rgb(0, 0, 0, (u8)(110 * (1 - d)))); } shadowSmall = fromCanvas(c, 12, 8); }
    { Canvas c(48, 48); for (int y = 0; y < 48; y++) for (int x = 0; x < 48; x++) { float d = std::sqrt((x + 0.5f - 24) * (x + 0.5f - 24) + (y + 0.5f - 24) * (y + 0.5f - 24)) / 24.0f; float a = std::exp(-std::pow((d - 0.78f) / 0.12f, 2.0f)); if (d < 1 && a > 0.01f) c.px[y * 48 + x] = Canvas::pack(Color{ 255, 255, 255, (u8)(a * 255) }); } teamRing = fromCanvasSmooth(c, 24, 24); teamRing.radial = 2; }
    { Canvas c(40, 26); for (int y = 0; y < 26; y++) for (int x = 0; x < 40; x++) { float dx = (x - 20) / 20.0f, dy = (y - 13) / 13.0f; float d = dx * dx + dy * dy; if (d < 1) c.set(x, y, rgb(0, 0, 0, (u8)(120 * (1 - d)))); } shadowLarge = fromCanvas(c, 20, 13); }
}

void Gfx::buildMinimap() {}   // the overview is cut from the baked terrain in bakeTerrain()
