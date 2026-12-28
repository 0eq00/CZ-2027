// license:BSD-3-Clause
// copyright-holders:Devin Acker
// Ported from MAME (upd933.cpp / upd933.h)
/*
  ==============================================================================
    CZ1Engine.h
    Casio CZ-1 Phase Distortion Sound Engine
    Based on NEC uPD933 emulation from MAME (Devin Acker)
  ==============================================================================
*/

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "CZ1SysExParser.h"

class CZ1Engine
{
public:
    static constexpr uint32_t NATIVE_RATE = 40000;
    static constexpr unsigned NOTE_SHIFT = 9;
    static constexpr unsigned PITCH_SHIFT = 20;
    static constexpr unsigned PITCH_FINE_SHIFT = 12;
    static constexpr unsigned VOLUME_SHIFT = 12;
    static constexpr unsigned ENV_DCA_SHIFT = 16;
    static constexpr unsigned ENV_DCW_SHIFT = 16;
    static constexpr unsigned ENV_DCO_SHIFT = 11;

    static constexpr int WAVETABLE_FRAME_SIZE = 2048;
    static constexpr int WAVETABLE_MAX_FRAMES = 256;

    enum class OscSource : int
    {
        InternalSine = 0,
        Wavetable = 1
    };

    struct WavetableSlot
    {
        std::vector<float> samples; // numFrames * WAVETABLE_FRAME_SIZE mono samples in [-1.0, 1.0]
        int numFrames = 0;
        std::string name = "No WAV Loaded";
        bool valid = false;

        float sampleInterpolated(float phaseNorm0to1, float position0to1) const noexcept;
    };

    struct WavetableRenderContext
    {
        bool enabled = false;
        const WavetableSlot* slot = nullptr;
        float position = 0.0f;
    };

    struct Envelope
    {
        uint8_t  direction = 0; // 0 = up, 1 = down
        uint8_t  sustain = 1;   // 1 = sustain level held
        uint8_t  irq = 0;
        uint32_t rate = 0;
        uint32_t target = 0;
        uint32_t current = 0;

        void update();
    };

    struct Voice
    {
        uint8_t  wave[2] = {0, 0};
        uint8_t  window = 0;
        uint8_t  ringMod = 0;
        uint8_t  pitchMod = 0;
        uint8_t  muteOther = 0;
        uint16_t pitch = 0; // 7.9 fixed point
        uint32_t position = 0;
        uint32_t pitchStep = 0;
        uint16_t dcwLimit = 0;
        int16_t  pmLevel = 0;

        void reset();
    };

    struct VoicePairDef
    {
        int chipIndex = 0; // 0..15
        int v1 = 7;        // Line 1 voice (odd)
        int v2 = 2;        // Line 2 voice (even)
    };

    struct LineVoiceState
    {
        int dcaStage = 0;
        int dcwStage = 0;
        int dcoStage = 0;
        bool finished = false;
    };

    struct NoteVoice
    {
        int  midiNote = -1;
        int  line1Note = 60;
        int  line2Note = 60;
        int  velocity = 0;
        bool active = false;
        int  pairIndex = 0;
        int  chipIndex = 0;
        int  v1 = 7;
        int  v2 = 2;

        int  dcaStage = 0;
        int  dcwStage = 0;
        int  dcoStage = 0;
        LineVoiceState line1;
        LineVoiceState line2;

        bool isReleased = false;
        bool keyHeld = false;
        int  keyRateOffset = 0;
        uint64_t noteOnCounter = 0;
        float vibratoPhase = 0.0f;
        int   vibratoDelayCounter = 0;
        int   currentVibPitchOffset = 0;

        float currentPitchUnits = static_cast<float>(0x6a00);
        float targetPitchUnits  = static_cast<float>(0x6a00);
        float pitchGlideStep    = 0.0f;

        // Super SAW UNISON per-voice parameters
        int   unisonIndex = 0;
        int   unisonCount = 1;
        int   unisonPitchOffset = 0;
        float unisonGain = 1.0f;
        float panL = 1.0f;
        float panR = 1.0f;
        float wtPositionOffset = 0.0f;
    };

    struct Upd933Chip
    {
        std::array<Voice, 8>    voices;
        std::array<Envelope, 8> dca;
        std::array<Envelope, 8> dcw;
        std::array<Envelope, 8> dco;
        std::array<uint16_t, 256> regs = {0};

        uint32_t sampleCount = 0;
        int16_t  lastSample = 0;
        uint32_t noiseLfsr = 0x12345678;

