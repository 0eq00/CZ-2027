// license:BSD-3-Clause
// copyright-holders:Devin Acker
// Ported from MAME (upd933.cpp / upd933.h)
/*
  ==============================================================================
    PluginEditor.cpp
    Casio CZ-1 Phase Distortion Synthesizer Audio Processor Editor Implementation
    Modern dark cyan hardware aesthetic with 100% authentic Casio CZ-1 controls:
      - EFFECT section (Portamento, Glide, Bend Range, M.Wheel/A.Touch, Solo,
        Modulation, Stereo Chorus + BBD Depth)
      - 16x2 Backlit Cyan Phosphor LCD + Live Keyboard Patch Rename
      - Interactive 8-Step Casio CZ-1 Rate (R1..R8) / Level (L1..L8) Envelope Editor
      - Dual-Mode Live Oscilloscope / NEC uPD933 Phase Distortion Waveform Monitor
      - Authentic PARAMETER Matrix:
          * LINE 1 / LINE 2 focus, NAME, LINE SELECT (1, 2, 1+2', 1+1'),
            MODULATION (RING / NOISE), OCTAVE (-1, 0, +1), PARAM COPY, INIT
          * DCO 1/2: 8 authentic waveforms (SAW, SQR, PLS, D.SIN, SAW-P, RES I-III)
            with hardware Resonance mutual-exclusion + DCO Pitch Env Velocity (0-15)
          * DCW 1/2: Key Follow (0-9) + Velocity (0-15)
          * DCA 1/2: Line Level (1-15) + Velocity (0-15) + Key Follow (0-9)
          * DETUNE: +/- Sign, Octave (0-3), Note (0-11), Fine (00-60)
          * VIBRATO: 4 LFO Waves (TRI, SAW+, SAW-, SQR), Delay, Rate, Depth (00-99)
          * DCW DEPTH OFFSET: Real-time APVTS macros for DCW 1 & DCW 2
      - Performance Bar (Pitch Bend, Mod Wheel, After Touch) + 88-Key Keyboard
  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace
{
    static const char* const kAllowedNameChars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-/ ";

    // Palette matching the dark obsidian & cyan phosphor studio aesthetic
    const juce::Colour kColChassisBg    (0xff0b0e14);
    const juce::Colour kColPanelBg      (0xff131822);
    const juce::Colour kColRecessBg     (0xff0d1118);
    const juce::Colour kColCardBg       (0xff0e131c);
    const juce::Colour kColInnerCardBg  (0xff0a0f17);
    const juce::Colour kColBorder       (0xff232c3d);
    const juce::Colour kColBorderSubtle (0xff1c2534);
    const juce::Colour kColCyan         (0xff22d3ee);
    const juce::Colour kColCyanBright   (0xff67e8f9);
    const juce::Colour kColCyanDim      (0xff0e7490);
    const juce::Colour kColRedLed       (0xffef4444);
    const juce::Colour kColAmber        (0xfffbbf24);
    const juce::Colour kColEmerald      (0xff34d399);
    const juce::Colour kColTextPrimary  (0xffe2e8f0);
    const juce::Colour kColTextMuted    (0xff94a3b8);
    const juce::Colour kColTextDim      (0xff64748b);

    juce::String pad16 (const juce::String& s)
    {
        return s.substring (0, 16).paddedRight (' ', 16);
    }

    juce::String fmt2 (int v)
    {
        v = std::clamp (v, 0, 99);
        return juce::String (v).paddedLeft ('0', 2);
    }

    // Exact Casio CZ-1 Hardware <-> Panel 0..99 Envelope Conversions
    int sysexToDcaRate (uint8_t b)   { return (b == 0) ? 0 : (b >= 119 ? 99 : std::min (99, (b * 99) / 119 + 1)); }
    uint8_t dcaRateToSysex (int r)   { r = std::clamp (r, 0, 99); return (r == 0) ? 0 : (r >= 99 ? 119 : static_cast<uint8_t> (std::clamp ((r * 119) / 99, 1, 118))); }
    int sysexToDcaLevel (uint8_t b)  { return (b == 0) ? 0 : std::clamp (static_cast<int> (b) - 28, 0, 99); }
    uint8_t dcaLevelToSysex (int l)  { l = std::clamp (l, 0, 99); return (l == 0) ? 0 : static_cast<uint8_t> (std::clamp (l + 28, 29, 127)); }

    int sysexToDcwRate (uint8_t b)   { return (b <= 8) ? 0 : (b >= 127 ? 99 : std::min (99, ((b - 8) * 99) / 119 + 1)); }
    uint8_t dcwRateToSysex (int r)   { r = std::clamp (r, 0, 99); return (r == 0) ? 8 : (r >= 99 ? 127 : static_cast<uint8_t> (std::clamp (8 + (r * 119) / 99, 9, 126))); }
    int sysexToDcwLevel (uint8_t b)  { return (b == 0) ? 0 : std::min (99, (b * 99) / 127 + 1); }
    uint8_t dcwLevelToSysex (int l)  { l = std::clamp (l, 0, 99); return (l == 0) ? 0 : (l >= 99 ? 127 : static_cast<uint8_t> (std::clamp ((l * 127) / 99, 1, 126))); }

    int sysexToDcoRate (uint8_t b)   { return (b == 0) ? 0 : (b >= 127 ? 99 : std::min (99, (b * 99) / 127 + 1)); }
    uint8_t dcoRateToSysex (int r)   { r = std::clamp (r, 0, 99); return (r == 0) ? 0 : (r >= 99 ? 127 : static_cast<uint8_t> (std::clamp ((r * 127) / 99, 1, 126))); }
    int sysexToDcoLevel (uint8_t b)  { return (b > 63) ? std::clamp (static_cast<int> (b) - 4, 0, 99) : std::clamp (static_cast<int> (b), 0, 99); }
    uint8_t dcoLevelToSysex (int l)  { l = std::clamp (l, 0, 99); return (l >= 64) ? static_cast<uint8_t> (std::min (103, l + 4)) : static_cast<uint8_t> (l); }

    int chipWaveToPanelWave (uint8_t chipWave, uint8_t windowIdx)
    {
        switch (chipWave & 7)
        {
            case 0: return 1; // Sawtooth
            case 1: return 2; // Square
            case 2: return 3; // Pulse
            case 4: return 4; // Double Sine
            case 5: return 5; // Saw-Pulse
            case 6:
                if (windowIdx == 2) return 7; // Reso II (Triangle Window)
                if (windowIdx == 3) return 8; // Reso III (Trapezoid Window)
                return 6;                     // Reso I (Saw Window)
            default: return 1;
        }
    }

    void panelWaveToChip (int panelWave, uint8_t& outWave, uint8_t& outWin, bool& outIsReso)
    {
        outIsReso = false;
        switch (panelWave)
        {
            case 1: outWave = 0; outWin = 0; break;
            case 2: outWave = 1; outWin = 0; break;
            case 3: outWave = 2; outWin = 0; break;
            case 4: outWave = 4; outWin = 0; break;
            case 5: outWave = 5; outWin = 0; break;
            case 6: outWave = 6; outWin = 1; outIsReso = true; break;
            case 7: outWave = 6; outWin = 2; outIsReso = true; break;
            case 8: outWave = 6; outWin = 3; outIsReso = true; break;
            default: outWave = 0; outWin = 0; break;
        }
    }

    const char* getPanelWaveName (int panelWave)
    {
        static const char* const kNames[9] = {
            "Off", "Sawtooth", "Square", "Pulse", "Double Sine",
            "Saw-Pulse", "Reso I (Saw)", "Reso II (Tri)", "Reso III (Trap)"
        };
        return kNames[std::clamp (panelWave, 0, 8)];
    }

    void updateLineRawWord (PresetLine& line, int w1Panel, int w2Panel, bool ringMod, bool noiseMod)
    {
        uint8_t c1 = 0, win1 = 0, c2 = 0, win2 = 0;
        bool r1 = false, r2 = false;
        panelWaveToChip (w1Panel, c1, win1, r1);
        const bool hasW2 = (w2Panel > 0);
        if (hasW2)
            panelWaveToChip (w2Panel, c2, win2, r2);
        else
            c2 = c1;

        const uint8_t win = r1 ? win1 : (r2 ? win2 : 0);
        const uint16_t modBits = ringMod ? 0x20 : (noiseMod ? 0x18 : 0x00);

        line.wave1 = c1;
        line.wave2 = c2;
        line.window = win;
        line.modulation = ringMod ? 4 : (noiseMod ? 3 : 0);
        line.rawWord = static_cast<uint16_t> (
            ((c1 & 7) << 13) |
            (((hasW2 ? c2 : 0) & 7) << 10) |
            (hasW2 ? (1 << 9) : 0) |
            ((win & 7) << 6) |
            modBits);
    }

    EnvelopeDef createInitEnv (int envKind) // 0=DCO, 1=DCW, 2=DCA
    {
        EnvelopeDef e{};
        e.end = 7;
        e.sustain = 0;
        for (int i = 0; i < 8; ++i)
        {
            if (envKind == 0)
            {
                e.steps[i].rate = dcoRateToSysex (50);
                e.steps[i].level = 0;
            }
            else if (envKind == 1)
            {
                e.steps[i].rate = dcwRateToSysex (i == 0 ? 99 : 50);
                e.steps[i].level = dcwLevelToSysex (i == 0 ? 99 : 0);
            }
            else
            {
                e.steps[i].rate = dcaRateToSysex (i == 0 ? 99 : 50);
                e.steps[i].level = dcaLevelToSysex (i == 0 ? 99 : 0);
            }
            e.steps[i].sustain = (i == 0);
        }
        return e;
    }

    void drawCz2027OutlineLogo (juce::Graphics& g, juce::Rectangle<float> bounds)
    {
        juce::Path p;
        p.setUsingNonZeroWinding (false);

        // 'C' - circular arc Casio CZ style with horizontal terminals
        {
            constexpr float cx = 13.4f;
            constexpr float cy = 13.0f;
            constexpr float rOut = 13.4f;
            constexpr float rIn  = 7.7f;
            constexpr float halfGap = 4.2f;
            const float aOut = std::acos (halfGap / rOut);
            const float aIn  = std::acos (halfGap / rIn);
            const float pi   = juce::MathConstants<float>::pi;

            p.addCentredArc (cx, cy, rOut, rOut, 0.0f, aOut, -(pi + aOut), true);
            p.addCentredArc (cx, cy, rIn,  rIn,  0.0f, -(pi + aIn), aIn, false);
            p.closeSubPath();
        }

        // 'Z'
        {
            constexpr float zx = 28.8f;
            constexpr float t  = 5.8f;
            p.startNewSubPath (zx, 0.0f);
            p.lineTo (zx + 21.0f, 0.0f);
            p.lineTo (zx + 21.0f, t);
            p.lineTo (zx + 7.6f, 26.0f - t);
            p.lineTo (zx + 21.0f, 26.0f - t);
            p.lineTo (zx + 21.0f, 26.0f);
            p.lineTo (zx, 26.0f);
            p.lineTo (zx, 26.0f - t);
            p.lineTo (zx + 13.4f, t);
            p.lineTo (zx, t);
            p.closeSubPath();
        }

        // '-'
        p.addRectangle (53.3f, 10.2f, 8.5f, 5.6f);

        auto addDigit2 = [&p] (float x)
        {
            constexpr float w = 20.4f;
            constexpr float t = 5.4f;
            p.startNewSubPath (x, 0.0f);
            p.lineTo (x + w, 0.0f);
            p.lineTo (x + w, 15.7f);
            p.lineTo (x + t, 15.7f);
            p.lineTo (x + t, 26.0f - t);
            p.lineTo (x + w, 26.0f - t);
            p.lineTo (x + w, 26.0f);
            p.lineTo (x, 26.0f);
            p.lineTo (x, 10.3f);
            p.lineTo (x + w - t, 10.3f);
            p.lineTo (x + w - t, t);
            p.lineTo (x, t);
            p.closeSubPath();
        };

        // '2'
        addDigit2 (65.2f);

        // '0' (hollow geometric rounded ring using even-odd winding)
        {
            constexpr float x0 = 89.2f;
            constexpr float w  = 21.0f;
            constexpr float t  = 5.4f;
            p.addRoundedRectangle (x0, 0.0f, w, 26.0f, 6.0f);
            p.addRoundedRectangle (x0 + t, t, w - t * 2.0f, 26.0f - t * 2.0f, 2.2f);
        }

        // '2'
        addDigit2 (113.8f);

        // '7'
        {
            constexpr float x7 = 137.8f;
            constexpr float w  = 20.4f;
            constexpr float t  = 5.4f;
            p.startNewSubPath (x7, 0.0f);
            p.lineTo (x7 + w, 0.0f);
            p.lineTo (x7 + w, t);
            p.lineTo (x7 + 9.4f, 26.0f);
            p.lineTo (x7 + 3.0f, 26.0f);
            p.lineTo (x7 + 13.8f, t);
            p.lineTo (x7, t);
            p.closeSubPath();
        }

        const auto transform = p.getTransformToScaleToFit (bounds, true, juce::Justification::centredLeft);
        p.applyTransform (transform);

        g.setColour (juce::Colour (0xff0b0e14));
        g.fillPath (p);

        g.setColour (juce::Colour (0xfff1f5f9));
        g.strokePath (p, juce::PathStrokeType (1.65f, juce::PathStrokeType::mitered, juce::PathStrokeType::square));
    }

    juce::Path createCzWaveGlyphPath (int waveId, juce::Rectangle<float> r)
    {
        juce::Path p;
        const float x0 = r.getX();
        const float y0 = r.getY();
        const float w  = r.getWidth();
        const float h  = r.getHeight();
        auto pt = [x0, y0, w, h] (float nx, float ny) -> juce::Point<float>
        {
            return { x0 + nx * w, y0 + ny * h };
        };

        switch (waveId)
        {
            case 1: // Sawtooth
                p.startNewSubPath (pt (0.0f, 0.85f));
                p.lineTo (pt (0.0f, 0.15f));
                p.lineTo (pt (1.0f, 0.85f));
                p.lineTo (pt (1.0f, 0.15f));
                break;

            case 2: // Square
                p.startNewSubPath (pt (0.0f, 0.85f));
                p.lineTo (pt (0.0f, 0.15f));
                p.lineTo (pt (0.5f, 0.15f));
                p.lineTo (pt (0.5f, 0.85f));
                p.lineTo (pt (1.0f, 0.85f));
                p.lineTo (pt (1.0f, 0.15f));
                break;

            case 3: // Pulse
                p.startNewSubPath (pt (0.0f, 0.85f));
                p.lineTo (pt (0.0f, 0.15f));
                p.lineTo (pt (0.24f, 0.15f));
                p.lineTo (pt (0.24f, 0.85f));
                p.lineTo (pt (0.76f, 0.85f));
                p.lineTo (pt (0.76f, 0.15f));
                p.lineTo (pt (1.0f, 0.15f));
                p.lineTo (pt (1.0f, 0.85f));
                break;

            case 4: // Double Sine
                for (int i = 0; i <= 20; ++i)
                {
                    const float t = static_cast<float> (i) / 20.0f;
                    const float y = 0.5f - 0.38f * std::sin (t * juce::MathConstants<float>::twoPi * 2.0f);
                    if (i == 0) p.startNewSubPath (pt (t, y));
                    else        p.lineTo (pt (t, y));
                }
                break;

            case 5: // Saw-Pulse
                p.startNewSubPath (pt (0.0f, 0.85f));
                p.lineTo (pt (0.0f, 0.15f));
                p.lineTo (pt (0.48f, 0.85f));
                p.lineTo (pt (0.48f, 0.15f));
                p.lineTo (pt (0.72f, 0.15f));
                p.lineTo (pt (0.72f, 0.85f));
                p.lineTo (pt (1.0f, 0.85f));
                break;

            case 6: // Reso I (Saw Window)
                for (int i = 0; i <= 24; ++i)
                {
                    const float t = static_cast<float> (i) / 24.0f;
                    const float env = 1.0f - t;
                    const float y = 0.5f - 0.42f * env * std::sin (t * juce::MathConstants<float>::twoPi * 3.5f);
                    if (i == 0) p.startNewSubPath (pt (t, y));
                    else        p.lineTo (pt (t, y));
                }
                break;

            case 7: // Reso II (Triangle Window)
                for (int i = 0; i <= 24; ++i)
                {
                    const float t = static_cast<float> (i) / 24.0f;
                    const float env = 1.0f - std::abs (t * 2.0f - 1.0f);
                    const float y = 0.5f - 0.42f * env * std::sin (t * juce::MathConstants<float>::twoPi * 3.5f);
                    if (i == 0) p.startNewSubPath (pt (t, y));
                    else        p.lineTo (pt (t, y));
                }
                break;

            case 8: // Reso III (Trapezoid Window)
            default:
                for (int i = 0; i <= 24; ++i)
                {
                    const float t = static_cast<float> (i) / 24.0f;
                    const float env = (t < 0.55f) ? 1.0f : std::max (0.0f, 1.0f - (t - 0.55f) / 0.45f);
                    const float y = 0.5f - 0.42f * env * std::sin (t * juce::MathConstants<float>::twoPi * 3.5f);
                    if (i == 0) p.startNewSubPath (pt (t, y));
                    else        p.lineTo (pt (t, y));
                }
                break;
        }
        return p;
    }

    void drawKnobWithCaption (juce::Graphics& g, const juce::Slider& slider, const juce::String& caption)
    {
        const auto b = slider.getBounds();
        g.setColour (kColTextMuted);
        g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
        g.drawText (caption, b.getX() - 8, b.getBottom() - 2, b.getWidth() + 16, 12,
                    juce::Justification::centred, false);

        // Subtle live numeric readout above/inside bottom of knob
        g.setColour (kColCyanBright.withAlpha (0.85f));
        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 8.5f, juce::Font::bold));
        g.drawText (juce::String (static_cast<int> (std::round (slider.getValue()))),
                    b.getX(), b.getBottom() + 9, b.getWidth(), 10, juce::Justification::centred, false);
    }

    void configureInlineTextEditor (juce::TextEditor& ed)
    {
        ed.setMultiLine (false);
        ed.setReturnKeyStartsNewLine (false);
        ed.setScrollbarsShown (false);
        ed.setCaretVisible (true);
        ed.setPopupMenuEnabled (false);
        ed.setJustification (juce::Justification::centred);
        ed.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 9.5f, juce::Font::bold)));
        ed.setBorder (juce::BorderSize<int> (1));
        ed.setIndents (2, 1);
        ed.setInputRestrictions (6, "0123456789-+%.");
        ed.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff06202a));
        ed.setColour (juce::TextEditor::textColourId, juce::Colour (0xffecfeff));
        ed.setColour (juce::TextEditor::outlineColourId, kColCyan);
        ed.setColour (juce::TextEditor::focusedOutlineColourId, kColCyanBright);
        ed.setColour (juce::TextEditor::highlightColourId, kColCyan.withAlpha (0.35f));
        ed.setColour (juce::TextEditor::highlightedTextColourId, juce::Colours::white);
    }

    bool parseNumericInput (const juce::String& raw, double& outValue)
    {
        const auto cleaned = raw.trim().removeCharacters ("%");
        if (!cleaned.containsAnyOf ("0123456789"))
            return false;
        outValue = cleaned.getDoubleValue();
        return std::isfinite (outValue);
    }
}

// ==============================================================================
// CZ1LookAndFeel
// ==============================================================================

CZ1AudioProcessorEditor::CZ1LookAndFeel::CZ1LookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff0e131d));
    setColour (juce::PopupMenu::textColourId, kColTextPrimary);
    setColour (juce::PopupMenu::headerTextColourId, kColCyan);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff12414f));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
}

juce::Font CZ1AudioProcessorEditor::CZ1LookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return juce::Font (juce::FontOptions (juce::jmin (10.5f, static_cast<float> (buttonHeight) * 0.48f), juce::Font::bold));
}

void CZ1AudioProcessorEditor::CZ1LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                                                    const juce::Colour& backgroundColour,
                                                                    bool shouldDrawButtonAsHighlighted,
                                                                    bool shouldDrawButtonAsDown)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
    auto baseCol = backgroundColour;
    if (shouldDrawButtonAsDown)
        baseCol = baseCol.brighter (0.16f);
    else if (shouldDrawButtonAsHighlighted)
        baseCol = baseCol.brighter (0.09f);

    g.setColour (baseCol);
    g.fillRoundedRectangle (bounds, 4.0f);

    const bool isToggled = button.getToggleState();
    const auto borderCol = isToggled
        ? kColCyan.withAlpha (0.85f)
        : (shouldDrawButtonAsHighlighted ? juce::Colour (0xff475569) : juce::Colour (0xff2c3648));

    g.setColour (borderCol);
    g.drawRoundedRectangle (bounds, 4.0f, 1.0f);
}

void CZ1AudioProcessorEditor::CZ1LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button,
                                                              bool /*shouldDrawButtonAsHighlighted*/,
                                                              bool /*shouldDrawButtonAsDown*/)
{
    const auto font = getTextButtonFont (button, button.getHeight());
    g.setFont (font);
    g.setColour (button.findColour (button.getToggleState() ? juce::TextButton::textColourOnId
                                                           : juce::TextButton::textColourOffId)
                        .withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.45f));

    const int yIndent = juce::jmin (2, button.proportionOfHeight (0.12f));
    const int xIndent = 2;
    const int textWidth = button.getWidth() - xIndent * 2;
    const int textHeight = button.getHeight() - yIndent * 2;

    if (textWidth > 0 && textHeight > 0)
    {
        g.drawFittedText (button.getButtonText(),
                          xIndent, yIndent, textWidth, textHeight,
                          juce::Justification::centred, 2, 0.7f);
    }
}

