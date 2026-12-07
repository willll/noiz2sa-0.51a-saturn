#ifndef SDL_WRAPPER_H
#define SDL_WRAPPER_H

#include <stdint.h>
#include <stddef.h>
#include <limits.h>
#include <srl.hpp>
#include <srl_timer.hpp>
#include <srl_vdp1.hpp>
#include <srl_scene2d.hpp>

// SDL type stubs for Saturn noiz2sa - Hybrid approach
// These stubs allow compilation now, can be replaced with SRL incrementally later
// Note: Most SDL types are already defined in gamepad.h

// Basic SDL types
typedef uint8_t Uint8;
typedef int16_t Sint16;
typedef uint16_t Uint16;
typedef uint32_t Uint32;
typedef int32_t Sint32;

// Forward declarations
struct SRL_Surface;
struct SDL_PixelFormat;

// SDL Rect type (defined early to avoid forward declaration issues)
typedef struct {
    int16_t x, y;
    uint16_t w, h;
} SDL_Rect;

// SDL Color - now using SRL HighColor
// Kept as typedef for compatibility but redirects to SRL::Types::HighColor
#include <srl_color.hpp>

// SDL PixelFormat
typedef struct SDL_PixelFormat {
    void* palette;
    uint8_t BitsPerPixel;
    uint8_t BytesPerPixel;
    uint32_t Rmask, Gmask, Bmask, Amask;
    uint8_t Rshift, Gshift, Bshift, Ashift;
} SDL_PixelFormat;

// SDL Surface type - C++ struct with constructor
struct SRL_Surface {
    int32_t textureIndex;
    int w, h;
    const void* pixels;
    bool dirty;
    int16_t dirtyX1;
    int16_t dirtyY1;
    int16_t dirtyX2;
    int16_t dirtyY2;
    
    // Constructor for proper initialization
    SRL_Surface() : textureIndex(-1), w(0), h(0), pixels(nullptr), dirty(true), dirtyX1(0), dirtyY1(0), dirtyX2(0), dirtyY2(0) {}
    
    // Constructor with dimensions
    SRL_Surface(int32_t textureIndex, int width, int height) : textureIndex(textureIndex), w(width), h(height), pixels(nullptr), dirty(true), dirtyX1(0), dirtyY1(0), dirtyX2((int16_t)width), dirtyY2((int16_t)height) {}
};

// SDL Event type - needs 'type' field for the main event loop
typedef struct {
    uint32_t type;
    uint8_t padding[60];
} SDL_Event;

// SDL init flags
#define SDL_INIT_VIDEO 0x00000020
#define SDL_INIT_AUDIO 0x00000010
#define SDL_INIT_JOYSTICK 0x00000200

// SDL audio format constants
#define AUDIO_S16 0x8010  // Signed 16-bit samples

// SDL video flags
#define SDL_SWSURFACE 0x00000000
#define SDL_HWSURFACE 0x00000001
#define SDL_DOUBLEBUF 0x40000000
#define SDL_FULLSCREEN 0x80000000
#define SDL_HWPALETTE 0x20000000


// SDL timing - backed by SRL::Timer so the project uses a single timing source.
// SDL_GetTicks() and SDL_GetProfileMicros() measure elapsed time since SDL_Init().
// inline, not static: one copy for the whole game, so every file shares one clock.
inline SRL::Tickstamp sdl_ticksStart;
inline SRL::Tickstamp sdl_profilerStart;
inline volatile int sdl_initialized = 0;
inline volatile int16_t sdl_blitPaletteBank = 0;
inline uint32_t sdl_blitUploadUs = 0;
inline uint32_t sdl_blitDrawUs = 0;

static inline uint32_t SDL_GetTicks(void);
static inline uint32_t SDL_GetProfileMicros(void);

static inline void SDL_ClearDirtyRect(SRL_Surface* surface)
{
    if (surface == nullptr)
    {
        return;
    }

    surface->dirty = false;
    surface->dirtyX1 = (int16_t)surface->w;
    surface->dirtyY1 = (int16_t)surface->h;
    surface->dirtyX2 = 0;
    surface->dirtyY2 = 0;
}

