#include "Theme.h"

#include "BinaryData.h"

#include <cmath>

namespace samplex::theme
{

namespace
{
    // Heritage: values measured from the reference image (pixel means), text tokens
    // darkened/lightened where needed for WCAG AA (see docs/DESIGN_SYSTEM.md, section 8).
    const Palette heritage {
        juce::Colour (0xffdbd8ce), juce::Colour (0xffd1cdc1), juce::Colour (0xffc7c5b9), juce::Colour (0xffdcd4c2), juce::Colour (0xff2b2f31),
        juce::Colour (0xff2e3336), juce::Colour (0xff323639), juce::Colour (0xff222a2d), juce::Colour (0xff434a4e),
        juce::Colour (0xffb77f58), juce::Colour (0xfff6e1a9), juce::Colour (0xffccf2c0), juce::Colour (0xff3a3f42),
        juce::Colour (0xffd78148), juce::Colour (0xff8ca878), juce::Colour (0xff6d9d9f), juce::Colour (0xffc2775d),
        juce::Colour (0xff7da978), juce::Colour (0xfff6bb77),
        juce::Colour (0xff2e3336), juce::Colour (0xff545a5e), juce::Colour (0xffe2ddd2), juce::Colour (0xffa9aaa5)
    };

    // Midnight: obsidian and dark graphite, copper accent, muted amber.
    const Palette midnight {
        juce::Colour (0xff1b1e20), juce::Colour (0xff222629), juce::Colour (0xff2c3134), juce::Colour (0xff30353a), juce::Colour (0xffe2ddd2),
        juce::Colour (0xff2a2f33), juce::Colour (0xff15181a), juce::Colour (0xff111416), juce::Colour (0xff3a4146),
        juce::Colour (0xffc48a62), juce::Colour (0xffe0c98f), juce::Colour (0xffa9d79c), juce::Colour (0xff3a3f42),
        juce::Colour (0xffd78148), juce::Colour (0xff8ca878), juce::Colour (0xff6d9d9f), juce::Colour (0xffc2775d),
        juce::Colour (0xff7da978), juce::Colour (0xfff6bb77),
        juce::Colour (0xffe2ddd2), juce::Colour (0xffa3a5a2), juce::Colour (0xffe2ddd2), juce::Colour (0xff9fa29f)
    };

    Edition active = Edition::heritage;

    double luminance (juce::Colour c) noexcept
    {
        auto ch = [] (juce::uint8 v)
        {
            const double s = v / 255.0;
            return s <= 0.04045 ? s / 12.92 : std::pow ((s + 0.055) / 1.055, 2.4);
        };

        return 0.2126 * ch (c.getRed()) + 0.7152 * ch (c.getGreen()) + 0.0722 * ch (c.getBlue());
    }

    juce::Typeface::Ptr loadTypeface (const char* data, int size)
    {
        return juce::Typeface::createSystemTypefaceFor (data, static_cast<size_t> (size));
    }

    struct Initialiser { Initialiser() { apply (Edition::heritage); } };
    const Initialiser initialiser;
}

const Palette& paletteFor (Edition e) noexcept { return e == Edition::midnight ? midnight : heritage; }
Edition current() noexcept { return active; }

void apply (Edition e)
{
    active = e;
    const auto& p = paletteFor (e);
    chassisIvory = p.chassisIvory; chassisShade = p.chassisShade; chassisEdge = p.chassisEdge;
    padIvory = p.padIvory; padText = p.padText;
    panelGraphite = p.panelGraphite; panelWell = p.panelWell; displayLcd = p.displayLcd; panelLine = p.panelLine;
    brandCopper = p.brandCopper; ledAmber = p.ledAmber; ledSage = p.ledSage; ledOff = p.ledOff;
    cueOrange = p.cueOrange; cueSage = p.cueSage; cueTeal = p.cueTeal; cueRust = p.cueRust;
    meterGreen = p.meterGreen; meterAmber = p.meterAmber;
    textGraphite = p.textGraphite; textMuted = p.textMuted; textOnDark = p.textOnDark; textOnDarkMuted = p.textOnDarkMuted;
}

double contrastRatio (juce::Colour a, juce::Colour b) noexcept
{
    const auto la = luminance (a), lb = luminance (b);
    return (std::max (la, lb) + 0.05) / (std::min (la, lb) + 0.05);
}

juce::Font label (float height, bool bold)
{
    static auto semiBold = loadTypeface (BinaryData::BarlowSemiCondensedSemiBold_ttf, BinaryData::BarlowSemiCondensedSemiBold_ttfSize);
    static auto medium = loadTypeface (BinaryData::BarlowSemiCondensedMedium_ttf, BinaryData::BarlowSemiCondensedMedium_ttfSize);
    return juce::Font (juce::FontOptions (bold ? semiBold : medium).withHeight (height));
}

juce::Font heading (float height)
{
    static auto bold = loadTypeface (BinaryData::BarlowSemiCondensedBold_ttf, BinaryData::BarlowSemiCondensedBold_ttfSize);
    return juce::Font (juce::FontOptions (bold).withHeight (height));
}

juce::Font value (float height)
{
    static auto mono = loadTypeface (BinaryData::IBMPlexMonoMedium_ttf, BinaryData::IBMPlexMonoMedium_ttfSize);
    return juce::Font (juce::FontOptions (mono).withHeight (height));
}

} // namespace samplex::theme
