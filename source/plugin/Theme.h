#pragma once

#include <juce_graphics/juce_graphics.h>

namespace samplex::theme
{

/** Design tokens (docs/DESIGN_SYSTEM.md). Two editions with identical function:
    Heritage (measured from design/reference_heritage_v1.jpeg) and Midnight (dark).

    The active edition is an app-wide preference (like a host's own theme), so the token
    variables below are shared by every SampleX window in the process and change together.
    Only the message thread reads or writes them. */
enum class Edition { heritage, midnight };

struct Palette
{
    juce::Colour chassisIvory, chassisShade, chassisEdge, padIvory, padText,
        panelGraphite, panelWell, displayLcd, panelLine,
        brandCopper, ledAmber, ledSage, ledOff,
        cueOrange, cueSage, cueTeal, cueRust,
        meterGreen, meterAmber,
        textGraphite, textMuted, textOnDark, textOnDarkMuted;
};

[[nodiscard]] const Palette& paletteFor (Edition) noexcept;

void apply (Edition);
[[nodiscard]] Edition current() noexcept;

// Active tokens (set by apply()).
inline juce::Colour chassisIvory, chassisShade, chassisEdge, padIvory, padText,
    panelGraphite, panelWell, displayLcd, panelLine,
    brandCopper, ledAmber, ledSage, ledOff,
    cueOrange, cueSage, cueTeal, cueRust,
    meterGreen, meterAmber,
    textGraphite, textMuted, textOnDark, textOnDarkMuted;

/** WCAG 2.x contrast ratio (1 … 21). */
[[nodiscard]] double contrastRatio (juce::Colour a, juce::Colour b) noexcept;

// Typography ------------------------------------------------------------------------
/** Labels: Barlow Semi Condensed (SIL OFL, embedded). Values: IBM Plex Mono (SIL OFL). */
[[nodiscard]] juce::Font label (float height, bool bold = true);
[[nodiscard]] juce::Font value (float height);
[[nodiscard]] juce::Font heading (float height); // Barlow Semi Condensed Bold, for the wordmark

} // namespace samplex::theme