void CZ1AudioProcessorEditor::CZ1LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                                                float sliderPosProportional, float rotaryStartAngle,
                                                                float rotaryEndAngle, juce::Slider& slider)
{
    const float diameter = static_cast<float> (juce::jmin (width, height)) - 4.0f;
    const float radius   = diameter * 0.5f;
    const float cx       = static_cast<float> (x) + static_cast<float> (width) * 0.5f;
    const float cy       = static_cast<float> (y) + static_cast<float> (height) * 0.5f;
    const float arcR     = radius * 0.88f;
    const float angle    = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    // Outer recessed track
    juce::Path bgArc;
    bgArc.addCentredArc (cx, cy, arcR, arcR, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (juce::Colour (0xff222d3d));
    g.strokePath (bgArc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Active glowing cyan arc
    const bool isBipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float startArcAngle = isBipolar
        ? rotaryStartAngle + static_cast<float> ((0.0 - slider.getMinimum()) / (slider.getMaximum() - slider.getMinimum())) * (rotaryEndAngle - rotaryStartAngle)
        : rotaryStartAngle;

    if (std::abs (angle - startArcAngle) > 0.01f)
    {
        juce::Path valArc;
        valArc.addCentredArc (cx, cy, arcR, arcR, 0.0f,
                              std::min (startArcAngle, angle), std::max (startArcAngle, angle), true);
        const auto arcCol = slider.isMouseButtonDown() ? kColCyanBright : kColCyan;
        g.setColour (arcCol.withAlpha (0.25f));
        g.strokePath (valArc, juce::PathStrokeType (5.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (arcCol);
        g.strokePath (valArc, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Brushed metallic dark knob body
    const float capR = radius * 0.68f;
    juce::ColourGradient capGrad (juce::Colour (0xff2a3446), cx - capR * 0.45f, cy - capR * 0.45f,
                                  juce::Colour (0xff0f141d), cx + capR * 0.65f, cy + capR * 0.65f, true);
    g.setGradientFill (capGrad);
    g.fillEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);

    g.setColour (slider.isMouseButtonDown() ? kColCyanBright : juce::Colour (0xff313f55));
    g.drawEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.2f);

    // Indicator notch
    const float notchAngle = angle - juce::MathConstants<float>::halfPi;
    const float innerR = capR * 0.28f;
    const float outerR = capR * 0.82f;
    g.setColour (slider.isMouseButtonDown() ? juce::Colour (0xffa5f3fc) : juce::Colour (0xff38bdf8));
    g.drawLine (cx + innerR * std::cos (notchAngle), cy + innerR * std::sin (notchAngle),
                cx + outerR * std::cos (notchAngle), cy + outerR * std::sin (notchAngle), 2.0f);
}

void CZ1AudioProcessorEditor::CZ1LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                                                float sliderPos, float minSliderPos, float maxSliderPos,
                                                                juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
        return;
    }

    const float cy = static_cast<float> (y) + static_cast<float> (height) * 0.5f;
    const float trackH = 5.0f;
    const float trackX = static_cast<float> (x) + 4.0f;
    const float trackW = static_cast<float> (width) - 8.0f;

    // Track groove
    g.setColour (juce::Colour (0xff192230));
    g.fillRoundedRectangle (trackX, cy - trackH * 0.5f, trackW, trackH, 2.5f);
    g.setColour (juce::Colour (0xff2a364a));
    g.drawRoundedRectangle (trackX, cy - trackH * 0.5f, trackW, trackH, 2.5f, 1.0f);

    const auto thumbCol = slider.findColour (juce::Slider::thumbColourId);
    const bool isBipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float anchorX = isBipolar ? (trackX + trackW * 0.5f) : trackX;
    const float clampedPos = std::clamp (sliderPos, trackX, trackX + trackW);
    const float fillLeft = std::min (anchorX, clampedPos);
    const float fillWidth = std::abs (clampedPos - anchorX);

    if (fillWidth > 1.0f)
    {
        g.setColour (thumbCol.withAlpha (0.72f));
        g.fillRoundedRectangle (fillLeft, cy - trackH * 0.5f + 0.5f, fillWidth, trackH - 1.0f, 2.0f);
    }

    // Glowing circular thumb
    const float thumbR = 6.2f;
    g.setColour (thumbCol.withAlpha (0.28f));
    g.fillEllipse (clampedPos - thumbR - 2.0f, cy - thumbR - 2.0f, (thumbR + 2.0f) * 2.0f, (thumbR + 2.0f) * 2.0f);
    g.setColour (thumbCol);
    g.fillEllipse (clampedPos - thumbR, cy - thumbR, thumbR * 2.0f, thumbR * 2.0f);
    g.setColour (juce::Colour (0xff0b1018));
    g.drawEllipse (clampedPos - thumbR, cy - thumbR, thumbR * 2.0f, thumbR * 2.0f, 1.5f);
}

void CZ1AudioProcessorEditor::CZ1LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                                                bool shouldDrawButtonAsHighlighted,
                                                                bool /*shouldDrawButtonAsDown*/)
{
    const auto bounds = button.getLocalBounds().toFloat();
    const float boxSize = 15.0f;
    const juce::Rectangle<float> box (bounds.getX() + 2.0f, bounds.getCentreY() - boxSize * 0.5f, boxSize, boxSize);
    const bool checked = button.getToggleState();

    g.setColour (checked ? kColCyan.withAlpha (0.22f) : juce::Colour (0xff111722));
    g.fillRoundedRectangle (box, 3.0f);
    g.setColour (checked ? kColCyan : (shouldDrawButtonAsHighlighted ? kColTextMuted : juce::Colour (0xff334155)));
    g.drawRoundedRectangle (box, 3.0f, 1.2f);

    if (checked)
    {
        juce::Path tick;
        tick.startNewSubPath (box.getX() + 3.2f, box.getCentreY() + 0.4f);
        tick.lineTo (box.getX() + 6.4f, box.getBottom() - 3.6f);
        tick.lineTo (box.getRight() - 3.0f, box.getY() + 3.6f);
        g.setColour (kColCyanBright);
        g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.setColour (button.isEnabled() ? kColTextPrimary : kColTextDim);
    g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
    g.drawText (button.getButtonText(),
                static_cast<int> (box.getRight() + 8.0f), 0,
                button.getWidth() - static_cast<int> (box.getRight() + 10.0f), button.getHeight(),
                juce::Justification::centredLeft, true);
}

void CZ1AudioProcessorEditor::CZ1LookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool /*isButtonDown*/,
                                                            int /*buttonX*/, int /*buttonY*/, int /*buttonW*/, int /*buttonH*/,
                                                            juce::ComboBox& box)
{
    const juce::Rectangle<float> r (0.5f, 0.5f, static_cast<float> (width) - 1.0f, static_cast<float> (height) - 1.0f);
    g.setColour (juce::Colour (0xff0c1119));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (box.findColour (juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (r, 4.0f, 1.2f);

    // Clean chevron
    const float cx = static_cast<float> (width) - 14.0f;
    const float cy = static_cast<float> (height) * 0.5f;
    juce::Path chevron;
    chevron.startNewSubPath (cx - 4.0f, cy - 2.0f);
    chevron.lineTo (cx, cy + 2.5f);
    chevron.lineTo (cx + 4.0f, cy - 2.0f);
    g.setColour (kColCyan);
    g.strokePath (chevron, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// ==============================================================================
// WaveformSelectorComponent (Authentic 8 Casio CZ-1 Waveforms)
// ==============================================================================

CZ1AudioProcessorEditor::WaveformSelectorComponent::WaveformSelectorComponent (const juce::String& titleText, bool allowOffOption)
    : title (titleText), allowOff (allowOffOption)
{
}

void CZ1AudioProcessorEditor::WaveformSelectorComponent::setSelectedWave (int panelWave)
{
    const int clamped = allowOff ? std::clamp (panelWave, 0, 8) : std::clamp (panelWave, 1, 8);
    if (selectedWave != clamped)
    {
        selectedWave = clamped;
        repaint();
    }
}

void CZ1AudioProcessorEditor::WaveformSelectorComponent::setDisableReso (bool shouldDisable)
{
    if (disableReso != shouldDisable)
    {
        disableReso = shouldDisable;
        repaint();
    }
}

juce::Rectangle<int> CZ1AudioProcessorEditor::WaveformSelectorComponent::getOffButtonBounds() const
{
    return { getWidth() - 34, 0, 34, 13 };
}

juce::Rectangle<int> CZ1AudioProcessorEditor::WaveformSelectorComponent::getWaveButtonBounds (int index0to7) const
{
    const int gap = 3;
    const int totalGap = gap * 7;
    const int cellW = (getWidth() - totalGap) / 8;
    const int x = index0to7 * (cellW + gap);
    return { x, 16, cellW, getHeight() - 16 };
}

void CZ1AudioProcessorEditor::WaveformSelectorComponent::paint (juce::Graphics& g)
{
    g.setColour (kColTextMuted);
    g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
    g.drawText (title, 0, 0, getWidth() - (allowOff ? 40 : 0), 13, juce::Justification::centredLeft);

    if (allowOff)
    {
        const auto offR = getOffButtonBounds().toFloat();
        const bool isOff = (selectedWave == 0);
        g.setColour (isOff ? juce::Colour (0xff0b3542) : juce::Colour (0xff10151f));
        g.fillRoundedRectangle (offR, 2.5f);
        g.setColour (isOff ? kColCyan : juce::Colour (0xff253042));
        g.drawRoundedRectangle (offR, 2.5f, 1.0f);
        g.setColour (isOff ? kColCyanBright : kColTextDim);
        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 8.0f, juce::Font::bold));
        g.drawText ("OFF", offR.toNearestInt(), juce::Justification::centred);
    }

    static const char* const kShortLabels[8] = {
        "SAW", "SQR", "PLS", "D.SIN", "SAW-P", "RES I", "RES II", "RESIII"
    };

    for (int i = 0; i < 8; ++i)
    {
        const int waveId = i + 1;
        const bool isActive = (selectedWave == waveId);
        const bool isDisabled = (disableReso && waveId >= 6);
        const auto cell = getWaveButtonBounds (i);

        // Top LED bar
        const juce::Rectangle<float> led (static_cast<float> (cell.getX()) + 2.0f,
                                          static_cast<float> (cell.getY()),
                                          static_cast<float> (cell.getWidth()) - 4.0f, 3.0f);
        g.setColour (isActive ? kColCyan : juce::Colour (0xff1a2230));
        g.fillRoundedRectangle (led, 1.0f);

        // Button body
        const juce::Rectangle<float> btn (static_cast<float> (cell.getX()),
                                          static_cast<float> (cell.getY() + 5),
                                          static_cast<float> (cell.getWidth()),
                                          static_cast<float> (cell.getHeight() - 5));
        g.setColour (isDisabled ? juce::Colour (0xff0b0f17)
                                : (isActive ? juce::Colour (0xff0a2e38) : juce::Colour (0xff10151f)));
        g.fillRoundedRectangle (btn, 3.0f);
        g.setColour (isDisabled ? juce::Colour (0xff1b2230)
                                : (isActive ? kColCyan.withAlpha (0.85f) : juce::Colour (0xff253042)));
        g.drawRoundedRectangle (btn, 3.0f, 1.0f);

        // Waveform vector glyph
        const auto glyphRect = btn.reduced (5.0f, 3.0f).withHeight (btn.getHeight() * 0.52f);
        const auto glyphPath = createCzWaveGlyphPath (waveId, glyphRect);
        g.setColour (isDisabled ? juce::Colour (0xff334155)
                                : (isActive ? kColCyanBright : kColTextMuted));
        g.strokePath (glyphPath, juce::PathStrokeType (1.45f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Short label
        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 7.2f, juce::Font::bold));
        g.drawText (kShortLabels[i],
                    static_cast<int> (btn.getX()), static_cast<int> (btn.getBottom() - 10.5f),
                    static_cast<int> (btn.getWidth()), 10, juce::Justification::centred, false);
    }
}

void CZ1AudioProcessorEditor::WaveformSelectorComponent::mouseDown (const juce::MouseEvent& e)
{
    if (allowOff && getOffButtonBounds().contains (e.getPosition()))
    {
        if (onWaveSelected) onWaveSelected (0);
        return;
    }

    for (int i = 0; i < 8; ++i)
    {
        if (getWaveButtonBounds (i).contains (e.getPosition()))
        {
            const int waveId = i + 1;
            if (disableReso && waveId >= 6)
                return;

            if (allowOff && selectedWave == waveId)
            {
                if (onWaveSelected) onWaveSelected (0);
            }
            else
            {
                if (onWaveSelected) onWaveSelected (waveId);
            }
            return;
        }
    }
}

// ==============================================================================
// VibratoWaveSelectorComponent (Authentic 4 Casio CZ-1 Vibrato LFO Waves)
// ==============================================================================

void CZ1AudioProcessorEditor::VibratoWaveSelectorComponent::setWave (int wave1to4)
{
    const int clamped = std::clamp (wave1to4, 1, 4);
    if (selectedWave != clamped)
    {
        selectedWave = clamped;
        repaint();
    }
}

void CZ1AudioProcessorEditor::VibratoWaveSelectorComponent::paint (juce::Graphics& g)
{
    static const char* const kLabels[4] = { "TRI", "SAW+", "SAW-", "SQR" };
    const int gap = 4;
    const int cellW = (getWidth() - gap * 3) / 4;

    for (int i = 0; i < 4; ++i)
    {
        const int waveId = i + 1;
        const bool active = (selectedWave == waveId);
        const juce::Rectangle<float> r (static_cast<float> (i * (cellW + gap)), 0.0f,
                                        static_cast<float> (cellW), static_cast<float> (getHeight()));
        g.setColour (active ? juce::Colour (0xff0a2e38) : juce::Colour (0xff10151f));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (active ? kColCyan.withAlpha (0.85f) : juce::Colour (0xff253042));
        g.drawRoundedRectangle (r, 3.0f, 1.0f);

        // Mini LFO wave icon on left half
        const juce::Rectangle<float> iconR (r.getX() + 5.0f, r.getY() + 5.0f, 16.0f, r.getHeight() - 10.0f);
        juce::Path p;
        const float x0 = iconR.getX(), y0 = iconR.getY(), w = iconR.getWidth(), h = iconR.getHeight();
        if (waveId == 1) // TRI
        {
            p.startNewSubPath (x0, y0 + h * 0.5f);
            p.lineTo (x0 + w * 0.25f, y0);
            p.lineTo (x0 + w * 0.75f, y0 + h);
            p.lineTo (x0 + w, y0 + h * 0.5f);
        }
        else if (waveId == 2) // SAW+
        {
            p.startNewSubPath (x0, y0 + h);
            p.lineTo (x0 + w * 0.5f, y0);
            p.lineTo (x0 + w * 0.5f, y0 + h);
            p.lineTo (x0 + w, y0);
        }
        else if (waveId == 3) // SAW-
        {
            p.startNewSubPath (x0, y0);
            p.lineTo (x0 + w * 0.5f, y0 + h);
            p.lineTo (x0 + w * 0.5f, y0);
            p.lineTo (x0 + w, y0 + h);
        }
        else // SQR
        {
            p.startNewSubPath (x0, y0 + h);
            p.lineTo (x0, y0);
            p.lineTo (x0 + w * 0.5f, y0);
            p.lineTo (x0 + w * 0.5f, y0 + h);
            p.lineTo (x0 + w, y0 + h);
            p.lineTo (x0 + w, y0);
        }

        g.setColour (active ? kColCyanBright : kColTextMuted);
        g.strokePath (p, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 8.5f, juce::Font::bold));
        g.drawText (kLabels[i], static_cast<int> (iconR.getRight() + 2.0f), 0,
                    static_cast<int> (r.getRight() - iconR.getRight() - 4.0f), getHeight(),
                    juce::Justification::centred);
    }
}

void CZ1AudioProcessorEditor::VibratoWaveSelectorComponent::mouseDown (const juce::MouseEvent& e)
{
    const int gap = 4;
    const int cellW = (getWidth() - gap * 3) / 4;
    for (int i = 0; i < 4; ++i)
    {
        const juce::Rectangle<int> r (i * (cellW + gap), 0, cellW, getHeight());
        if (r.contains (e.getPosition()))
        {
            if (onWaveSelected) onWaveSelected (i + 1);
            return;
        }
    }
}

// ==============================================================================
// EnvelopeEditorComponent (Interactive 8-Step Casio CZ-1 Rate / Level Graph)
// ==============================================================================

CZ1AudioProcessorEditor::EnvelopeEditorComponent::EnvelopeEditorComponent()
{
    static const char* const kTabLabels[6] = { "DCO 1", "DCW 1", "DCA 1", "DCO 2", "DCW 2", "DCA 2" };
    for (int i = 0; i < 6; ++i)
    {
        auto& btn = tabButtons[static_cast<size_t> (i)];
        btn.setButtonText (kTabLabels[i]);
        btn.setWantsKeyboardFocus (false);
        btn.onClick = [this, i]()
        {
            const auto target = static_cast<EnvTarget> (i);
            setTarget (target);
            if (onTargetChanged) onTargetChanged (target);
        };
        addAndMakeVisible (btn);
    }

    susButton.setWantsKeyboardFocus (false);
    susButton.onClick = [this]()
    {
        const int st = std::clamp (selectedStep, 0, static_cast<int> (currentEnv.end));
        const int nextSus = (currentEnv.sustain == st) ? -1 : st;
        currentEnv.sustain = static_cast<int8_t> (nextSus);
        for (int i = 0; i < 8; ++i)
            currentEnv.steps[i].sustain = (i == nextSus);
        syncStepSliders();
        if (onEnvelopeChanged) onEnvelopeChanged (currentEnv);
        repaint();
    };
    addAndMakeVisible (susButton);

    endButton.setWantsKeyboardFocus (false);
    endButton.onClick = [this]()
    {
        const int st = std::clamp (selectedStep, 1, 7);
        currentEnv.end = static_cast<uint8_t> (st);
        currentEnv.steps[st].level = 0;
        if (currentEnv.sustain > st)
        {
            currentEnv.sustain = -1;
            for (int i = 0; i < 8; ++i)
                currentEnv.steps[i].sustain = false;
        }
        syncStepSliders();
        if (onEnvelopeChanged) onEnvelopeChanged (currentEnv);
        repaint();
    };
    addAndMakeVisible (endButton);

    auto initSlider = [this] (juce::Slider& s, std::function<void()> onChg)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setRange (0.0, 99.0, 1.0);
        s.setColour (juce::Slider::thumbColourId, kColCyan);
        s.setWantsKeyboardFocus (false);
        s.onValueChange = std::move (onChg);
        addAndMakeVisible (s);
    };

    initSlider (stepRateSlider, [this]()
    {
        const int curLvl = (selectedStep == static_cast<int> (currentEnv.end))
            ? 0
            : toPanelLevel (currentEnv.steps[selectedStep].level);
        updateStepValues (selectedStep, static_cast<int> (std::round (stepRateSlider.getValue())), curLvl);
    });

    initSlider (stepLevelSlider, [this]()
    {
        const int curRate = toPanelRate (currentEnv.steps[selectedStep].rate);
        updateStepValues (selectedStep, curRate, static_cast<int> (std::round (stepLevelSlider.getValue())));
    });

    configureInlineTextEditor (inlineValueEditor);
    inlineValueEditor.setInputRestrictions (3, "0123456789");
    inlineValueEditor.onReturnKey = [this]() { finishInlineEdit (true); };
    inlineValueEditor.onEscapeKey = [this]() { finishInlineEdit (false); };
    inlineValueEditor.onFocusLost = [this]() { finishInlineEdit (true); };
    addChildComponent (inlineValueEditor);
}

int CZ1AudioProcessorEditor::EnvelopeEditorComponent::envKind() const noexcept
{
    if (activeTarget == EnvTarget::Dco1 || activeTarget == EnvTarget::Dco2) return 0;
    if (activeTarget == EnvTarget::Dcw1 || activeTarget == EnvTarget::Dcw2) return 1;
    return 2;
}

int CZ1AudioProcessorEditor::EnvelopeEditorComponent::toPanelRate (uint8_t b) const noexcept
{
    const int k = envKind();
    return (k == 2) ? sysexToDcaRate (b) : (k == 1 ? sysexToDcwRate (b) : sysexToDcoRate (b));
}

uint8_t CZ1AudioProcessorEditor::EnvelopeEditorComponent::toSysexRate (int r) const noexcept
{
    const int k = envKind();
    return (k == 2) ? dcaRateToSysex (r) : (k == 1 ? dcwRateToSysex (r) : dcoRateToSysex (r));
}

int CZ1AudioProcessorEditor::EnvelopeEditorComponent::toPanelLevel (uint8_t b) const noexcept
{
    const int k = envKind();
    return (k == 2) ? sysexToDcaLevel (b) : (k == 1 ? sysexToDcwLevel (b) : sysexToDcoLevel (b));
}

uint8_t CZ1AudioProcessorEditor::EnvelopeEditorComponent::toSysexLevel (int l) const noexcept
{
    const int k = envKind();
    return (k == 2) ? dcaLevelToSysex (l) : (k == 1 ? dcwLevelToSysex (l) : dcoLevelToSysex (l));
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::setTarget (EnvTarget target)
{
    if (inlineEditActive)
        finishInlineEdit (false);

    if (activeTarget != target)
    {
        activeTarget = target;
        selectedStep = 0;
    }

    for (int i = 0; i < 6; ++i)
    {
        const bool isAct = (i == static_cast<int> (activeTarget));
        auto& btn = tabButtons[static_cast<size_t> (i)];
        btn.setToggleState (isAct, juce::dontSendNotification);
        btn.setColour (juce::TextButton::buttonColourId, isAct ? juce::Colour (0xff0b3542) : juce::Colour (0xff0e141f));
        btn.setColour (juce::TextButton::textColourOffId, isAct ? kColCyanBright : kColTextMuted);
        btn.setColour (juce::TextButton::textColourOnId, kColCyanBright);
    }
    repaint();
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::setEnvelope (const EnvelopeDef& env)
{
    currentEnv = env;
    syncStepSliders();
    repaint();
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::syncStepSliders()
{
    const int st = std::clamp (selectedStep, 0, 7);
    const bool isEnd = (st == static_cast<int> (currentEnv.end));
    const int r = toPanelRate (currentEnv.steps[st].rate);
    const int l = isEnd ? 0 : toPanelLevel (currentEnv.steps[st].level);

    stepRateSlider.setValue (r, juce::dontSendNotification);
    stepLevelSlider.setValue (l, juce::dontSendNotification);
    stepLevelSlider.setEnabled (!isEnd);

    const bool isSus = (currentEnv.sustain == st);
    susButton.setToggleState (isSus, juce::dontSendNotification);
    susButton.setColour (juce::TextButton::buttonColourId, isSus ? juce::Colour (0xff0b3542) : juce::Colour (0xff131a25));
    susButton.setColour (juce::TextButton::textColourOffId, isSus ? kColCyanBright : kColTextMuted);
    susButton.setColour (juce::TextButton::textColourOnId, kColCyanBright);

    endButton.setToggleState (isEnd, juce::dontSendNotification);
    endButton.setColour (juce::TextButton::buttonColourId, isEnd ? juce::Colour (0xff0b3542) : juce::Colour (0xff131a25));
    endButton.setColour (juce::TextButton::textColourOffId, isEnd ? kColCyanBright : kColTextMuted);
    endButton.setColour (juce::TextButton::textColourOnId, kColCyanBright);
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::updateStepValues (int stepIdx, int nextRate, int nextLevel)
{
    const int idx = std::clamp (stepIdx, 0, 7);
    const int safeRate = std::clamp (nextRate, 0, 99);
    const int nextEnd = std::max (static_cast<int> (currentEnv.end), idx);
    const int safeLevel = (idx == nextEnd) ? 0 : std::clamp (nextLevel, 0, 99);

    currentEnv.end = static_cast<uint8_t> (nextEnd);
    currentEnv.steps[idx].rate  = toSysexRate (safeRate);
    currentEnv.steps[idx].level = (idx == nextEnd) ? 0 : toSysexLevel (safeLevel);

    syncStepSliders();
    if (onEnvelopeChanged) onEnvelopeChanged (currentEnv);
    repaint();
}

juce::Rectangle<float> CZ1AudioProcessorEditor::EnvelopeEditorComponent::getPlotArea() const
{
    return { 8.0f, 44.0f, static_cast<float> (getWidth()) - 16.0f, static_cast<float> (getHeight()) - 102.0f };
}

juce::Rectangle<int> CZ1AudioProcessorEditor::EnvelopeEditorComponent::getFooterCellArea (int stepIdx) const
{
    const int y = getHeight() - 54;
    const int w = (getWidth() - 16) / 8;
    return { 8 + stepIdx * w, y, w, 26 };
}

juce::Rectangle<int> CZ1AudioProcessorEditor::EnvelopeEditorComponent::getRateReadoutBounds() const
{
    return { 181, getHeight() - 25, 24, 21 };
}

juce::Rectangle<int> CZ1AudioProcessorEditor::EnvelopeEditorComponent::getLevelReadoutBounds() const
{
    return { 330, getHeight() - 25, 24, 21 };
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::beginInlineEdit (bool isLevelField)
{
    const int st = std::clamp (selectedStep, 0, 7);
    const int endIdx = std::clamp (static_cast<int> (currentEnv.end), 0, 7);
    if (isLevelField && st == endIdx)
        return;

    inlineEditActive = true;
    inlineEditIsLevel = isLevelField;

    const int curVal = isLevelField
        ? toPanelLevel (currentEnv.steps[st].level)
        : toPanelRate (currentEnv.steps[st].rate);

    const int barY = getHeight() - 25;
    const juce::Rectangle<int> edBounds = isLevelField
        ? juce::Rectangle<int> (318, barY + 1, 34, 19)
        : juce::Rectangle<int> (172, barY + 1, 34, 19);

    if (onInlineEditStateChanged)
        onInlineEditStateChanged (true);

    inlineValueEditor.setBounds (edBounds);
    inlineValueEditor.setText (juce::String (curVal), false);
    inlineValueEditor.setVisible (true);
    inlineValueEditor.toFront (true);
    inlineValueEditor.grabKeyboardFocus();
    inlineValueEditor.selectAll();
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::finishInlineEdit (bool commit)
{
    if (!inlineEditActive)
        return;

    inlineEditActive = false;
    const bool wasLevel = inlineEditIsLevel;
    const juce::String text = inlineValueEditor.getText();
    inlineValueEditor.setVisible (false);

    if (commit)
    {
        double parsed = 0.0;
        if (parseNumericInput (text, parsed))
        {
            const int st = std::clamp (selectedStep, 0, 7);
            const int clamped = std::clamp (static_cast<int> (std::round (parsed)), 0, 99);
            const int curR = toPanelRate (currentEnv.steps[st].rate);
            const int curL = (st == static_cast<int> (currentEnv.end)) ? 0 : toPanelLevel (currentEnv.steps[st].level);
            if (wasLevel)
                updateStepValues (st, curR, clamped);
            else
                updateStepValues (st, clamped, curL);
        }
    }

    if (onInlineEditStateChanged)
        onInlineEditStateChanged (false);

    repaint();
}

juce::Point<float> CZ1AudioProcessorEditor::EnvelopeEditorComponent::getNodePosition (int stepIdx) const
{
    const auto plot = getPlotArea();
    const float padX = 16.0f;
    const float padTop = 18.0f;
    const float padBot = 12.0f;
    const float plotW = plot.getWidth() - padX * 2.0f;
    const float plotH = plot.getHeight() - padTop - padBot;

    const int lvl = (stepIdx == static_cast<int> (currentEnv.end))
        ? 0
        : toPanelLevel (currentEnv.steps[stepIdx].level);

    const float x = plot.getX() + padX + (static_cast<float> (stepIdx) / 7.0f) * plotW;
    const float y = plot.getY() + padTop + (1.0f - static_cast<float> (std::clamp (lvl, 0, 99)) / 99.0f) * plotH;
    return { x, y };
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::resized()
{
    susButton.setBounds (getWidth() - 74, 5, 32, 16);
    endButton.setBounds (getWidth() - 38, 5, 32, 16);

    const int tabY = 24;
    const int tabGap = 2;
    const int tabW = (getWidth() - 16 - tabGap * 5) / 6;
    for (int i = 0; i < 6; ++i)
        tabButtons[static_cast<size_t> (i)].setBounds (8 + i * (tabW + tabGap), tabY, tabW, 17);

    const int barY = getHeight() - 24;
    stepRateSlider.setBounds  (84, barY, 96, 20);
    stepLevelSlider.setBounds (236, barY, 94, 20);
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::paint (juce::Graphics& g)
{
    const auto full = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff0c1119));
    g.fillRoundedRectangle (full, 5.0f);
    g.setColour (kColBorder);
    g.drawRoundedRectangle (full.reduced (0.5f), 5.0f, 1.0f);

    // Header title
    g.setColour (kColTextPrimary);
    g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
    g.drawText ("8-STEP ENVELOPE (RATE / LEVEL)", 9, 5, getWidth() - 90, 16, juce::Justification::centredLeft);

    // Plot Background & Calibrated Grid
    const auto plot = getPlotArea();
    g.setColour (juce::Colour (0xff070d14));
    g.fillRoundedRectangle (plot, 3.0f);
    g.setColour (juce::Colour (0xff1a2433));
    g.drawRoundedRectangle (plot, 3.0f, 1.0f);

    const float padTop = 18.0f;
    const float padBot = 12.0f;
    const float plotH = plot.getHeight() - padTop - padBot;

    g.setColour (juce::Colour (0xff14202e));
    for (int i = 0; i <= 4; ++i)
    {
        const float y = plot.getY() + padTop + (static_cast<float> (i) / 4.0f) * plotH;
        g.drawHorizontalLine (static_cast<int> (y), plot.getX() + 4.0f, plot.getRight() - 4.0f);
    }

    std::array<juce::Point<float>, 8> pts;
    for (int i = 0; i < 8; ++i)
    {
        pts[static_cast<size_t> (i)] = getNodePosition (i);
        g.setColour (i == selectedStep ? juce::Colour (0xff1e3a4c) : juce::Colour (0xff121c29));
        g.drawVerticalLine (static_cast<int> (pts[static_cast<size_t> (i)].x), plot.getY() + 4.0f, plot.getBottom() - 4.0f);
    }

    const int endIdx = std::clamp (static_cast<int> (currentEnv.end), 0, 7);

    // Active Curve & Gradient Area Fill
    juce::Path curve;
    curve.startNewSubPath (pts[0]);
    for (int i = 1; i <= endIdx; ++i)
        curve.lineTo (pts[static_cast<size_t> (i)]);

    juce::Path area = curve;
    const float baseY = plot.getY() + padTop + plotH;
    area.lineTo (pts[static_cast<size_t> (endIdx)].x, baseY);
    area.lineTo (pts[0].x, baseY);
    area.closeSubPath();

    juce::ColourGradient fillGrad (kColCyan.withAlpha (0.28f), 0.0f, plot.getY() + padTop,
                                   kColCyan.withAlpha (0.02f), 0.0f, baseY, false);
    g.setGradientFill (fillGrad);
    g.fillPath (area);

    // Trailing inactive dashed curve
    if (endIdx < 7)
    {
        juce::Path trail;
        trail.startNewSubPath (pts[static_cast<size_t> (endIdx)]);
        for (int i = endIdx + 1; i < 8; ++i)
            trail.lineTo (pts[static_cast<size_t> (i)]);
        const float dash[2] = { 3.0f, 3.0f };
        juce::Path dashed;
        juce::PathStrokeType (1.2f).createDashedStroke (dashed, trail, dash, 2);
        g.setColour (juce::Colour (0xff27384d));
        g.fillPath (dashed);
    }

    // Active glowing cyan stroke
    g.setColour (kColCyan.withAlpha (0.30f));
    g.strokePath (curve, juce::PathStrokeType (4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (kColCyan);
    g.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // SUSTAIN Badge
    if (currentEnv.sustain >= 0 && currentEnv.sustain <= endIdx)
    {
        const auto sp = pts[static_cast<size_t> (currentEnv.sustain)];
        const float bx = std::clamp (sp.x - 22.0f, plot.getX() + 4.0f, plot.getRight() - 48.0f);
        const float by = std::max (plot.getY() + 3.0f, sp.y - 21.0f);
        g.setColour (juce::Colour (0xff0891b2));
        g.fillRoundedRectangle (bx, by, 44.0f, 12.0f, 2.5f);
        g.setColour (kColCyanBright);
        g.drawRoundedRectangle (bx, by, 44.0f, 12.0f, 2.5f, 0.8f);
        g.setColour (juce::Colour (0xffecfeff));
        g.setFont (juce::FontOptions (7.5f, juce::Font::bold));
        g.drawText ("SUSTAIN", static_cast<int> (bx), static_cast<int> (by), 44, 12, juce::Justification::centred);
    }

    // END Badge
    {
        const auto ep = pts[static_cast<size_t> (endIdx)];
        const float bx = std::clamp (ep.x - 14.0f, plot.getX() + 4.0f, plot.getRight() - 32.0f);
        const float by = std::max (plot.getY() + 3.0f, ep.y - 21.0f);
        g.setColour (juce::Colour (0xff0e7490));
        g.fillRoundedRectangle (bx, by, 28.0f, 12.0f, 2.5f);
        g.setColour (kColCyanBright);
        g.drawRoundedRectangle (bx, by, 28.0f, 12.0f, 2.5f, 0.8f);
        g.setColour (juce::Colour (0xffecfeff));
        g.setFont (juce::FontOptions (7.5f, juce::Font::bold));
        g.drawText ("END", static_cast<int> (bx), static_cast<int> (by), 28, 12, juce::Justification::centred);
    }

    // Draggable Step Nodes 1..8
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 8.5f, juce::Font::bold));
    for (int i = 0; i < 8; ++i)
    {
        const auto p = pts[static_cast<size_t> (i)];
        const bool isAct = (i <= endIdx);
        const bool isSel = (i == selectedStep);
        const float r = isSel ? 9.5f : 8.0f;

        if (isAct)
        {
            g.setColour (kColCyan.withAlpha (isSel ? 0.30f : 0.14f));
            g.fillEllipse (p.x - r - 2.0f, p.y - r - 2.0f, (r + 2.0f) * 2.0f, (r + 2.0f) * 2.0f);
        }

        g.setColour (isAct ? (isSel ? juce::Colour (0xff083344) : juce::Colour (0xff0b1c26)) : juce::Colour (0xff0f1621));
        g.fillEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f);

        g.setColour (isAct ? (isSel ? kColCyanBright : kColCyan) : juce::Colour (0xff334155));
        g.drawEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f, isSel ? 1.8f : 1.3f);

        g.setColour (isAct ? juce::Colour (0xffcffafe) : kColTextDim);
        g.drawText (juce::String (i + 1),
                    static_cast<int> (p.x - r), static_cast<int> (p.y - r),
                    static_cast<int> (r * 2.0f), static_cast<int> (r * 2.0f),
                    juce::Justification::centred);
    }

    // Authentic Casio CZ-1 R1..R8 / L1..L8 Footer Readout
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 8.2f, juce::Font::bold));
    for (int i = 0; i < 8; ++i)
    {
        const auto cell = getFooterCellArea (i);
        const bool isSel = (i == selectedStep);
        const bool isAct = (i <= endIdx);
        const int rVal = toPanelRate (currentEnv.steps[i].rate);
        const int lVal = (i == endIdx) ? 0 : toPanelLevel (currentEnv.steps[i].level);

        if (isSel)
        {
            g.setColour (juce::Colour (0xff092b36));
            g.fillRoundedRectangle (cell.toFloat(), 2.5f);
            g.setColour (kColCyan.withAlpha (0.55f));
            g.drawRoundedRectangle (cell.toFloat(), 2.5f, 1.0f);
        }

        g.setColour (isAct ? kColCyanBright : kColTextDim);
        g.drawText ("R" + juce::String (i + 1) + " " + fmt2 (rVal),
                    cell.getX(), cell.getY() + 1, cell.getWidth(), 11, juce::Justification::centred);
        g.setColour (isAct ? kColTextPrimary : kColTextDim);
        g.drawText ("L" + juce::String (i + 1) + " " + fmt2 (lVal),
                    cell.getX(), cell.getY() + 13, cell.getWidth(), 11, juce::Justification::centred);
    }

    // Selected Step Precision Control Bar
    const int barY = getHeight() - 25;
    const juce::Rectangle<float> barR (8.0f, static_cast<float> (barY), static_cast<float> (getWidth() - 16), 21.0f);
    g.setColour (juce::Colour (0xff080d14));
    g.fillRoundedRectangle (barR, 3.0f);
    g.setColour (juce::Colour (0xff1a2433));
    g.drawRoundedRectangle (barR, 3.0f, 1.0f);

    const int curR = toPanelRate (currentEnv.steps[selectedStep].rate);
    const int curL = (selectedStep == endIdx) ? 0 : toPanelLevel (currentEnv.steps[selectedStep].level);

    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 8.8f, juce::Font::bold));
    g.setColour (kColCyanBright);
    g.drawText ("STEP " + juce::String (selectedStep + 1), 13, barY, 44, 21, juce::Justification::centredLeft);

    g.setColour (kColTextMuted);
    g.drawText ("RATE", 58, barY, 26, 21, juce::Justification::centredLeft);
    g.setColour (kColCyanBright);
    g.drawText (fmt2 (curR), 182, barY, 20, 21, juce::Justification::centredRight);

    g.setColour (kColTextMuted);
    g.drawText ("LVL", 210, barY, 24, 21, juce::Justification::centredLeft);
    g.setColour (selectedStep == endIdx ? kColTextDim : kColTextPrimary);
    g.drawText (fmt2 (curL), 330, barY, 20, 21, juce::Justification::centredRight);
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::mouseDown (const juce::MouseEvent& e)
{
    const auto pos = e.position;
    const auto pt = e.getPosition();

    // Click directly on RATE or LVL numeric readout to type exact 0-99 value
    if (getRateReadoutBounds().contains (pt))
    {
        beginInlineEdit (false);
        return;
    }

    if (getLevelReadoutBounds().contains (pt))
    {
        beginInlineEdit (true);
        return;
    }

    if (inlineEditActive)
        finishInlineEdit (true);

    // Check step nodes first
    for (int i = 0; i < 8; ++i)
    {
        if (pos.getDistanceFrom (getNodePosition (i)) <= 13.0f)
        {
            selectedStep = i;
            draggingStep = i;
            dragStartPos = pos;
            dragStartRate = toPanelRate (currentEnv.steps[i].rate);
            dragStartLevel = (i == static_cast<int> (currentEnv.end))
                ? 0
                : toPanelLevel (currentEnv.steps[i].level);
            syncStepSliders();
            repaint();
            return;
        }
    }

    // Check R1..R8 / L1..L8 footer cells
    for (int i = 0; i < 8; ++i)
    {
        if (getFooterCellArea (i).contains (pt))
        {
            selectedStep = i;
            syncStepSliders();
            repaint();
            return;
        }
    }
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto pt = e.getPosition();
    for (int i = 0; i < 8; ++i)
    {
        const auto cell = getFooterCellArea (i);
        if (cell.contains (pt))
        {
            selectedStep = i;
            syncStepSliders();
            repaint();
            const bool isLowerHalf = (pt.y >= cell.getCentreY());
            beginInlineEdit (isLowerHalf);
            return;
        }
    }
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::mouseMove (const juce::MouseEvent& e)
{
    const auto pt = e.getPosition();
    const bool overRate = getRateReadoutBounds().contains (pt);
    const bool overLevel = getLevelReadoutBounds().contains (pt) && (selectedStep != static_cast<int> (currentEnv.end));
    setMouseCursor ((overRate || overLevel) ? juce::MouseCursor::IBeamCursor : juce::MouseCursor::NormalCursor);
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (draggingStep < 0)
        return;

    const float dx = e.position.x - dragStartPos.x;
    const float dy = dragStartPos.y - e.position.y;
    const int nextRate  = std::clamp (static_cast<int> (std::round (dragStartRate  + dx * 0.7f)), 0, 99);
    const int nextLevel = std::clamp (static_cast<int> (std::round (dragStartLevel + dy * 1.1f)), 0, 99);
    updateStepValues (draggingStep, nextRate, nextLevel);
}

void CZ1AudioProcessorEditor::EnvelopeEditorComponent::mouseUp (const juce::MouseEvent&)
{
    draggingStep = -1;
}

// ==============================================================================
// WaveformMonitorComponent (Live Oscilloscope + NEC uPD933 PD Shape Preview)
// ==============================================================================

CZ1AudioProcessorEditor::WaveformMonitorComponent::WaveformMonitorComponent (CZ1AudioProcessor& proc)
    : processor (proc)
{
    lineToggleBtn.setWantsKeyboardFocus (false);
    lineToggleBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0b3542));
    lineToggleBtn.setColour (juce::TextButton::textColourOffId, kColCyanBright);
    lineToggleBtn.onClick = [this]()
    {
        if (onLineSelectRequested)
            onLineSelectRequested (activeLineIdx == 0 ? 1 : 0);
    };
    addAndMakeVisible (lineToggleBtn);

    modeToggleBtn.setWantsKeyboardFocus (false);
    modeToggleBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff121a26));
    modeToggleBtn.setColour (juce::TextButton::textColourOffId, kColCyanBright);
    modeToggleBtn.onClick = [this]()
    {
        liveMode = !liveMode;
        modeToggleBtn.setButtonText (liveMode ? "LIVE" : "SHAPE");
        repaint();
    };
    addAndMakeVisible (modeToggleBtn);

    srcSineBtn.setWantsKeyboardFocus (false);
    srcSineBtn.onClick = [this]()
    {
        setLineSourceParam (activeLineIdx, CZ1Engine::OscSource::InternalSine);
        computePdPreview();
        updateSourceButtonStyles();
        repaint();
    };
    addAndMakeVisible (srcSineBtn);

    srcWtBtn.setWantsKeyboardFocus (false);
    srcWtBtn.onClick = [this]()
    {
        setLineSourceParam (activeLineIdx, CZ1Engine::OscSource::Wavetable);
        computePdPreview();
        updateSourceButtonStyles();
        repaint();
    };
    addAndMakeVisible (srcWtBtn);

    loadWavBtn.setWantsKeyboardFocus (false);
    loadWavBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0d2d37));
    loadWavBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffa5f3fc));
    loadWavBtn.onClick = [this]()
    {
        const int targetLine = activeLineIdx;
        wtFileChooser = std::make_unique<juce::FileChooser> (
            "Load Serum/Vital Mono Wavetable WAV for Line " + juce::String (targetLine + 1),
            CZ1AudioProcessor::getDefaultPresetDirectory(),
            "*.wav;*.WAV");

        const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
        wtFileChooser->launchAsync (flags, [this, targetLine] (const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (!file.existsAsFile())
                return;

            if (processor.loadWavetableFile (targetLine, file))
            {
                setLineSourceParam (targetLine, CZ1Engine::OscSource::Wavetable);
                computePdPreview();
                updateSourceButtonStyles();
                repaint();
                if (onStatusFlash)
                {
                    int frames = 0;
                    {
                        const juce::ScopedLock sl (processor.getEngineLock());
                        frames = processor.getEngine().getLineWavetable (targetLine).numFrames;
                    }
                    onStatusFlash ("L" + juce::String (targetLine + 1) + " WT LOADED",
                                   file.getFileNameWithoutExtension().toUpperCase().substring (0, 10) + " " + juce::String (frames) + "F");
                }
            }
            else if (onStatusFlash)
            {
                onStatusFlash ("WAV LOAD ERROR", "INVALID WAV FILE");
            }
        });
    };
    addAndMakeVisible (loadWavBtn);

    wtPosSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    wtPosSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    wtPosSlider.setRange (0.0, 1.0, 0.001);
    wtPosSlider.setDoubleClickReturnValue (true, 0.0);
    wtPosSlider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                     juce::MathConstants<float>::pi * 2.75f,
                                     true);
    wtPosSlider.setMouseDragSensitivity (130);
    wtPosSlider.setWantsKeyboardFocus (false);
    wtPosSlider.onValueChange = [this]()
    {
        const float v = static_cast<float> (wtPosSlider.getValue());
        setLinePositionParam (activeLineIdx, v);
        activeWtPosition = v;
        computePdPreview();
        repaint();
    };
    addAndMakeVisible (wtPosSlider);

    updateSourceButtonStyles();
    computePdPreview();
}