        void reset();
        void writeReg(uint8_t reg, uint16_t val);
        int16_t renderVoiceSample(int vnum, const uint16_t* cosine, const uint16_t* volumeTable, const uint32_t* pitchTable, const uint16_t* pitchFine, float dcwOffset = 0.0f, const WavetableRenderContext* wtCtx = nullptr);
        float renderChipSample(const uint16_t* cosine, const uint16_t* volumeTable, const uint32_t* pitchTable, const uint16_t* pitchFine, float dcw1Offset = 0.0f, float dcw2Offset = 0.0f, const WavetableRenderContext* wtCtx1 = nullptr, const WavetableRenderContext* wtCtx2 = nullptr);
        void updatePitchStep(int vnum, const uint32_t* pitchTable, const uint16_t* pitchFine);
    };

    CZ1Engine();
    ~CZ1Engine() = default;

    void reset();
    void noteOn(int midiNote, int velocity = 81);
    void noteOff(int midiNote, int velocity = 66);
    void allNotesOff();

    void setSustainPedal(bool down);
    bool isSustainPedalDown() const { return sustainPedal; }
    void handleControlChange(int controller, int value);

    using VibratoParams = CZSysEx::VibratoDef;

    struct DetuneParams
    {
        int sign = 1;  // +1 or -1
        int oct = 0;   // 0..3
        int note = 0;  // 0..11
        int fine = 0;  // 0..60
    };

    struct EffectSettings
    {
        bool  modulationOn = false;
        bool  portamentoOn = false;
        bool  glideOn = false;
        bool  soloOn = false;
        int   soloTriggerMode = 0;     // 0 = Continue (legacy), 1 = Legato (Single Trigger), 2 = Hard Retrigger
        int   portamentoSweep = 0;     // 0 = fixed time, 1 = variable time
        int   portamentoTime = 30;     // 0..99
        int   glideNote = -2;          // -12..+12 semitones
        int   glideTime = 30;          // 0..99
        int   bendRange = 3;           // 0..12 semitones
        int   modWheelDepth = 50;      // 0..99
        int   modAfterTouchDepth = 50; // 0..99
        int   ampAfterTouchRange = 0;  // 0..15
        float pitchBend = 0.0f;        // -1.0..+1.0
        float modWheel = 0.0f;         // 0.0..1.0
        float afterTouch = 0.0f;       // 0.0..1.0
    };

    void setEffectSettings(const EffectSettings& settings);
    const EffectSettings& getEffectSettings() const { return effectSettings; }
    void setModulationOn(bool on);
    void setPortamentoOn(bool on);
    void setGlideOn(bool on);
    void setSoloOn(bool on);
    void setPitchBend(float bendNorm);
    void setModWheel(float wheelNorm);
    void setAfterTouch(float atNorm);

    void loadPreset(int presetIndex);
    int getCurrentPresetIndex() const { return currentPresetIndex; }
    int getPresetCount() const { return static_cast<int>(activePresets.size()); }
    const char* getPresetName(int presetIndex) const;
    const char* getPresetSlot(int presetIndex) const;
    const CZ1PresetDef& getPresetDef(int presetIndex) const;
    const CZ1PresetDef& getCurrentPresetDef() const;
    CZ1PresetDef& getCurrentPresetMutable();
    const VibratoParams& getCurrentVibrato() const { return currentVibrato; }
    VibratoParams& getCurrentVibratoMutable() { return currentVibrato; }
    const DetuneParams& getCurrentDetune() const { return currentDetune; }
    DetuneParams& getCurrentDetuneMutable() { return currentDetune; }
    void updateCurrentPresetLive();
    void restorePresetAt(int index, const CZ1PresetDef& preset, const VibratoParams& vib, const DetuneParams& det);
    void setBankMetadata(const std::string& name, const std::string& format);
    bool isInitBankExcept(int skipIndex) const;

    const std::string& getBankName() const { return currentBankName; }
    const std::string& getBankFormat() const { return currentBankFormat; }

    bool loadSyxData(const uint8_t* data, size_t size, const std::string& bankName = "bank.syx");
    void resetInitBank();
    std::vector<uint8_t> exportBankToSyx() const;

    static const char* getWaveformName(uint8_t waveIndex);
    static const char* getWindowName(uint8_t windowIndex);
    static const char* getLineModeName(int8_t lineMode);
    static constexpr size_t DEFAULT_BANK_SIZE = 64;
    static constexpr int MAX_PROGRAMS = 128;
    static constexpr int NUM_PRESETS = 128;

    // Render 1 stereo sample frame at native 40,000 Hz
    void renderNativeSample(float& outLeft, float& outRight);

    void setChorusEnabled(bool enabled) { chorusEnabled = enabled; }
    bool isChorusEnabled() const { return chorusEnabled; }
    void setChorusDepth(float depth) { chorusDepth = std::clamp(depth, 0.0f, 1.0f); }
    float getChorusDepth() const { return chorusDepth; }

