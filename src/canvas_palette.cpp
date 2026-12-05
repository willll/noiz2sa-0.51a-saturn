#include "canvas_palette.h"

#include "graphics_factory.h"

#include "clrtbl.h"

#include <srl_cram.hpp>
#include <srl_log.hpp>

SRL::CRAM::Palette* Palette::palette = nullptr;

/** @brief Creates a palette with the requested number of entries. */
Palette::Palette(size_t count)
    : SRL::Bitmap::Palette(count)
{
}

/** @brief Stores a colour at the specified index. */
void Palette::SetColor(uint16_t index, HighColor&& color)
{
    if (index < Count)
    {
        Colors[index] = std::move(color);
    }
    else
    {
        SRL::Logger::LogFatal("[CanvasPalette] index(%d) out of bound", index);
    }
}

/** @brief Returns the colour stored at the specified index. */
HighColor Palette::GetColor(uint16_t index) const
{
    if (index < Count)
    {
        return Colors[index];
    }

    SRL::Logger::LogFatal("[CanvasPalette] index(%d) out of bound", index);
    return HighColor(0, 0, 0);
}

/** @brief Initialises the palette contents with a gradient and white terminator. */
void Palette::Init()
{
    if (Count == 0)
    {
        return;
    }

    for (uint16_t i = 0; i < Count - 1; ++i)
    {
        SetColor(i, HighColor::FromRGB555(i, (i * 2) % 256, (i * 4) % 256));
    }

    SetColor(Count - 1, HighColor::FromRGB555(255, 255, 255));
}

/** @brief Applies a brightness adjustment to every palette entry. */
void Palette::ApplyBrightness(uint8_t brightness)
{
    if (Count == 0)
    {
        return;
    }

    for (uint16_t i = 0; i < Count; ++i)
    {
        HighColor colorValue = GetColor(i);

        uint8_t red = (colorValue >> 10) & 0x1F;
        uint8_t green = (colorValue >> 5) & 0x1F;
        uint8_t blue = colorValue & 0x1F;

        red = (red * brightness) / 256;
        green = (green * brightness) / 256;
        blue = (blue * brightness) / 256;

        if (red > 31) red = 31;
        if (green > 31) green = 31;
        if (blue > 31) blue = 31;

        SetColor(i, HighColor::FromRGB555(red, green, blue));
    }
}

/** @brief Loads or initialises a palette from a bitmap. */
int16_t Palette::LoadPalette(SRL::Bitmap::BitmapInfo* bitmap)
{
    if (bitmap == nullptr || bitmap->Palette == nullptr)
    {
        SRL::Logger::LogFatal("[Palette::LoadPalette] Null bitmap or palette pointer");
        return -1;
    }

    return initPalette();
}

/** @brief Initialises the shared global palette resource. */
int32_t Palette::initPalette()
{
    initColorTable();
    if (palette)
    {
        return palette->GetId();
    }

    int32_t id = SRL::CRAM::GetFreeBank(SRL::CRAM::TextureColorMode::Paletted256);
    if (id < 0)
    {
        return id;
    }

    palette = createCramPalette(SRL::CRAM::TextureColorMode::Paletted256, id);
    if (palette == nullptr)
    {
        return -1;
    }

    SRL::Types::HighColor* data = palette->GetData();
    if (data == nullptr)
    {
        destroyCramPalette(palette);
        return -1;
    }

    for (int i = 0; i < 256; ++i)
    {
        data[i] = color[i];
    }

    SRL::CRAM::SetBankUsedState(id, SRL::CRAM::TextureColorMode::Paletted256, true);
    return id;
}