void CZ1AudioProcessorEditor::WaveformMonitorComponent::setLineSourceParam (int lineIdx, CZ1Engine::OscSource src)
{
    const int idx = std::clamp (lineIdx, 0, 1);
    const char* paramId = (idx == 0) ? "wt1Source" : "wt2Source";
    if (auto* p = processor.getVTS().getParameter (paramId))
        p->setValueNotifyingHost (src == CZ1Engine::OscSource::Wavetable ? 1.0f : 0.0f);

    const juce::ScopedLock sl (processor.getEngineLock());
    processor.getEngine().setLineSource (idx, src);
}

void CZ1AudioProcessorEditor::WaveformMonitorComponent::setLinePositionParam (int lineIdx, float pos0to1)
{
    const int idx = std::clamp (lineIdx, 0, 1);
    const float clamped = std::clamp (pos0to1, 0.0f, 1.0f);
    const char* paramId = (idx == 0) ? "wt1Position" : "wt2Position";
    if (auto* p = processor.getVTS().getParameter (paramId))
        p->setValueNotifyingHost (p->convertTo0to1 (clamped));

    const juce::ScopedLock sl (processor.getEngineLock());
    processor.getEngine().setWavetablePosition (idx, clamped);
}

void CZ1AudioProcessorEditor::WaveformMonitorComponent::updateSourceButtonStyles()
{
    const int effIdx = mirrorsLine1 ? 0 : activeLineIdx;
    const bool isWt = (lineSources[static_cast<size_t> (effIdx)] == CZ1Engine::OscSource::Wavetable);

    srcSineBtn.setToggleState (!isWt, juce::dontSendNotification);
    srcSineBtn.setColour (juce::TextButton::buttonColourId, !isWt ? juce::Colour (0xff0b3542) : juce::Colour (0xff121822));
    srcSineBtn.setColour (juce::TextButton::textColourOffId, !isWt ? kColCyanBright : kColTextMuted);
    srcSineBtn.setColour (juce::TextButton::textColourOnId, kColCyanBright);

    srcWtBtn.setToggleState (isWt, juce::dontSendNotification);
    srcWtBtn.setColour (juce::TextButton::buttonColourId, isWt ? juce::Colour (0xff2b1b42) : juce::Colour (0xff121822));
    srcWtBtn.setColour (juce::TextButton::textColourOffId, isWt ? juce::Colour (0xffe879f9) : kColTextMuted);
    srcWtBtn.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe879f9));

    lineToggleBtn.setButtonText ("LINE " + juce::String (activeLineIdx + 1));
    wtPosSlider.setEnabled (isWt && !mirrorsLine1);
    srcSineBtn.setEnabled (!mirrorsLine1);
    srcWtBtn.setEnabled (!mirrorsLine1);
    loadWavBtn.setEnabled (!mirrorsLine1);
}

void CZ1AudioProcessorEditor::WaveformMonitorComponent::setActiveLineContext (int lineIndex, int lineMode, const PresetLine& line, float dcwOffset)
{
    activeLineIdx = std::clamp (lineIndex, 0, 1);
    currentLineMode = lineMode;
    activeLine = line;
    dcwDepthOffset = dcwOffset;
    mirrorsLine1 = (activeLineIdx == 1 && currentLineMode == 2);

    const int effIdx = mirrorsLine1 ? 0 : activeLineIdx;
    {
        const juce::ScopedLock sl (processor.getEngineLock());
        const auto& eng = processor.getEngine();
        lineSources[0] = eng.getLineSource (0);
        lineSources[1] = eng.getLineSource (1);
        lineWtFrames[0] = eng.getLineWavetable (0).numFrames;
        lineWtFrames[1] = eng.getLineWavetable (1).numFrames;
        activeWtName = juce::String (eng.getLineWavetable (effIdx).name);
        activeWtPosition = eng.getWavetablePosition (effIdx);
    }

    if (!wtPosSlider.isMouseButtonDown() && std::abs (wtPosSlider.getValue() - activeWtPosition) > 0.0005)
        wtPosSlider.setValue (activeWtPosition, juce::dontSendNotification);

    updateSourceButtonStyles();
    computePdPreview();
}

void CZ1AudioProcessorEditor::WaveformMonitorComponent::tick()
{
    if (liveMode)
    {
        processor.copyScopeSamples (liveSamples.data(), static_cast<int> (liveSamples.size()));
        float dcMean = 0.0f;
        for (float s : liveSamples)
            dcMean += s;
        dcMean /= static_cast<float> (liveSamples.size());

        float peak = 0.0f;
        for (float s : liveSamples)
            peak = std::max (peak, std::abs (s - dcMean));

        if (peak > 0.002f)
        {
            const float coeff = (peak > smoothedLivePeak) ? 0.55f : 0.12f;
            smoothedLivePeak += coeff * (peak - smoothedLivePeak);
        }
        else
        {
            smoothedLivePeak = 0.08f;
        }
    }
    repaint();
}