static inline void SDL_SetSurfaceDirty(SRL_Surface* surface)
{
    if (surface == nullptr)
    {
        return;
    }

    surface->dirty = true;
    surface->dirtyX1 = 0;
    surface->dirtyY1 = 0;
    surface->dirtyX2 = (int16_t)surface->w;
    surface->dirtyY2 = (int16_t)surface->h;
}

// SDL initialization and system
static inline int SDL_Init(uint32_t flags) { 
    (void)flags;

    // SRL::Core::Initialize() already calls SRL::Timer::Init().
    // We only snapshot the current timer so SDL-style elapsed APIs can measure
    // time relative to SDL_Init() without maintaining a separate timer stack.
    sdl_ticksStart = SRL::Timer::Capture();
    sdl_profilerStart = sdl_ticksStart;
    sdl_initialized = 1;
    
    return 0; 
}

static inline void SDL_SetBlitPaletteBank(int16_t paletteBank)
{
    sdl_blitPaletteBank = paletteBank;
}

static inline void SDL_ResetBlitStats()
{
    sdl_blitUploadUs = 0;
    sdl_blitDrawUs = 0;
}

static inline void SDL_GetBlitStats(uint32_t* uploadUs, uint32_t* drawUs)
{
    if (uploadUs != nullptr) *uploadUs = sdl_blitUploadUs;
    if (drawUs != nullptr) *drawUs = sdl_blitDrawUs;
}

/** @brief Uploads src's dirty rows and draws it at dstrect, or, when quad is given, onto
 *  those 4 scene-coordinate corners (top-left, top-right, bottom-right, bottom-left). */
