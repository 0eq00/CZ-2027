/*
  ==============================================================================
    PluginEditor.h
    Casio CZ-1 Phase Distortion Synthesizer Audio Processor Editor
    Modern dark studio hardware console strictly faithful to the Casio CZ-1
    architecture (NEC uPD933 8 waveforms, 8-step Rate/Level envelopes,
    DCO/DCW/DCA per line, Detune, Vibrato, Effect section, Live PD Scope).
  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <array>
#include <functional>
#include <memory>

class CZ1AudioProcessorEditor : public juce::AudioProcessorEditor,
                                private juce::Timer,
                                public juce::FileDragAndDropTarget
{
public:
    explicit CZ1AudioProcessorEditor (CZ1AudioProcessor&);
    ~CZ1AudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void timerCallback() override;
    bool keyPressed (const juce::KeyPress& key) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    void refreshPresetList();

private:
    enum class LcdScreen
    {
        Default = 0,
        Name,
        EffectPortamento,
        EffectGlide,
        EffectBendRange,
        EffectMwAt,
        EffectUnison,
        EffectSolo
    };

    enum class EnvTarget
    {
        Dco1 = 0,
        Dcw1,
        Dca1,
        Dco2,
        Dcw2,
        Dca2
    };

    struct LcdDisplayState
    {
        juce::String line1;
        juce::String line2;
        int cursorRow = -1;
        int cursorStart = 0;
        int cursorLen = 0;
    };

    // Custom dark cyan studio LookAndFeel
    struct CZ1LookAndFeel : public juce::LookAndFeel_V4
    {
        CZ1LookAndFeel();

        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
        void drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                   const juce::Colour& backgroundColour,
                                   bool shouldDrawButtonAsHighlighted,
                                   bool shouldDrawButtonAsDown) override;
        void drawButtonText (juce::Graphics& g, juce::TextButton& button,
                             bool shouldDrawButtonAsHighlighted,
                             bool shouldDrawButtonAsDown) override;
        void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                               float sliderPosProportional, float rotaryStartAngle,
                               float rotaryEndAngle, juce::Slider& slider) override;
        void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                               float sliderPos, float minSliderPos, float maxSliderPos,
                               juce::Slider::SliderStyle style, juce::Slider& slider) override;
        void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override;
        void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                           int buttonX, int buttonY, int buttonW, int buttonH,
                           juce::ComboBox& box) override;
    };

    class ScaledContentComponent : public juce::Component
    {
    public:
        explicit ScaledContentComponent (CZ1AudioProcessorEditor& ownerEditor) : owner (ownerEditor) {}

        void paint (juce::Graphics& g) override             { owner.paintContent (g); }
        void paintOverChildren (juce::Graphics& g) override { owner.paintContentOverlay (g); }
        void mouseDown (const juce::MouseEvent& e) override { owner.handleContentMouseDown (e); }
        void mouseMove (const juce::MouseEvent& e) override { owner.handleContentMouseMove (e); }
        void mouseExit (const juce::MouseEvent&) override   { owner.handleContentMouseExit(); }

    private:
        CZ1AudioProcessorEditor& owner;
    };

    class SpringReturnSlider : public juce::Slider
    {
    public:
        std::function<void()> onMouseRelease;
        void mouseUp (const juce::MouseEvent& e) override
        {
            juce::Slider::mouseUp (e);
            if (onMouseRelease)
                onMouseRelease();
        }
    };

    // Authentic 8-waveform Casio CZ-1 DCO selector (SAW, SQR, PLS, D.SIN, SAW-P, RES I/II/III)
    class WaveformSelectorComponent : public juce::Component
    {
    public:
        WaveformSelectorComponent (const juce::String& titleText, bool allowOffOption);

        void setSelectedWave (int panelWave);
        void setDisableReso (bool shouldDisable);
        int  getSelectedWave() const noexcept { return selectedWave; }

        std::function<void (int)> onWaveSelected;

        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent& e) override;

    private:
        juce::Rectangle<int> getWaveButtonBounds (int index0to7) const;
        juce::Rectangle<int> getOffButtonBounds() const;

        juce::String title;
        bool allowOff = false;
        bool disableReso = false;
        int  selectedWave = 1; // 0=Off (when allowOff), 1..8
    };

    // Authentic 4-waveform Casio CZ-1 Vibrato LFO selector (TRI, SAW+, SAW-, SQR)
    class VibratoWaveSelectorComponent : public juce::Component
    {
    public:
        void setWave (int wave1to4);
        int  getWave() const noexcept { return selectedWave; }

        std::function<void (int)> onWaveSelected;

        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent& e) override;

    private:
        int selectedWave = 1; // 1..4
    };

    // Interactive 8-Step Casio CZ-1 Rate / Level Envelope Editor
    class EnvelopeEditorComponent : public juce::Component
    {
    public:
        EnvelopeEditorComponent();

        void setTarget (EnvTarget target);
        EnvTarget getTarget() const noexcept { return activeTarget; }
        void setEnvelope (const EnvelopeDef& env);

        std::function<void (EnvTarget)> onTargetChanged;
        std::function<void (const EnvelopeDef&)> onEnvelopeChanged;
        std::function<void (bool)> onInlineEditStateChanged;

        void paint (juce::Graphics& g) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent& e) override;
        void mouseDoubleClick (const juce::MouseEvent& e) override;
        void mouseMove (const juce::MouseEvent& e) override;
        void mouseDrag (const juce::MouseEvent& e) override;
        void mouseUp (const juce::MouseEvent& e) override;

    private:
        int envKind() const noexcept; // 0=DCO, 1=DCW, 2=DCA
        int toPanelRate (uint8_t b) const noexcept;
        uint8_t toSysexRate (int r) const noexcept;
        int toPanelLevel (uint8_t b) const noexcept;
        uint8_t toSysexLevel (int l) const noexcept;

        juce::Rectangle<float> getPlotArea() const;
        juce::Rectangle<int>   getFooterCellArea (int stepIdx) const;
        juce::Rectangle<int>   getRateReadoutBounds() const;
        juce::Rectangle<int>   getLevelReadoutBounds() const;
        juce::Point<float>     getNodePosition (int stepIdx) const;

        void updateStepValues (int stepIdx, int nextRate, int nextLevel);
        void syncStepSliders();
        void beginInlineEdit (bool isLevelField);
        void finishInlineEdit (bool commit);

        EnvTarget activeTarget = EnvTarget::Dcw1;
        EnvelopeDef currentEnv {};
        int selectedStep = 0; // 0..7
        int draggingStep = -1;
        juce::Point<float> dragStartPos;
        int dragStartRate = 50;
        int dragStartLevel = 50;

        std::array<juce::TextButton, 6> tabButtons;
        juce::TextButton susButton { "SUS" };
        juce::TextButton endButton { "END" };
        juce::Slider stepRateSlider;
        juce::Slider stepLevelSlider;
        juce::TextEditor inlineValueEditor;
        bool inlineEditActive = false;
        bool inlineEditIsLevel = false;
    };

    // Dual-mode Live Oscilloscope, NEC uPD933 PD Shape Monitor & Per-Line Wavetable Source Bar
    class WaveformMonitorComponent : public juce::Component
    {
    public:
        explicit WaveformMonitorComponent (CZ1AudioProcessor& proc);

        void setActiveLineContext (int lineIndex, int lineMode, const PresetLine& line, float dcwOffset);
        void tick();

        std::function<void (int)> onLineSelectRequested;
        std::function<void (const juce::String&, const juce::String&)> onStatusFlash;

        void paint (juce::Graphics& g) override;
        void resized() override;

    private:
        void computePdPreview();
        void updateSourceButtonStyles();
        void setLineSourceParam (int lineIdx, CZ1Engine::OscSource src);
        void setLinePositionParam (int lineIdx, float pos0to1);

        CZ1AudioProcessor& processor;
        PresetLine activeLine {};
        int activeLineIdx = 0;
        int currentLineMode = 0;
        float dcwDepthOffset = 0.0f;
        bool liveMode = true;

        std::array<CZ1Engine::OscSource, 2> lineSources { CZ1Engine::OscSource::InternalSine, CZ1Engine::OscSource::InternalSine };
        std::array<int, 2> lineWtFrames { 0, 0 };
        juce::String activeWtName;
        float activeWtPosition = 0.0f;
        bool mirrorsLine1 = false;

        std::array<float, CZ1AudioProcessor::kScopeBufferSize> liveSamples {};
        std::array<float, 256> pdPreview {};
        float smoothedLivePeak = 0.08f;

        juce::TextButton lineToggleBtn { "LINE 1" };
        juce::TextButton modeToggleBtn { "LIVE" };
        juce::TextButton srcSineBtn    { "INT (SINE)" };
        juce::TextButton srcWtBtn      { "WAVETABLE" };
        juce::TextButton loadWavBtn    { "LOAD .WAV" };
        juce::Slider     wtPosSlider;
        std::unique_ptr<juce::FileChooser> wtFileChooser;
    };

    // Helper methods
    LcdDisplayState buildLcdState() const;
    void syncControlsFromEngine();
    void updateLcdInlineControls();
    void setEditingLine (int lineIdx, bool syncEnvTab = true);
    void selectEnvTarget (EnvTarget target);
    void applyEffectAdjust (int delta);
    void cycleEffectField();
    void onLineSelectClicked();
    void onRingClicked();
    void onNoiseClicked();
    void onParamCopyClicked();
    void onInitToneClicked();
    void showFlash (const juce::String& l1, const juce::String& l2, int ticks = 40);
    void drawLed (juce::Graphics& g, juce::Rectangle<int> bounds, bool lit,
                  juce::Colour litColour = juce::Colour (0xffef4444));
    void configureRotaryKnob (juce::Slider& slider, double minVal, double maxVal,
                              double stepVal, double defaultVal, bool bipolar = false);
    enum class InlineValueMode
    {
        Integer = 0,
        Percent,
        Decimal
    };

    struct InlineEditableTarget
    {
        juce::Slider* slider = nullptr;
        juce::Rectangle<int> hitBounds;
        juce::Rectangle<int> editorBounds;
        InlineValueMode mode = InlineValueMode::Integer;
    };

    static constexpr int kBaseWidth  = 1280;
    static constexpr int kBaseHeight = 710;
    static constexpr std::array<float, 11> kUiScalePresets = {{
        0.70f, 0.80f, 0.90f, 1.00f, 1.10f, 1.20f, 1.30f, 1.40f, 1.50f, 1.75f, 2.00f
    }};

    static juce::Rectangle<int> getLogoMenuBounds() noexcept { return { 12, 16, 208, 48 }; }

    void applyUiScale (float newScale, bool updateWindowSize = true);
    void showUiScaleMenu();
    void layoutContent();
    void paintContent (juce::Graphics& g);
    void paintContentOverlay (juce::Graphics& g);
    void handleContentMouseDown (const juce::MouseEvent& event);
    void handleContentMouseMove (const juce::MouseEvent& event);
    void handleContentMouseExit();

    void styleHardwareButton (juce::TextButton& btn, bool active = false);
    void syncKeyboardFocusForScreen();
    bool findInlineTargetAt (juce::Point<int> pos, InlineEditableTarget& outTarget) const;
    void beginInlineEdit (const InlineEditableTarget& target);
    void finishInlineEdit (bool commit);

    CZ1LookAndFeel customLookAndFeel;
    CZ1AudioProcessor& audioProcessor;
    ScaledContentComponent contentComponent;
    juce::MidiKeyboardComponent keyboardComponent;

    // Header Controls
    juce::Label      presetLabel;
    juce::ComboBox   presetSelector;
    juce::TextButton loadSyxButton    { "Load .SYX" };
    juce::TextButton saveSyxButton    { "Save .SYX" };
    juce::TextButton loadPresetButton { "Load" };
    juce::TextButton savePresetButton { "Save" };
    juce::TextButton initBankButton   { "Init Bank" };
    juce::Label      volumeLabel;
    juce::Slider     volumeSlider;

    // Column 1: EFFECT Section
    juce::TextButton   effectPortamentoBtn { "PORTA-\nMENTO" };
    juce::TextButton   effectGlideBtn      { "GLIDE" };
    juce::TextButton   effectBendRangeBtn  { "BEND\nRANGE" };
    juce::TextButton   effectMwAtBtn       { "M.WHEEL\n/A.TOUCH" };
    juce::TextButton   effectUnisonBtn     { "UNISON" };
    juce::ToggleButton soloToggle          { "SOLO" };
    juce::TextButton   soloModeBtn         { "CONT" };
    juce::ToggleButton modulationToggle    { "MODULATION" };
    juce::ToggleButton portamentoToggle    { "PORTAMENTO" };
    juce::ToggleButton glideToggle         { "GLIDE" };
    juce::ToggleButton chorusButton        { "STEREO CHORUS" };
    juce::Label        chorusDepthLabel;
    juce::Slider       chorusDepthSlider;

    // Column 2: LCD Inline Controls + 8-Step Envelope Editor + PD Waveform Monitor
    juce::TextButton lcdDecBtn  { "-" };
    juce::TextButton lcdIncBtn  { "+" };
    juce::TextButton lcdNextBtn { "FIELD" };
    juce::TextButton lcdHomeBtn { "HOME" };
    EnvelopeEditorComponent  envelopeEditor;
    WaveformMonitorComponent waveformMonitor;

    // Column 3: PARAMETER Section - Top Switch Bar
    std::array<juce::TextButton, 2> lineFocusBtns;
    juce::TextButton nameBtn       { "NAME" };
    juce::TextButton lineSelectBtn { "LINE\nSELECT" };
    juce::TextButton ringBtn       { "RING" };
    juce::TextButton noiseBtn      { "NOISE" };
    std::array<juce::TextButton, 3> octaveBtns; // -1, 0, +1
    juce::TextButton paramCopyBtn  { "PARAM\nCOPY" };
    juce::TextButton initToneBtn   { "INIT" };

    // Column 3 Left: Active Line Synth Path (DCO / DCW / DCA)
    juce::TextButton dcoEnvJumpBtn { "DCO ENV" };
    juce::TextButton dcwEnvJumpBtn { "DCW ENV" };
    juce::TextButton dcaEnvJumpBtn { "DCA ENV" };
    WaveformSelectorComponent wave1Selector { "WAVEFORM 1 (FIRST)", false };
    WaveformSelectorComponent wave2Selector { "WAVEFORM 2 (SECOND)", true };
    juce::Slider dcoVelKnob;
    juce::Slider dcwKfKnob;
    juce::Slider dcwVelKnob;
    juce::Slider dcaLevelKnob;
    juce::Slider dcaVelKnob;
    juce::Slider dcaKfKnob;

    // Column 3 Right: Tone-Wide Shared Sections (DETUNE / VIBRATO / DCW DEPTH OFFSET)
    juce::TextButton detunePlusBtn  { "+" };
    juce::TextButton detuneMinusBtn { "-" };
    juce::Slider detuneOctKnob;
    juce::Slider detuneNoteKnob;
    juce::Slider detuneFineKnob;

    VibratoWaveSelectorComponent vibratoWaveSelector;
    juce::Slider vibDelayKnob;
    juce::Slider vibRateKnob;
    juce::Slider vibDepthKnob;

    juce::TextButton dcwOffsetZeroBtn { "ZERO" };
    juce::Slider dcw1OffsetSlider;
    juce::Slider dcw2OffsetSlider;

    // Bottom Performance Strip
    SpringReturnSlider pitchBendSlider;
    juce::Slider       modWheelSlider;
    juce::Slider       afterTouchSlider;
    juce::TextButton   atZeroBtn { "0" };

    // APVTS Attachments
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> volumeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> chorusAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> chorusDepthAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> dcw1OffsetAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> dcw2OffsetAttachment;

    // Editor Interactive State
    LcdScreen currentScreen = LcdScreen::Default;
    int activeLine = 0;   // 0 = Line 1, 1 = Line 2
    int mwPage = 0;       // 0 = MOD.WHEEL, 1 = MOD.AFTER TOUCH, 2 = AMP.AFTER TOUCH
    int unisonPage = 0;   // 0 = VOICES, 1 = DETUNE, 2 = MIX, 3 = SPREAD, 4 = WT SPREAD
    int cursorField = 0;

    int flashTicks = 0;
    juce::String flashLine1;
    juce::String flashLine2;

    juce::TextEditor inlineValueEditor;
    InlineEditableTarget activeInlineTarget {};
    bool inlineEditActive = false;

    std::unique_ptr<juce::FileChooser> fileChooser;
    bool isDraggingFile = false;
    int lastPresetCount = -1;
    int lastProgramIndex = -1;
    uint64_t lastStateRevision = 0;
    juce::String lastBankName;
    CZ1Engine::EffectSettings lastObservedEffect;
    int   lastObservedUnisonVoices = 1;
    float lastObservedUnisonDetune = 0.25f;
    float lastObservedUnisonMix = 0.75f;
    float lastObservedUnisonSpread = 0.50f;
    float lastObservedUnisonWtSpread = 0.0f;
    float currentUiScale = 1.0f;
    bool isLogoHovered = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CZ1AudioProcessorEditor)
};