void CZ1AudioProcessorEditor::WaveformMonitorComponent::computePdPreview()
{
    uint8_t peakLevel = 0;
    const int endStep = std::clamp (static_cast<int> (activeLine.dcw.end), 0, 7);
    for (int s = 0; s <= endStep; ++s)
        peakLevel = std::max (peakLevel, activeLine.dcw.steps[s].level);

    const int rawDcw = std::clamp (static_cast<int> (std::round ((peakLevel / 127.0f) * 1016.0f + dcwDepthOffset * 1016.0f)), 0, 1016);
    const int ldcw   = std::clamp (rawDcw, 0, 960);
    const int pivot  = (0x400 > ldcw) ? (0x400 - ldcw) : 1;
    const float pivotF = static_cast<float> (pivot);

    const bool hasW2 = ((activeLine.rawWord >> 9) & 1) != 0;
    const int wave0  = activeLine.wave1 & 7;
    const int wave1  = hasW2 ? (activeLine.wave2 & 7) : wave0;
    const int winType = activeLine.window & 7;

    const int effIdx = mirrorsLine1 ? 0 : activeLineIdx;
    const juce::ScopedLock sl (processor.getEngineLock());
    const auto& eng = processor.getEngine();
    const auto src = eng.getLineSource (effIdx);
    const auto& wtSlot = eng.getLineWavetable (effIdx);
    const float wtPos = eng.getWavetablePosition (effIdx);
    const bool useWt = (src == CZ1Engine::OscSource::Wavetable && wtSlot.valid && wtSlot.numFrames > 0);

    constexpr int N = 256;
    for (int i = 0; i < N; ++i)
    {
        const float totalPos = (static_cast<float> (i) / static_cast<float> (N)) * 2.0f * 2048.0f;
        const int cycleIdx   = static_cast<int> (totalPos / 2048.0f) & 1;
        const float posF     = std::fmod (totalPos, 2048.0f);
        const int pos        = static_cast<int> (posF) & 0x7ff;
        const int activeWave = (cycleIdx == 0) ? wave0 : wave1;

        float phase = 0.0f;
        switch (activeWave)
        {
            case 0: // Sawtooth
                phase = (posF < pivotF)
                    ? (posF * 1024.0f) / pivotF
                    : 1024.0f + ((posF - pivotF) * 1024.0f) / (2048.0f - pivotF);
                break;
            case 1: // Square
            {
                const float halfOffset = (posF >= 1024.0f) ? 1024.0f : 0.0f;
                const float p10 = posF - halfOffset;
                const float ph10 = (p10 < pivotF) ? (p10 * 1024.0f) / pivotF : 1023.0f;
                phase = halfOffset + ph10;
                break;
            }
            case 2: // Pulse
                phase = (posF < pivotF * 2.0f) ? (posF * 2048.0f) / (pivotF * 2.0f) : 2047.0f;
                break;
            case 4: // Double Sine
                phase = (posF < pivotF)
                    ? (posF * 2048.0f) / pivotF
                    : ((posF - pivotF) * 2048.0f) / (2048.0f - pivotF);
                break;
            case 5: // Saw-Pulse
                if (posF < 1024.0f) phase = posF;
                else if (posF < pivotF + 1024.0f) phase = 1024.0f + ((posF - 1024.0f) * 1024.0f) / pivotF;
                else phase = 2047.0f;
                break;
            case 6: // Resonance
                phase = std::fmod (posF * (1.0f + static_cast<float> (ldcw) / 64.0f), 2048.0f);
                break;
            case 7: // Double Pulse
            {
                const float p10 = (posF >= 1024.0f) ? (posF - 1024.0f) : posF;
                phase = (p10 < pivotF) ? (p10 * 1024.0f) / pivotF : 2047.0f;
                break;
            }
            default:
                phase = 0.0f;
                break;
        }

        if (useWt)
        {
            float winNorm = 0.0f;
            switch (winType)
            {
                case 0: break;
                case 1: winNorm = posF * (1.0f / 2048.0f); break;
                case 2:
                    winNorm = (posF < 1024.0f) ? (1.0f - posF * (1.0f / 1024.0f))
                                               : ((posF - 1024.0f) * (1.0f / 1024.0f));
                    break;
                case 3:
                    if (posF >= 1024.0f) winNorm = (posF - 1024.0f) * (1.0f / 1024.0f);
                    break;
                case 4:
                    winNorm = (posF < 1024.0f) ? (posF * (1.0f / 1024.0f)) : 1.0f;
                    break;
                default:
                {
                    const float p10 = (posF >= 1024.0f) ? (posF - 1024.0f) : posF;
                    winNorm = 1.0f - p10 * (1.0f / 1024.0f);
                    break;
                }
            }
            // Align -90 deg (+0.75 mod 1) so standard sin(2*pi*p) wavetables match CZ -cos(2*pi*p) phase
            const float phaseNorm = phase * (1.0f / 2048.0f) + 0.75f;
            float wtSample = (activeWave == 3) ? 0.0f : wtSlot.sampleInterpolated (phaseNorm, wtPos);
            if (winNorm > 0.0f)
                wtSample *= (1.0f - winNorm);
            pdPreview[static_cast<size_t> (i)] = std::clamp (wtSample, -1.0f, 1.0f);
        }
        else
        {
            int win = 0;
            switch (winType)
            {
                case 0: break;
                case 1: win = pos; break;
                case 2:
                    win = (pos & 0x3ff) * 2;
                    if (pos < 0x400) win ^= 0x7fe;
                    break;
                case 3:
                    if (pos >= 0x400) win = (pos & 0x3ff) * 2;
                    break;
                case 4:
                    win = (pos < 0x400) ? pos * 2 : 0x7ff;
                    break;
                default:
                    win = (0x3ff ^ (pos & 0x3ff)) * 2;
                    break;
            }

            const int phIdx = static_cast<int> (phase) & 0x7ff;
            const float cosVal = (1.0f - std::cos (juce::MathConstants<float>::twoPi * static_cast<float> (phIdx) / 2047.0f)) * 0.5f;
            const float windowed = (win != 0) ? cosVal * (static_cast<float> (2048 - win) / 2048.0f) : cosVal;
            pdPreview[static_cast<size_t> (i)] = windowed * 2.0f - 1.0f;
        }
    }
}

void CZ1AudioProcessorEditor::WaveformMonitorComponent::resized()
{
    lineToggleBtn.setBounds (getWidth() - 102, 4, 46, 16);
    modeToggleBtn.setBounds (getWidth() - 52,  4, 44, 16);

    // Bottom Wavetable Control Bar (y = 95..145)
    srcSineBtn.setBounds (13,  99, 72, 19);
    srcWtBtn.setBounds   (88,  99, 78, 19);
    loadWavBtn.setBounds (170, 99, 74, 19);
    wtPosSlider.setBounds (254, 100, 38, 38);
}

void CZ1AudioProcessorEditor::WaveformMonitorComponent::paint (juce::Graphics& g)
{
    const auto full = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff0c1119));
    g.fillRoundedRectangle (full, 5.0f);
    g.setColour (kColBorder);
    g.drawRoundedRectangle (full.reduced (0.5f), 5.0f, 1.0f);

    g.setColour (kColTextPrimary);
    g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
    g.drawText ("PHASE DISTORTION WAVEFORM MONITOR", 9, 4, getWidth() - 116, 16, juce::Justification::centredLeft);

    const juce::Rectangle<float> scope (8.0f, 23.0f, static_cast<float> (getWidth() - 16), 68.0f);
    g.setColour (juce::Colour (0xff070d14));
    g.fillRoundedRectangle (scope, 3.0f);
    g.setColour (juce::Colour (0xff1a2433));
    g.drawRoundedRectangle (scope, 3.0f, 1.0f);

    // Calibrated Grid
    g.setColour (juce::Colour (0xff132030));
    for (int i = 1; i < 8; ++i)
        g.drawVerticalLine (static_cast<int> (scope.getX() + (scope.getWidth() / 8.0f) * i), scope.getY() + 1.0f, scope.getBottom() - 1.0f);
    for (int j = 1; j < 4; ++j)
        g.drawHorizontalLine (static_cast<int> (scope.getY() + (scope.getHeight() / 4.0f) * j), scope.getX() + 1.0f, scope.getRight() - 1.0f);

    const float midY = scope.getCentreY();
    g.setColour (juce::Colour (0xff1b2f44));
    g.drawHorizontalLine (static_cast<int> (midY), scope.getX() + 1.0f, scope.getRight() - 1.0f);

    // Check if live audio has meaningful signal
    bool useLive = false;
    float liveMean = 0.0f;
    float livePeak = 0.0f;
    if (liveMode)
    {
        for (float s : liveSamples)
            liveMean += s;
        liveMean /= static_cast<float> (liveSamples.size());

        for (float s : liveSamples)
            livePeak = std::max (livePeak, std::abs (s - liveMean));
        useLive = (livePeak > 0.002f);
    }

    const int effIdx = mirrorsLine1 ? 0 : activeLineIdx;
    const bool isWtActive = (lineSources[static_cast<size_t> (effIdx)] == CZ1Engine::OscSource::Wavetable);
    const int effFrames = lineWtFrames[static_cast<size_t> (effIdx)];
    const bool useWtColor = isWtActive && (effFrames > 0);
    const juce::Colour traceCol = useWtColor ? juce::Colour (0xffe879f9) : kColCyan;

    const float ampY = scope.getHeight() * 0.44f;
    juce::Path trace;

    if (useLive)
    {
        const int total = static_cast<int> (liveSamples.size());
        const int drawCount = 512;
        int startIdx = 0;
        for (int i = 1; i < total - drawCount; ++i)
        {
            const float prev = liveSamples[static_cast<size_t> (i - 1)] - liveMean;
            const float curr = liveSamples[static_cast<size_t> (i)] - liveMean;
            if (prev <= 0.0f && curr > 0.0f)
            {
                startIdx = i;
                break;
            }
        }

        const float refPeak = std::max ({ livePeak, smoothedLivePeak, 0.03f });
        const float autoGain = std::clamp (0.90f / refPeak, 0.9f, 18.0f);

        for (int i = 0; i < drawCount; ++i)
        {
            const float x = scope.getX() + (static_cast<float> (i) / static_cast<float> (drawCount - 1)) * scope.getWidth();
            const float centered = liveSamples[static_cast<size_t> (startIdx + i)] - liveMean;
            const float v = std::clamp (centered * autoGain, -1.0f, 1.0f);
            const float y = midY - v * ampY;
            if (i == 0) trace.startNewSubPath (x, y);
            else        trace.lineTo (x, y);
        }
    }
    else
    {
        const int drawCount = static_cast<int> (pdPreview.size());
        for (int i = 0; i < drawCount; ++i)
        {
            const float x = scope.getX() + (static_cast<float> (i) / static_cast<float> (drawCount - 1)) * scope.getWidth();
            const float v = std::clamp (pdPreview[static_cast<size_t> (i)] * 0.92f, -1.0f, 1.0f);
            const float y = midY - v * ampY;
            if (i == 0) trace.startNewSubPath (x, y);
            else        trace.lineTo (x, y);
        }
    }

    // Subtle vertical fill under trace
    juce::Path fillPath = trace;
    fillPath.lineTo (scope.getRight(), midY);
    fillPath.lineTo (scope.getX(), midY);
    fillPath.closeSubPath();
    g.setColour (traceCol.withAlpha (0.14f));
    g.fillPath (fillPath);

    // Phosphor glow + core trace
    g.setColour (traceCol.withAlpha (0.28f));
    g.strokePath (trace, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (traceCol);
    g.strokePath (trace, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Bottom Recessed Wavetable Source & Position Bar (y = 95..145)
    const juce::Rectangle<float> wtBar (8.0f, 95.0f, static_cast<float> (getWidth() - 16), 50.0f);
    g.setColour (juce::Colour (0xff0a0f17));
    g.fillRoundedRectangle (wtBar, 3.0f);
    g.setColour (juce::Colour (0xff1d2738));
    g.drawRoundedRectangle (wtBar, 3.0f, 1.0f);

    // Vertical divider before POS knob
    g.setColour (juce::Colour (0xff1c2536));
    g.drawVerticalLine (249, wtBar.getY() + 5.0f, wtBar.getBottom() - 5.0f);

    // File name + frame count + dual-line source status readout (y = 122..140)
    const juce::Rectangle<float> infoSlot (13.0f, 122.0f, 231.0f, 18.0f);
    g.setColour (juce::Colour (0xff060a10));
    g.fillRoundedRectangle (infoSlot, 2.5f);
    g.setColour (juce::Colour (0xff1a2333));
    g.drawRoundedRectangle (infoSlot, 2.5f, 0.8f);

    juce::String wtText;
    if (mirrorsLine1)
        wtText = "1+1' MIRRORS LINE 1";
    else if (effFrames > 0)
        wtText = activeWtName.substring (0, 16) + " (" + juce::String (effFrames) + "F)";
    else
        wtText = "NO WAV LOADED";

    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 8.5f, juce::Font::bold));
    g.setColour (effFrames > 0 ? juce::Colour (0xfff0abfc) : kColTextDim);
    g.drawText (wtText, 17, 122, 148, 18, juce::Justification::centredLeft, true);

    const juce::String l1Tag = (lineSources[0] == CZ1Engine::OscSource::Wavetable) ? "L1:WT" : "L1:SN";
    const juce::String l2Tag = (currentLineMode == 2)
                                   ? "L2=L1"
                                   : ((lineSources[1] == CZ1Engine::OscSource::Wavetable) ? "L2:WT" : "L2:SN");
    g.setColour (kColCyan.withAlpha (0.85f));
    g.drawText (l1Tag + " " + l2Tag, 165, 122, 75, 18, juce::Justification::centredRight);

    // Position knob readout on right side (x = 294..349)
    g.setFont (juce::FontOptions (8.0f, juce::Font::bold));
    g.setColour (kColTextMuted);
    g.drawText ("WT POS", 294, 99, 54, 12, juce::Justification::centredLeft);

    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 10.0f, juce::Font::bold));
    g.setColour (isWtActive ? juce::Colour (0xffe879f9) : kColTextDim);
    g.drawText (juce::String (activeWtPosition, 2), 294, 111, 54, 14, juce::Justification::centredLeft);

    juce::String frameStr = "---";
    if (effFrames > 0)
    {
        const int curFrame = std::clamp (static_cast<int> (std::round (activeWtPosition * static_cast<float> (effFrames - 1))) + 1, 1, effFrames);
        frameStr = "F" + juce::String (curFrame) + "/" + juce::String (effFrames);
    }
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 8.0f, juce::Font::plain));
    g.setColour (kColTextMuted);
    g.drawText (frameStr, 294, 126, 54, 12, juce::Justification::centredLeft);
}

// ==============================================================================
// CZ1AudioProcessorEditor - Constructor & Destructor
// ==============================================================================