    // Super SAW UNISON parameters
    void  setUnisonVoices(int voices) { unisonVoices = std::clamp(voices, 1, 7); }
    int   getUnisonVoices() const { return unisonVoices; }
    void  setUnisonDetune(float detune);
    float getUnisonDetune() const { return unisonDetune; }
    void  setUnisonMix(float mix);
    float getUnisonMix() const { return unisonMix; }
    void  setUnisonSpread(float spread);
    float getUnisonSpread() const { return unisonSpread; }
    void  setUnisonWtSpread(float wtSpread);
    float getUnisonWtSpread() const { return unisonWtSpread; }

    void setDcw1DepthOffset(float offset) { dcw1DepthOffset = std::clamp(offset, -1.0f, 1.0f); }
    float getDcw1DepthOffset() const { return dcw1DepthOffset; }
    void setDcw2DepthOffset(float offset) { dcw2DepthOffset = std::clamp(offset, -1.0f, 1.0f); }
    float getDcw2DepthOffset() const { return dcw2DepthOffset; }

    // Per-line Oscillator Source & External Wavetable controls (independent for Line 1 [0] & Line 2 [1])
    void setLineSource(int lineIndex, OscSource source);
    OscSource getLineSource(int lineIndex) const;
    void setLineWavetable(int lineIndex, std::vector<float>&& monoSamples, int numFrames, const std::string& name);
    void clearLineWavetable(int lineIndex);
    const WavetableSlot& getLineWavetable(int lineIndex) const;
    void setWavetablePosition(int lineIndex, float pos0to1);
    float getWavetablePosition(int lineIndex) const;

    int getActiveVoiceCount() const;

private:
    static uint32_t envRate(uint8_t data)
    {
        return static_cast<uint32_t>((8 | (data & 7)) << (data >> 3));
    }

    static int getKeyRateOffset(int midiNote);
    static uint8_t getDcaAttackTarget(int velocity);
    static uint8_t getDcaSustainTarget(int velocity);
    static uint8_t getDcaRelease1Target(int velocity);
    static uint8_t getDcwAttackTarget(int velocity);
    static uint8_t getDcwDecay1Target(int velocity);
    static uint8_t getDcoAttackTarget(int velocity);

    void writeDcaStep(Upd933Chip& chip, int vnum, const EnvelopeDef& envDef, int stage, int dcaDrop, int keyFollow, int note, bool isReleased);
    void writeDcwStep(Upd933Chip& chip, int vnum, const EnvelopeDef& envDef, int stage, int dcwDrop, int keyFollow, int note, bool isReleased);
    void writeDcoStep(Upd933Chip& chip, int vnum, const EnvelopeDef& envDef, int stage, float velScale, int keyFollow, int note, bool isReleased);
    void triggerVoiceRelease(NoteVoice& v);
    void applyPresetWaveforms(bool resetEnvelopes = true);
    void syncDetuneAndVibratoFromPreset();
    static int   getLineLevelAttenuation(uint8_t lineLevel);
    static float getVelocityAttenuationNorm(int velocity);
    static int   getDcaVelocityDrop(int velocity, uint8_t dcaVelocity, uint8_t lineLevel);
    static int   getDcwVelocityDrop(int velocity, uint8_t dcwVelocity);
    static float getDcoVelocityScale(int velocity, uint8_t dcoVelocity);

    void triggerVoiceNoteOn(int midiNote, int velocity, bool wasLegato);
    static float getDurationSecondsForTime(int timeVal);
    void initTables();
    void processEnvelopeSequencer();
    static constexpr int NUM_CHIPS = 16;
    static constexpr int NUM_VOICE_PAIRS = 64;

    int  findVoiceToAllocate(int midiNote, const std::array<bool, NUM_VOICE_PAIRS>& excludeMask);
    void allocateUnisonVoices(int midiNote, int count, std::array<int, 7>& outIndices);
    void computeUnisonVoiceParams(int unisonIdx, int unisonCount, int& outPitchOffset, float& outPanL, float& outPanR, float& outWtOffset, float& outVoiceGain) const;
    void updateActiveUnisonVoices();
    void silenceVoicePair(int pairIdx);
    float readBbdLine(int lineIndex, float delaySamples) const;

    uint16_t cosineTable[0x800] = {0};
    uint32_t pitchTable[0x80] = {0};
    uint16_t pitchFine[0x200] = {0};
    uint16_t volumeTable[0x200] = {0};

    std::array<Upd933Chip, NUM_CHIPS> chips;