static inline int SDL_BlitSurface(SRL_Surface* src, SDL_Rect* srcrect, SRL_Surface* dst, SDL_Rect* dstrect,
                                  const SRL::Math::Types::Vector2D* quad = nullptr,
                                  const SRL::Math::Types::Fxp depth = 500.0) {
    if (src == nullptr || dst == nullptr) {
        return -1;
    }

    // Create a dynamic texture for software surfaces on first use.
    if (src->textureIndex < 0) {
        if (src->w <= 0 || src->h <= 0) {
            return -1;
        }

        const SRL::CRAM::TextureColorMode blitMode = SRL::CRAM::TextureColorMode::Paletted256;
        const uint16_t paletteId = (uint16_t)(sdl_blitPaletteBank < 0 ? 0 : sdl_blitPaletteBank);

        src->textureIndex = SRL::VDP1::TryAllocateTexture(
            (uint16_t)src->w,
            (uint16_t)src->h,
            blitMode,
            paletteId);

        if (src->textureIndex < 0) {
            return -1;
        }
    }

    // Upload source pixels if this is a software-backed surface.
    if (src->pixels != nullptr && src->dirty) {
        const uint32_t uploadStart = SDL_GetProfileMicros();
        int uploadX = src->dirtyX1;
        int uploadY = src->dirtyY1;
        int uploadW = src->dirtyX2 - src->dirtyX1;
        int uploadH = src->dirtyY2 - src->dirtyY1;

        if (uploadW <= 0 || uploadH <= 0)
        {
            uploadX = 0;
            uploadY = 0;
            uploadW = src->w;
            uploadH = src->h;
        }

        void* dstData = SRL::VDP1::Textures[src->textureIndex].GetData();

        if (src->pixels == nullptr || dstData == nullptr) {
            return -1;
        }

        const uint8_t* src8 = (const uint8_t*)src->pixels;
        uint8_t* dst8 = (uint8_t*)dstData;
        const bool srcInHwram = ((((uintptr_t)src8) & 0xFF000000u) == 0x06000000u);

        if (uploadX == 0 && uploadY == 0 && uploadW == src->w && uploadH == src->h)
        {
            if (srcInHwram)
            {
                memcpy(dst8, src8, (size_t)(src->w * src->h));
            }
            else
            {
                slDMACopy((void*)src8, dst8, (uint32_t)(src->w * src->h));
            }
        }
        else
        {
            for (int row = 0; row < uploadH; row++)
            {
                const uint8_t* srcRow = src8 + ((uploadY + row) * src->w) + uploadX;
                uint8_t* dstRow = dst8 + ((uploadY + row) * src->w) + uploadX;
                if (srcInHwram)
                {
                    memcpy(dstRow, srcRow, (size_t)uploadW);
                }
                else
                {
                    slDMACopy((void*)srcRow, dstRow, (uint32_t)uploadW);
                }
            }
        }
        if (!srcInHwram)
        {
            slDMAWait();
        }

        SDL_ClearDirtyRect(src);
        sdl_blitUploadUs += (SDL_GetProfileMicros() - uploadStart);
    }

    SDL_Rect resolvedRect;
    if (dstrect != nullptr) {
        resolvedRect = *dstrect;
    } else {
        resolvedRect.x = 0;
        resolvedRect.y = 0;
        resolvedRect.w = (uint16_t)src->w;
        resolvedRect.h = (uint16_t)src->h;
    }

    // Partial source rectangle support is not implemented in this wrapper yet.
    if (srcrect != nullptr) {
        if (srcrect->x != 0 || srcrect->y != 0 || srcrect->w != src->w || srcrect->h != src->h) {
            return -1;
        }
    }

    const int16_t sceneX = (int16_t)(resolvedRect.x - (dst->w / 2));
    const int16_t sceneY = (int16_t)(resolvedRect.y - (dst->h / 2));

    const SRL::Math::Types::Vector3D pos(
        SRL::Math::Types::Fxp::Convert(sceneX),
        SRL::Math::Types::Fxp::Convert(sceneY),
        depth);

    SRL::CRAM::Palette paletteOverride;
    SRL::CRAM::Palette* paletteOverridePtr = nullptr;
    const uint16_t paletteId = (uint16_t)(sdl_blitPaletteBank < 0 ? 0 : sdl_blitPaletteBank);
    if (src->textureIndex >= 0 &&
        SRL::VDP1::Metadata[src->textureIndex].ColorMode == SRL::CRAM::TextureColorMode::Paletted256 &&
        SRL::VDP1::Metadata[src->textureIndex].PaletteId != paletteId) {
        paletteOverride = SRL::CRAM::Palette(SRL::CRAM::TextureColorMode::Paletted256, paletteId);
        paletteOverridePtr = &paletteOverride;
    }

    // In paletted modes, index 0xFF is a valid color for this game data.
    // Keep ECD disabled here so 0xFF does not terminate scanline drawing.
    const int32_t prevEndCode = SRL::Scene2D::GetEffect(SRL::Scene2D::SpriteEffect::EnableECD);
    SRL::Scene2D::SetEffect(SRL::Scene2D::SpriteEffect::EnableECD, 0);

    const uint32_t drawStart = SDL_GetProfileMicros();
    const bool drawn = quad != nullptr
        ? SRL::Scene2D::DrawSprite((uint16_t)src->textureIndex, paletteOverridePtr, quad, pos.Z)
        : SRL::Scene2D::DrawSprite(
               (uint16_t)src->textureIndex,
               paletteOverridePtr,
               pos,
               SRL::Math::Types::Angle::Zero(),
               SRL::Math::Types::Vector2D(1.0, 1.0),
               SRL::Scene2D::ZoomPoint::UpperLeft);
    const int result = drawn ? 0 : -1;
    const uint32_t drawEnd = SDL_GetProfileMicros();
    sdl_blitDrawUs += (drawEnd - drawStart);
    
    SRL::Scene2D::SetEffect(SRL::Scene2D::SpriteEffect::EnableECD, prevEndCode == 1 ? 1 : 0);
    return result;
}

static inline int SDL_Flip(SRL_Surface* screen) { (void)screen; return 0; }

// SDL event and input functions - Saturn implementation
// Time conversion uses SRL::Timer snapshots instead of direct FRT access.

static inline uint32_t SDL_GetTicks(void) {
    if (!sdl_initialized) {
        SDL_Init(0);
    }

    const SRL::Tickstamp elapsed = SRL::Timer::Capture() - sdl_ticksStart;
    const uint32_t secondsRaw = (uint32_t)elapsed.ToSeconds().RawValue();
    return (uint32_t)(((uint64_t)secondsRaw * 1000ull) >> 16);
}

static inline uint32_t SDL_GetProfileMicros(void) {
    if (!sdl_initialized) {
        SDL_Init(0);
    }

    const SRL::Tickstamp elapsed = SRL::Timer::Capture() - sdl_profilerStart;
    const uint32_t secondsRaw = (uint32_t)elapsed.ToSeconds().RawValue();
    return (uint32_t)(((uint64_t)secondsRaw * 1000000ull) >> 16);
}

#endif // SDL_WRAPPER_H