CZ1AudioProcessorEditor::CZ1AudioProcessorEditor (CZ1AudioProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      contentComponent (*this),
      keyboardComponent (p.getKeyboardState(), juce::MidiKeyboardComponent::horizontalKeyboard),
      waveformMonitor (p)
{
    setLookAndFeel (&customLookAndFeel);
    setWantsKeyboardFocus (true);
    addAndMakeVisible (contentComponent);

    // ---- Top Header Controls ----
    presetLabel.setText ("PRESET TONE", juce::dontSendNotification);
    presetLabel.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    presetLabel.setColour (juce::Label::textColourId, kColCyan);
    contentComponent.addAndMakeVisible (presetLabel);

    presetSelector.onChange = [this]()
    {
        const int selected = presetSelector.getSelectedItemIndex();
        if (selected >= 0)
        {
            audioProcessor.setCurrentProgram (selected);
            juce::AudioProcessor::ChangeDetails details;
            details.programChanged = true;
            audioProcessor.updateHostDisplay (details);
            currentScreen = LcdScreen::Default;
            updateLcdInlineControls();
            syncKeyboardFocusForScreen();
            syncControlsFromEngine();
            repaint();
        }
    };
    presetSelector.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0c1119));
    presetSelector.setColour (juce::ComboBox::textColourId, kColTextPrimary);
    presetSelector.setColour (juce::ComboBox::outlineColourId, kColCyan.withAlpha (0.7f));
    presetSelector.setWantsKeyboardFocus (false);
    contentComponent.addAndMakeVisible (presetSelector);

    loadSyxButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0d2d37));
    loadSyxButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffa5f3fc));
    loadSyxButton.setWantsKeyboardFocus (false);
    loadSyxButton.onClick = [this]()
    {
        fileChooser = std::make_unique<juce::FileChooser> (
            "Select Casio CZ SysEx File (.syx, .bin)",
            CZ1AudioProcessor::getDefaultPresetDirectory(),
            "*.syx;*.bin;*.SYX;*.BIN");

        const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
        fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (file.existsAsFile() && audioProcessor.loadSyxFile (file))
            {
                refreshPresetList();
                currentScreen = LcdScreen::Default;
                updateLcdInlineControls();
                syncKeyboardFocusForScreen();
                syncControlsFromEngine();
                showFlash ("SYSEX LOADED", juce::String (audioProcessor.getEngine().getPresetCount()) + " TONES READY");
            }
        });
    };
    contentComponent.addAndMakeVisible (loadSyxButton);

    saveSyxButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0c3329));
    saveSyxButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffa7f3d0));
    saveSyxButton.setWantsKeyboardFocus (false);
    saveSyxButton.onClick = [this]()
    {
        auto dir = CZ1AudioProcessor::getDefaultPresetDirectory();
        juce::File defaultFile = dir.getChildFile ("CZ1_Bank.syx");
        for (int n = 1; n < 1000 && defaultFile.exists(); ++n)
            defaultFile = dir.getChildFile ("CZ1_Bank_" + juce::String (n).paddedLeft ('0', 2) + ".syx");

        fileChooser = std::make_unique<juce::FileChooser> (
            "Save Casio CZ SysEx Bank as New File (.syx)",
            defaultFile,
            "*.syx;*.SYX");

        const auto flags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles;
        fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (file == juce::File())
                return;

            if (!file.hasFileExtension (".syx") && !file.hasFileExtension (".SYX") && !file.hasFileExtension (".bin"))
                file = file.withFileExtension (".syx");

            // Strictly prohibit overwriting any existing file
            if (file.exists())
            {
                showFlash ("SAVE ERROR", "FILE EXISTS!", 45);
                juce::AlertWindow::showMessageBoxAsync (
                    juce::MessageBoxIconType::WarningIcon,
                    "Save .SYX",
                    "Cannot overwrite an existing file. Please specify a new file name.");
                return;
            }

            if (audioProcessor.saveSyxBankToFile (file))
                showFlash ("BANK SAVED!", file.getFileName().toUpperCase().substring (0, 16), 40);
            else
                showFlash ("SAVE ERROR", "WRITE FAILED!", 40);
        });
    };
    contentComponent.addAndMakeVisible (saveSyxButton);

    loadPresetButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff15253d));
    loadPresetButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffbae6fd));
    loadPresetButton.setTooltip ("Load Preset (.xml)");
    loadPresetButton.setWantsKeyboardFocus (false);
    loadPresetButton.onClick = [this]()
    {
        fileChooser = std::make_unique<juce::FileChooser> (
            "Load CZ-2027 Preset (.xml)",
            CZ1AudioProcessor::getDefaultPresetDirectory(),
            "*.xml;*.XML");

        const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
        fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (!file.existsAsFile())
                return;

            if (audioProcessor.loadPresetXmlFromFile (file))
            {
                refreshPresetList();
                currentScreen = LcdScreen::Default;
                updateLcdInlineControls();
                syncKeyboardFocusForScreen();
                syncControlsFromEngine();
                repaint();
                showFlash ("PRESET LOADED", file.getFileNameWithoutExtension().toUpperCase().substring (0, 16), 40);
            }
            else
            {
                showFlash ("LOAD ERROR", "INVALID XML FILE", 40);
            }
        });
    };
    contentComponent.addAndMakeVisible (loadPresetButton);

    savePresetButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b210f));
    savePresetButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xfffde68a));
    savePresetButton.setTooltip ("Save Preset (.xml)");
    savePresetButton.setWantsKeyboardFocus (false);
    savePresetButton.onClick = [this]()
    {
        auto dir = CZ1AudioProcessor::getDefaultPresetDirectory();
        juce::String baseName;
        {
            const juce::ScopedLock sl (audioProcessor.getEngineLock());
            baseName = juce::File::createLegalFileName (
                juce::String (audioProcessor.getEngine().getCurrentPresetDef().name).trim());
        }
        baseName = baseName.trimCharactersAtStart (".").trim();
        if (baseName.isEmpty())
            baseName = "CZ-2027_Preset";

        juce::File defaultFile = dir.getChildFile (baseName + ".xml");

        fileChooser = std::make_unique<juce::FileChooser> (
            "Save CZ-2027 Preset (.xml)",
            defaultFile,
            "*.xml;*.XML");

        const auto flags = juce::FileBrowserComponent::saveMode
                         | juce::FileBrowserComponent::canSelectFiles
                         | juce::FileBrowserComponent::warnAboutOverwriting;
        fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (file == juce::File())
                return;

            if (!file.hasFileExtension (".xml") && !file.hasFileExtension (".XML"))
                file = file.withFileExtension (".xml");

            if (audioProcessor.savePresetXmlToFile (file))
                showFlash ("PRESET SAVED!", file.getFileNameWithoutExtension().toUpperCase().substring (0, 16), 40);
            else
                showFlash ("SAVE ERROR", "WRITE FAILED!", 40);
        });
    };
    contentComponent.addAndMakeVisible (savePresetButton);

    initBankButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1a202c));
    initBankButton.setColour (juce::TextButton::textColourOffId, kColTextPrimary);
    initBankButton.setWantsKeyboardFocus (false);
    initBankButton.onClick = [this]()
    {
        audioProcessor.resetInitBank();
        refreshPresetList();
        currentScreen = LcdScreen::Default;
        updateLcdInlineControls();
        syncKeyboardFocusForScreen();
        syncControlsFromEngine();
        showFlash ("INIT BANK", "64 INIT TONES");
    };
    contentComponent.addAndMakeVisible (initBankButton);

    volumeLabel.setText ("VOLUME", juce::dontSendNotification);
    volumeLabel.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    volumeLabel.setColour (juce::Label::textColourId, kColTextPrimary);
    contentComponent.addAndMakeVisible (volumeLabel);

    volumeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    volumeSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    volumeSlider.setDoubleClickReturnValue (true, 0.85);
    volumeSlider.setColour (juce::Slider::thumbColourId, kColCyan);
    volumeSlider.setWantsKeyboardFocus (false);
    volumeSlider.onValueChange = [this]() { contentComponent.repaint (1036, 26, 232, 36); };
    contentComponent.addAndMakeVisible (volumeSlider);
    volumeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        p.getVTS(), "volume", volumeSlider);

    // ---- Column 1: EFFECT Section ----
    auto setupEffectBtn = [this] (juce::TextButton& b, LcdScreen target)
    {
        styleHardwareButton (b, false);
        b.onClick = [this, target]()
        {
            if (currentScreen == target)
            {
                if (target == LcdScreen::EffectMwAt)
                {
                    mwPage = (mwPage + 1) % 3;
                    cursorField = 0;
                }
                else if (target == LcdScreen::EffectUnison)
                {
                    unisonPage = (unisonPage + 1) % 5;
                    cursorField = 0;
                }
                else
                {
                    currentScreen = LcdScreen::Default;
                }
            }
            else
            {
                currentScreen = target;
                cursorField = 0;
                if (target == LcdScreen::EffectMwAt) mwPage = 0;
                if (target == LcdScreen::EffectUnison) unisonPage = 0;
            }
            updateLcdInlineControls();
            syncKeyboardFocusForScreen();
            repaint();
        };
        contentComponent.addAndMakeVisible (b);
    };

    setupEffectBtn (effectPortamentoBtn, LcdScreen::EffectPortamento);
    setupEffectBtn (effectGlideBtn,      LcdScreen::EffectGlide);
    setupEffectBtn (effectBendRangeBtn,  LcdScreen::EffectBendRange);
    setupEffectBtn (effectMwAtBtn,       LcdScreen::EffectMwAt);
    setupEffectBtn (effectUnisonBtn,     LcdScreen::EffectUnison);

    const auto initEff = audioProcessor.getEngine().getEffectSettings();
    lastObservedEffect = initEff;

    auto setupToggle = [this] (juce::ToggleButton& tb, bool initialOn, std::function<void()> fn)
    {
        tb.setWantsKeyboardFocus (false);
        tb.setToggleState (initialOn, juce::dontSendNotification);
        tb.onClick = std::move (fn);
        contentComponent.addAndMakeVisible (tb);
    };

    setupToggle (soloToggle, initEff.soloOn, [this]()
    {
        const bool nextSolo = soloToggle.getToggleState();
        int curMode = 0;
        {
            const juce::ScopedLock sl (audioProcessor.getEngineLock());
            auto& eng = audioProcessor.getEngine();
            eng.setSoloOn (nextSolo);
            curMode = std::clamp (eng.getEffectSettings().soloTriggerMode, 0, 2);
        }
        static const char* kSoloShortTags[3] = { "CONT", "LEGA", "RETR" };
        soloModeBtn.setButtonText (kSoloShortTags[curMode]);
        soloModeBtn.setVisible (nextSolo);
        if (nextSolo)
        {
            currentScreen = LcdScreen::EffectSolo;
            cursorField = 0;
        }
        else if (currentScreen == LcdScreen::EffectSolo)
        {
            currentScreen = LcdScreen::Default;
            cursorField = 0;
        }
        updateLcdInlineControls();
        syncKeyboardFocusForScreen();
        repaint();
    });

    {
        static const char* kSoloShortTags[3] = { "CONT", "LEGA", "RETR" };
        styleHardwareButton (soloModeBtn, false);
        soloModeBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff10202a));
        soloModeBtn.setColour (juce::TextButton::textColourOffId, kColCyanBright);
        soloModeBtn.setButtonText (kSoloShortTags[std::clamp (initEff.soloTriggerMode, 0, 2)]);
        soloModeBtn.setVisible (initEff.soloOn);
        soloModeBtn.onClick = [this]()
        {
            currentScreen = (currentScreen == LcdScreen::EffectSolo)
                ? LcdScreen::Default
                : LcdScreen::EffectSolo;
            cursorField = 0;
            updateLcdInlineControls();
            syncKeyboardFocusForScreen();
            repaint();
        };
        contentComponent.addAndMakeVisible (soloModeBtn);
        soloModeBtn.setVisible (initEff.soloOn);
    }

    setupToggle (modulationToggle, initEff.modulationOn, [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().setModulationOn (modulationToggle.getToggleState());
        repaint();
    });

    setupToggle (portamentoToggle, initEff.portamentoOn, [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        auto& eng = audioProcessor.getEngine();
        eng.setPortamentoOn (portamentoToggle.getToggleState());
        const auto eff = eng.getEffectSettings();
        portamentoToggle.setToggleState (eff.portamentoOn, juce::dontSendNotification);
        glideToggle.setToggleState (eff.glideOn, juce::dontSendNotification);
        repaint();
    });

    setupToggle (glideToggle, initEff.glideOn, [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        auto& eng = audioProcessor.getEngine();
        eng.setGlideOn (glideToggle.getToggleState());
        const auto eff = eng.getEffectSettings();
        portamentoToggle.setToggleState (eff.portamentoOn, juce::dontSendNotification);
        glideToggle.setToggleState (eff.glideOn, juce::dontSendNotification);
        repaint();
    });

    chorusButton.setWantsKeyboardFocus (false);
    contentComponent.addAndMakeVisible (chorusButton);
    chorusAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        p.getVTS(), "chorus", chorusButton);

    chorusDepthLabel.setText ("CHORUS DEPTH", juce::dontSendNotification);
    chorusDepthLabel.setFont (juce::FontOptions (9.0f, juce::Font::bold));
    chorusDepthLabel.setColour (juce::Label::textColourId, kColTextMuted);
    contentComponent.addAndMakeVisible (chorusDepthLabel);

    chorusDepthSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    chorusDepthSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    chorusDepthSlider.setDoubleClickReturnValue (true, 0.40);
    chorusDepthSlider.setColour (juce::Slider::thumbColourId, kColCyan);
    chorusDepthSlider.setWantsKeyboardFocus (false);
    chorusDepthSlider.onValueChange = [this]() { contentComponent.repaint (28, 502, 162, 32); };
    contentComponent.addAndMakeVisible (chorusDepthSlider);
    chorusDepthAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        p.getVTS(), "chorusDepth", chorusDepthSlider);

    // ---- Column 2: LCD Inline Controls + Envelope Editor + Waveform Monitor ----
    auto setupLcdMiniBtn = [this] (juce::TextButton& b, std::function<void()> fn)
    {
        b.setWantsKeyboardFocus (false);
        b.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff062832));
        b.setColour (juce::TextButton::textColourOffId, kColCyanBright);
        b.onClick = std::move (fn);
        contentComponent.addChildComponent (b);
    };

    setupLcdMiniBtn (lcdDecBtn,  [this]() { applyEffectAdjust (-1); });
    setupLcdMiniBtn (lcdIncBtn,  [this]() { applyEffectAdjust (+1); });
    lcdDecBtn.setRepeatSpeed (320, 65);
    lcdIncBtn.setRepeatSpeed (320, 65);
    setupLcdMiniBtn (lcdNextBtn, [this]() { cycleEffectField(); });
    setupLcdMiniBtn (lcdHomeBtn, [this]()
    {
        currentScreen = LcdScreen::Default;
        updateLcdInlineControls();
        syncKeyboardFocusForScreen();
        repaint();
    });

    envelopeEditor.onTargetChanged = [this] (EnvTarget target)
    {
        selectEnvTarget (target);
    };
    envelopeEditor.onEnvelopeChanged = [this] (const EnvelopeDef& nextEnv)
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        const auto target = envelopeEditor.getTarget();
        const int lineIdx = (target == EnvTarget::Dco2 || target == EnvTarget::Dcw2 || target == EnvTarget::Dca2) ? 1 : 0;
        auto& line = audioProcessor.getEngine().getCurrentPresetMutable().lines[lineIdx];
        if (target == EnvTarget::Dco1 || target == EnvTarget::Dco2)      line.dco = nextEnv;
        else if (target == EnvTarget::Dcw1 || target == EnvTarget::Dcw2) line.dcw = nextEnv;
        else                                                             line.dca = nextEnv;
        audioProcessor.notifyLiveEdit();
    };
    envelopeEditor.onInlineEditStateChanged = [this] (bool editing)
    {
        if (editing)
            keyboardComponent.setWantsKeyboardFocus (false);
        else
            syncKeyboardFocusForScreen();
    };
    contentComponent.addAndMakeVisible (envelopeEditor);
    waveformMonitor.onLineSelectRequested = [this] (int lineIdx) { setEditingLine (lineIdx, true); };
    waveformMonitor.onStatusFlash = [this] (const juce::String& l1, const juce::String& l2) { showFlash (l1, l2); };
    contentComponent.addAndMakeVisible (waveformMonitor);

    // ---- Column 3: PARAMETER Section - Top Switch Bar ----
    for (int i = 0; i < 2; ++i)
    {
        auto& btn = lineFocusBtns[static_cast<size_t> (i)];
        btn.setButtonText ("LINE " + juce::String (i + 1));
        btn.setWantsKeyboardFocus (false);
        btn.onClick = [this, i]() { setEditingLine (i, true); };
        contentComponent.addAndMakeVisible (btn);
    }

    styleHardwareButton (nameBtn);
    nameBtn.onClick = [this]()
    {
        currentScreen = (currentScreen == LcdScreen::Name) ? LcdScreen::Default : LcdScreen::Name;
        cursorField = 0;
        updateLcdInlineControls();
        syncKeyboardFocusForScreen();
        repaint();
    };
    contentComponent.addAndMakeVisible (nameBtn);

    styleHardwareButton (lineSelectBtn);
    lineSelectBtn.onClick = [this]() { onLineSelectClicked(); };
    contentComponent.addAndMakeVisible (lineSelectBtn);

    styleHardwareButton (ringBtn);
    ringBtn.onClick = [this]() { onRingClicked(); };
    contentComponent.addAndMakeVisible (ringBtn);

    styleHardwareButton (noiseBtn);
    noiseBtn.onClick = [this]() { onNoiseClicked(); };
    contentComponent.addAndMakeVisible (noiseBtn);

    static const char* const kOctLabels[3] = { "-1", "0", "+1" };
    for (int i = 0; i < 3; ++i)
    {
        auto& btn = octaveBtns[static_cast<size_t> (i)];
        btn.setButtonText (kOctLabels[i]);
        styleHardwareButton (btn);
        btn.onClick = [this, oct = i - 1]()
        {
            const juce::ScopedLock sl (audioProcessor.getEngineLock());
            audioProcessor.getEngine().getCurrentPresetMutable().octave = static_cast<int8_t> (oct);
            audioProcessor.notifyLiveEdit();
            syncControlsFromEngine();
            repaint();
        };
        contentComponent.addAndMakeVisible (btn);
    }

    styleHardwareButton (paramCopyBtn);
    paramCopyBtn.onClick = [this]() { onParamCopyClicked(); };
    contentComponent.addAndMakeVisible (paramCopyBtn);

    styleHardwareButton (initToneBtn);
    initToneBtn.onClick = [this]() { onInitToneClicked(); };
    contentComponent.addAndMakeVisible (initToneBtn);

    // ---- Column 3 Left: DCO / DCW / DCA Authentic Line Controls ----
    auto setupEnvJumpBtn = [this] (juce::TextButton& b, int kind) // 0=DCO, 1=DCW, 2=DCA
    {
        b.setWantsKeyboardFocus (false);
        b.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff121a26));
        b.setColour (juce::TextButton::textColourOffId, kColCyanBright);
        b.onClick = [this, kind]()
        {
            const EnvTarget t = (activeLine == 0)
                ? (kind == 0 ? EnvTarget::Dco1 : (kind == 1 ? EnvTarget::Dcw1 : EnvTarget::Dca1))
                : (kind == 0 ? EnvTarget::Dco2 : (kind == 1 ? EnvTarget::Dcw2 : EnvTarget::Dca2));
            selectEnvTarget (t);
        };
        contentComponent.addAndMakeVisible (b);
    };

    setupEnvJumpBtn (dcoEnvJumpBtn, 0);
    setupEnvJumpBtn (dcwEnvJumpBtn, 1);
    setupEnvJumpBtn (dcaEnvJumpBtn, 2);

    wave1Selector.onWaveSelected = [this] (int panelWave)
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        auto& preset = audioProcessor.getEngine().getCurrentPresetMutable();
        auto& line = preset.lines[activeLine];
        const bool ring  = (activeLine == 0) && (((preset.lines[0].rawWord >> 5) & 1) != 0);
        const bool noise = (activeLine == 0) && (((preset.lines[0].rawWord >> 3) & 3) == 3);
        const bool hasW2 = ((line.rawWord >> 9) & 1) != 0;
        int w2 = hasW2 ? chipWaveToPanelWave (line.wave2, line.window) : 0;
        if (panelWave >= 6 && w2 >= 6) w2 = 0; // NEC uPD933 hardware constraint
        updateLineRawWord (line, panelWave, w2, ring, noise);
        audioProcessor.notifyLiveEdit();
        syncControlsFromEngine();
        repaint();
    };
    contentComponent.addAndMakeVisible (wave1Selector);

    wave2Selector.onWaveSelected = [this] (int panelWave)
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        auto& preset = audioProcessor.getEngine().getCurrentPresetMutable();
        auto& line = preset.lines[activeLine];
        const bool ring  = (activeLine == 0) && (((preset.lines[0].rawWord >> 5) & 1) != 0);
        const bool noise = (activeLine == 0) && (((preset.lines[0].rawWord >> 3) & 3) == 3);
        const int w1 = chipWaveToPanelWave (line.wave1, line.window);
        const int safeW2 = (w1 >= 6 && panelWave >= 6) ? 0 : panelWave;
        updateLineRawWord (line, w1, safeW2, ring, noise);
        audioProcessor.notifyLiveEdit();
        syncControlsFromEngine();
        repaint();
    };
    contentComponent.addAndMakeVisible (wave2Selector);

    configureRotaryKnob (dcoVelKnob, 0.0, 15.0, 1.0, 0.0);
    dcoVelKnob.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentPresetMutable().lines[activeLine].dcoVelocity =
            static_cast<uint8_t> (std::clamp (static_cast<int> (std::round (dcoVelKnob.getValue())), 0, 15));
        audioProcessor.notifyLiveEdit();
        repaint();
    };

    configureRotaryKnob (dcwKfKnob, 0.0, 9.0, 1.0, 0.0);
    dcwKfKnob.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentPresetMutable().lines[activeLine].dcwKeyFollow =
            static_cast<uint8_t> (std::clamp (static_cast<int> (std::round (dcwKfKnob.getValue())), 0, 9));
        audioProcessor.notifyLiveEdit();
        repaint();
    };

    configureRotaryKnob (dcwVelKnob, 0.0, 15.0, 1.0, 0.0);
    dcwVelKnob.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentPresetMutable().lines[activeLine].dcwVelocity =
            static_cast<uint8_t> (std::clamp (static_cast<int> (std::round (dcwVelKnob.getValue())), 0, 15));
        audioProcessor.notifyLiveEdit();
        repaint();
    };

    configureRotaryKnob (dcaLevelKnob, 1.0, 15.0, 1.0, 15.0);
    dcaLevelKnob.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentPresetMutable().lines[activeLine].lineLevel =
            static_cast<uint8_t> (std::clamp (static_cast<int> (std::round (dcaLevelKnob.getValue())), 1, 15));
        audioProcessor.notifyLiveEdit();
        repaint();
    };

    configureRotaryKnob (dcaVelKnob, 0.0, 15.0, 1.0, 0.0);
    dcaVelKnob.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentPresetMutable().lines[activeLine].dcaVelocity =
            static_cast<uint8_t> (std::clamp (static_cast<int> (std::round (dcaVelKnob.getValue())), 0, 15));
        audioProcessor.notifyLiveEdit();
        repaint();
    };

    configureRotaryKnob (dcaKfKnob, 0.0, 9.0, 1.0, 0.0);
    dcaKfKnob.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentPresetMutable().lines[activeLine].dcaKeyFollow =
            static_cast<uint8_t> (std::clamp (static_cast<int> (std::round (dcaKfKnob.getValue())), 0, 9));
        audioProcessor.notifyLiveEdit();
        repaint();
    };

    // ---- Column 3 Right: DETUNE / VIBRATO / DCW DEPTH OFFSET ----
    styleHardwareButton (detunePlusBtn);
    detunePlusBtn.onClick = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentDetuneMutable().sign = 1;
        audioProcessor.notifyLiveEdit();
        syncControlsFromEngine();
        repaint();
    };
    contentComponent.addAndMakeVisible (detunePlusBtn);

    styleHardwareButton (detuneMinusBtn);
    detuneMinusBtn.onClick = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentDetuneMutable().sign = -1;
        audioProcessor.notifyLiveEdit();
        syncControlsFromEngine();
        repaint();
    };
    contentComponent.addAndMakeVisible (detuneMinusBtn);

    configureRotaryKnob (detuneOctKnob, 0.0, 3.0, 1.0, 0.0);
    detuneOctKnob.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentDetuneMutable().oct =
            std::clamp (static_cast<int> (std::round (detuneOctKnob.getValue())), 0, 3);
        audioProcessor.notifyLiveEdit();
        repaint();
    };

    configureRotaryKnob (detuneNoteKnob, 0.0, 11.0, 1.0, 0.0);
    detuneNoteKnob.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentDetuneMutable().note =
            std::clamp (static_cast<int> (std::round (detuneNoteKnob.getValue())), 0, 11);
        audioProcessor.notifyLiveEdit();
        repaint();
    };

    configureRotaryKnob (detuneFineKnob, 0.0, 60.0, 1.0, 0.0);
    detuneFineKnob.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentDetuneMutable().fine =
            std::clamp (static_cast<int> (std::round (detuneFineKnob.getValue())), 0, 60);
        audioProcessor.notifyLiveEdit();
        repaint();
    };

    vibratoWaveSelector.onWaveSelected = [this] (int wave1to4)
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentVibratoMutable().wave = std::clamp (wave1to4, 1, 4);
        audioProcessor.notifyLiveEdit();
        syncControlsFromEngine();
        repaint();
    };
    contentComponent.addAndMakeVisible (vibratoWaveSelector);

    configureRotaryKnob (vibDelayKnob, 0.0, 99.0, 1.0, 0.0);
    vibDelayKnob.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentVibratoMutable().delay =
            std::clamp (static_cast<int> (std::round (vibDelayKnob.getValue())), 0, 99);
        audioProcessor.notifyLiveEdit();
        repaint();
    };

    configureRotaryKnob (vibRateKnob, 0.0, 99.0, 1.0, 50.0);
    vibRateKnob.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentVibratoMutable().rate =
            std::clamp (static_cast<int> (std::round (vibRateKnob.getValue())), 0, 99);
        audioProcessor.notifyLiveEdit();
        repaint();
    };

    configureRotaryKnob (vibDepthKnob, 0.0, 99.0, 1.0, 0.0);
    vibDepthKnob.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().getCurrentVibratoMutable().depth =
            std::clamp (static_cast<int> (std::round (vibDepthKnob.getValue())), 0, 99);
        audioProcessor.notifyLiveEdit();
        repaint();
    };

    dcwOffsetZeroBtn.setWantsKeyboardFocus (false);
    dcwOffsetZeroBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff121a26));
    dcwOffsetZeroBtn.setColour (juce::TextButton::textColourOffId, kColTextMuted);
    dcwOffsetZeroBtn.onClick = [this]()
    {
        if (auto* p1 = audioProcessor.getVTS().getParameter ("dcw1DepthOffset"))
            p1->setValueNotifyingHost (p1->convertTo0to1 (0.0f));
        if (auto* p2 = audioProcessor.getVTS().getParameter ("dcw2DepthOffset"))
            p2->setValueNotifyingHost (p2->convertTo0to1 (0.0f));
        repaint();
    };
    contentComponent.addAndMakeVisible (dcwOffsetZeroBtn);

    auto initDcwOffsetSlider = [this] (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setDoubleClickReturnValue (true, 0.0);
        s.setColour (juce::Slider::thumbColourId, kColCyan);
        s.setWantsKeyboardFocus (false);
        s.onValueChange = [this]() { repaint(); };
        contentComponent.addAndMakeVisible (s);
    };

    initDcwOffsetSlider (dcw1OffsetSlider);
    initDcwOffsetSlider (dcw2OffsetSlider);
    dcw1OffsetAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        p.getVTS(), "dcw1DepthOffset", dcw1OffsetSlider);
    dcw2OffsetAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        p.getVTS(), "dcw2DepthOffset", dcw2OffsetSlider);

    // ---- Performance Bar (Pitch Bend / Mod Wheel / After Touch) ----
    pitchBendSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    pitchBendSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    pitchBendSlider.setRange (-1.0, 1.0, 0.01);
    pitchBendSlider.setValue (initEff.pitchBend, juce::dontSendNotification);
    pitchBendSlider.setColour (juce::Slider::thumbColourId, kColCyan);
    pitchBendSlider.setWantsKeyboardFocus (false);
    pitchBendSlider.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().setPitchBend (static_cast<float> (pitchBendSlider.getValue()));
        contentComponent.repaint (16, 580, kBaseWidth - 32, 38);
    };
    pitchBendSlider.onMouseRelease = [this]()
    {
        pitchBendSlider.setValue (0.0, juce::sendNotificationSync);
    };
    contentComponent.addAndMakeVisible (pitchBendSlider);

    modWheelSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    modWheelSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    modWheelSlider.setRange (0.0, 1.0, 0.01);
    modWheelSlider.setValue (initEff.modWheel, juce::dontSendNotification);
    modWheelSlider.setColour (juce::Slider::thumbColourId, kColAmber);
    modWheelSlider.setWantsKeyboardFocus (false);
    modWheelSlider.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().setModWheel (static_cast<float> (modWheelSlider.getValue()));
        contentComponent.repaint (16, 580, kBaseWidth - 32, 38);
    };
    contentComponent.addAndMakeVisible (modWheelSlider);

    afterTouchSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    afterTouchSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    afterTouchSlider.setRange (0.0, 1.0, 0.01);
    afterTouchSlider.setValue (initEff.afterTouch, juce::dontSendNotification);
    afterTouchSlider.setColour (juce::Slider::thumbColourId, kColEmerald);
    afterTouchSlider.setWantsKeyboardFocus (false);
    afterTouchSlider.onValueChange = [this]()
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        audioProcessor.getEngine().setAfterTouch (static_cast<float> (afterTouchSlider.getValue()));
        contentComponent.repaint (16, 580, kBaseWidth - 32, 38);
    };
    contentComponent.addAndMakeVisible (afterTouchSlider);

    styleHardwareButton (atZeroBtn);
    atZeroBtn.onClick = [this]() { afterTouchSlider.setValue (0.0, juce::sendNotificationSync); };
    contentComponent.addAndMakeVisible (atZeroBtn);

    // ---- 88-Key Piano Keyboard ----
    keyboardComponent.setAvailableRange (21, 108);
    keyboardComponent.setKeyWidth (21.0f);
    keyboardComponent.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, kColCyan.withAlpha (0.72f));
    keyboardComponent.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, kColCyan.withAlpha (0.28f));
    contentComponent.addAndMakeVisible (keyboardComponent);

    // Inline Click-to-Type Value Editor (overlay, zero idle footprint)
    configureInlineTextEditor (inlineValueEditor);
    inlineValueEditor.onReturnKey = [this]() { finishInlineEdit (true); };
    inlineValueEditor.onEscapeKey = [this]() { finishInlineEdit (false); };
    inlineValueEditor.onFocusLost = [this]() { finishInlineEdit (true); };
    contentComponent.addChildComponent (inlineValueEditor);

    // Initial State Sync & Scale Application
    envelopeEditor.setTarget (EnvTarget::Dcw1);
    refreshPresetList();
    syncControlsFromEngine();
    updateLcdInlineControls();
    applyUiScale (audioProcessor.getUiScale(), true);
    startTimerHz (30);
}

CZ1AudioProcessorEditor::~CZ1AudioProcessorEditor()
{
    stopTimer();
    juce::PopupMenu::dismissAllActiveMenus();
    setLookAndFeel (nullptr);
}

// ==============================================================================
// Helpers & State Synchronization
// ==============================================================================

void CZ1AudioProcessorEditor::configureRotaryKnob (juce::Slider& slider, double minVal, double maxVal,
                                                   double stepVal, double defaultVal, bool /*bipolar*/)
{
    slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRange (minVal, maxVal, stepVal);
    slider.setDoubleClickReturnValue (true, defaultVal);
    slider.setMouseDragSensitivity (120);
    slider.setWantsKeyboardFocus (false);
    contentComponent.addAndMakeVisible (slider);
}

void CZ1AudioProcessorEditor::styleHardwareButton (juce::TextButton& btn, bool active)
{
    btn.setWantsKeyboardFocus (false);
    btn.setColour (juce::TextButton::buttonColourId, active ? juce::Colour (0xff1d2b3c) : juce::Colour (0xff171d29));
    btn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff0b3542));
    btn.setColour (juce::TextButton::textColourOffId, kColTextPrimary);
    btn.setColour (juce::TextButton::textColourOnId, kColCyanBright);
}

void CZ1AudioProcessorEditor::showFlash (const juce::String& l1, const juce::String& l2, int ticks)
{
    flashLine1 = pad16 (l1);
    flashLine2 = pad16 (l2);
    flashTicks = ticks;
    repaint();
}

void CZ1AudioProcessorEditor::drawLed (juce::Graphics& g, juce::Rectangle<int> bounds, bool lit, juce::Colour litColour)
{
    if (lit)
    {
        g.setColour (litColour.withAlpha (0.35f));
        g.fillRoundedRectangle (bounds.toFloat().expanded (1.5f), 2.0f);
    }
    g.setColour (lit ? litColour : juce::Colour (0xff2c191d));
    g.fillRoundedRectangle (bounds.toFloat(), 1.2f);
    g.setColour (lit ? litColour.brighter (0.35f) : juce::Colour (0xff43262b));
    g.drawRoundedRectangle (bounds.toFloat(), 1.2f, 0.8f);
}

void CZ1AudioProcessorEditor::syncKeyboardFocusForScreen()
{
    if (inlineEditActive)
    {
        keyboardComponent.setWantsKeyboardFocus (false);
        return;
    }

    if (currentScreen == LcdScreen::Name)
    {
        keyboardComponent.setWantsKeyboardFocus (false);
        if (isShowing())
            grabKeyboardFocus();
    }
    else
    {
        keyboardComponent.setWantsKeyboardFocus (true);
    }
}

bool CZ1AudioProcessorEditor::findInlineTargetAt (juce::Point<int> pos, InlineEditableTarget& outTarget) const
{
    // 0. Header VOLUME & Effect CHORUS DEPTH decimal readouts (0.00..1.00)
    const juce::Rectangle<int> volHit (1214, 32, 48, 24);
    if (volHit.contains (pos))
    {
        outTarget = { const_cast<juce::Slider*> (&volumeSlider), volHit, { 1214, 35, 48, 18 }, InlineValueMode::Decimal };
        return true;
    }

    const juce::Rectangle<int> chorusHit (146, 506, 42, 24);
    if (chorusHit.contains (pos))
    {
        outTarget = { const_cast<juce::Slider*> (&chorusDepthSlider), chorusHit, { 144, 509, 44, 18 }, InlineValueMode::Decimal };
        return true;
    }

    // 1. DCO Pitch Env Velocity inline readout
    const juce::Rectangle<int> dcoVelHit (856, 365, 46, 22);
    if (dcoVelHit.contains (pos))
    {
        outTarget = { const_cast<juce::Slider*> (&dcoVelKnob), dcoVelHit, { 860, 368, 42, 18 }, InlineValueMode::Integer };
        return true;
    }

    // 2. Rotary knobs with bottom numeric readout (DCW, DCA, DETUNE, VIBRATO)
    const juce::Slider* const rotaryKnobs[] = {
        &dcwKfKnob, &dcwVelKnob,
        &dcaLevelKnob, &dcaVelKnob, &dcaKfKnob,
        &detuneOctKnob, &detuneNoteKnob, &detuneFineKnob,
        &vibDelayKnob, &vibRateKnob, &vibDepthKnob
    };

    for (const auto* knob : rotaryKnobs)
    {
        const auto b = knob->getBounds();
        const juce::Rectangle<int> hit (b.getX(), b.getBottom() + 6, b.getWidth(), 16);
        if (hit.contains (pos))
        {
            const juce::Rectangle<int> ed (b.getCentreX() - 22, b.getBottom() + 4, 44, 18);
            outTarget = { const_cast<juce::Slider*> (knob), hit, ed, InlineValueMode::Integer };
            return true;
        }
    }

    // 3. DCW Depth Offset percentage readouts (-100%..+100%)
    const juce::Rectangle<int> dcw1Hit (1196, 497, 46, 22);
    if (dcw1Hit.contains (pos))
    {
        outTarget = { const_cast<juce::Slider*> (&dcw1OffsetSlider), dcw1Hit, { 1192, 499, 48, 18 }, InlineValueMode::Percent };
        return true;
    }

    if (dcw2OffsetSlider.isEnabled())
    {
        const juce::Rectangle<int> dcw2Hit (1196, 525, 46, 22);
        if (dcw2Hit.contains (pos))
        {
            outTarget = { const_cast<juce::Slider*> (&dcw2OffsetSlider), dcw2Hit, { 1192, 527, 48, 18 }, InlineValueMode::Percent };
            return true;
        }
    }

    return false;
}