    const VoicePairDef voicePairs[NUM_VOICE_PAIRS] = {
        // Interleaved dual-line voice pairs across 16 uPD933 chips (64 pairs = 128 oscillators)
        { 0, 7, 2}, { 1, 7, 2}, { 2, 7, 2}, { 3, 7, 2}, { 4, 7, 2}, { 5, 7, 2}, { 6, 7, 2}, { 7, 7, 2},
        { 8, 7, 2}, { 9, 7, 2}, {10, 7, 2}, {11, 7, 2}, {12, 7, 2}, {13, 7, 2}, {14, 7, 2}, {15, 7, 2},
        { 0, 1, 4}, { 1, 1, 4}, { 2, 1, 4}, { 3, 1, 4}, { 4, 1, 4}, { 5, 1, 4}, { 6, 1, 4}, { 7, 1, 4},
        { 8, 1, 4}, { 9, 1, 4}, {10, 1, 4}, {11, 1, 4}, {12, 1, 4}, {13, 1, 4}, {14, 1, 4}, {15, 1, 4},
        { 0, 3, 6}, { 1, 3, 6}, { 2, 3, 6}, { 3, 3, 6}, { 4, 3, 6}, { 5, 3, 6}, { 6, 3, 6}, { 7, 3, 6},
        { 8, 3, 6}, { 9, 3, 6}, {10, 3, 6}, {11, 3, 6}, {12, 3, 6}, {13, 3, 6}, {14, 3, 6}, {15, 3, 6},
        { 0, 5, 0}, { 1, 5, 0}, { 2, 5, 0}, { 3, 5, 0}, { 4, 5, 0}, { 5, 5, 0}, { 6, 5, 0}, { 7, 5, 0},
        { 8, 5, 0}, { 9, 5, 0}, {10, 5, 0}, {11, 5, 0}, {12, 5, 0}, {13, 5, 0}, {14, 5, 0}, {15, 5, 0}
    };

    std::array<NoteVoice, NUM_VOICE_PAIRS> allocatedVoices;
    uint64_t globalNoteCounter = 0;

    // Super SAW UNISON settings
    int      unisonVoices = 1;
    float    unisonDetune = 0.25f;
    float    unisonMix = 0.75f;
    float    unisonSpread = 0.50f;
    float    unisonWtSpread = 0.0f;
    uint32_t unisonPhaseSeed = 0x12345678u;

    bool chorusEnabled = true;
    bool sustainPedal = false;

    // Previous Stereo Chorus delay line (kept commented out as requested)
    /*
    static constexpr int CHORUS_BUF_SIZE = 1024;
    float chorusBuffer[CHORUS_BUF_SIZE] = {0.0f};
    int   chorusWritePos = 0;
    float chorusPhase = 0.0f;
    */

    // Analog BBD Stereo Chorus (MN3209 x 3 parallel 256-stage BBD ensemble)
    static constexpr int BBD_NUM_LINES = 3;
    static constexpr int BBD_BUF_SIZE = 512;
    static constexpr int BBD_BUF_MASK = 511;
    std::array<std::array<float, BBD_BUF_SIZE>, BBD_NUM_LINES> bbdBuffers{};
    int   bbdWritePos = 0;
    float bbdSlowPhase = 0.0f; // ~0.56 Hz LFO
    float bbdFastPhase = 0.0f; // ~7.14 Hz LFO
    float bbdPreLpfState = 0.0f;
    float bbdPostLpfL = 0.0f;
    float bbdPostLpfR = 0.0f;
    float chorusDepth = 0.4f;

    std::vector<CZ1PresetDef> activePresets;
    std::vector<CZSysEx::VibratoDef> presetVibratos;
    std::string currentBankName = "Init Bank (64 Slots)";
    std::string currentBankFormat = "CZ-1 (144 bytes)";
    int   currentPresetIndex = 0;
    VibratoParams  currentVibrato;
    DetuneParams   currentDetune;
    EffectSettings effectSettings;

    std::vector<int> heldNotes;
    float lastPortamentoPitchUnits = static_cast<float>(0x6a00);
    bool  hasLastPortamentoPitch = false;
    float smoothedAtGain = 1.0f;
    float dcw1DepthOffset = 0.0f;
    float dcw2DepthOffset = 0.0f;
    float smoothedDcw1DepthOffset = 0.0f;
    float smoothedDcw2DepthOffset = 0.0f;

    std::array<WavetableSlot, 2> wavetables;
    std::array<OscSource, 2> lineSources = { OscSource::InternalSine, OscSource::InternalSine };
    std::array<float, 2> wtPositions = { 0.0f, 0.0f };
    std::array<float, 2> smoothedWtPositions = { 0.0f, 0.0f };
};