void CZ1AudioProcessorEditor::beginInlineEdit (const InlineEditableTarget& target)
{
    if (target.slider == nullptr)
        return;

    if (inlineEditActive)
        finishInlineEdit (true);

    activeInlineTarget = target;
    inlineEditActive = true;
    keyboardComponent.setWantsKeyboardFocus (false);

    juce::String initialText;
    if (target.mode == InlineValueMode::Percent)
    {
        initialText = juce::String (static_cast<int> (std::round (target.slider->getValue() * 100.0)));
        inlineValueEditor.setInputRestrictions (5, "0123456789-+%");
    }
    else if (target.mode == InlineValueMode::Decimal)
    {
        initialText = juce::String (target.slider->getValue(), 2);
        inlineValueEditor.setInputRestrictions (5, "0123456789.");
    }
    else
    {
        initialText = juce::String (static_cast<int> (std::round (target.slider->getValue())));
        inlineValueEditor.setInputRestrictions (3, "0123456789");
    }

    inlineValueEditor.setBounds (target.editorBounds);
    inlineValueEditor.setText (initialText, false);
    inlineValueEditor.setVisible (true);
    inlineValueEditor.toFront (true);
    inlineValueEditor.grabKeyboardFocus();
    inlineValueEditor.selectAll();
}

void CZ1AudioProcessorEditor::finishInlineEdit (bool commit)
{
    if (!inlineEditActive)
        return;

    inlineEditActive = false;
    const auto target = activeInlineTarget;
    activeInlineTarget = {};
    const juce::String text = inlineValueEditor.getText();
    inlineValueEditor.setVisible (false);

    if (commit && target.slider != nullptr)
    {
        double parsed = 0.0;
        if (parseNumericInput (text, parsed))
        {
            double nextVal = parsed;
            if (target.mode == InlineValueMode::Percent)
                nextVal = parsed / 100.0;
            else if (target.mode == InlineValueMode::Integer)
                nextVal = std::round (parsed);

            nextVal = std::clamp (nextVal, target.slider->getMinimum(), target.slider->getMaximum());
            target.slider->setValue (nextVal, juce::sendNotificationSync);
        }
    }

    syncKeyboardFocusForScreen();
    repaint();
}

void CZ1AudioProcessorEditor::updateLcdInlineControls()
{
    const bool showAdjust = (currentScreen == LcdScreen::EffectPortamento ||
                             currentScreen == LcdScreen::EffectGlide ||
                             currentScreen == LcdScreen::EffectBendRange ||
                             currentScreen == LcdScreen::EffectMwAt ||
                             currentScreen == LcdScreen::EffectUnison ||
                             currentScreen == LcdScreen::EffectSolo);
    const bool showNext   = (currentScreen == LcdScreen::EffectPortamento ||
                             currentScreen == LcdScreen::EffectGlide ||
                             currentScreen == LcdScreen::EffectMwAt ||
                             currentScreen == LcdScreen::EffectUnison);
    const bool showHome   = (currentScreen != LcdScreen::Default);

    lcdDecBtn.setVisible (showAdjust);
    lcdIncBtn.setVisible (showAdjust);
    lcdNextBtn.setVisible (showNext);
    lcdHomeBtn.setVisible (showHome);

    if (currentScreen == LcdScreen::EffectMwAt)
        lcdNextBtn.setButtonText ("PG " + juce::String (mwPage + 1) + "/3");
    else if (currentScreen == LcdScreen::EffectUnison)
        lcdNextBtn.setButtonText ("PG " + juce::String (unisonPage + 1) + "/5");
    else
        lcdNextBtn.setButtonText ("FIELD");

    lcdHomeBtn.setButtonText (currentScreen == LcdScreen::Name ? "DONE" : "HOME");
}

void CZ1AudioProcessorEditor::setEditingLine (int lineIdx, bool syncEnvTab)
{
    activeLine = std::clamp (lineIdx, 0, 1);
    if (syncEnvTab)
    {
        const auto cur = envelopeEditor.getTarget();
        if (cur == EnvTarget::Dco1 || cur == EnvTarget::Dco2)
            envelopeEditor.setTarget (activeLine == 0 ? EnvTarget::Dco1 : EnvTarget::Dco2);
        else if (cur == EnvTarget::Dcw1 || cur == EnvTarget::Dcw2)
            envelopeEditor.setTarget (activeLine == 0 ? EnvTarget::Dcw1 : EnvTarget::Dcw2);
        else
            envelopeEditor.setTarget (activeLine == 0 ? EnvTarget::Dca1 : EnvTarget::Dca2);
    }
    syncControlsFromEngine();
    repaint();
}

void CZ1AudioProcessorEditor::selectEnvTarget (EnvTarget target)
{
    const int lineIdx = (target == EnvTarget::Dco2 || target == EnvTarget::Dcw2 || target == EnvTarget::Dca2) ? 1 : 0;
    activeLine = lineIdx;
    envelopeEditor.setTarget (target);
    syncControlsFromEngine();
    repaint();
}

void CZ1AudioProcessorEditor::syncControlsFromEngine()
{
    CZ1PresetDef preset;
    CZ1Engine::VibratoParams vib;
    CZ1Engine::DetuneParams det;
    CZ1Engine::EffectSettings eff;
    float dcw1Off = 0.0f;
    float dcw2Off = 0.0f;
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        const auto& eng = audioProcessor.getEngine();
        preset  = eng.getCurrentPresetDef();
        vib     = eng.getCurrentVibrato();
        det     = eng.getCurrentDetune();
        eff     = eng.getEffectSettings();
        dcw1Off = eng.getDcw1DepthOffset();
        dcw2Off = eng.getDcw2DepthOffset();
    }

    soloToggle.setToggleState       (eff.soloOn,       juce::dontSendNotification);
    {
        static const char* kSoloShortTags[3] = { "CONT", "LEGA", "RETR" };
        soloModeBtn.setButtonText (kSoloShortTags[std::clamp (eff.soloTriggerMode, 0, 2)]);
        soloModeBtn.setVisible (eff.soloOn);
    }
    modulationToggle.setToggleState (eff.modulationOn, juce::dontSendNotification);
    portamentoToggle.setToggleState (eff.portamentoOn, juce::dontSendNotification);
    glideToggle.setToggleState      (eff.glideOn,      juce::dontSendNotification);

    // Line focus buttons
    for (int i = 0; i < 2; ++i)
    {
        const bool isAct = (activeLine == i);
        auto& btn = lineFocusBtns[static_cast<size_t> (i)];
        btn.setToggleState (isAct, juce::dontSendNotification);
        btn.setColour (juce::TextButton::buttonColourId, isAct ? juce::Colour (0xff0b3542) : juce::Colour (0xff0e141f));
        btn.setColour (juce::TextButton::textColourOffId, isAct ? kColCyanBright : kColTextMuted);
        btn.setColour (juce::TextButton::textColourOnId, kColCyanBright);
    }

    // Octave buttons (-1, 0, +1)
    for (int i = 0; i < 3; ++i)
    {
        const bool isAct = (preset.octave == (i - 1));
        auto& btn = octaveBtns[static_cast<size_t> (i)];
        btn.setToggleState (isAct, juce::dontSendNotification);
        btn.setColour (juce::TextButton::buttonColourId, isAct ? juce::Colour (0xff0b3542) : juce::Colour (0xff171d29));
        btn.setColour (juce::TextButton::textColourOffId, isAct ? kColCyanBright : kColTextPrimary);
        btn.setColour (juce::TextButton::textColourOnId, kColCyanBright);
    }

    // Active line parameters
    const auto& line = preset.lines[activeLine];
    const int w1 = chipWaveToPanelWave (line.wave1, line.window);
    const bool hasW2 = ((line.rawWord >> 9) & 1) != 0;
    const int w2 = hasW2 ? chipWaveToPanelWave (line.wave2, line.window) : 0;

    wave1Selector.setSelectedWave (w1);
    wave2Selector.setDisableReso (w1 >= 6);
    wave2Selector.setSelectedWave (w2);

    dcoVelKnob.setValue (line.dcoVelocity, juce::dontSendNotification);
    dcwKfKnob.setValue (line.dcwKeyFollow, juce::dontSendNotification);
    dcwVelKnob.setValue (line.dcwVelocity, juce::dontSendNotification);

    const int safeLevel = (line.lineLevel == 0) ? 15 : std::clamp (static_cast<int> (line.lineLevel), 1, 15);
    dcaLevelKnob.setValue (safeLevel, juce::dontSendNotification);
    dcaVelKnob.setValue (line.dcaVelocity, juce::dontSendNotification);
    dcaKfKnob.setValue (line.dcaKeyFollow, juce::dontSendNotification);

    // Detune
    const bool plusActive = (det.sign >= 0);
    detunePlusBtn.setToggleState (plusActive, juce::dontSendNotification);
    detunePlusBtn.setColour (juce::TextButton::buttonColourId, plusActive ? juce::Colour (0xff0b3542) : juce::Colour (0xff121822));
    detuneMinusBtn.setToggleState (!plusActive, juce::dontSendNotification);
    detuneMinusBtn.setColour (juce::TextButton::buttonColourId, !plusActive ? juce::Colour (0xff0b3542) : juce::Colour (0xff121822));

    detuneOctKnob.setValue (det.oct, juce::dontSendNotification);
    detuneNoteKnob.setValue (det.note, juce::dontSendNotification);
    detuneFineKnob.setValue (det.fine, juce::dontSendNotification);

    // Vibrato
    vibratoWaveSelector.setWave (vib.wave);
    vibDelayKnob.setValue (vib.delay, juce::dontSendNotification);
    vibRateKnob.setValue (vib.rate, juce::dontSendNotification);
    vibDepthKnob.setValue (vib.depth, juce::dontSendNotification);

    // DCW2 Offset enable state (1+1' mirrors DCW1)
    dcw2OffsetSlider.setEnabled (preset.lineMode != 2);

    // Active Envelope Editor
    const auto envT = envelopeEditor.getTarget();
    const int envLine = (envT == EnvTarget::Dco2 || envT == EnvTarget::Dcw2 || envT == EnvTarget::Dca2) ? 1 : 0;
    const auto& envLineDef = preset.lines[envLine];
    if (envT == EnvTarget::Dco1 || envT == EnvTarget::Dco2)      envelopeEditor.setEnvelope (envLineDef.dco);
    else if (envT == EnvTarget::Dcw1 || envT == EnvTarget::Dcw2) envelopeEditor.setEnvelope (envLineDef.dcw);
    else                                                         envelopeEditor.setEnvelope (envLineDef.dca);

    // Env Jump button highlights
    const bool isDcoTab = (envT == EnvTarget::Dco1 || envT == EnvTarget::Dco2);
    const bool isDcwTab = (envT == EnvTarget::Dcw1 || envT == EnvTarget::Dcw2);
    const bool isDcaTab = (envT == EnvTarget::Dca1 || envT == EnvTarget::Dca2);
    dcoEnvJumpBtn.setToggleState (isDcoTab, juce::dontSendNotification);
    dcwEnvJumpBtn.setToggleState (isDcwTab, juce::dontSendNotification);
    dcaEnvJumpBtn.setToggleState (isDcaTab, juce::dontSendNotification);

    // Waveform Monitor context
    const float activeDcwOff = (activeLine == 0 || preset.lineMode == 2) ? dcw1Off : dcw2Off;
    waveformMonitor.setActiveLineContext (activeLine, preset.lineMode, line, activeDcwOff);
}

// ==============================================================================
// Hardware Parameter & Effect Actions
// ==============================================================================

void CZ1AudioProcessorEditor::applyEffectAdjust (int delta)
{
    if (currentScreen == LcdScreen::EffectUnison)
    {
        auto& vts = audioProcessor.getVTS();
        if (unisonPage == 0)
        {
            if (auto* p = vts.getParameter ("unisonVoices"))
            {
                const int cur = static_cast<int> (std::round (p->convertFrom0to1 (p->getValue())));
                const int next = std::clamp (cur + delta, 1, 7);
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 (static_cast<float> (next)));
                p->endChangeGesture();
                const juce::ScopedLock sl (audioProcessor.getEngineLock());
                audioProcessor.getEngine().setUnisonVoices (next);
            }
        }
        else
        {
            const char* paramId = (unisonPage == 1) ? "unisonDetune"
                                : (unisonPage == 2) ? "unisonMix"
                                : (unisonPage == 3) ? "unisonSpread"
                                                    : "unisonWtSpread";
            if (auto* p = vts.getParameter (paramId))
            {
                const int cur0to99 = std::clamp (static_cast<int> (std::round (p->convertFrom0to1 (p->getValue()) * 99.0f)), 0, 99);
                const int next0to99 = std::clamp (cur0to99 + delta, 0, 99);
                const float nextNorm = static_cast<float> (next0to99) / 99.0f;
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 (nextNorm));
                p->endChangeGesture();
                const juce::ScopedLock sl (audioProcessor.getEngineLock());
                if (unisonPage == 1)      audioProcessor.getEngine().setUnisonDetune (nextNorm);
                else if (unisonPage == 2) audioProcessor.getEngine().setUnisonMix (nextNorm);
                else if (unisonPage == 3) audioProcessor.getEngine().setUnisonSpread (nextNorm);
                else                      audioProcessor.getEngine().setUnisonWtSpread (nextNorm);
            }
        }
        repaint();
        return;
    }

    const juce::ScopedLock sl (audioProcessor.getEngineLock());
    auto& engine = audioProcessor.getEngine();
    auto eff = engine.getEffectSettings();

    if (currentScreen == LcdScreen::EffectPortamento)
    {
        if (cursorField == 0) eff.portamentoSweep = (eff.portamentoSweep == 0) ? 1 : 0;
        else                  eff.portamentoTime  = std::clamp (eff.portamentoTime + delta, 0, 99);
    }
    else if (currentScreen == LcdScreen::EffectGlide)
    {
        if (cursorField == 0) eff.glideNote = std::clamp (eff.glideNote + delta, -12, 12);
        else                  eff.glideTime = std::clamp (eff.glideTime + delta, 0, 99);
    }
    else if (currentScreen == LcdScreen::EffectBendRange)
    {
        eff.bendRange = std::clamp (eff.bendRange + delta, 0, 12);
    }
    else if (currentScreen == LcdScreen::EffectMwAt)
    {
        if (mwPage == 0)      eff.modWheelDepth      = std::clamp (eff.modWheelDepth + delta, 0, 99);
        else if (mwPage == 1) eff.modAfterTouchDepth = std::clamp (eff.modAfterTouchDepth + delta, 0, 99);
        else                  eff.ampAfterTouchRange = std::clamp (eff.ampAfterTouchRange + delta, 0, 15);
    }
    else if (currentScreen == LcdScreen::EffectSolo)
    {
        const int step = (delta >= 0) ? 1 : -1;
        eff.soloTriggerMode = (eff.soloTriggerMode + step + 3) % 3;
        static const char* kSoloShortTags[3] = { "CONT", "LEGA", "RETR" };
        soloModeBtn.setButtonText (kSoloShortTags[eff.soloTriggerMode]);
    }

    engine.setEffectSettings (eff);
    repaint();
}

void CZ1AudioProcessorEditor::cycleEffectField()
{
    if (currentScreen == LcdScreen::EffectMwAt)
    {
        mwPage = (mwPage + 1) % 3;
        cursorField = 0;
        updateLcdInlineControls();
    }
    else if (currentScreen == LcdScreen::EffectUnison)
    {
        unisonPage = (unisonPage + 1) % 5;
        cursorField = 0;
        updateLcdInlineControls();
    }
    else if (currentScreen == LcdScreen::EffectPortamento || currentScreen == LcdScreen::EffectGlide)
    {
        cursorField = (cursorField == 0) ? 1 : 0;
    }
    repaint();
}

void CZ1AudioProcessorEditor::onLineSelectClicked()
{
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        auto& preset = audioProcessor.getEngine().getCurrentPresetMutable();
        const int nextMode = (preset.lineMode == 0) ? 1 : (preset.lineMode == 1 ? 3 : (preset.lineMode == 3 ? 2 : 0));
        preset.lineMode = static_cast<int8_t> (nextMode);

        if (nextMode == 0 || nextMode == 1)
        {
            auto& l1 = preset.lines[0];
            const int w1 = chipWaveToPanelWave (l1.wave1, l1.window);
            const bool hasW2 = ((l1.rawWord >> 9) & 1) != 0;
            const int w2 = hasW2 ? chipWaveToPanelWave (l1.wave2, l1.window) : 0;
            updateLineRawWord (l1, w1, w2, false, false);
        }
        audioProcessor.notifyLiveEdit();
    }
    syncControlsFromEngine();
    repaint();
}

void CZ1AudioProcessorEditor::onRingClicked()
{
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        auto& preset = audioProcessor.getEngine().getCurrentPresetMutable();
        if (preset.lineMode != 2 && preset.lineMode != 3)
        {
            showFlash ("RING MODULATION", "SET 1+2' OR 1+1'");
            return;
        }
        auto& l1 = preset.lines[0];
        const bool curRing = ((l1.rawWord >> 5) & 1) != 0;
        const int w1 = chipWaveToPanelWave (l1.wave1, l1.window);
        const bool hasW2 = ((l1.rawWord >> 9) & 1) != 0;
        const int w2 = hasW2 ? chipWaveToPanelWave (l1.wave2, l1.window) : 0;
        updateLineRawWord (l1, w1, w2, !curRing, false);
        audioProcessor.notifyLiveEdit();
    }
    repaint();
}

void CZ1AudioProcessorEditor::onNoiseClicked()
{
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        auto& preset = audioProcessor.getEngine().getCurrentPresetMutable();
        if (preset.lineMode != 2 && preset.lineMode != 3)
        {
            showFlash ("NOISE MODULATION", "SET 1+2' OR 1+1'");
            return;
        }
        auto& l1 = preset.lines[0];
        const bool curNoise = ((l1.rawWord >> 3) & 3) == 3;
        const int w1 = chipWaveToPanelWave (l1.wave1, l1.window);
        const bool hasW2 = ((l1.rawWord >> 9) & 1) != 0;
        const int w2 = hasW2 ? chipWaveToPanelWave (l1.wave2, l1.window) : 0;
        updateLineRawWord (l1, w1, w2, false, !curNoise);
        audioProcessor.notifyLiveEdit();
    }
    repaint();
}

void CZ1AudioProcessorEditor::onParamCopyClicked()
{
    const int src = activeLine;
    const int dst = (src == 0) ? 1 : 0;
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        auto& lines = audioProcessor.getEngine().getCurrentPresetMutable().lines;
        const bool dstRing  = (dst == 0) && (((lines[0].rawWord >> 5) & 1) != 0);
        const bool dstNoise = (dst == 0) && (((lines[0].rawWord >> 3) & 3) == 3);
        lines[dst] = lines[src];
        // Preserve Line 1 modulation bits cleanly
        const int w1 = chipWaveToPanelWave (lines[dst].wave1, lines[dst].window);
        const bool hasW2 = ((lines[dst].rawWord >> 9) & 1) != 0;
        const int w2 = hasW2 ? chipWaveToPanelWave (lines[dst].wave2, lines[dst].window) : 0;
        updateLineRawWord (lines[dst], w1, w2, dstRing, dstNoise);
        audioProcessor.notifyLiveEdit();
    }
    syncControlsFromEngine();
    showFlash ("PARAM COPIED", "LINE " + juce::String (src + 1) + " -> LINE " + juce::String (dst + 1));
}

void CZ1AudioProcessorEditor::onInitToneClicked()
{
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        auto& engine = audioProcessor.getEngine();
        auto& preset = engine.getCurrentPresetMutable();
        preset.lineMode = 0;
        preset.octave = 0;
        engine.getCurrentDetuneMutable() = { 1, 0, 0, 0 };
        engine.getCurrentVibratoMutable() = { 1, 0, 50, 0 };
        for (int l = 0; l < 2; ++l)
        {
            auto& line = preset.lines[l];
            updateLineRawWord (line, 1, 0, false, false);
            line.dcwKeyFollow = 0;
            line.dcaKeyFollow = 0;
            line.lineLevel = 15;
            line.dcaVelocity = 0;
            line.dcwVelocity = 0;
            line.dcoVelocity = 0;
            line.dco = createInitEnv (0);
            line.dcw = createInitEnv (1);
            line.dca = createInitEnv (2);
        }
        audioProcessor.notifyLiveEdit();
    }
    if (auto* p1 = audioProcessor.getVTS().getParameter ("dcw1DepthOffset"))
        p1->setValueNotifyingHost (p1->convertTo0to1 (0.0f));
    if (auto* p2 = audioProcessor.getVTS().getParameter ("dcw2DepthOffset"))
        p2->setValueNotifyingHost (p2->convertTo0to1 (0.0f));

    syncControlsFromEngine();
    showFlash ("INITIALIZE", "TONE COMPLETED!");
}

// ==============================================================================
// Keyboard Rename & Drag-and-Drop .SYX
// ==============================================================================

void CZ1AudioProcessorEditor::handleContentMouseDown (const juce::MouseEvent& event)
{
    if (getLogoMenuBounds().contains (event.getPosition()))
    {
        if (inlineEditActive)
            finishInlineEdit (true);
        showUiScaleMenu();
        return;
    }

    InlineEditableTarget target;
    if (findInlineTargetAt (event.getPosition(), target))
    {
        beginInlineEdit (target);
        return;
    }

    if (inlineEditActive)
        finishInlineEdit (true);

    if (currentScreen == LcdScreen::Name && isShowing())
        grabKeyboardFocus();
}

void CZ1AudioProcessorEditor::handleContentMouseMove (const juce::MouseEvent& event)
{
    const bool overLogo = getLogoMenuBounds().contains (event.getPosition());
    if (overLogo != isLogoHovered)
    {
        isLogoHovered = overLogo;
        contentComponent.repaint (getLogoMenuBounds().expanded (4));
    }

    if (overLogo)
    {
        contentComponent.setMouseCursor (juce::MouseCursor::PointingHandCursor);
        return;
    }

    InlineEditableTarget target;
    contentComponent.setMouseCursor (findInlineTargetAt (event.getPosition(), target)
                                         ? juce::MouseCursor::IBeamCursor
                                         : juce::MouseCursor::NormalCursor);
}

void CZ1AudioProcessorEditor::handleContentMouseExit()
{
    if (isLogoHovered)
    {
        isLogoHovered = false;
        contentComponent.repaint (getLogoMenuBounds().expanded (4));
    }
    contentComponent.setMouseCursor (juce::MouseCursor::NormalCursor);
}

bool CZ1AudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    if (currentScreen != LcdScreen::Name)
        return false;

    if (key == juce::KeyPress::leftKey)  { cursorField = (cursorField + 15) % 16; repaint(); return true; }
    if (key == juce::KeyPress::rightKey) { cursorField = (cursorField + 1) % 16;  repaint(); return true; }
    if (key == juce::KeyPress::homeKey)  { cursorField = 0;  repaint(); return true; }
    if (key == juce::KeyPress::endKey)   { cursorField = 15; repaint(); return true; }
    if (key == juce::KeyPress::returnKey || key == juce::KeyPress::escapeKey)
    {
        currentScreen = LcdScreen::Default;
        updateLcdInlineControls();
        syncKeyboardFocusForScreen();
        repaint();
        return true;
    }

    auto readPaddedName = [] (const CZ1PresetDef& p, char outBuf[17])
    {
        std::memset (outBuf, ' ', 16);
        const size_t len = std::min<size_t> (16, std::strlen (p.name));
        for (size_t i = 0; i < len; ++i)
            outBuf[i] = static_cast<char> (std::toupper (static_cast<unsigned char> (p.name[i])));
        outBuf[16] = '\0';
    };

    auto commitNameBuffer = [this] (CZ1PresetDef& p, const char inBuf[17])
    {
        char trimmed[17] = {};
        std::memcpy (trimmed, inBuf, 16);
        int lastNonSpace = 15;
        while (lastNonSpace >= 0 && trimmed[lastNonSpace] == ' ')
            --lastNonSpace;
        trimmed[lastNonSpace + 1] = '\0';
        std::memset (p.name, 0, sizeof (p.name));
        std::strncpy (p.name, trimmed, sizeof (p.name) - 1);
        refreshPresetList();
        repaint();
    };

    if (key == juce::KeyPress::backspaceKey)
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        auto& preset = audioProcessor.getEngine().getCurrentPresetMutable();
        char buf[17] = {};
        readPaddedName (preset, buf);
        int idx = std::clamp (cursorField, 0, 15);
        if (idx > 0 && buf[idx] == ' ') --idx;
        buf[idx] = ' ';
        cursorField = idx;
        commitNameBuffer (preset, buf);
        return true;
    }

    if (key == juce::KeyPress::deleteKey)
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        auto& preset = audioProcessor.getEngine().getCurrentPresetMutable();
        char buf[17] = {};
        readPaddedName (preset, buf);
        const int idx = std::clamp (cursorField, 0, 15);
        buf[idx] = ' ';
        commitNameBuffer (preset, buf);
        return true;
    }

    const juce::juce_wchar ch = key.getTextCharacter();
    if (ch >= 32 && ch <= 126)
    {
        const char upper = static_cast<char> (std::toupper (static_cast<int> (ch)));
        if (std::strchr (kAllowedNameChars, upper) != nullptr)
        {
            const juce::ScopedLock sl (audioProcessor.getEngineLock());
            auto& preset = audioProcessor.getEngine().getCurrentPresetMutable();
            char buf[17] = {};
            readPaddedName (preset, buf);
            const int idx = std::clamp (cursorField, 0, 15);
            buf[idx] = upper;
            cursorField = std::min (15, idx + 1);
            commitNameBuffer (preset, buf);
            return true;
        }
    }

    return false;
}

bool CZ1AudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (f.endsWithIgnoreCase (".syx") || f.endsWithIgnoreCase (".bin")
            || f.endsWithIgnoreCase (".xml") || f.endsWithIgnoreCase (".wav"))
            return true;
    return false;
}

void CZ1AudioProcessorEditor::fileDragEnter (const juce::StringArray&, int, int) { isDraggingFile = true; contentComponent.repaint(); }
void CZ1AudioProcessorEditor::fileDragExit  (const juce::StringArray&)           { isDraggingFile = false; contentComponent.repaint(); }

void CZ1AudioProcessorEditor::filesDropped (const juce::StringArray& files, int, int)
{
    isDraggingFile = false;
    for (const auto& f : files)
    {
        if (f.endsWithIgnoreCase (".syx") || f.endsWithIgnoreCase (".bin"))
        {
            if (audioProcessor.loadSyxFile (juce::File (f)))
            {
                refreshPresetList();
                currentScreen = LcdScreen::Default;
                updateLcdInlineControls();
                syncKeyboardFocusForScreen();
                syncControlsFromEngine();
                showFlash ("SYSEX LOADED", juce::String (audioProcessor.getEngine().getPresetCount()) + " TONES READY");
                break;
            }
        }
        else if (f.endsWithIgnoreCase (".xml"))
        {
            const juce::File xmlFile (f);
            if (audioProcessor.loadPresetXmlFromFile (xmlFile))
            {
                refreshPresetList();
                currentScreen = LcdScreen::Default;
                updateLcdInlineControls();
                syncKeyboardFocusForScreen();
                syncControlsFromEngine();
                showFlash ("PRESET LOADED", xmlFile.getFileNameWithoutExtension().toUpperCase().substring (0, 16), 40);
                break;
            }
            else
            {
                showFlash ("LOAD ERROR", "INVALID XML FILE", 40);
                break;
            }
        }
        else if (f.endsWithIgnoreCase (".wav"))
        {
            const juce::File wavFile (f);
            if (audioProcessor.loadWavetableFile (activeLine, wavFile))
            {
                const char* srcParamId = (activeLine == 0) ? "wt1Source" : "wt2Source";
                if (auto* p = audioProcessor.getVTS().getParameter (srcParamId))
                    p->setValueNotifyingHost (1.0f);
                int frames = 0;
                {
                    const juce::ScopedLock sl (audioProcessor.getEngineLock());
                    audioProcessor.getEngine().setLineSource (activeLine, CZ1Engine::OscSource::Wavetable);
                    frames = audioProcessor.getEngine().getLineWavetable (activeLine).numFrames;
                }
                syncControlsFromEngine();
                showFlash ("L" + juce::String (activeLine + 1) + " WT LOADED",
                           wavFile.getFileNameWithoutExtension().toUpperCase().substring (0, 10) + " " + juce::String (frames) + "F");
                break;
            }
            else
            {
                showFlash ("WAV LOAD ERROR", "INVALID WAV FILE");
                break;
            }
        }
    }
    repaint();
}

void CZ1AudioProcessorEditor::refreshPresetList()
{
    presetSelector.clear (juce::dontSendNotification);
    const int count = audioProcessor.getEngine().getPresetCount();
    for (int i = 0; i < count; ++i)
    {
        presetSelector.addItem (
            juce::String (audioProcessor.getEngine().getPresetSlot (i)) + "  " +
            juce::String (audioProcessor.getEngine().getPresetName (i)), i + 1);
    }
    presetSelector.setSelectedId (audioProcessor.getCurrentProgram() + 1, juce::dontSendNotification);
    lastPresetCount = count;
    lastProgramIndex = audioProcessor.getCurrentProgram();
    lastStateRevision = audioProcessor.getStateRevision();
    lastBankName = juce::String (audioProcessor.getEngine().getBankName());
    presetLabel.setText ("PRESET (" + juce::String (count) + " TONES - " +
                         juce::String (audioProcessor.getEngine().getBankFormat()) + ")",
                         juce::dontSendNotification);
}

// ==============================================================================
// Timer Callback (30 Hz Live Scope, MIDI Performance & Host Sync)
// ==============================================================================

void CZ1AudioProcessorEditor::timerCallback()
{
    const float desiredScale = audioProcessor.getUiScale();
    if (std::abs (desiredScale - currentUiScale) > 0.001f)
        applyUiScale (desiredScale, true);

    const uint64_t curStateRev   = audioProcessor.getStateRevision();
    const int curPresetCount     = audioProcessor.getEngine().getPresetCount();
    const juce::String curBank   (audioProcessor.getEngine().getBankName());
    const int curProgram         = audioProcessor.getCurrentProgram();

    bool fullSyncNeeded = false;
    if (curStateRev != lastStateRevision || curPresetCount != lastPresetCount || curBank != lastBankName)
    {
        refreshPresetList();
        fullSyncNeeded = true;
    }
    else if (curProgram != lastProgramIndex)
    {
        lastProgramIndex = curProgram;
        presetSelector.setSelectedId (curProgram + 1, juce::dontSendNotification);
        fullSyncNeeded = true;
    }

    if (flashTicks > 0)
    {
        --flashTicks;
        if (flashTicks == 0) contentComponent.repaint (212, 82, 376, 120);
    }

    CZ1Engine::EffectSettings curEff;
    PresetLine curLineCopy;
    int curLineMode = 0;
    float dcwOff = 0.0f;
    int curUnisonVoices = 1;
    float curUnisonDetune = 0.25f;
    float curUnisonMix = 0.75f;
    float curUnisonSpread = 0.50f;
    float curUnisonWtSpread = 0.0f;
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        const auto& eng = audioProcessor.getEngine();
        curEff = eng.getEffectSettings();
        const auto& p = eng.getCurrentPresetDef();
        curLineMode = p.lineMode;
        curLineCopy = p.lines[activeLine];
        dcwOff = (activeLine == 0 || p.lineMode == 2) ? eng.getDcw1DepthOffset() : eng.getDcw2DepthOffset();
        curUnisonVoices   = eng.getUnisonVoices();
        curUnisonDetune   = eng.getUnisonDetune();
        curUnisonMix      = eng.getUnisonMix();
        curUnisonSpread   = eng.getUnisonSpread();
        curUnisonWtSpread = eng.getUnisonWtSpread();
    }

    if (const auto* p = audioProcessor.getVTS().getRawParameterValue ("unisonVoices"))
        curUnisonVoices = static_cast<int> (std::round (p->load()));
    if (const auto* p = audioProcessor.getVTS().getRawParameterValue ("unisonDetune"))
        curUnisonDetune = p->load();
    if (const auto* p = audioProcessor.getVTS().getRawParameterValue ("unisonMix"))
        curUnisonMix = p->load();
    if (const auto* p = audioProcessor.getVTS().getRawParameterValue ("unisonSpread"))
        curUnisonSpread = p->load();
    if (const auto* p = audioProcessor.getVTS().getRawParameterValue ("unisonWtSpread"))
        curUnisonWtSpread = p->load();

    waveformMonitor.setActiveLineContext (activeLine, curLineMode, curLineCopy, dcwOff);
    waveformMonitor.tick();

    if (!pitchBendSlider.isMouseButtonDown() && std::abs (pitchBendSlider.getValue() - curEff.pitchBend) > 0.002)
        pitchBendSlider.setValue (curEff.pitchBend, juce::dontSendNotification);
    if (!modWheelSlider.isMouseButtonDown() && std::abs (modWheelSlider.getValue() - curEff.modWheel) > 0.002)
        modWheelSlider.setValue (curEff.modWheel, juce::dontSendNotification);
    if (!afterTouchSlider.isMouseButtonDown() && std::abs (afterTouchSlider.getValue() - curEff.afterTouch) > 0.002)
        afterTouchSlider.setValue (curEff.afterTouch, juce::dontSendNotification);

    if (soloToggle.getToggleState() != curEff.soloOn)
        soloToggle.setToggleState (curEff.soloOn, juce::dontSendNotification);
    {
        static const char* kSoloShortTags[3] = { "CONT", "LEGA", "RETR" };
        const juce::String tag (kSoloShortTags[std::clamp (curEff.soloTriggerMode, 0, 2)]);
        if (soloModeBtn.isVisible() != curEff.soloOn)
            soloModeBtn.setVisible (curEff.soloOn);
        if (soloModeBtn.getButtonText() != tag)
            soloModeBtn.setButtonText (tag);
    }
    if (modulationToggle.getToggleState() != curEff.modulationOn)
        modulationToggle.setToggleState (curEff.modulationOn, juce::dontSendNotification);
    if (portamentoToggle.getToggleState() != curEff.portamentoOn)
        portamentoToggle.setToggleState (curEff.portamentoOn, juce::dontSendNotification);
    if (glideToggle.getToggleState() != curEff.glideOn)
        glideToggle.setToggleState (curEff.glideOn, juce::dontSendNotification);

    const bool unisonChanged =
        curUnisonVoices != lastObservedUnisonVoices ||
        std::abs (curUnisonDetune - lastObservedUnisonDetune) > 0.002f ||
        std::abs (curUnisonMix - lastObservedUnisonMix) > 0.002f ||
        std::abs (curUnisonSpread - lastObservedUnisonSpread) > 0.002f ||
        std::abs (curUnisonWtSpread - lastObservedUnisonWtSpread) > 0.002f;

    const bool effectChanged =
        curEff.modulationOn       != lastObservedEffect.modulationOn ||
        curEff.portamentoOn       != lastObservedEffect.portamentoOn ||
        curEff.glideOn            != lastObservedEffect.glideOn ||
        curEff.soloOn             != lastObservedEffect.soloOn ||
        curEff.soloTriggerMode    != lastObservedEffect.soloTriggerMode ||
        curEff.portamentoSweep    != lastObservedEffect.portamentoSweep ||
        curEff.portamentoTime     != lastObservedEffect.portamentoTime ||
        curEff.glideNote          != lastObservedEffect.glideNote ||
        curEff.glideTime          != lastObservedEffect.glideTime ||
        curEff.bendRange          != lastObservedEffect.bendRange ||
        curEff.modWheelDepth      != lastObservedEffect.modWheelDepth ||
        curEff.modAfterTouchDepth != lastObservedEffect.modAfterTouchDepth ||
        curEff.ampAfterTouchRange != lastObservedEffect.ampAfterTouchRange ||
        std::abs (curEff.pitchBend  - lastObservedEffect.pitchBend)  > 0.002f ||
        std::abs (curEff.modWheel   - lastObservedEffect.modWheel)   > 0.002f ||
        std::abs (curEff.afterTouch - lastObservedEffect.afterTouch) > 0.002f ||
        unisonChanged;

    if (fullSyncNeeded)
    {
        syncControlsFromEngine();
        lastObservedEffect = curEff;
        lastObservedUnisonVoices   = curUnisonVoices;
        lastObservedUnisonDetune   = curUnisonDetune;
        lastObservedUnisonMix      = curUnisonMix;
        lastObservedUnisonSpread   = curUnisonSpread;
        lastObservedUnisonWtSpread = curUnisonWtSpread;
        repaint();
    }
    else if (effectChanged)
    {
        lastObservedEffect = curEff;
        lastObservedUnisonVoices   = curUnisonVoices;
        lastObservedUnisonDetune   = curUnisonDetune;
        lastObservedUnisonMix      = curUnisonMix;
        lastObservedUnisonSpread   = curUnisonSpread;
        lastObservedUnisonWtSpread = curUnisonWtSpread;
        repaint();
    }
    else if (currentScreen == LcdScreen::Default)
    {
        contentComponent.repaint (220, 168, 360, 26); // Keep LCD footer active voice count live
    }
}

// ==============================================================================
// LCD State Builder
// ==============================================================================

CZ1AudioProcessorEditor::LcdDisplayState CZ1AudioProcessorEditor::buildLcdState() const
{
    if (flashTicks > 0)
        return { flashLine1, flashLine2, -1, 0, 0 };

    const auto& engine = audioProcessor.getEngine();
    const auto& preset = engine.getCurrentPresetDef();
    const auto& eff    = engine.getEffectSettings();

    switch (currentScreen)
    {
        case LcdScreen::Default:
            return { pad16 ("            " + juce::String (preset.slot)),
                     pad16 (juce::String (preset.name).toUpperCase()),
                     -1, 0, 0 };

        case LcdScreen::Name:
            return { pad16 ("NAME        " + juce::String (preset.slot)),
                     pad16 (juce::String (preset.name).toUpperCase()),
                     1, std::clamp (cursorField, 0, 15), 1 };

        case LcdScreen::EffectPortamento:
            return { pad16 ("   PORTAMENTO"),
                     pad16 ("SWEEP=" + juce::String (eff.portamentoSweep) + "  TIME=" + fmt2 (eff.portamentoTime)),
                     1, (cursorField == 0) ? 6 : 14, (cursorField == 0) ? 1 : 2 };

        case LcdScreen::EffectGlide:
        {
            const juce::String sign = (eff.glideNote >= 0) ? "+" : "-";
            return { pad16 ("     GLIDE"),
                     pad16 ("NOTE=" + sign + fmt2 (std::abs (eff.glideNote)) + " TIME=" + fmt2 (eff.glideTime)),
                     1, (cursorField == 0) ? 5 : 14, (cursorField == 0) ? 3 : 2 };
        }

        case LcdScreen::EffectBendRange:
            return { pad16 ("   BEND RANGE"),
                     pad16 ("    RANGE=" + fmt2 (eff.bendRange)),
                     1, 10, 2 };

        case LcdScreen::EffectMwAt:
            if (mwPage == 0)
                return { pad16 ("   MOD.WHEEL"), pad16 ("    DEPTH=" + fmt2 (eff.modWheelDepth)), 1, 10, 2 };
            if (mwPage == 1)
                return { pad16 ("MOD.AFTER TOUCH"), pad16 ("    DEPTH=" + fmt2 (eff.modAfterTouchDepth)), 1, 10, 2 };
            return { pad16 ("AMP.AFTER TOUCH"), pad16 ("    RANGE=" + fmt2 (eff.ampAfterTouchRange)), 1, 10, 2 };

        case LcdScreen::EffectUnison:
        {
            const auto& vts = audioProcessor.getVTS();
            const int voices = (vts.getRawParameterValue ("unisonVoices") != nullptr)
                ? std::clamp (static_cast<int> (std::round (vts.getRawParameterValue ("unisonVoices")->load())), 1, 7)
                : engine.getUnisonVoices();
            const int detune0to99 = std::clamp (static_cast<int> (std::round (
                ((vts.getRawParameterValue ("unisonDetune") != nullptr) ? vts.getRawParameterValue ("unisonDetune")->load() : engine.getUnisonDetune()) * 99.0f)), 0, 99);
            const int mix0to99 = std::clamp (static_cast<int> (std::round (
                ((vts.getRawParameterValue ("unisonMix") != nullptr) ? vts.getRawParameterValue ("unisonMix")->load() : engine.getUnisonMix()) * 99.0f)), 0, 99);
            const int spread0to99 = std::clamp (static_cast<int> (std::round (
                ((vts.getRawParameterValue ("unisonSpread") != nullptr) ? vts.getRawParameterValue ("unisonSpread")->load() : engine.getUnisonSpread()) * 99.0f)), 0, 99);
            const int wtSpread0to99 = std::clamp (static_cast<int> (std::round (
                ((vts.getRawParameterValue ("unisonWtSpread") != nullptr) ? vts.getRawParameterValue ("unisonWtSpread")->load() : engine.getUnisonWtSpread()) * 99.0f)), 0, 99);

            if (unisonPage == 0)
                return { pad16 ("     UNISON"), pad16 ("   VOICES = " + juce::String (voices)), 1, 12, 1 };
            if (unisonPage == 1)
                return { pad16 ("     UNISON"), pad16 ("   DETUNE = " + fmt2 (detune0to99)), 1, 12, 2 };
            if (unisonPage == 2)
                return { pad16 ("     UNISON"), pad16 ("      MIX = " + fmt2 (mix0to99)), 1, 12, 2 };
            if (unisonPage == 3)
                return { pad16 ("     UNISON"), pad16 ("   SPREAD = " + fmt2 (spread0to99)), 1, 12, 2 };
            return { pad16 ("     UNISON"), pad16 (" WT SPREAD = " + fmt2 (wtSpread0to99)), 1, 13, 2 };
        }

        case LcdScreen::EffectSolo:
        {
            static const char* kSoloModeNames[3] = { "CONTINUE", "LEGATO", "RETRIG" };
            const int mode = std::clamp (eff.soloTriggerMode, 0, 2);
            const juce::String modeName (kSoloModeNames[mode]);
            return { pad16 ("  SOLO TRIGGER"),
                     pad16 ("  MODE=" + modeName),
                     1, 7, modeName.length() };
        }
    }

    return { pad16 ("CASIO CZ-1"), pad16 (""), -1, 0, 0 };
}

// ==============================================================================
// UI Scaling, Paint & Resized (1280 x 710 Base Dark Hardware Console)
// ==============================================================================

void CZ1AudioProcessorEditor::applyUiScale (float newScale, bool updateWindowSize)
{
    const float clamped = juce::jlimit (0.7f, 2.0f, newScale);
    currentUiScale = clamped;
    audioProcessor.setUiScale (clamped);

    contentComponent.setBounds (0, 0, kBaseWidth, kBaseHeight);
    contentComponent.setTransform (juce::AffineTransform::scale (clamped));

    if (updateWindowSize)
    {
        const int scaledW = juce::roundToInt (static_cast<float> (kBaseWidth) * clamped);
        const int scaledH = juce::roundToInt (static_cast<float> (kBaseHeight) * clamped);
        if (getWidth() != scaledW || getHeight() != scaledH)
            setSize (scaledW, scaledH);
        else
            layoutContent();
    }

    contentComponent.repaint();
}

void CZ1AudioProcessorEditor::showUiScaleMenu()
{
    int bestIdx = 3; // Default 100%
    float bestDiff = 100.0f;
    for (int i = 0; i < static_cast<int> (kUiScalePresets.size()); ++i)
    {
        const float diff = std::abs (kUiScalePresets[static_cast<size_t> (i)] - currentUiScale);
        if (diff < bestDiff)
        {
            bestDiff = diff;
            bestIdx = i;
        }
    }

    juce::PopupMenu menu;
    menu.setLookAndFeel (&customLookAndFeel);
    menu.addSectionHeader ("UI SCALE");

    for (int i = 0; i < static_cast<int> (kUiScalePresets.size()); ++i)
    {
        const int pct = juce::roundToInt (kUiScalePresets[static_cast<size_t> (i)] * 100.0f);
        menu.addItem (i + 1, juce::String (pct) + "%", true, i == bestIdx);
    }

    const auto logoScreenArea = contentComponent.localAreaToGlobal (getLogoMenuBounds());
    const auto options = juce::PopupMenu::Options()
                             .withTargetScreenArea (logoScreenArea)
                             .withMinimumWidth (120);

    juce::Component::SafePointer<CZ1AudioProcessorEditor> safeThis (this);
    menu.showMenuAsync (options, [safeThis] (int result)
    {
        if (safeThis == nullptr || result <= 0)
            return;

        const int idx = result - 1;
        if (idx >= 0 && idx < static_cast<int> (kUiScalePresets.size()))
            safeThis->applyUiScale (kUiScalePresets[static_cast<size_t> (idx)], true);
    });
}

void CZ1AudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kColChassisBg);
}

void CZ1AudioProcessorEditor::paintContent (juce::Graphics& g)
{
    g.fillAll (kColChassisBg);

    // Signature CZ-1 Top Gradient Hairline Stripe
    juce::ColourGradient topStripe (juce::Colour (0xffdc2626), 0.0f, 0.0f,
                                    kColCyan, static_cast<float> (kBaseWidth), 0.0f, false);
    topStripe.addColour (0.55, juce::Colour (0xff0284c7));
    g.setGradientFill (topStripe);
    g.fillRect (0, 0, kBaseWidth, 4);

    // Header Background & Bottom Divider
    g.setColour (juce::Colour (0xff0d1118));
    g.fillRect (0, 4, kBaseWidth, 70);
    g.setColour (juce::Colour (0xff1e2635));
    g.drawHorizontalLine (74, 0.0f, static_cast<float> (kBaseWidth));

    // Outlined Geometric CZ-2027 Logo (click to open UI Scale menu)
    if (isLogoHovered)
    {
        const auto logoHoverRect = getLogoMenuBounds().toFloat();
        g.setColour (kColCyan.withAlpha (0.09f));
        g.fillRoundedRectangle (logoHoverRect, 5.0f);
        g.setColour (kColCyan.withAlpha (0.42f));
        g.drawRoundedRectangle (logoHoverRect.reduced (0.5f), 5.0f, 1.0f);
    }
    drawCz2027OutlineLogo (g, { 18.0f, 25.0f, 196.0f, 30.0f });

    // Master Volume numeric readout (unified with other sliders)
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 10.5f, juce::Font::bold));
    g.setColour (kColCyanBright);
    g.drawText (juce::String (volumeSlider.getValue(), 2), 1216, 34, 46, 20, juce::Justification::centredRight);

    CZ1PresetDef curPreset;
    CZ1Engine::EffectSettings curEff;
    CZ1Engine::DetuneParams curDet;
    LcdDisplayState lcd;
    int activeVoices = 0;
    int curUnisonVoices = 1;
    float dcw1Off = 0.0f;
    float dcw2Off = 0.0f;
    {
        const juce::ScopedLock sl (audioProcessor.getEngineLock());
        const auto& engine = audioProcessor.getEngine();
        curPreset       = engine.getCurrentPresetDef();
        curEff          = engine.getEffectSettings();
        curDet          = engine.getCurrentDetune();
        activeVoices    = engine.getActiveVoiceCount();
        curUnisonVoices = engine.getUnisonVoices();
        dcw1Off         = engine.getDcw1DepthOffset();
        dcw2Off         = engine.getDcw2DepthOffset();
        lcd             = buildLcdState();
    }

    if (const auto* uvParam = audioProcessor.getVTS().getRawParameterValue ("unisonVoices"))
        curUnisonVoices = std::clamp (static_cast<int> (std::round (uvParam->load())), 1, 7);

    auto drawPanelFrame = [&g] (juce::Rectangle<int> r, juce::Colour bg, float radius = 6.0f)
    {
        g.setColour (bg);
        g.fillRoundedRectangle (r.toFloat(), radius);
        g.setColour (kColBorder);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), radius, 1.0f);
    };

    auto drawBlackBadge = [&g] (int x, int y, int w, int h, const juce::String& text)
    {
        g.setColour (juce::Colours::black);
        g.fillRoundedRectangle (static_cast<float> (x), static_cast<float> (y),
                                static_cast<float> (w), static_cast<float> (h), 2.0f);
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText (text, x, y, w, h, juce::Justification::centred);
    };

    // ---- COLUMN 1: EFFECT PANEL (x=16..202, y=82..574) ----
    drawPanelFrame ({ 16, 82, 186, 492 }, kColPanelBg);
    drawBlackBadge (24, 90, 74, 18, "EFFECT");

    // 2x2 Effect Matrix + UNISON Row Box + LEDs
    drawPanelFrame ({ 24, 113, 170, 176 }, kColRecessBg, 5.0f);
    drawLed (g, { 57,  120, 24, 5 }, currentScreen == LcdScreen::EffectPortamento);
    drawLed (g, { 137, 120, 24, 5 }, currentScreen == LcdScreen::EffectGlide);
    drawLed (g, { 57,  179, 24, 5 }, currentScreen == LcdScreen::EffectBendRange);
    drawLed (g, { 137, 179, 24, 5 }, currentScreen == LcdScreen::EffectMwAt);
    drawLed (g, { 97,  238, 24, 5 },
             currentScreen == LcdScreen::EffectUnison || curUnisonVoices > 1,
             currentScreen == LcdScreen::EffectUnison ? juce::Colour (0xffef4444) : kColCyan);

    // Performance Checkboxes + Chorus Depth Box
    drawPanelFrame ({ 24, 296, 170, 268 }, kColRecessBg, 5.0f);
    g.setColour (kColBorderSubtle);
    g.drawHorizontalLine (474, 34.0f, 184.0f);

    // Chorus Depth numeric readout (unified with other sliders)
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 9.5f, juce::Font::bold));
    g.setColour (kColCyanBright);
    g.drawText (juce::String (chorusDepthSlider.getValue(), 2), 148, 508, 38, 20, juce::Justification::centredRight);

    // ---- COLUMN 2: LCD + ENVELOPE + WAVEFORM MONITOR (x=212..588, y=82..574) ----
    drawPanelFrame ({ 212, 82, 376, 492 }, kColPanelBg);

    // Backlit Cyan Phosphor LCD Display
    const juce::Rectangle<int> lcdBox (220, 90, 360, 104);
    juce::ColourGradient lcdGrad (juce::Colour (0xff041d24), 220.0f, 90.0f,
                                  juce::Colour (0xff021217), 220.0f, 194.0f, false);
    g.setGradientFill (lcdGrad);
    g.fillRoundedRectangle (lcdBox.toFloat(), 5.0f);
    g.setColour (juce::Colour (0xff184b58));
    g.drawRoundedRectangle (lcdBox.toFloat().reduced (0.5f), 5.0f, 1.3f);

    const float cellW = static_cast<float> (lcdBox.getWidth() - 24) / 16.0f;
    const float cellH = 26.0f;
    const int rowStartY = lcdBox.getY() + 10;
    const int rowPitch  = 28;
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 16.5f, juce::Font::bold));

    for (int row = 0; row < 2; ++row)
    {
        const juce::String& rowText = (row == 0) ? lcd.line1 : lcd.line2;
        const float yPos = static_cast<float> (rowStartY + row * rowPitch);
        for (int col = 0; col < 16; ++col)
        {
            const float xPos = static_cast<float> (lcdBox.getX() + 12) + static_cast<float> (col) * cellW;
            const bool isCursor = (lcd.cursorRow == row && col >= lcd.cursorStart && col < lcd.cursorStart + lcd.cursorLen);
            if (isCursor)
            {
                g.setColour (kColCyan.withAlpha (0.24f));
                g.fillRect (xPos, yPos, cellW - 1.0f, cellH);
                g.setColour (kColCyanBright);
                g.fillRect (xPos, yPos + cellH - 2.0f, cellW - 1.0f, 2.0f);
            }
            g.setColour (isCursor ? juce::Colour (0xffecfeff) : kColCyanBright);
            g.drawText (rowText.substring (col, col + 1),
                        static_cast<int> (xPos), static_cast<int> (yPos),
                        static_cast<int> (std::ceil (cellW)), static_cast<int> (cellH),
                        juce::Justification::centred);
        }
    }

    // LCD Footer Separator & Status / Edit Hint
    g.setColour (juce::Colour (0xff0e3a46));
    g.drawHorizontalLine (lcdBox.getBottom() - 24, static_cast<float> (lcdBox.getX() + 10), static_cast<float> (lcdBox.getRight() - 10));

    if (currentScreen == LcdScreen::Default)
    {
        static const char* kSoloShortTags[3] = { "CONT", "LEGA", "RETR" };
        const juce::String soloTag = " [" + juce::String (kSoloShortTags[std::clamp (curEff.soloTriggerMode, 0, 2)]) + "]";
        const juce::String voiceSuffix = curEff.soloOn
            ? (curUnisonVoices > 1
                ? (" / " + juce::String (curUnisonVoices) + " MONO U" + juce::String (curUnisonVoices) + soloTag)
                : (" / 1 MONO" + soloTag))
            : (curUnisonVoices > 1
                ? (" / 64 U" + juce::String (curUnisonVoices))
                : ((curPreset.lineMode == 0 || curPreset.lineMode == 1) ? " / 64 SINGLE" : " / 64 DUAL"));
        const juce::String voicesStr = "VOICES ACTIVE: " + juce::String (activeVoices) + voiceSuffix;
        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 9.5f, juce::Font::bold));
        g.setColour (activeVoices > 0 ? kColCyanBright : kColCyan.withAlpha (0.78f));
        g.drawText (voicesStr, lcdBox.getX() + 10, lcdBox.getBottom() - 22, lcdBox.getWidth() - 20, 18,
                    juce::Justification::centred, false);
    }
    else
    {
        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 9.2f, juce::Font::bold));
        const juce::String hintStr = (currentScreen == LcdScreen::Name)
            ? "TYPE TO RENAME | ENTER=DONE"
            : "EFFECT PARAMETER EDIT";
        g.setColour (currentScreen == LcdScreen::Name ? kColCyanBright : kColCyan.withAlpha (0.72f));
        g.drawText (hintStr, lcdBox.getX() + 10, lcdBox.getBottom() - 22, 176, 18, juce::Justification::centredLeft);
    }

    // ---- COLUMN 3: PARAMETER PANEL (x=598..1264, y=82..574) ----
    drawPanelFrame ({ 598, 82, 666, 492 }, kColPanelBg);
    drawBlackBadge (608, 90, 96, 18, "PARAMETER");

    // Line mode status & mute/mirror note
    juce::String statusNote;
    if (activeLine == 1 && curPreset.lineMode == 0)      statusNote = "(MUTED IN LINE 1)  ";
    else if (activeLine == 1 && curPreset.lineMode == 2) statusNote = "(MIRRORS L1 IN 1+1')  ";
    else if (activeLine == 0 && curPreset.lineMode == 1) statusNote = "(MUTED IN LINE 2)  ";

    if (statusNote.isNotEmpty())
    {
        g.setColour (kColAmber.withAlpha (0.85f));
        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 9.0f, juce::Font::bold));
        g.drawText (statusNote, 846, 90, 190, 18, juce::Justification::centredLeft);
    }

    g.setColour (kColTextMuted);
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 10.0f, juce::Font::plain));
    g.drawText (CZ1Engine::getLineModeName (curPreset.lineMode), 1040, 90, 214, 18, juce::Justification::centredRight);

    // Top Hardware Switch Bar (x=608, y=116, w=646, h=72)
    drawPanelFrame ({ 608, 116, 646, 72 }, kColCardBg, 5.0f);

    // NAME LED
    drawLed (g, { 635, 126, 24, 5 }, currentScreen == LcdScreen::Name);

    // LINE SELECT 4 Mode LEDs: 1, 2, 1+2', 1+1'
    const int modes[4] = { 0, 1, 3, 2 };
    const char* modeLbls[4] = { "1", "2", "1+2'", "1+1'" };
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 7.8f, juce::Font::bold));
    for (int m = 0; m < 4; ++m)
    {
        const int lx = 686 + m * 23;
        drawLed (g, { lx, 124, 18, 5 }, curPreset.lineMode == modes[m]);
        g.setColour (kColTextMuted);
        g.drawText (modeLbls[m], lx - 2, 130, 22, 10, juce::Justification::centred);
    }

    // MODULATION Box (RING / NOISE)
    g.setColour (juce::Colour (0xff101621));
    g.fillRoundedRectangle (786.0f, 120.0f, 136.0f, 64.0f, 4.0f);
    g.setColour (juce::Colour (0xff2b3547));
    g.drawRoundedRectangle (786.0f, 120.0f, 136.0f, 64.0f, 4.0f, 1.0f);
    g.setColour (kColTextMuted);
    g.setFont (juce::FontOptions (8.0f, juce::Font::bold));
    g.drawText ("MODULATION", 786, 121, 136, 11, juce::Justification::centred);

    const bool isRing  = ((curPreset.lines[0].rawWord >> 5) & 1) != 0;
    const bool isNoise = ((curPreset.lines[0].rawWord >> 3) & 3) == 3;
    drawLed (g, { 811, 135, 22, 5 }, isRing);
    drawLed (g, { 875, 135, 22, 5 }, isNoise);

    // OCTAVE Box (-1 / 0 / +1)
    g.setColour (juce::Colour (0xff101621));
    g.fillRoundedRectangle (930.0f, 120.0f, 136.0f, 64.0f, 4.0f);
    g.setColour (juce::Colour (0xff2b3547));
    g.drawRoundedRectangle (930.0f, 120.0f, 136.0f, 64.0f, 4.0f, 1.0f);
    g.setColour (kColTextMuted);
    g.setFont (juce::FontOptions (8.0f, juce::Font::bold));
    g.drawText ("OCTAVE", 930, 121, 136, 11, juce::Justification::centred);

    for (int i = 0; i < 3; ++i)
        drawLed (g, { 944 + i * 42, 135, 22, 5 }, curPreset.octave == (i - 1));

    // PARAM COPY & INIT amber indicators
    drawLed (g, { 1107, 126, 24, 5 }, false, kColAmber);
    drawLed (g, { 1195, 126, 24, 5 }, false, kColAmber);

    // ---- LEFT SUB-COLUMN: ACTIVE LINE VOICE PATH (x=608, y=196, w=368, h=368) ----
    drawPanelFrame ({ 608, 196, 368, 368 }, kColCardBg, 5.0f);

    // 1. DCO Card (x=616, y=204, w=352, h=198)
    drawPanelFrame ({ 616, 204, 352, 198 }, kColInnerCardBg, 4.0f);
    g.setColour (kColTextPrimary);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("DCO " + juce::String (activeLine + 1), 624, 208, 52, 16, juce::Justification::centredLeft);

    const auto& curLine = curPreset.lines[activeLine];
    const int w1 = chipWaveToPanelWave (curLine.wave1, curLine.window);
    const bool hasW2 = ((curLine.rawWord >> 9) & 1) != 0;
    const int w2 = hasW2 ? chipWaveToPanelWave (curLine.wave2, curLine.window) : 0;
    const juce::String wavePairStr = juce::String (getPanelWaveName (w1)) +
        (w2 > 0 ? (" + " + juce::String (getPanelWaveName (w2))) : "");
    g.setColour (kColCyan.withAlpha (0.85f));
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 9.0f, juce::Font::bold));
    g.drawText (wavePairStr, 678, 208, 218, 16, juce::Justification::centredLeft, true);

    // DCO Velocity strip
    g.setColour (juce::Colour (0xff121926));
    g.fillRoundedRectangle (622.0f, 344.0f, 340.0f, 52.0f, 3.0f);
    g.setColour (kColBorderSubtle);
    g.drawRoundedRectangle (622.0f, 344.0f, 340.0f, 52.0f, 3.0f, 1.0f);

    g.setColour (kColTextPrimary);
    g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
    g.drawText ("DCO PITCH ENV VELOCITY", 632, 353, 210, 14, juce::Justification::centredLeft);
    g.setColour (kColTextDim);
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 8.5f, juce::Font::plain));
    g.drawText ("Scales DCO " + juce::String (activeLine + 1) + " 8-step pitch envelope", 632, 369, 220, 14, juce::Justification::centredLeft);

    // Inline VEL readout to the left of dcoVelKnob (fits cleanly inside the 52px strip)
    g.setColour (kColTextMuted);
    g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
    g.drawText ("VEL", 858, 354, 42, 14, juce::Justification::centredRight);
    g.setColour (kColCyanBright);
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 10.5f, juce::Font::bold));
    g.drawText (fmt2 (static_cast<int> (std::round (dcoVelKnob.getValue()))), 858, 369, 42, 16, juce::Justification::centredRight);

    // 2. DCW Card (x=616, y=410, w=152, h=146)
    drawPanelFrame ({ 616, 410, 152, 146 }, kColInnerCardBg, 4.0f);
    g.setColour (kColTextPrimary);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("DCW " + juce::String (activeLine + 1), 624, 415, 68, 16, juce::Justification::centredLeft);
    drawKnobWithCaption (g, dcwKfKnob,  "KEY FOL");
    drawKnobWithCaption (g, dcwVelKnob, "VELOCITY");

    // 3. DCA Card (x=776, y=410, w=192, h=146)
    drawPanelFrame ({ 776, 410, 192, 146 }, kColInnerCardBg, 4.0f);
    g.setColour (kColTextPrimary);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("DCA " + juce::String (activeLine + 1), 784, 415, 68, 16, juce::Justification::centredLeft);
    drawKnobWithCaption (g, dcaLevelKnob, "LEVEL");
    drawKnobWithCaption (g, dcaVelKnob,   "VELOCITY");
    drawKnobWithCaption (g, dcaKfKnob,    "KEY FOL");

    // ---- RIGHT SUB-COLUMN: TONE-WIDE SHARED SECTIONS (x=984, y=196, w=270, h=368) ----
    drawPanelFrame ({ 984, 196, 270, 368 }, kColCardBg, 5.0f);

    // 1. DETUNE Card (x=992, y=204, w=254, h=114)
    drawPanelFrame ({ 992, 204, 254, 114 }, kColInnerCardBg, 4.0f);
    g.setColour (kColTextPrimary);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("DETUNE", 1000, 209, 58, 16, juce::Justification::centredLeft);

    const juce::String detStr = juce::String (curDet.sign < 0 ? "-" : "+")
        + juce::String (curDet.oct) + "o " + fmt2 (curDet.note) + "st " + fmt2 (curDet.fine) + "f";
    g.setColour (kColCyan.withAlpha (0.85f));
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 9.0f, juce::Font::bold));
    g.drawText (detStr, 1060, 209, 126, 16, juce::Justification::centredLeft);

    drawKnobWithCaption (g, detuneOctKnob,  "OCTAVE");
    drawKnobWithCaption (g, detuneNoteKnob, "NOTE");
    drawKnobWithCaption (g, detuneFineKnob, "FINE");

    // 2. VIBRATO Card (x=992, y=326, w=254, h=136)
    drawPanelFrame ({ 992, 326, 254, 136 }, kColInnerCardBg, 4.0f);
    g.setColour (kColTextPrimary);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("VIBRATO", 1000, 331, 90, 16, juce::Justification::centredLeft);
    drawKnobWithCaption (g, vibDelayKnob, "DELAY");
    drawKnobWithCaption (g, vibRateKnob,  "RATE");
    drawKnobWithCaption (g, vibDepthKnob, "DEPTH");

    // 3. DCW DEPTH OFFSET Card (x=992, y=470, w=254, h=86)
    drawPanelFrame ({ 992, 470, 254, 86 }, kColInnerCardBg, 4.0f);
    g.setColour (kColTextPrimary);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.drawText ("DCW DEPTH OFFSET", 1000, 475, 160, 16, juce::Justification::centredLeft);

    g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
    g.setColour (kColTextPrimary);
    g.drawText ("DCW 1", 1000, 498, 42, 20, juce::Justification::centredLeft);
    g.setColour (curPreset.lineMode == 2 ? kColTextDim : kColTextPrimary);
    g.drawText ("DCW 2", 1000, 526, 42, 20, juce::Justification::centredLeft);

    const float shownDcw2Off = (curPreset.lineMode == 2) ? dcw1Off : dcw2Off;
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 9.5f, juce::Font::bold));
    g.setColour (kColCyanBright);
    g.drawText ((dcw1Off >= 0.0f ? "+" : "") + juce::String (static_cast<int> (std::round (dcw1Off * 100.0f))) + "%",
                1198, 498, 42, 20, juce::Justification::centredRight);
    g.setColour (curPreset.lineMode == 2 ? kColTextDim : kColCyanBright);
    g.drawText ((shownDcw2Off >= 0.0f ? "+" : "") + juce::String (static_cast<int> (std::round (shownDcw2Off * 100.0f))) + "%",
                1198, 526, 42, 20, juce::Justification::centredRight);

    // ---- PERFORMANCE CONTROL STRIP (x=16..1264, y=582..616) ----
    drawPanelFrame ({ 16, 582, kBaseWidth - 32, 34 }, kColPanelBg, 5.0f);
    g.setColour (kColBorderSubtle);
    g.drawVerticalLine (432, 588.0f, 610.0f);
    g.drawVerticalLine (848, 588.0f, 610.0f);

    g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
    g.setColour (kColTextPrimary);
    g.drawText ("PITCH BEND", 28, 583, 82, 32, juce::Justification::centredLeft);
    const float bendSt = curEff.pitchBend * static_cast<float> (curEff.bendRange);
    g.setColour (kColCyanBright);
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 10.5f, juce::Font::bold));
    g.drawText ((bendSt >= 0.0f ? "+" : "") + juce::String (bendSt, 1) + " st", 362, 583, 60, 32, juce::Justification::centredRight);

    g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
    g.setColour (curEff.modulationOn ? kColTextPrimary : kColTextDim);
    g.drawText ("MOD WHEEL", 446, 583, 82, 32, juce::Justification::centredLeft);
    g.setColour (curEff.modulationOn ? kColAmber : kColTextDim);
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 10.5f, juce::Font::bold));
    const juce::String mwStr = fmt2 (static_cast<int> (std::round (curEff.modWheel * 99.0f))) + (curEff.modulationOn ? "" : " (OFF)");
    g.drawText (mwStr, 768, 583, 70, 32, juce::Justification::centredRight);

    g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
    g.setColour (kColTextPrimary);
    g.drawText ("AFTER TOUCH", 862, 583, 86, 32, juce::Justification::centredLeft);
    g.setColour (kColEmerald);
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 10.5f, juce::Font::bold));
    g.drawText (juce::String (static_cast<int> (std::round (curEff.afterTouch * 127.0f))), 1184, 583, 36, 32, juce::Justification::centredRight);
}

void CZ1AudioProcessorEditor::paintContentOverlay (juce::Graphics& g)
{
    if (isDraggingFile)
    {
        g.setColour (juce::Colour (0xd8021920));
        g.fillAll();
        g.setColour (kColCyan);
        g.drawRoundedRectangle (12.0f, 12.0f, static_cast<float> (kBaseWidth - 24), static_cast<float> (kBaseHeight - 24), 8.0f, 2.5f);
        g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
        g.drawText ("DROP .SYX / .BIN BANK, .XML PRESET OR .WAV WAVETABLE", 0, kBaseHeight / 2 - 20, kBaseWidth, 32, juce::Justification::centred);
    }
}

void CZ1AudioProcessorEditor::resized()
{
    contentComponent.setBounds (0, 0, kBaseWidth, kBaseHeight);
    contentComponent.setTransform (juce::AffineTransform::scale (currentUiScale));
    layoutContent();
}

void CZ1AudioProcessorEditor::layoutContent()
{
    // Top Header Controls (logical width = 1280)
    presetLabel.setBounds      (290, 12, 310, 16);
    presetSelector.setBounds   (290, 30, 310, 28);
    loadSyxButton.setBounds    (608, 30, 84, 28);
    saveSyxButton.setBounds    (698, 30, 84, 28);
    loadPresetButton.setBounds (792, 30, 64, 28);
    savePresetButton.setBounds (862, 30, 64, 28);
    initBankButton.setBounds   (936, 30, 80, 28);
    volumeLabel.setBounds      (1040, 12, 222, 16);
    volumeSlider.setBounds     (1040, 34, 172, 20);

    // Column 1: EFFECT Section
    effectPortamentoBtn.setBounds (32,  129, 73, 42);
    effectGlideBtn.setBounds      (113, 129, 73, 42);
    effectBendRangeBtn.setBounds  (32,  188, 73, 42);
    effectMwAtBtn.setBounds       (113, 188, 73, 42);
    effectUnisonBtn.setBounds     (32,  247, 154, 34);

    soloToggle.setBounds          (34, 306, 98, 26);
    soloModeBtn.setBounds         (136, 308, 48, 22);
    modulationToggle.setBounds    (34, 338, 150, 26);
    portamentoToggle.setBounds    (34, 370, 150, 26);
    glideToggle.setBounds         (34, 402, 150, 26);
    chorusButton.setBounds        (34, 434, 150, 26);
    chorusDepthLabel.setBounds    (34, 486, 150, 16);
    chorusDepthSlider.setBounds   (32, 508, 114, 20);

    // Column 2: LCD Inline Controls + Envelope Editor + Waveform Monitor
    lcdDecBtn.setBounds  (400, 171, 24, 18);
    lcdIncBtn.setBounds  (427, 171, 24, 18);
    lcdNextBtn.setBounds (455, 171, 60, 18);
    lcdHomeBtn.setBounds (520, 171, 50, 18);

    envelopeEditor.setBounds  (220, 202, 360, 206);
    waveformMonitor.setBounds (220, 414, 360, 152);

    // Column 3: PARAMETER Header & Top Hardware Switch Bar
    lineFocusBtns[0].setBounds (712, 88, 62, 22);
    lineFocusBtns[1].setBounds (778, 88, 62, 22);

    nameBtn.setBounds       (618, 138, 58, 42);
    lineSelectBtn.setBounds (684, 143, 94, 37);
    ringBtn.setBounds       (794, 144, 56, 35);
    noiseBtn.setBounds      (858, 144, 56, 35);
    octaveBtns[0].setBounds (937, 144, 36, 35);
    octaveBtns[1].setBounds (979, 144, 36, 35);
    octaveBtns[2].setBounds (1021, 144, 36, 35);
    paramCopyBtn.setBounds  (1076, 138, 86, 42);
    initToneBtn.setBounds   (1170, 138, 74, 42);

    // Column 3 Left: DCO / DCW / DCA
    dcoEnvJumpBtn.setBounds (900, 207, 60, 18);
    wave1Selector.setBounds (622, 230, 340, 52);
    wave2Selector.setBounds (622, 286, 340, 52);
    dcoVelKnob.setBounds    (908, 349, 42, 42);

    dcwEnvJumpBtn.setBounds (700, 414, 60, 18);
    dcwKfKnob.setBounds     (632, 456, 52, 52);
    dcwVelKnob.setBounds    (700, 456, 52, 52);

    dcaEnvJumpBtn.setBounds (900, 414, 60, 18);
    dcaLevelKnob.setBounds  (786, 456, 50, 50);
    dcaVelKnob.setBounds    (846, 456, 50, 50);
    dcaKfKnob.setBounds     (906, 456, 50, 50);

    // Column 3 Right: DETUNE / VIBRATO / DCW DEPTH OFFSET
    detunePlusBtn.setBounds  (1192, 208, 22, 18);
    detuneMinusBtn.setBounds (1217, 208, 22, 18);
    detuneOctKnob.setBounds  (1010, 236, 50, 50);
    detuneNoteKnob.setBounds (1094, 236, 50, 50);
    detuneFineKnob.setBounds (1178, 236, 50, 50);

    vibratoWaveSelector.setBounds (1000, 352, 238, 24);
    vibDelayKnob.setBounds        (1010, 384, 48, 48);
    vibRateKnob.setBounds         (1095, 384, 48, 48);
    vibDepthKnob.setBounds        (1180, 384, 48, 48);

    dcwOffsetZeroBtn.setBounds (1194, 474, 44, 16);
    dcw1OffsetSlider.setBounds (1046, 498, 148, 20);
    dcw2OffsetSlider.setBounds (1046, 526, 148, 20);

    // Performance Bar
    pitchBendSlider.setBounds  (114, 588, 244, 22);
    modWheelSlider.setBounds   (532, 588, 232, 22);
    afterTouchSlider.setBounds (952, 588, 226, 22);
    atZeroBtn.setBounds        (1226, 588, 26, 22);

    // Bottom 88-Key Piano Keyboard (52 white keys * 21px = 1092px)
    const int kbdW = 1094;
    keyboardComponent.setBounds ((kBaseWidth - kbdW) / 2, 624, kbdW, 78);
}
