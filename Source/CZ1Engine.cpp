// license:BSD-3-Clause
// copyright-holders:Devin Acker
// Ported from MAME (upd933.cpp / upd933.h)
/*
  ==============================================================================
    CZ1Engine.cpp
    Casio CZ-1 Phase Distortion Sound Engine Implementation
    Directly incorporates MAME uPD933 algorithms and the exact CZ-1
    initialization and note on/off envelope step sequence from hardware debug logs.
  ==============================================================================
*/

#include "CZ1Engine.h"
#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <cstring>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

float CZ1Engine::WavetableSlot::sampleInterpolated(float phaseNorm0to1, float position0to1) const noexcept
{
    if (!valid || numFrames <= 0 || samples.size() < static_cast<size_t>(WAVETABLE_FRAME_SIZE))
        return 0.0f;

    float wrapped = phaseNorm0to1 - std::floor(phaseNorm0to1);
    if (wrapped < 0.0f) wrapped += 1.0f;

    const float wtIdx = wrapped * static_cast<float>(WAVETABLE_FRAME_SIZE);
    const int idx0 = static_cast<int>(wtIdx) & (WAVETABLE_FRAME_SIZE - 1);
    const int idx1 = (idx0 + 1) & (WAVETABLE_FRAME_SIZE - 1);
    const float sFrac = wtIdx - std::floor(wtIdx);

    const float clampedPos = std::clamp(position0to1, 0.0f, 1.0f);
    const float framePos = clampedPos * static_cast<float>(numFrames - 1);
    const int f0 = std::clamp(static_cast<int>(std::floor(framePos)), 0, numFrames - 1);
    const int f1 = std::min(f0 + 1, numFrames - 1);
    const float fFrac = framePos - static_cast<float>(f0);

    const float* frameA = samples.data() + static_cast<size_t>(f0) * static_cast<size_t>(WAVETABLE_FRAME_SIZE);
    const float sA = frameA[idx0] + sFrac * (frameA[idx1] - frameA[idx0]);

    if (f1 == f0 || fFrac <= 0.0f)
        return sA;

    const float* frameB = samples.data() + static_cast<size_t>(f1) * static_cast<size_t>(WAVETABLE_FRAME_SIZE);
    const float sB = frameB[idx0] + sFrac * (frameB[idx1] - frameB[idx0]);
    return sA + fFrac * (sB - sA);
}

void CZ1Engine::Envelope::update()
{
    if (current != target)
    {
        if (!direction) // increasing
        {
            if (current > target || (target - current) <= rate)
                current = target;
            else
                current += rate;
        }
        else // decreasing
        {
            if (current < target || (current - target) <= rate)
                current = target;
            else
                current -= rate;
        }
    }

    if (!sustain && current == target)
    {
        irq = 1;
        sustain = 1;
    }
}

void CZ1Engine::Voice::reset()
{
    wave[0] = wave[1] = 0;
    window = 0;
    ringMod = 0;
    pitchMod = 0;
    muteOther = 0;
    pitch = 0;
    position = 0;
    pitchStep = 0;
    dcwLimit = 0;
    pmLevel = 0;
}

void CZ1Engine::Upd933Chip::reset()
{
    sampleCount = 0;
    lastSample = 0;
    noiseLfsr = 0x12345678;
    regs.fill(0);
    for (int i = 0; i < 8; ++i)
    {
        voices[i].reset();
        dca[i] = Envelope();
        dcw[i] = Envelope();
        dco[i] = Envelope();
    }
}

void CZ1Engine::Upd933Chip::writeReg(uint8_t reg, uint16_t val)
{
    regs[reg] = val;
    const int vnum = reg & 7;
    Voice& voice = voices[vnum];

    switch (reg >> 3)
    {
    case 0x0: // DCA step (volume envelope)
    {
        Envelope& env = dca[vnum];
        env.direction = (val >> 15) & 1;
        env.rate      = CZ1Engine::envRate((val >> 8) & 0x7f);
        env.sustain   = (val >> 7) & 1;
        env.target    = (val & 0x7f) << (ENV_DCA_SHIFT + 2);
        env.irq       = 0;
        break;
    }
    case 0x2: // DCO step (pitch envelope)
    {
        Envelope& env = dco[vnum];
        env.direction = (val >> 15) & 1;
        env.rate      = CZ1Engine::envRate((val >> 8) & 0x7f);
        env.sustain   = (val >> 7) & 1;
        env.target    = (val & 0x3f) << (ENV_DCO_SHIFT + 5);
        if ((val >> 6) & 1)
            env.target <<= 5;
        env.irq       = 0;
        break;
    }
    case 0x4: // DCW step (waveform envelope)
    {
        Envelope& env = dcw[vnum];
        env.direction = (val >> 15) & 1;
        env.rate      = CZ1Engine::envRate((val >> 8) & 0x7f);
        env.sustain   = (val >> 7) & 1;
        env.target    = (val & 0x7f) << (ENV_DCW_SHIFT + 3);
        env.irq       = 0;
        break;
    }
    case 0xc: // Pitch (semitones in 7.9 fixed point)
        voice.pitch = val;
        break;
    case 0xd: // Waveform and modulation flags
        voice.wave[0] = (val >> 13) & 7;
        if ((val >> 9) & 1)
            voice.wave[1] = (val >> 10) & 7;
        else
            voice.wave[1] = voice.wave[0];
        voice.window = (val >> 6) & 7;
        voice.ringMod   = (val >> 5) & 1;
        voice.pitchMod  = (val >> 3) & 3;
        voice.muteOther = (val >> 2) & 1;
        break;
    case 0x13: // Phase counter
        voice.position = (static_cast<uint32_t>(val) << (PITCH_SHIFT - 4));
        break;
    case 0x17: // Pitch modulator level
        if (vnum < 4)
            voices[vnum << 1].pmLevel = static_cast<int16_t>(val);
        break;
    default:
        break;
    }
}

void CZ1Engine::Upd933Chip::updatePitchStep(int vnum, const uint32_t* pitchTable, const uint16_t* pitchFine)
{
    Voice& voice = voices[vnum];
    const int32_t pitch = static_cast<int32_t>(voice.pitch + (dco[vnum].current >> ENV_DCO_SHIFT)) + voice.pmLevel;
    uint32_t step = 0;

    if (pitch > 0 && pitch < 0x10000)
    {
        const uint8_t note = (pitch >> NOTE_SHIFT) & 0x7f;
        const uint16_t fine = pitch & ((1 << NOTE_SHIFT) - 1);
        step = pitchTable[note];
        if (fine)
            step += static_cast<uint32_t>((step >> PITCH_FINE_SHIFT) * pitchFine[fine]);
    }

    voice.pitchStep = step;
    voice.dcwLimit = static_cast<uint16_t>(0x400 - std::min(0x400U, (step >> (PITCH_SHIFT - 2))));
}

int16_t CZ1Engine::Upd933Chip::renderVoiceSample(int vnum, const uint16_t* cosine, const uint16_t* volumeTable, const uint32_t* pitchTable, const uint16_t* pitchFine, float dcwOffset, const WavetableRenderContext* wtCtx)
{
    Voice& voice = voices[vnum];
    int16_t sample = 0;

    const uint16_t pos = (voice.position >> PITCH_SHIFT) & 0x7ff;
    const uint8_t wave = (voice.position >> (PITCH_SHIFT + 11)) & 1;

    constexpr float kMaxDcwDepth = 1016.0f; // 0x7f << 3 (max uPD933 DCW envelope output)
    const uint32_t rawDcw = dcw[vnum].current >> ENV_DCW_SHIFT;
    uint16_t modulatedDcw = static_cast<uint16_t>(rawDcw);
    if (dcwOffset != 0.0f)
    {
        const float envDepthNorm = static_cast<float>(rawDcw) / kMaxDcwDepth;
        const float clampedDepth = std::clamp(envDepthNorm + dcwOffset, 0.0f, 1.0f);
        modulatedDcw = static_cast<uint16_t>(std::round(clampedDepth * kMaxDcwDepth));
    }

    const uint16_t ldcw = std::min(modulatedDcw, voice.dcwLimit);
    const uint16_t pivot = (0x400 > ldcw) ? (0x400 - ldcw) : 1;

    const uint16_t volume = dca[vnum].current >> ENV_DCA_SHIFT;
    const uint16_t volGain = (volume < 0x200) ? volumeTable[volume] : volumeTable[0x1ff];

    const bool useWavetable = (wtCtx != nullptr && wtCtx->enabled && wtCtx->slot != nullptr && wtCtx->slot->valid);
    if (useWavetable)
    {
        // High-precision floating-point phase in [0.0, 2048.0) preserving all 20 fractional bits
        const uint32_t posMask = (1U << (PITCH_SHIFT + 11)) - 1U;
        const float posF = static_cast<float>(voice.position & posMask) * (1.0f / static_cast<float>(1U << PITCH_SHIFT));
        const float pivotF = static_cast<float>(pivot);
        float phaseF = 0.0f;
        const uint8_t activeWave = voice.wave[wave] & 7;

        switch (activeWave)
        {
        case 0: // Sawtooth
            if (posF < pivotF)
                phaseF = (posF * 1024.0f) / pivotF;
            else
                phaseF = 1024.0f + ((posF - pivotF) * 1024.0f) / (2048.0f - pivotF);
            break;
        case 1: // Square
        {
            const float p10 = (posF >= 1024.0f) ? (posF - 1024.0f) : posF;
            const float ph10 = (p10 < pivotF) ? ((p10 * 1024.0f) / pivotF) : 1024.0f;
            phaseF = ph10 + ((posF >= 1024.0f) ? 1024.0f : 0.0f);
            break;
        }
        case 2: // Pulse
        {
            const float p2 = pivotF * 2.0f;
            phaseF = (posF < p2) ? ((posF * 2048.0f) / p2) : 0.0f;
            break;
        }
        case 3: // Silent
            phaseF = 0.0f;
            break;
        case 4: // Double sine
            if (posF < pivotF)
                phaseF = (posF * 2048.0f) / pivotF;
            else
                phaseF = ((posF - pivotF) * 2048.0f) / (2048.0f - pivotF);
            break;
        case 5: // Saw pulse
            if (posF < 1024.0f)
                phaseF = posF;
            else if (posF < pivotF + 1024.0f)
                phaseF = 1024.0f + ((posF - 1024.0f) * 1024.0f) / pivotF;
            else
                phaseF = 0.0f;
            break;
        case 6: // Resonance
            phaseF = std::fmod(posF * (1.0f + static_cast<float>(ldcw) / 64.0f), 2048.0f);
            break;
        case 7: // Double pulse
        {
            const float p10 = (posF >= 1024.0f) ? (posF - 1024.0f) : posF;
            phaseF = (p10 < pivotF) ? ((p10 * 1024.0f) / pivotF) : 0.0f;
            break;
        }
        }

        // Normalized distorted phase (0.0..1.0) aligned -90 deg (+0.75 mod 1) to match CZ -cos(2*pi*p) phase
        const float phaseNorm = phaseF * (1.0f / 2048.0f) + 0.75f;
        float wtSample = (activeWave == 3) ? 0.0f : wtCtx->slot->sampleInterpolated(phaseNorm, wtCtx->position);

        // Apply CZ window function smoothly for Resonance I / II / III
        float winNorm = 0.0f;
        switch (voice.window & 7)
        {
        case 0: break; // None
        case 1: winNorm = posF * (1.0f / 2048.0f); break; // Sawtooth
        case 2: // Triangle
            winNorm = (posF < 1024.0f) ? (1.0f - posF * (1.0f / 1024.0f)) : ((posF - 1024.0f) * (1.0f / 1024.0f));
            break;
        case 3: // Trapezoid
            if (posF >= 1024.0f)
                winNorm = (posF - 1024.0f) * (1.0f / 1024.0f);
            break;
        case 4: // Pulse
            winNorm = (posF < 1024.0f) ? (posF * (1.0f / 1024.0f)) : 1.0f;
            break;
        default: // Double saw
        {
            const float p10 = (posF >= 1024.0f) ? (posF - 1024.0f) : posF;
            winNorm = 1.0f - p10 * (1.0f / 1024.0f);
            break;
        }
        }
        if (winNorm > 0.0f)
            wtSample *= (1.0f - winNorm);

        sample = static_cast<int16_t>(std::clamp(static_cast<int32_t>(std::round(wtSample * (static_cast<float>(volGain) * 0.5f))), -32768, 32767));
    }
    else
    {
        uint16_t phase = 0;
        uint16_t window = 0;

        // Apply transfer function (Phase Distortion)
        switch (voice.wave[wave] & 7)
        {
        case 0: // Sawtooth
            if (pos < pivot)
                phase = static_cast<uint16_t>(pos * 0x400 / pivot);
            else
                phase = static_cast<uint16_t>(0x400 + (pos - pivot) * 0x400 / (0x800 - pivot));
            break;
        case 1: // Square
            if ((pos & 0x3ff) < pivot)
                phase = static_cast<uint16_t>((pos & 0x3ff) * 0x400 / pivot);
            else
                phase = 0x3ff;
            phase |= (pos & 0x400);
            break;
        case 2: // Pulse
            if (pos < pivot * 2)
                phase = static_cast<uint16_t>(pos * 0x800 / (pivot * 2));
            else
                phase = 0x7ff;
            break;
        case 3: // Silent
            break;
        case 4: // Double sine
            if (pos < pivot)
                phase = static_cast<uint16_t>(pos * 0x800 / pivot);
            else
                phase = static_cast<uint16_t>((pos - pivot) * 0x800 / (0x800 - pivot));
            break;
        case 5: // Saw pulse (Default CZ-1 wave)
            if (pos < 0x400)
                phase = pos;
            else if (pos < (pivot + 0x400))
                phase = static_cast<uint16_t>(0x400 + (pos & 0x3ff) * 0x400 / pivot);
            else
                phase = 0x7ff;
            break;
        case 6: // Resonance
            phase = (pos + ((pos * ldcw) >> 6)) & 0x7ff;
            break;
        case 7: // Double pulse
            if ((pos & 0x3ff) < pivot)
                phase = static_cast<uint16_t>((pos & 0x3ff) * 0x400 / pivot);
            else
                phase = 0x7ff;
            break;
        }

        // Apply window function
        switch (voice.window & 7)
        {
        case 0: // None
            break;
        case 1: // Sawtooth
            window = pos;
            break;
        case 2: // Triangle
            window = static_cast<uint16_t>((pos & 0x3ff) * 2);
            if (pos < 0x400) window ^= 0x7fe;
            break;
        case 3: // Trapezoid
            if (pos >= 0x400) window = static_cast<uint16_t>((pos & 0x3ff) * 2);
            break;
        case 4: // Pulse
            if (pos < 0x400) window = static_cast<uint16_t>(pos * 2);
            else window = 0x7ff;
            break;
        default: // Double saw
            window = static_cast<uint16_t>((0x3ff ^ (pos & 0x3ff)) * 2);
            break;
        }

        sample = cosine[phase & 0x7ff];
        if (window)
            sample = static_cast<int16_t>((static_cast<int32_t>(sample) * (0x800 - window)) / 0x800);

        sample = static_cast<int16_t>(((static_cast<int32_t>(sample) * volGain) >> VOLUME_SHIFT) - (volGain / 2));
    }

    if (voice.ringMod)
        sample = static_cast<int16_t>((static_cast<int32_t>(sample) * lastSample) / 0x1000);

    if (voice.muteOther)
        sample = static_cast<int16_t>(sample - lastSample);

    // Update envelopes and pitch modulation
    const uint32_t oldDco = dco[vnum].current;
    const int16_t oldPm = voice.pmLevel;

    dca[vnum].update();
    dcw[vnum].update();
    dco[vnum].update();

    if (!(sampleCount & 7))
    {
        switch (voice.pitchMod & 3)
        {
        default:
            voice.pmLevel = 0;
            break;
        case 2:
            voice.pmLevel = lastSample;
            break;
        case 3:
            noiseLfsr ^= noiseLfsr << 13;
            noiseLfsr ^= noiseLfsr >> 17;
            noiseLfsr ^= noiseLfsr << 5;
            voice.pmLevel = (noiseLfsr & 1) ? static_cast<int16_t>(32 << NOTE_SHIFT) : 0;
            break;
        }
    }

    if (((oldDco ^ dco[vnum].current) >> ENV_DCO_SHIFT) || oldPm != voice.pmLevel)
        updatePitchStep(vnum, pitchTable, pitchFine);

    voice.position += voice.pitchStep;
    lastSample = sample;
    return sample;
}

float CZ1Engine::Upd933Chip::renderChipSample(const uint16_t* cosine, const uint16_t* volumeTable, const uint32_t* pitchTable, const uint16_t* pitchFine, float dcw1Offset, float dcw2Offset, const WavetableRenderContext* wtCtx1, const WavetableRenderContext* wtCtx2)
{
    int32_t total = 0;
    static const int voiceMap[] = {5, 0, 7, 2, 1, 4, 3, 6};
    for (int v : voiceMap)
    {
        // Odd voices (7, 1, 3, 5) are Line 1; even voices (2, 4, 6, 0) are Line 2
        const bool isLine1 = (v & 1) != 0;
        const float dcwOffset = isLine1 ? dcw1Offset : dcw2Offset;
        const WavetableRenderContext* wtCtx = isLine1 ? wtCtx1 : wtCtx2;
        total += renderVoiceSample(v, cosine, volumeTable, pitchTable, pitchFine, dcwOffset, wtCtx);
    }
    sampleCount++;
    return static_cast<float>(total) / 32768.0f;
}

// -----------------------------------------------------------------------------
// CZ1Engine Main Class
// -----------------------------------------------------------------------------

CZ1Engine::CZ1Engine()
{
    initTables();
    resetInitBank();
    reset();
}

void CZ1Engine::resetInitBank()
{
    activePresets.clear();
    activePresets.reserve(DEFAULT_BANK_SIZE);
    presetVibratos.clear();
    presetVibratos.reserve(DEFAULT_BANK_SIZE);
    for (size_t i = 0; i < DEFAULT_BANK_SIZE; ++i)
    {
        activePresets.push_back(CZSysEx::createInitPreset(static_cast<int>(i)));
        presetVibratos.push_back(CZSysEx::VibratoDef{});
    }
    currentBankName = "Init Bank (64 Slots)";
    currentBankFormat = "CZ-1 (144 bytes)";
    currentPresetIndex = 0;
    syncDetuneAndVibratoFromPreset();
    applyPresetWaveforms(true);
}

bool CZ1Engine::loadSyxData(const uint8_t* data, size_t size, const std::string& bankName)
{
    auto result = CZSysEx::parseSyx(data, size, bankName);
    if (!result.success || result.presets.empty())
        return false;

    activePresets = std::move(result.presets);
    presetVibratos = std::move(result.vibratos);
    presetVibratos.resize(activePresets.size());
    currentBankName = result.bankName;
    currentBankFormat = result.format;
    currentPresetIndex = 0;
    syncDetuneAndVibratoFromPreset();
    applyPresetWaveforms(true);
    return true;
}

std::vector<uint8_t> CZ1Engine::exportBankToSyx() const
{
    std::vector<CZSysEx::VibratoDef> vibs = presetVibratos;
    vibs.resize(activePresets.size());
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(vibs.size()))
        vibs[static_cast<size_t>(currentPresetIndex)] = currentVibrato;
    return CZSysEx::encodeBankToSyx(activePresets, vibs);
}

void CZ1Engine::initTables()
{
    for (int i = 0; i < 0x800; ++i)
        cosineTable[i] = static_cast<uint16_t>(std::round(0xfff * (1.0 - std::cos(2.0 * M_PI * i / 0x7ff)) / 2.0));

    for (int i = 0; i < 0x80; ++i)
    {
        const double freq = 442.0 * std::pow(2.0, (i - 62) / 12.0);
        pitchTable[i] = static_cast<uint32_t>((1 << PITCH_SHIFT) * (freq * 0x800 / 40000.0));
    }

    for (int i = 0; i < 0x200; ++i)
        pitchFine[i] = static_cast<uint16_t>((1 << PITCH_FINE_SHIFT) * (std::pow(2.0, static_cast<double>(i) / (12.0 * 0x200)) - 1.0));

    for (int i = 1; i < 0x200; ++i)
        volumeTable[i] = static_cast<uint16_t>(std::pow(2 << VOLUME_SHIFT, static_cast<double>(i) / 0x1ff));
    volumeTable[0] = 0;
}

void CZ1Engine::reset()
{
    for (auto& chip : chips)
        chip.reset();

    for (auto& v : allocatedVoices)
        v = NoteVoice();

    heldNotes.clear();
    hasLastPortamentoPitch = false;
    lastPortamentoPitchUnits = static_cast<float>(0x6a00);
    smoothedAtGain = 1.0f;
    smoothedDcw1DepthOffset = dcw1DepthOffset;
    smoothedDcw2DepthOffset = dcw2DepthOffset;
    smoothedWtPositions[0] = wtPositions[0];
    smoothedWtPositions[1] = wtPositions[1];
    sustainPedal = false;

    for (auto& buf : bbdBuffers)
        buf.fill(0.0f);
    bbdWritePos = 0;
    bbdSlowPhase = 0.0f;
    bbdFastPhase = 0.0f;
    bbdPreLpfState = 0.0f;
    bbdPostLpfL = 0.0f;
    bbdPostLpfR = 0.0f;

    applyPresetWaveforms();
}

float CZ1Engine::getDurationSecondsForTime(int timeVal)
{
    if (timeVal <= 0)
        return 0.0f;
    const float norm = static_cast<float>(std::clamp(timeVal, 0, 99)) / 99.0f;
    return std::pow(norm, 2.2f) * 4.5f + 0.015f;
}

void CZ1Engine::setEffectSettings(const EffectSettings& settings)
{
    EffectSettings next = settings;

    if (next.portamentoOn && next.glideOn)
    {
        if (!effectSettings.portamentoOn)
            next.glideOn = false;
        else
            next.portamentoOn = false;
    }

    next.soloTriggerMode    = std::clamp(next.soloTriggerMode, 0, 2);
    next.portamentoSweep    = (next.portamentoSweep == 1) ? 1 : 0;
    next.portamentoTime     = std::clamp(next.portamentoTime, 0, 99);
    next.glideNote          = std::clamp(next.glideNote, -12, 12);
    next.glideTime          = std::clamp(next.glideTime, 0, 99);
    next.bendRange          = std::clamp(next.bendRange, 0, 12);
    next.modWheelDepth      = std::clamp(next.modWheelDepth, 0, 99);
    next.modAfterTouchDepth = std::clamp(next.modAfterTouchDepth, 0, 99);
    next.ampAfterTouchRange = std::clamp(next.ampAfterTouchRange, 0, 15);
    next.pitchBend          = std::clamp(next.pitchBend, -1.0f, 1.0f);
    next.modWheel           = std::clamp(next.modWheel, 0.0f, 1.0f);
    next.afterTouch         = std::clamp(next.afterTouch, 0.0f, 1.0f);

    if (next.soloOn && !effectSettings.soloOn)
    {
        const int keepNote = heldNotes.empty() ? -1 : heldNotes.back();
        for (int i = 0; i < NUM_VOICE_PAIRS; ++i)
        {
            if (allocatedVoices[i].active && (keepNote < 0 || allocatedVoices[i].midiNote != keepNote))
                silenceVoicePair(i);
        }
        if (heldNotes.size() > 1)
        {
            const int lastHeld = heldNotes.back();
            heldNotes.clear();
            heldNotes.push_back(lastHeld);
        }
    }

    effectSettings = next;
}

void CZ1Engine::setModulationOn(bool on)
{
    effectSettings.modulationOn = on;
}

void CZ1Engine::setPortamentoOn(bool on)
{
    EffectSettings next = effectSettings;
    next.portamentoOn = on;
    if (on)
        next.glideOn = false;
    setEffectSettings(next);
}

void CZ1Engine::setGlideOn(bool on)
{
    EffectSettings next = effectSettings;
    next.glideOn = on;
    if (on)
        next.portamentoOn = false;
    setEffectSettings(next);
}

void CZ1Engine::setSoloOn(bool on)
{
    EffectSettings next = effectSettings;
    next.soloOn = on;
    setEffectSettings(next);
}

void CZ1Engine::setPitchBend(float bendNorm)
{
    effectSettings.pitchBend = std::clamp(bendNorm, -1.0f, 1.0f);
}

void CZ1Engine::setModWheel(float wheelNorm)
{
    effectSettings.modWheel = std::clamp(wheelNorm, 0.0f, 1.0f);
}

void CZ1Engine::setAfterTouch(float atNorm)
{
    effectSettings.afterTouch = std::clamp(atNorm, 0.0f, 1.0f);
}

int CZ1Engine::getLineLevelAttenuation(uint8_t lineLevel)
{
    const int lvl = (lineLevel == 0) ? 15 : std::clamp(static_cast<int>(lineLevel), 1, 15);
    // CZ-1 Line Level operates in the logarithmic DCA domain (~2 DCA units ≈ 1.23 dB per step)
    return (15 - lvl) * 2;
}

float CZ1Engine::getVelocityAttenuationNorm(int velocity)
{
    // MAME-calibrated CZ-1 hardware velocity curve (saturates at vel >= 102, max attenuation at vel <= 29)
    return static_cast<float>(127 - static_cast<int>(getDcwAttackTarget(velocity))) / 39.0f;
}

int CZ1Engine::getDcaVelocityDrop(int velocity, uint8_t dcaVelocity, uint8_t lineLevel)
{
    const int lineDrop = getLineLevelAttenuation(lineLevel);
    const int velDrop = (dcaVelocity > 0)
        ? static_cast<int>(std::round(getVelocityAttenuationNorm(velocity) * (5.0f + static_cast<float>(dcaVelocity) * 4.5f)))
        : 0;
    return lineDrop + velDrop;
}

int CZ1Engine::getDcwVelocityDrop(int velocity, uint8_t dcwVelocity)
{
    return (dcwVelocity > 0)
        ? static_cast<int>(std::round(getVelocityAttenuationNorm(velocity) * (static_cast<float>(dcwVelocity) * 9.75f)))
        : 0;
}

float CZ1Engine::getDcoVelocityScale(int velocity, uint8_t dcoVelocity)
{
    if (dcoVelocity == 0)
        return 1.0f;
    return std::max(0.0f, 1.0f - getVelocityAttenuationNorm(velocity) * (static_cast<float>(dcoVelocity) / 15.0f));
}

void CZ1Engine::syncDetuneAndVibratoFromPreset()
{
    const auto& preset = getCurrentPresetDef();
    currentDetune.sign = (preset.detuneSemitones < 0.0f) ? -1 : 1;
    const float absSt = std::abs(preset.detuneSemitones);
    const int totalNote = static_cast<int>(std::floor(absSt + 1e-4f));
    currentDetune.oct = std::clamp(totalNote / 12, 0, 3);
    currentDetune.note = std::clamp(totalNote % 12, 0, 11);
    currentDetune.fine = std::clamp(static_cast<int>(std::round((absSt - totalNote) * 60.0f)), 0, 60);
    if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(presetVibratos.size()))
        currentVibrato = presetVibratos[static_cast<size_t>(currentPresetIndex)];
    else
        currentVibrato = VibratoParams();
}

void CZ1Engine::updateCurrentPresetLive()
{
    if (!activePresets.empty())
    {
        auto& preset = getCurrentPresetMutable();
        const int totalCoarse = currentDetune.oct * 12 + currentDetune.note;
        preset.detuneSemitones = static_cast<float>(currentDetune.sign) * (totalCoarse + currentDetune.fine / 60.0f);
        if (currentPresetIndex >= 0 && currentPresetIndex < static_cast<int>(presetVibratos.size()))
            presetVibratos[static_cast<size_t>(currentPresetIndex)] = currentVibrato;
    }
    applyPresetWaveforms(false);
}

void CZ1Engine::restorePresetAt(int index, const CZ1PresetDef& preset, const VibratoParams& vib, const DetuneParams& det)
{
    if (activePresets.empty())
        return;

    currentPresetIndex = std::clamp(index, 0, static_cast<int>(activePresets.size()) - 1);
    activePresets[static_cast<size_t>(currentPresetIndex)] = preset;
    activePresets[static_cast<size_t>(currentPresetIndex)].index = currentPresetIndex;

    if (presetVibratos.size() != activePresets.size())
        presetVibratos.resize(activePresets.size());
    presetVibratos[static_cast<size_t>(currentPresetIndex)] = vib;

    currentVibrato = vib;
    currentDetune = det;
    applyPresetWaveforms(true);
}

void CZ1Engine::setBankMetadata(const std::string& name, const std::string& format)
{
    if (!name.empty())
        currentBankName = name;
    if (!format.empty())
        currentBankFormat = format;
}

static bool envelopesEqual(const EnvelopeDef& a, const EnvelopeDef& b)
{
    if (a.end != b.end || a.sustain != b.sustain)
        return false;
    for (int i = 0; i < 8; ++i)
    {
        if (a.steps[i].rate != b.steps[i].rate ||
            a.steps[i].level != b.steps[i].level ||
            a.steps[i].sustain != b.steps[i].sustain)
        {
            return false;
        }
    }
    return true;
}

static bool linesEqual(const PresetLine& a, const PresetLine& b)
{
    return a.rawWord == b.rawWord &&
           a.wave1 == b.wave1 &&
           a.wave2 == b.wave2 &&
           a.window == b.window &&
           a.modulation == b.modulation &&
           a.lineLevel == b.lineLevel &&
           a.dcaKeyFollow == b.dcaKeyFollow &&
           a.dcwKeyFollow == b.dcwKeyFollow &&
           a.dcaVelocity == b.dcaVelocity &&
           a.dcwVelocity == b.dcwVelocity &&
           a.dcoVelocity == b.dcoVelocity &&
           envelopesEqual(a.dco, b.dco) &&
           envelopesEqual(a.dcw, b.dcw) &&
           envelopesEqual(a.dca, b.dca);
}

static bool presetsEqual(const CZ1PresetDef& a, const CZ1PresetDef& b)
{
    return a.lineMode == b.lineMode &&
           a.octave == b.octave &&
           std::abs(a.detuneSemitones - b.detuneSemitones) < 1e-6f &&
           std::strncmp(a.name, b.name, sizeof(a.name)) == 0 &&
           linesEqual(a.lines[0], b.lines[0]) &&
           linesEqual(a.lines[1], b.lines[1]);
}

bool CZ1Engine::isInitBankExcept(int skipIndex) const
{
    if (activePresets.size() != DEFAULT_BANK_SIZE ||
        presetVibratos.size() != DEFAULT_BANK_SIZE ||
        currentBankName != "Init Bank (64 Slots)")
    {
        return false;
    }

    const CZSysEx::VibratoDef defaultVib{};
    for (size_t i = 0; i < DEFAULT_BANK_SIZE; ++i)
    {
        if (static_cast<int>(i) == skipIndex)
            continue;

        const CZ1PresetDef initPreset = CZSysEx::createInitPreset(static_cast<int>(i));
        if (!presetsEqual(activePresets[i], initPreset))
            return false;

        const auto& va = presetVibratos[i];
        if (va.wave != defaultVib.wave || va.delay != defaultVib.delay || va.rate != defaultVib.rate || va.depth != defaultVib.depth)
            return false;
    }
    return true;
}

void CZ1Engine::applyPresetWaveforms(bool resetEnvelopes)
{
    if (activePresets.empty())
        return;

    const auto& preset = getCurrentPresetDef();
    const int lineMode = preset.lineMode;

    const uint16_t wordLine1 = preset.lines[0].rawWord;
    const uint16_t wordLine2 = (lineMode == 2) ? preset.lines[0].rawWord : preset.lines[1].rawWord;

    const bool isRingMod = (wordLine1 >> 5) & 1;
    const uint8_t pitchMod = (wordLine1 >> 3) & 3;
    const bool isNoiseMod = (pitchMod == 3);

    // Line 1: waveforms & window from wordLine1.
    // Line 1 is the melodic tonal carrier (rendered first in the pair).
    const uint16_t regWordV1 = static_cast<uint16_t>(wordLine1 & 0xffc0);

    // Line 2: waveforms & window from wordLine2.
    // Ring Modulation and Noise Modulation are applied on Line 2 (which modulates Line 1).
    const uint16_t regWordV2 = static_cast<uint16_t>((wordLine2 & 0xffc0) | (isRingMod ? 0x20 : 0) | (pitchMod == 2 ? 0x10 : 0) | (isNoiseMod ? 0x18 : 0) | (wordLine1 & 0x04));

    for (int i = 0; i < NUM_VOICE_PAIRS; ++i)
    {
        const int chipIdx = voicePairs[i].chipIndex;
        const int v1 = voicePairs[i].v1;
        const int v2 = voicePairs[i].v2;
        Upd933Chip& chip = chips[static_cast<size_t>(chipIdx)];

        chip.writeReg(0x68 + v1, regWordV1);
        chip.writeReg(0x68 + v2, regWordV2);

        if (resetEnvelopes)
        {
            chip.writeReg(0x00 + v1, 0xff80);
            chip.writeReg(0x00 + v2, 0xff80);
            chip.writeReg(0x20 + v1, 0x7f80);
            chip.writeReg(0x20 + v2, 0x7f80);
            chip.writeReg(0x10 + v1, 0x7f80);
            chip.writeReg(0x10 + v2, 0x7f80);
            chip.dca[v1].current = 0;
            chip.dca[v2].current = 0;
        }
    }
}

void CZ1Engine::writeDcaStep(Upd933Chip& chip, int vnum, const EnvelopeDef& envDef, int stage, int dcaDrop, int keyFollow, int note, bool isReleased)
{
    uint32_t target = 0;
    uint32_t rate = 0;
    uint32_t sus = 0;

    if (stage >= envDef.end)
    {
        target = 0;
        const auto& step = envDef.steps[std::min(stage, 7)];
        rate = step.rate ? step.rate : 67;
        sus = 0;
    }
    else
    {
        const auto& step = envDef.steps[stage];
        target = (step.level > 0)
            ? static_cast<uint32_t>(std::clamp(static_cast<int>(step.level) - dcaDrop, 0, 127))
            : 0u;
        rate = step.rate;
        sus = (stage == envDef.sustain && !isReleased) ? 1 : 0;
    }

    // Authentic Casio CZ-1 Key Follow rate scaling:
    // In the uPD933 chip, every +8 in the rate register doubles the envelope speed.
    if (keyFollow > 0)
    {
        const int baseOffset = getKeyRateOffset(note);
        const int rateOffset = static_cast<int>(std::round(baseOffset * (keyFollow / 9.0f)));
        rate = static_cast<uint32_t>(std::clamp(static_cast<int>(rate) + rateOffset, 0, 127));
    }
    rate = std::clamp(rate, 0u, 127u);

    const uint32_t currentVal = chip.dca[vnum].current >> (ENV_DCA_SHIFT + 2);
    const uint32_t dir = (target < currentVal) ? 1 : 0;
    const uint16_t regWord = static_cast<uint16_t>((dir << 15) | (rate << 8) | (sus << 7) | (target & 0x7f));
    chip.writeReg(0x00 + vnum, regWord);
}

void CZ1Engine::writeDcwStep(Upd933Chip& chip, int vnum, const EnvelopeDef& envDef, int stage, int dcwDrop, int keyFollow, int note, bool isReleased)
{
    uint32_t target = 0;
    uint32_t rate = 0;
    uint32_t sus = 0;

    if (stage >= envDef.end)
    {
        target = 0;
        const auto& step = envDef.steps[std::min(stage, 7)];
        rate = step.rate;
        sus = isReleased ? 1 : 0;
    }
    else
    {
        const auto& step = envDef.steps[stage];
        target = (step.level > 0)
            ? static_cast<uint32_t>(std::clamp(static_cast<int>(step.level) - dcwDrop, 0, 127))
            : 0u;
        rate = step.rate;
        sus = (stage == envDef.sustain && !isReleased) ? 1 : 0;
    }

    if (keyFollow > 0)
    {
        // DCW rate scales mildly with key follow (approx. half the slope of DCA)
        const int baseOffset = getKeyRateOffset(note);
        const int dcwRateOffset = static_cast<int>(std::round(baseOffset * (keyFollow / 18.0f)));
        rate = static_cast<uint32_t>(std::clamp(static_cast<int>(rate) + dcwRateOffset, 0, 127));

        // DCW Key Follow reduces upper harmonics on high notes (approaches pure sine wave)
        if (note > 36)
        {
            const float kfRatio = keyFollow / 9.0f;
            const float noteRatio = std::clamp((note - 36) / 72.0f, 0.0f, 1.0f);
            const float rollOff = std::max(0.05f, 1.0f - kfRatio * noteRatio * 0.85f);
            target = static_cast<uint32_t>(std::clamp(static_cast<int>(std::round(target * rollOff)), 0, 127));
        }
    }
    rate = std::clamp(rate, 0u, 127u);

    const uint32_t currentVal = chip.dcw[vnum].current >> (ENV_DCW_SHIFT + 3);
    const uint32_t dir = (target < currentVal) ? 1 : 0;
    const uint16_t regWord = static_cast<uint16_t>((dir << 15) | (rate << 8) | (sus << 7) | (target & 0x7f));
    chip.writeReg(0x20 + vnum, regWord);
}

void CZ1Engine::writeDcoStep(Upd933Chip& chip, int vnum, const EnvelopeDef& envDef, int stage, float velScale, int keyFollow, int note, bool isReleased)
{
    uint32_t target = 0;
    uint32_t rate = 0;
    uint32_t sus = 0;

    if (stage >= envDef.end)
    {
        target = 0;
        const auto& step = envDef.steps[std::min(stage, 7)];
        rate = step.rate;
        sus = isReleased ? 1 : 0;
    }
    else
    {
        const auto& step = envDef.steps[stage];
        // Preserves bit 6 (level units: 0 = 6.25 cents/unit, 1 = 2 semitones/unit)
        const uint8_t rawLvl = step.level & 0x7f;
        const bool bit6 = (rawLvl >> 6) & 1;
        const int units = rawLvl & 0x3f;
        const int scaledUnits = std::clamp(static_cast<int>(std::round(units * velScale)), 0, 63);
        target = static_cast<uint32_t>(scaledUnits | (bit6 ? 0x40 : 0));
        rate = step.rate;
        sus = (stage == envDef.sustain && !isReleased) ? 1 : 0;
    }

    // DCO pitch envelope does NOT have key follow in CZ synths
    rate = std::clamp(rate, 0u, 127u);

    uint32_t targetPitch = (target & 0x3f) << (ENV_DCO_SHIFT + 5);
    if ((target >> 6) & 1)
        targetPitch <<= 5;

    const uint32_t currentVal = chip.dco[vnum].current;
    const uint32_t dir = (targetPitch < currentVal) ? 1 : 0;
    const uint16_t regWord = static_cast<uint16_t>((dir << 15) | (rate << 8) | (sus << 7) | (target & 0x7f));
    chip.writeReg(0x10 + vnum, regWord);
}

int CZ1Engine::getKeyRateOffset(int midiNote)
{
    // Authentic Casio CZ-1 Key Follow rate offsets across 88 keys (by sounding line note).
    // Calibrated against MAME hardware logs (A-1 octave=-1, kf=9) and VES D-4 (octave=0, kf=5):
    // Sounding Note <=36: 0, 48: 1, 60: 4, 72: 11, 84: 23, 96: 40
    if (midiNote <= 36)
        return 0;

    const float x = (midiNote - 36) / 12.0f;
    float off = x * x;
    if (x > 2.0f)
        off += std::pow(x - 2.0f, 2.0f) * 1.666f;

    return std::min(64, static_cast<int>(std::round(off)));
}

uint8_t CZ1Engine::getDcaAttackTarget(int velocity)
{
    const int v = std::clamp(velocity, 0, 127);
    if (v <= 28) return 117;
    if (v <= 41) return 118;
    if (v <= 48) return 119;
    if (v <= 55) return 120;
    if (v <= 65) return 121;
    if (v <= 73) return 122;
    if (v <= 81) return 123;
    if (v <= 87) return 124;
    if (v <= 95) return 125;
    if (v <= 101) return 126;
    return 127;
}

uint8_t CZ1Engine::getDcaSustainTarget(int velocity)
{
    return getDcaAttackTarget(velocity) - 1;
}

uint8_t CZ1Engine::getDcaRelease1Target(int velocity)
{
    return getDcaAttackTarget(velocity) - 20;
}

uint8_t CZ1Engine::getDcwAttackTarget(int velocity)
{
    const int v = std::clamp(velocity, 0, 127);
    if (v <= 29) return 88;
    if (v <= 32) return 89;
    if (v <= 36) return 90;
    if (v <= 40) return 91;
    if (v <= 42) return 92;
    if (v <= 44) return 93;
    if (v <= 45) return 94;
    if (v <= 47) return 95;
    if (v <= 49) return 96;
    if (v <= 50) return 97;
    if (v <= 51) return 98;
    if (v <= 53) return 99;
    if (v <= 55) return 100;
    if (v <= 59) return 101;
    if (v <= 61) return 102;
    if (v <= 63) return 103;
    if (v <= 67) return 104;
    if (v <= 69) return 105;
    if (v <= 71) return 106;
    if (v <= 73) return 107;
    if (v <= 75) return 108;
    if (v <= 77) return 109;
    if (v <= 79) return 111;
    if (v <= 81) return 112;
    if (v <= 83) return 113;
    if (v <= 85) return 114;
    if (v <= 87) return 115;
    if (v <= 89) return 116;
    if (v <= 91) return 117;
    if (v <= 93) return 118;
    if (v <= 95) return 120;
    if (v <= 97) return 121;
    if (v <= 99) return 122;
    if (v <= 101) return 123;
    return 127;
}

uint8_t CZ1Engine::getDcwDecay1Target(int velocity)
{
    return getDcwAttackTarget(velocity) - 33;
}

uint8_t CZ1Engine::getDcoAttackTarget(int velocity)
{
    const int v = std::clamp(velocity, 0, 127);
    if (v <= 28) return 3;
    if (v <= 29) return 4;
    if (v <= 32) return 5;
    if (v <= 34) return 6;
    if (v <= 36) return 7;
    if (v <= 40) return 8;
    if (v <= 41) return 9;
    if (v <= 42) return 10;
    if (v <= 44) return 11;
    if (v <= 45) return 12;
    if (v <= 46) return 13;
    if (v <= 48) return 14;
    if (v <= 49) return 15;
    if (v <= 50) return 16;
    if (v <= 52) return 17;
    if (v <= 53) return 18;
    if (v <= 55) return 19;
    if (v <= 59) return 20;
    if (v <= 61) return 21;
    if (v <= 63) return 22;
    if (v <= 67) return 23;
    if (v <= 69) return 24;
    if (v <= 71) return 25;
    if (v <= 75) return 26;
    if (v <= 77) return 27;
    if (v <= 81) return 29;
    if (v <= 83) return 30;
    if (v <= 85) return 31;
    if (v <= 89) return 32;
    return 33;
}

void CZ1Engine::silenceVoicePair(int pairIdx)
{
    if (pairIdx < 0 || pairIdx >= NUM_VOICE_PAIRS)
        return;

    auto& v = allocatedVoices[static_cast<size_t>(pairIdx)];
    const int chipIdx = voicePairs[pairIdx].chipIndex;
    const int v1 = voicePairs[pairIdx].v1;
    const int v2 = voicePairs[pairIdx].v2;
    Upd933Chip& chip = chips[static_cast<size_t>(chipIdx)];

    chip.writeReg(0x00 + v1, 0xff80);
    chip.writeReg(0x00 + v2, 0xff80);
    chip.writeReg(0x20 + v1, 0x7f80);
    chip.writeReg(0x20 + v2, 0x7f80);
    chip.writeReg(0x10 + v1, 0x7f80);
    chip.writeReg(0x10 + v2, 0x7f80);
    chip.dca[v1].current = 0;
    chip.dca[v2].current = 0;

    v.active = false;
    v.isReleased = false;
    v.keyHeld = false;
    v.midiNote = -1;
}

void CZ1Engine::computeUnisonVoiceParams(int unisonIdx, int unisonCount, int& outPitchOffset, float& outPanL, float& outPanR, float& outWtOffset, float& outVoiceGain) const
{
    const int n = std::clamp(unisonCount, 1, 7);
    const int idx = std::clamp(unisonIdx, 0, n - 1);

    if (n <= 1)
    {
        outPitchOffset = 0;
        outPanL = 1.0f;
        outPanR = 1.0f;
        outWtOffset = 0.0f;
        outVoiceGain = 1.0f;
        return;
    }

    // Roland JP-8000 Super SAW inspired symmetric non-linear pitch spacing (outer voices spread wider)
    static constexpr float kDetuneTable[7][7] = {
        {  0.00f,  0.00f,  0.00f,  0.00f,  0.00f,  0.00f,  0.00f },
        { -1.00f,  1.00f,  0.00f,  0.00f,  0.00f,  0.00f,  0.00f },
        { -1.00f,  0.00f,  1.00f,  0.00f,  0.00f,  0.00f,  0.00f },
        { -1.00f, -0.32f,  0.32f,  1.00f,  0.00f,  0.00f,  0.00f },
        { -1.00f, -0.42f,  0.00f,  0.42f,  1.00f,  0.00f,  0.00f },
        { -1.00f, -0.56f, -0.18f,  0.18f,  0.56f,  1.00f,  0.00f },
        { -1.00f, -0.57f, -0.18f,  0.00f,  0.18f,  0.57f,  1.00f }
    };

    // Alternating L/R stereo pan table so flat & sharp voices balance evenly across left and right
    static constexpr float kPanTable[7][7] = {
        {  0.00f,  0.00f,  0.00f,  0.00f,  0.00f,  0.00f,  0.00f },
        { -1.00f,  1.00f,  0.00f,  0.00f,  0.00f,  0.00f,  0.00f },
        { -1.00f,  0.00f,  1.00f,  0.00f,  0.00f,  0.00f,  0.00f },
        { -1.00f,  0.45f, -0.45f,  1.00f,  0.00f,  0.00f,  0.00f },
        { -1.00f,  0.50f,  0.00f, -0.50f,  1.00f,  0.00f,  0.00f },
        { -1.00f,  0.60f, -0.25f,  0.25f, -0.60f,  1.00f,  0.00f },
        { -1.00f,  0.66f, -0.33f,  0.00f,  0.33f, -0.66f,  1.00f }
    };

    // Non-linear detune curve: fine chorus-like control at low settings, wide JP-8000 Super SAW up to +/-80 cents at max
    const float detNorm = std::clamp(unisonDetune, 0.0f, 1.0f);
    const float maxCents = std::pow(detNorm, 1.8f) * 80.0f;
    const float voiceCents = kDetuneTable[n - 1][idx] * maxCents;
    // 7.9 fixed-point pitch: 1 semitone (100 cents) = 512 units
    outPitchOffset = static_cast<int>(std::round((voiceCents / 100.0f) * 512.0f));

    // Constant-power stereo panning normalized so pan == 0 yields (1.0, 1.0)
    const float pan = kPanTable[n - 1][idx] * std::clamp(unisonSpread, 0.0f, 1.0f);
    const float angle = (pan + 1.0f) * (static_cast<float>(M_PI) * 0.25f);
    constexpr float kSqrt2 = 1.41421356237f;
    outPanL = std::cos(angle) * kSqrt2;
    outPanR = std::sin(angle) * kSqrt2;

    // Symmetric Wavetable frame position offset across unison voices
    const float linNorm = (2.0f * static_cast<float>(idx) / static_cast<float>(n - 1)) - 1.0f;
    outWtOffset = linNorm * 0.5f * std::clamp(unisonWtSpread, 0.0f, 1.0f);

    // Roland JP-8000 Super SAW MIX (side-voice volume balance) with RMS power normalization:
    // - Odd counts (3, 5, 7): center voice vs detuned side voices
    // - Even counts (4, 6): symmetric inner pair vs outer detuned voices
    // - 2 voices: equal weight preserves stereo L/R balance
    const float mix = std::clamp(unisonMix, 0.0f, 1.0f);
    if (n == 2)
    {
        outVoiceGain = 0.70710678f; // 1 / sqrt(2)
    }
    else if ((n & 1) != 0)
    {
        const bool isCenter = (idx == (n - 1) / 2);
        const float wCenter = 1.0f - 0.45f * mix;
        const float wSide   = mix;
        const float rmsNorm = 1.0f / std::sqrt(wCenter * wCenter + static_cast<float>(n - 1) * wSide * wSide);
        outVoiceGain = (isCenter ? wCenter : wSide) * rmsNorm;
    }
    else
    {
        const bool isInner = (idx == (n / 2 - 1) || idx == (n / 2));
        const float wInner = 1.0f - 0.45f * mix;
        const float wOuter = mix;
        const float rmsNorm = 1.0f / std::sqrt(2.0f * wInner * wInner + static_cast<float>(n - 2) * wOuter * wOuter);
        outVoiceGain = (isInner ? wInner : wOuter) * rmsNorm;
    }
}

void CZ1Engine::updateActiveUnisonVoices()
{
    for (auto& v : allocatedVoices)
    {
        if (v.active && v.unisonCount > 1)
        {
            computeUnisonVoiceParams(v.unisonIndex, v.unisonCount, v.unisonPitchOffset, v.panL, v.panR, v.wtPositionOffset, v.unisonGain);
        }
    }
}

void CZ1Engine::setUnisonDetune(float detune)
{
    const float clamped = std::clamp(detune, 0.0f, 1.0f);
    if (std::abs(clamped - unisonDetune) > 1e-6f)
    {
        unisonDetune = clamped;
        updateActiveUnisonVoices();
    }
}

void CZ1Engine::setUnisonMix(float mix)
{
    const float clamped = std::clamp(mix, 0.0f, 1.0f);
    if (std::abs(clamped - unisonMix) > 1e-6f)
    {
        unisonMix = clamped;
        updateActiveUnisonVoices();
    }
}

void CZ1Engine::setUnisonSpread(float spread)
{
    const float clamped = std::clamp(spread, 0.0f, 1.0f);
    if (std::abs(clamped - unisonSpread) > 1e-6f)
    {
        unisonSpread = clamped;
        updateActiveUnisonVoices();
    }
}

void CZ1Engine::setUnisonWtSpread(float wtSpread)
{
    const float clamped = std::clamp(wtSpread, 0.0f, 1.0f);
    if (std::abs(clamped - unisonWtSpread) > 1e-6f)
    {
        unisonWtSpread = clamped;
        updateActiveUnisonVoices();
    }
}

int CZ1Engine::findVoiceToAllocate(int midiNote, const std::array<bool, NUM_VOICE_PAIRS>& excludeMask)
{
    // 1. Priority: Reuse an existing voice already assigned to this exact note (even if releasing)
    for (int i = 0; i < NUM_VOICE_PAIRS; ++i)
    {
        if (!excludeMask[static_cast<size_t>(i)] && allocatedVoices[i].active && allocatedVoices[i].midiNote == midiNote)
            return i;
    }

    // 2. Priority: Find an idle (completely inactive) voice
    for (int i = 0; i < NUM_VOICE_PAIRS; ++i)
    {
        if (!excludeMask[static_cast<size_t>(i)] && !allocatedVoices[i].active)
            return i;
    }

    // 3. Priority: Steal a releasing voice with the lowest current DCA volume
    int bestReleasingIdx = -1;
    uint32_t lowestDcaLevel = 0xffffffffu;
    for (int i = 0; i < NUM_VOICE_PAIRS; ++i)
    {
        if (!excludeMask[static_cast<size_t>(i)] && allocatedVoices[i].isReleased)
        {
            const auto& voice = allocatedVoices[i];
            const Upd933Chip& chip = chips[static_cast<size_t>(voice.chipIndex)];
            const uint32_t curLevel = chip.dca[voice.v1].current;
            if (curLevel < lowestDcaLevel)
            {
                lowestDcaLevel = curLevel;
                bestReleasingIdx = i;
            }
        }
    }
    if (bestReleasingIdx != -1)
        return bestReleasingIdx;

    // 3b. Priority: Steal a voice that is sustained ONLY by damper pedal (!v.keyHeld)
    int bestPedalSustainedIdx = -1;
    uint64_t oldestPedalSustainedTime = 0xffffffffffffffffULL;
    for (int i = 0; i < NUM_VOICE_PAIRS; ++i)
    {
        if (!excludeMask[static_cast<size_t>(i)] && allocatedVoices[i].active && !allocatedVoices[i].isReleased && !allocatedVoices[i].keyHeld)
        {
            if (allocatedVoices[i].noteOnCounter < oldestPedalSustainedTime)
            {
                oldestPedalSustainedTime = allocatedVoices[i].noteOnCounter;
                bestPedalSustainedIdx = i;
            }
        }
    }
    if (bestPedalSustainedIdx != -1)
        return bestPedalSustainedIdx;

    // 4. Priority: If all voices are held and active, steal the oldest voice (LRU)
    int oldestIdx = -1;
    uint64_t oldestTime = 0xffffffffffffffffULL;
    for (int i = 0; i < NUM_VOICE_PAIRS; ++i)
    {
        if (!excludeMask[static_cast<size_t>(i)] && allocatedVoices[i].noteOnCounter < oldestTime)
        {
            oldestTime = allocatedVoices[i].noteOnCounter;
            oldestIdx = i;
        }
    }
    return (oldestIdx >= 0) ? oldestIdx : 0;
}

void CZ1Engine::allocateUnisonVoices(int midiNote, int count, std::array<int, 7>& outIndices)
{
    std::array<bool, NUM_VOICE_PAIRS> excludeMask{};
    for (int u = 0; u < count; ++u)
    {
        const int idx = findVoiceToAllocate(midiNote, excludeMask);
        outIndices[static_cast<size_t>(u)] = idx;
        excludeMask[static_cast<size_t>(idx)] = true;
    }

    // If this midiNote previously had MORE unison voices active than the new count, silence leftovers
    for (int i = 0; i < NUM_VOICE_PAIRS; ++i)
    {
        if (!excludeMask[static_cast<size_t>(i)] && allocatedVoices[i].active && allocatedVoices[i].midiNote == midiNote)
            silenceVoicePair(i);
    }
}

void CZ1Engine::noteOn(int midiNote, int velocity)
{
    const bool wasLegato = !heldNotes.empty();
    heldNotes.erase(std::remove(heldNotes.begin(), heldNotes.end(), midiNote), heldNotes.end());
    heldNotes.push_back(midiNote);
    triggerVoiceNoteOn(midiNote, velocity, wasLegato);
}

void CZ1Engine::triggerVoiceNoteOn(int midiNote, int velocity, bool wasLegato)
{
    const int count = std::clamp(unisonVoices, 1, 7);
    std::array<int, 7> voiceIndices{};
    float prevMonoPitchUnits = lastPortamentoPitchUnits;
    bool hasPrevPitch = hasLastPortamentoPitch;

    if (effectSettings.soloOn)
    {
        if (allocatedVoices[0].active)
        {
            prevMonoPitchUnits = allocatedVoices[0].currentPitchUnits;
            hasPrevPitch = true;
        }
        for (int u = 0; u < count; ++u)
            voiceIndices[static_cast<size_t>(u)] = u;
        for (int i = count; i < NUM_VOICE_PAIRS; ++i)
        {
            if (allocatedVoices[i].active)
                silenceVoicePair(i);
        }
    }
    else
    {
        allocateUnisonVoices(midiNote, count, voiceIndices);
    }

    const auto& preset = getCurrentPresetDef();

    // Pitch calculation: Middle C (MIDI Key 60) standard Octave 0 baseline is 0x6a00 (C4 = 261.6 Hz).
    const int baseOctShift = preset.octave * 12 * 512;
    const int keyShift = (midiNote - 60) * 512;
    const float targetBasePitch = static_cast<float>(std::clamp(0x6a00 + keyShift + baseOctShift, 0, 0xffff));

    // Portamento & Glide computation (Manual p.16-17)
    float startPitchUnits = targetBasePitch;
    float pitchGlideStep = 0.0f;

    if (effectSettings.glideOn && effectSettings.glideTime > 0 && effectSettings.glideNote != 0)
    {
        startPitchUnits = static_cast<float>(std::clamp(static_cast<int>(std::round(targetBasePitch)) + effectSettings.glideNote * 512, 0, 0xffff));
        const float glideSec = getDurationSecondsForTime(effectSettings.glideTime);
        if (glideSec > 0.0f)
            pitchGlideStep = std::abs(targetBasePitch - startPitchUnits) / (glideSec * static_cast<float>(NATIVE_RATE));
    }
    else if (effectSettings.portamentoOn && effectSettings.portamentoTime > 0)
    {
        const bool allowPortamento = effectSettings.soloOn ? wasLegato : true;
        if (allowPortamento && hasPrevPitch)
        {
            startPitchUnits = prevMonoPitchUnits;
            const float portSec = getDurationSecondsForTime(effectSettings.portamentoTime);
            if (portSec > 0.0f && std::abs(targetBasePitch - startPitchUnits) > 0.001f)
            {
                if (effectSettings.portamentoSweep == 0)
                    pitchGlideStep = std::abs(targetBasePitch - startPitchUnits) / (portSec * static_cast<float>(NATIVE_RATE));
                else
                    pitchGlideStep = (12.0f * 512.0f) / (portSec * static_cast<float>(NATIVE_RATE));
            }
        }
    }

    lastPortamentoPitchUnits = startPitchUnits;
    hasLastPortamentoPitch = true;

    const int vel = std::clamp(velocity, 1, 127);
    const uint64_t groupNoteCounter = ++globalNoteCounter;
    const int kOffset = getKeyRateOffset(midiNote);

    const int lineMode = preset.lineMode;
    const auto& lineDef1 = preset.lines[0];
    const auto& lineDef2 = (lineMode == 2) ? preset.lines[0] : preset.lines[1];

    const bool hasLine1 = (lineMode != 1);
    const bool hasLine2 = (lineMode != 0);

    const int bendShift = static_cast<int>(std::round(effectSettings.pitchBend * effectSettings.bendRange * 512.0f));
    const int detuneShift = static_cast<int>(std::round(preset.detuneSemitones * 512.0f));

    const int dcaDrop1 = getDcaVelocityDrop(vel, lineDef1.dcaVelocity, lineDef1.lineLevel);
    const int dcwDrop1 = getDcwVelocityDrop(vel, lineDef1.dcwVelocity);
    const float velScaleDco1 = getDcoVelocityScale(vel, lineDef1.dcoVelocity);

    const int dcaDrop2 = getDcaVelocityDrop(vel, lineDef2.dcaVelocity, lineDef2.lineLevel);
    const int dcwDrop2 = getDcwVelocityDrop(vel, lineDef2.dcwVelocity);
    const float velScaleDco2 = getDcoVelocityScale(vel, lineDef2.dcoVelocity);

    const int line1Note = std::clamp(midiNote + preset.octave * 12, 0, 127);
    const int line2Note = std::clamp(static_cast<int>(std::round(midiNote + preset.octave * 12 + preset.detuneSemitones)), 0, 127);

    // Advance per-note phase seed so unison stacks avoid coherent attack click/phaser burst
    unisonPhaseSeed = unisonPhaseSeed * 1664525u + 1013904223u;
    const uint32_t noteBasePhase = (unisonPhaseSeed >> 17) & 0x7fffu;

    const int soloMode = effectSettings.soloOn ? std::clamp(effectSettings.soloTriggerMode, 0, 2) : 0;
    bool isLegatoPitchOnly = false;
    if (effectSettings.soloOn && soloMode == 1 && wasLegato)
    {
        bool allVoicesSounding = true;
        for (int u = 0; u < count; ++u)
        {
            const auto& v = allocatedVoices[static_cast<size_t>(voiceIndices[static_cast<size_t>(u)])];
            if (!v.active || v.isReleased)
            {
                allVoicesSounding = false;
                break;
            }
        }
        isLegatoPitchOnly = allVoicesSounding;
    }

    for (int u = 0; u < count; ++u)
    {
        const int idx = voiceIndices[static_cast<size_t>(u)];
        NoteVoice& voice = allocatedVoices[static_cast<size_t>(idx)];

        int uPitchOffset = 0;
        float uPanL = 1.0f;
        float uPanR = 1.0f;
        float uWtOffset = 0.0f;
        float uVoiceGain = 1.0f;
        computeUnisonVoiceParams(u, count, uPitchOffset, uPanL, uPanR, uWtOffset, uVoiceGain);

        if (isLegatoPitchOnly)
        {
            voice.midiNote          = midiNote;
            voice.keyHeld           = true;
            voice.noteOnCounter     = groupNoteCounter;
            voice.currentPitchUnits = startPitchUnits;
            voice.targetPitchUnits  = targetBasePitch;
            voice.pitchGlideStep    = pitchGlideStep;
            voice.keyRateOffset     = kOffset;
            voice.line1Note         = line1Note;
            voice.line2Note         = line2Note;
            voice.unisonIndex       = u;
            voice.unisonCount       = count;
            voice.unisonPitchOffset = uPitchOffset;
            voice.unisonGain        = uVoiceGain;
            voice.panL              = uPanL;
            voice.panR              = uPanR;
            voice.wtPositionOffset  = uWtOffset;

            const int v1 = voice.v1;
            const int v2 = voice.v2;
            Upd933Chip& chip = chips[static_cast<size_t>(voice.chipIndex)];

            const uint16_t basePitch = static_cast<uint16_t>(std::clamp(
                static_cast<int>(std::round(startPitchUnits)) + bendShift + voice.currentVibPitchOffset + uPitchOffset, 0, 0xffff));
            const uint16_t line2Pitch = static_cast<uint16_t>(std::clamp(
                static_cast<int>(basePitch) + detuneShift, 0, 0xffff));

            chip.writeReg(0x60 + v1, basePitch);
            chip.writeReg(0x60 + v2, hasLine2 ? line2Pitch : basePitch);
            chip.updatePitchStep(v1, pitchTable, pitchFine);
            chip.updatePitchStep(v2, pitchTable, pitchFine);
            continue;
        }

        voice.midiNote = midiNote;
        voice.velocity = vel;
        voice.active = true;
        voice.pairIndex = idx;
        voice.chipIndex = voicePairs[idx].chipIndex;
        voice.v1 = voicePairs[idx].v1;
        voice.v2 = voicePairs[idx].v2;
        voice.dcaStage = 0;
        voice.dcwStage = 0;
        voice.dcoStage = 0;
        voice.line1 = LineVoiceState();
        voice.line2 = LineVoiceState();
        voice.isReleased = false;
        voice.keyHeld = true;
        voice.noteOnCounter = groupNoteCounter;
        voice.vibratoPhase = 0.0f;
        voice.vibratoDelayCounter = 0;
        voice.currentVibPitchOffset = 0;
        voice.currentPitchUnits = startPitchUnits;
        voice.targetPitchUnits  = targetBasePitch;
        voice.pitchGlideStep    = pitchGlideStep;
        voice.keyRateOffset     = kOffset;
        voice.line1Note         = line1Note;
        voice.line2Note         = line2Note;
        voice.unisonIndex       = u;
        voice.unisonCount       = count;
        voice.unisonPitchOffset = uPitchOffset;
        voice.unisonGain        = uVoiceGain;
        voice.panL              = uPanL;
        voice.panR              = uPanR;
        voice.wtPositionOffset  = uWtOffset;

        const int v1 = voice.v1;
        const int v2 = voice.v2;
        Upd933Chip& chip = chips[static_cast<size_t>(voice.chipIndex)];

        const uint16_t basePitch = static_cast<uint16_t>(std::clamp(
            static_cast<int>(std::round(startPitchUnits)) + bendShift + uPitchOffset, 0, 0xffff));
        const uint16_t line2Pitch = static_cast<uint16_t>(std::clamp(
            static_cast<int>(basePitch) + detuneShift, 0, 0xffff));

        chip.voices[v1].pmLevel = 0;
        chip.voices[v2].pmLevel = 0;

        if (effectSettings.soloOn && soloMode == 2)
        {
            chip.dca[v1].current = 0;
            chip.dcw[v1].current = 0;
            chip.dco[v1].current = 0;
            chip.dca[v2].current = 0;
            chip.dcw[v2].current = 0;
            chip.dco[v2].current = 0;
        }

        chip.writeReg(0x60 + v1, basePitch);
        chip.writeReg(0x60 + v2, hasLine2 ? line2Pitch : basePitch);

        chip.updatePitchStep(v1, pitchTable, pitchFine);
        chip.updatePitchStep(v2, pitchTable, pitchFine);

        // Initial phase counters: disperse evenly across 0..2*pi when UNISON > 1 to eliminate attack burst
        if (count > 1)
        {
            const uint16_t phaseSpread = static_cast<uint16_t>((noteBasePhase + (static_cast<uint32_t>(u) * 0x8000u) / static_cast<uint32_t>(count)) & 0x7fffu);
            const uint16_t phaseV1 = static_cast<uint16_t>((0x0080u + phaseSpread) & 0x7fffu);
            const uint16_t phaseV2 = static_cast<uint16_t>((phaseSpread + 0x2000u * static_cast<uint32_t>(u & 1)) & 0x7fffu);
            chip.writeReg(0x98 + v1, phaseV1);
            chip.writeReg(0x98 + v2, phaseV2);
        }
        else
        {
            chip.writeReg(0x98 + v1, 0x0080);
            chip.writeReg(0x98 + v2, 0x0000);
        }

        if (hasLine1)
        {
            writeDcaStep(chip, v1, lineDef1.dca, 0, dcaDrop1, lineDef1.dcaKeyFollow, line1Note, false);
            writeDcwStep(chip, v1, lineDef1.dcw, 0, dcwDrop1, lineDef1.dcwKeyFollow, line1Note, false);
            writeDcoStep(chip, v1, lineDef1.dco, 0, velScaleDco1, 0, line1Note, false);
        }
        else
        {
            chip.writeReg(0x00 + v1, 0xff80);
            chip.dca[v1].current = 0;
            voice.line1.finished = true;
        }

        if (hasLine2)
        {
            writeDcaStep(chip, v2, lineDef2.dca, 0, dcaDrop2, lineDef2.dcaKeyFollow, line2Note, false);
            writeDcwStep(chip, v2, lineDef2.dcw, 0, dcwDrop2, lineDef2.dcwKeyFollow, line2Note, false);
            writeDcoStep(chip, v2, lineDef2.dco, 0, velScaleDco2, 0, line2Note, false);
        }
        else
        {
            chip.writeReg(0x00 + v2, 0xff80);
            chip.dca[v2].current = 0;
            voice.line2.finished = true;
        }
    }
}

void CZ1Engine::triggerVoiceRelease(NoteVoice& v)
{
    if (!v.active || v.isReleased) return;
    v.isReleased = true;

    const auto& preset = getCurrentPresetDef();
    const int lineMode = preset.lineMode;
    const auto& lineDef1 = preset.lines[0];
    const auto& lineDef2 = (lineMode == 2) ? preset.lines[0] : preset.lines[1];
    const bool hasLine1 = (lineMode != 1);
    const bool hasLine2 = (lineMode != 0);

    const int v1 = v.v1;
    const int v2 = v.v2;
    Upd933Chip& chip = chips[static_cast<size_t>(v.chipIndex)];
    const int kOffset = v.keyRateOffset;
    const int midiNote = v.midiNote;

    const int vel = v.velocity;
    const int dcaDrop1 = getDcaVelocityDrop(vel, lineDef1.dcaVelocity, lineDef1.lineLevel);
    const int dcwDrop1 = getDcwVelocityDrop(vel, lineDef1.dcwVelocity);
    const float velScaleDco1 = getDcoVelocityScale(vel, lineDef1.dcoVelocity);

    const int dcaDrop2 = getDcaVelocityDrop(vel, lineDef2.dcaVelocity, lineDef2.lineLevel);
    const int dcwDrop2 = getDcwVelocityDrop(vel, lineDef2.dcwVelocity);
    const float velScaleDco2 = getDcoVelocityScale(vel, lineDef2.dcoVelocity);

    const int line1Note = v.line1Note;
    const int line2Note = v.line2Note;

    if (hasLine1 && !v.line1.finished)
    {
        if (lineDef1.dca.sustain != -1)
        {
            if (v.line1.dcaStage <= lineDef1.dca.sustain)
                v.line1.dcaStage = lineDef1.dca.sustain + 1;
        }
        else
        {
            v.line1.dcaStage = lineDef1.dca.end;
        }
        if (v.line1.dcaStage > lineDef1.dca.end) v.line1.dcaStage = lineDef1.dca.end;
        writeDcaStep(chip, v1, lineDef1.dca, v.line1.dcaStage, dcaDrop1, lineDef1.dcaKeyFollow, line1Note, true);

        if (lineDef1.dcw.sustain != -1)
        {
            if (v.line1.dcwStage <= lineDef1.dcw.sustain)
                v.line1.dcwStage = lineDef1.dcw.sustain + 1;
        }
        else
        {
            v.line1.dcwStage = lineDef1.dcw.end;
        }
        if (v.line1.dcwStage > lineDef1.dcw.end) v.line1.dcwStage = lineDef1.dcw.end;
        writeDcwStep(chip, v1, lineDef1.dcw, v.line1.dcwStage, dcwDrop1, lineDef1.dcwKeyFollow, line1Note, true);

        if (lineDef1.dco.sustain != -1)
        {
            if (v.line1.dcoStage <= lineDef1.dco.sustain)
                v.line1.dcoStage = lineDef1.dco.sustain + 1;
        }
        else
        {
            v.line1.dcoStage = lineDef1.dco.end;
        }
        if (v.line1.dcoStage > lineDef1.dco.end) v.line1.dcoStage = lineDef1.dco.end;
        writeDcoStep(chip, v1, lineDef1.dco, v.line1.dcoStage, velScaleDco1, 0, line1Note, true);
    }

    if (hasLine2 && !v.line2.finished)
    {
        if (lineDef2.dca.sustain != -1)
        {
            if (v.line2.dcaStage <= lineDef2.dca.sustain)
                v.line2.dcaStage = lineDef2.dca.sustain + 1;
        }
        else
        {
            v.line2.dcaStage = lineDef2.dca.end;
        }
        if (v.line2.dcaStage > lineDef2.dca.end) v.line2.dcaStage = lineDef2.dca.end;
        writeDcaStep(chip, v2, lineDef2.dca, v.line2.dcaStage, dcaDrop2, lineDef2.dcaKeyFollow, line2Note, true);

        if (lineDef2.dcw.sustain != -1)
        {
            if (v.line2.dcwStage <= lineDef2.dcw.sustain)
                v.line2.dcwStage = lineDef2.dcw.sustain + 1;
        }
        else
        {
            v.line2.dcwStage = lineDef2.dcw.end;
        }
        if (v.line2.dcwStage > lineDef2.dcw.end) v.line2.dcwStage = lineDef2.dcw.end;
        writeDcwStep(chip, v2, lineDef2.dcw, v.line2.dcwStage, dcwDrop2, lineDef2.dcwKeyFollow, line2Note, true);

        if (lineDef2.dco.sustain != -1)
        {
            if (v.line2.dcoStage <= lineDef2.dco.sustain)
                v.line2.dcoStage = lineDef2.dco.sustain + 1;
        }
        else
        {
            v.line2.dcoStage = lineDef2.dco.end;
        }
        if (v.line2.dcoStage > lineDef2.dco.end) v.line2.dcoStage = lineDef2.dco.end;
        writeDcoStep(chip, v2, lineDef2.dco, v.line2.dcoStage, velScaleDco2, 0, line2Note, true);
    }
}

void CZ1Engine::noteOff(int midiNote, int /*velocity*/)
{
    heldNotes.erase(std::remove(heldNotes.begin(), heldNotes.end(), midiNote), heldNotes.end());

    if (effectSettings.soloOn)
    {
        auto& monoVoice = allocatedVoices[0];
        if (monoVoice.active && monoVoice.midiNote == midiNote && !monoVoice.isReleased)
        {
            if (!heldNotes.empty())
            {
                const int prevNote = heldNotes.back();
                triggerVoiceNoteOn(prevNote, monoVoice.velocity, true);
                return;
            }
            for (auto& v : allocatedVoices)
            {
                if (v.active && v.midiNote == midiNote && !v.isReleased)
                {
                    v.keyHeld = false;
                    if (!sustainPedal)
                        triggerVoiceRelease(v);
                }
            }
        }
        return;
    }

    for (auto& v : allocatedVoices)
    {
        if (v.active && v.midiNote == midiNote && !v.isReleased)
        {
            v.keyHeld = false;
            if (sustainPedal)
            {
                continue;
            }
            triggerVoiceRelease(v);
        }
    }
}

void CZ1Engine::setSustainPedal(bool down)
{
    sustainPedal = down;
    if (!down)
    {
        for (auto& v : allocatedVoices)
        {
            if (v.active && !v.isReleased && !v.keyHeld)
            {
                triggerVoiceRelease(v);
            }
        }
    }
}

void CZ1Engine::handleControlChange(int controller, int value)
{
    if (controller == 64)
    {
        setSustainPedal(value >= 64);
    }
    else if (controller == 1)
    {
        setModWheel(std::clamp(static_cast<float>(value) / 127.0f, 0.0f, 1.0f));
    }
    else if (controller == 5)
    {
        effectSettings.portamentoTime = std::clamp(static_cast<int>(std::round((static_cast<float>(value) / 127.0f) * 99.0f)), 0, 99);
    }
    else if (controller == 65)
    {
        setPortamentoOn(value >= 64);
    }
}

void CZ1Engine::allNotesOff()
{
    heldNotes.clear();
    sustainPedal = false;
    for (auto& v : allocatedVoices)
    {
        if (v.active && !v.isReleased)
        {
            v.keyHeld = false;
            triggerVoiceRelease(v);
        }
    }
}

int CZ1Engine::getActiveVoiceCount() const
{
    int count = 0;
    for (const auto& v : allocatedVoices)
    {
        if (v.active) ++count;
    }
    return count;
}

void CZ1Engine::processEnvelopeSequencer()
{
    const auto& preset = getCurrentPresetDef();
    const int lineMode = preset.lineMode;
    const auto& lineDef1 = preset.lines[0];
    const auto& lineDef2 = (lineMode == 2) ? preset.lines[0] : preset.lines[1];
    const bool hasLine1 = (lineMode != 1);
    const bool hasLine2 = (lineMode != 0);

    for (auto& v : allocatedVoices)
    {
        if (!v.active) continue;

        const int v1 = v.v1;
        const int v2 = v.v2;
        Upd933Chip& chip = chips[static_cast<size_t>(v.chipIndex)];
        const int kOffset = v.keyRateOffset;

        const int vel = v.velocity;
        const int note = v.midiNote;
        const int line1Note = v.line1Note;
        const int line2Note = v.line2Note;
        const bool isReleased = v.isReleased;

        const int dcaDrop1 = getDcaVelocityDrop(vel, lineDef1.dcaVelocity, lineDef1.lineLevel);
        const int dcwDrop1 = getDcwVelocityDrop(vel, lineDef1.dcwVelocity);
        const float velScaleDco1 = getDcoVelocityScale(vel, lineDef1.dcoVelocity);

        const int dcaDrop2 = getDcaVelocityDrop(vel, lineDef2.dcaVelocity, lineDef2.lineLevel);
        const int dcwDrop2 = getDcwVelocityDrop(vel, lineDef2.dcwVelocity);
        const float velScaleDco2 = getDcoVelocityScale(vel, lineDef2.dcoVelocity);

        // Portamento / Glide pitch ramp (Manual p.16-17)
        const int baseOctShift = preset.octave * 12 * 512;
        const int keyShift = (note - 60) * 512;
        v.targetPitchUnits = static_cast<float>(std::clamp(0x6a00 + keyShift + baseOctShift, 0, 0xffff));

        if (v.currentPitchUnits != v.targetPitchUnits)
        {
            if (v.pitchGlideStep <= 0.0f)
                v.currentPitchUnits = v.targetPitchUnits;
            else if (v.currentPitchUnits < v.targetPitchUnits)
                v.currentPitchUnits = std::min(v.targetPitchUnits, v.currentPitchUnits + v.pitchGlideStep);
            else
                v.currentPitchUnits = std::max(v.targetPitchUnits, v.currentPitchUnits - v.pitchGlideStep);
        }

        if (v.noteOnCounter == globalNoteCounter)
        {
            lastPortamentoPitchUnits = v.currentPitchUnits;
            hasLastPortamentoPitch = true;
        }

        // Vibrato LFO Modulation (every 64 samples, ~625 Hz) + MODULATION ON/OFF + Wheel/AfterTouch
        int vibDepthIdx = std::clamp(currentVibrato.depth, 0, 99);
        if (effectSettings.modulationOn)
        {
            const int mwDepth = static_cast<int>(std::round(effectSettings.modWheel * effectSettings.modWheelDepth));
            const int atDepth = static_cast<int>(std::round(effectSettings.afterTouch * effectSettings.modAfterTouchDepth));
            vibDepthIdx = std::clamp(std::max(mwDepth, atDepth), 0, 99);
        }

        if (vibDepthIdx == 0)
        {
            v.currentVibPitchOffset = 0;
        }
        else if ((chip.sampleCount & 63) == 0)
        {
            const int dIdx = std::clamp(currentVibrato.delay, 0, 99);
            const int rIdx = std::clamp(currentVibrato.rate, 0, 99);
            const int delaySteps = static_cast<int>(CZSysEx::kVibDelayWords[dIdx] * 8);

            if (v.vibratoDelayCounter < delaySteps)
            {
                v.vibratoDelayCounter++;
                v.currentVibPitchOffset = 0;
            }
            else
            {
                // Hardware 24-bit phase accumulator at 40 kHz native uPD933 sample rate
                const float rateHz = static_cast<float>(CZSysEx::kVibRateWords[rIdx]) * (static_cast<float>(NATIVE_RATE) / 16777216.0f);
                v.vibratoPhase = std::fmod(v.vibratoPhase + rateHz * (64.0f / static_cast<float>(NATIVE_RATE)), 1.0f);

                float lfo = 0.0f;
                switch (currentVibrato.wave)
                {
                    case 1: lfo = 1.0f - 4.0f * std::abs(v.vibratoPhase - 0.5f); break; // Triangle
                    case 2: lfo = v.vibratoPhase * 2.0f - 1.0f; break;                  // Saw Up
                    case 3: lfo = 1.0f - v.vibratoPhase * 2.0f; break;                  // Saw Down
                    default: lfo = (v.vibratoPhase < 0.5f) ? 1.0f : -1.0f; break;       // Square
                }

                const float maxCents = (static_cast<float>(CZSysEx::kVibDepthWords[vibDepthIdx]) / 768.0f) * 200.0f;
                v.currentVibPitchOffset = static_cast<int>(std::round((lfo * maxCents / 100.0f) * 512.0f));
            }
        }

        // Pitch Bend Wheel + Portamento/Glide + Vibrato + Unison Detune Pitch Update
        const int bendShift = static_cast<int>(std::round(effectSettings.pitchBend * effectSettings.bendRange * 512.0f));
        const uint16_t nextV1Pitch = static_cast<uint16_t>(std::clamp(
            static_cast<int>(std::round(v.currentPitchUnits)) + bendShift + v.currentVibPitchOffset + v.unisonPitchOffset, 0, 0xffff));
        if (chip.voices[v1].pitch != nextV1Pitch)
        {
            chip.voices[v1].pitch = nextV1Pitch;
            chip.updatePitchStep(v1, pitchTable, pitchFine);
        }
        if (hasLine2)
        {
            const int detuneShift = static_cast<int>(std::round(preset.detuneSemitones * 512.0f));
            const uint16_t nextV2Pitch = static_cast<uint16_t>(std::clamp(static_cast<int>(nextV1Pitch) + detuneShift, 0, 0xffff));
            if (chip.voices[v2].pitch != nextV2Pitch)
            {
                chip.voices[v2].pitch = nextV2Pitch;
                chip.updatePitchStep(v2, pitchTable, pitchFine);
            }
        }

        // Line 1 Progression
        if (hasLine1 && !v.line1.finished)
        {
            if (chip.dca[v1].current == chip.dca[v1].target)
            {
                if (v.line1.dcaStage == lineDef1.dca.sustain && !isReleased)
                {
                    // Hold sustain
                }
                else if (v.line1.dcaStage < lineDef1.dca.end)
                {
                    v.line1.dcaStage++;
                    writeDcaStep(chip, v1, lineDef1.dca, v.line1.dcaStage, dcaDrop1, lineDef1.dcaKeyFollow, line1Note, isReleased);
                }
                else
                {
                    if (chip.dca[v1].current == 0)
                    {
                        v.line1.finished = true;
                        chip.writeReg(0x00 + v1, 0xff80);
                    }
                }
            }

            if (chip.dcw[v1].current == chip.dcw[v1].target)
            {
                if (v.line1.dcwStage == lineDef1.dcw.sustain && !isReleased)
                {
                    // Hold sustain
                }
                else if (v.line1.dcwStage < lineDef1.dcw.end)
                {
                    v.line1.dcwStage++;
                    writeDcwStep(chip, v1, lineDef1.dcw, v.line1.dcwStage, dcwDrop1, lineDef1.dcwKeyFollow, line1Note, isReleased);
                }
            }

            if (chip.dco[v1].current == chip.dco[v1].target)
            {
                if (v.line1.dcoStage == lineDef1.dco.sustain && !isReleased)
                {
                    // Hold sustain
                }
                else if (v.line1.dcoStage < lineDef1.dco.end)
                {
                    v.line1.dcoStage++;
                    writeDcoStep(chip, v1, lineDef1.dco, v.line1.dcoStage, velScaleDco1, 0, line1Note, isReleased);
                }
            }
        }

        // Line 2 Progression
        if (hasLine2 && !v.line2.finished)
        {
            if (chip.dca[v2].current == chip.dca[v2].target)
            {
                if (v.line2.dcaStage == lineDef2.dca.sustain && !isReleased)
                {
                    // Hold sustain
                }
                else if (v.line2.dcaStage < lineDef2.dca.end)
                {
                    v.line2.dcaStage++;
                    writeDcaStep(chip, v2, lineDef2.dca, v.line2.dcaStage, dcaDrop2, lineDef2.dcaKeyFollow, line2Note, isReleased);
                }
                else
                {
                    if (chip.dca[v2].current == 0)
                    {
                        v.line2.finished = true;
                        chip.writeReg(0x00 + v2, 0xff80);
                    }
                }
            }

            if (chip.dcw[v2].current == chip.dcw[v2].target)
            {
                if (v.line2.dcwStage == lineDef2.dcw.sustain && !isReleased)
                {
                    // Hold sustain
                }
                else if (v.line2.dcwStage < lineDef2.dcw.end)
                {
                    v.line2.dcwStage++;
                    writeDcwStep(chip, v2, lineDef2.dcw, v.line2.dcwStage, dcwDrop2, lineDef2.dcwKeyFollow, line2Note, isReleased);
                }
            }

            if (chip.dco[v2].current == chip.dco[v2].target)
            {
                if (v.line2.dcoStage == lineDef2.dco.sustain && !isReleased)
                {
                    // Hold sustain
                }
                else if (v.line2.dcoStage < lineDef2.dco.end)
                {
                    v.line2.dcoStage++;
                    writeDcoStep(chip, v2, lineDef2.dco, v.line2.dcoStage, velScaleDco2, 0, line2Note, isReleased);
                }
            }
        }

        const bool line1Done = !hasLine1 || v.line1.finished;
        const bool line2Done = !hasLine2 || v.line2.finished;
        if (line1Done && line2Done)
        {
            v.active = false;
            v.isReleased = false;
            chip.writeReg(0x00 + v1, 0xff80);
            chip.writeReg(0x00 + v2, 0xff80);
            chip.writeReg(0x20 + v1, 0x7f80);
            chip.writeReg(0x20 + v2, 0x7f80);
            chip.writeReg(0x10 + v1, 0x7f80);
            chip.writeReg(0x10 + v2, 0x7f80);
        }
    }
}

static inline float softLimit(float x)
{
    constexpr float threshold = 0.85f;
    if (std::abs(x) <= threshold)
        return x;
    const float excess = std::abs(x) - threshold;
    constexpr float margin = 1.0f - threshold;
    const float compressed = threshold + margin * std::tanh(excess / margin);
    return (x < 0.0f) ? -compressed : compressed;
}

float CZ1Engine::readBbdLine(int lineIndex, float delaySamples) const
{
    const int intDelay = static_cast<int>(std::floor(delaySamples));
    const float frac = delaySamples - static_cast<float>(intDelay);
    const int idx0 = (bbdWritePos - intDelay + BBD_BUF_SIZE) & BBD_BUF_MASK;
    const int idx1 = (bbdWritePos - intDelay - 1 + BBD_BUF_SIZE) & BBD_BUF_MASK;
    const auto& buf = bbdBuffers[static_cast<size_t>(lineIndex)];
    return buf[static_cast<size_t>(idx0)] + frac * (buf[static_cast<size_t>(idx1)] - buf[static_cast<size_t>(idx0)]);
}

void CZ1Engine::renderNativeSample(float& outLeft, float& outRight)
{
    processEnvelopeSequencer();

    // Smooth DCW depth offsets (~5ms time constant at 40 kHz) to prevent zipper noise during DAW/MIDI sweeps
    constexpr float kDcwSmoothAlpha = 0.005f;
    if (std::abs(dcw1DepthOffset - smoothedDcw1DepthOffset) < 1e-6f)
        smoothedDcw1DepthOffset = dcw1DepthOffset;
    else
        smoothedDcw1DepthOffset += (dcw1DepthOffset - smoothedDcw1DepthOffset) * kDcwSmoothAlpha;

    if (std::abs(dcw2DepthOffset - smoothedDcw2DepthOffset) < 1e-6f)
        smoothedDcw2DepthOffset = dcw2DepthOffset;
    else
        smoothedDcw2DepthOffset += (dcw2DepthOffset - smoothedDcw2DepthOffset) * kDcwSmoothAlpha;

    // Smooth Wavetable Frame Positions (~5ms time constant at 40 kHz) to prevent zipper noise
    constexpr float kWtSmoothAlpha = 0.005f;
    for (int l = 0; l < 2; ++l)
    {
        if (std::abs(wtPositions[static_cast<size_t>(l)] - smoothedWtPositions[static_cast<size_t>(l)]) < 1e-6f)
            smoothedWtPositions[static_cast<size_t>(l)] = wtPositions[static_cast<size_t>(l)];
        else
            smoothedWtPositions[static_cast<size_t>(l)] += (wtPositions[static_cast<size_t>(l)] - smoothedWtPositions[static_cast<size_t>(l)]) * kWtSmoothAlpha;
    }

    const bool mirrorLine1 = (getCurrentPresetDef().lineMode == 2);
    const float effDcw1Offset = smoothedDcw1DepthOffset;
    const float effDcw2Offset = mirrorLine1 ? smoothedDcw1DepthOffset : smoothedDcw2DepthOffset;

    const bool wt1Active = (lineSources[0] == OscSource::Wavetable && wavetables[0].valid);
    const int l2Idx = mirrorLine1 ? 0 : 1;
    const bool wt2Active = (lineSources[static_cast<size_t>(l2Idx)] == OscSource::Wavetable && wavetables[static_cast<size_t>(l2Idx)].valid);

    float totalLeft = 0.0f;
    float totalRight = 0.0f;

    // Render each active voice pair (v1 before v2 to preserve Ring Mod / Noise Mod / Mute Other)
    // with per-voice stereo panning, unison gain normalization (1 / sqrt(N)), and wavetable position spread.
    for (int i = 0; i < NUM_VOICE_PAIRS; ++i)
    {
        const auto& v = allocatedVoices[static_cast<size_t>(i)];
        if (!v.active)
            continue;

        Upd933Chip& chip = chips[static_cast<size_t>(v.chipIndex)];

        const WavetableRenderContext wtCtx1 {
            wt1Active,
            &wavetables[0],
            std::clamp(smoothedWtPositions[0] + v.wtPositionOffset, 0.0f, 1.0f)
        };
        const WavetableRenderContext wtCtx2 {
            wt2Active,
            &wavetables[static_cast<size_t>(l2Idx)],
            std::clamp(smoothedWtPositions[static_cast<size_t>(l2Idx)] + v.wtPositionOffset, 0.0f, 1.0f)
        };

        const int16_t s1 = chip.renderVoiceSample(v.v1, cosineTable, volumeTable, pitchTable, pitchFine, effDcw1Offset, &wtCtx1);
        const int16_t s2 = chip.renderVoiceSample(v.v2, cosineTable, volumeTable, pitchTable, pitchFine, effDcw2Offset, &wtCtx2);

        const float pairSample = (static_cast<float>(static_cast<int32_t>(s1) + static_cast<int32_t>(s2)) / 32768.0f) * v.unisonGain;
        totalLeft  += pairSample * v.panL;
        totalRight += pairSample * v.panR;
    }

    for (auto& chip : chips)
        chip.sampleCount++;

    // Analog BBD Stereo Chorus (MN3209 x 3, 256-stage 3-phase ensemble)
    const float depth = std::clamp(chorusDepth, 0.0f, 1.0f);
    if (chorusEnabled && depth > 0.0f)
    {
        constexpr float TWO_PI = 2.0f * static_cast<float>(M_PI);
        constexpr float PHASE_120 = TWO_PI / 3.0f;
        constexpr float PHASE_240 = (2.0f * TWO_PI) / 3.0f;
        constexpr float SLOW_LFO_INC = (TWO_PI * 0.56f) / static_cast<float>(NATIVE_RATE);
        constexpr float FAST_LFO_INC = (TWO_PI * 7.14f) / static_cast<float>(NATIVE_RATE);
        static const float PRE_LPF_ALPHA  = 1.0f - std::exp((-TWO_PI * 9000.0f) / static_cast<float>(NATIVE_RATE));
        static const float POST_LPF_ALPHA = 1.0f - std::exp((-TWO_PI * 8800.0f) / static_cast<float>(NATIVE_RATE));
        static constexpr float BASE_DELAY_MS[BBD_NUM_LINES] = { 2.20f, 2.25f, 2.30f };

        // 1. Advance dual LFOs (~0.56 Hz slow + ~7.14 Hz fast)
        bbdSlowPhase += SLOW_LFO_INC;
        if (bbdSlowPhase >= TWO_PI) bbdSlowPhase -= TWO_PI;

        bbdFastPhase += FAST_LFO_INC;
        if (bbdFastPhase >= TWO_PI) bbdFastPhase -= TWO_PI;

        // 2. Pre-BBD anti-aliasing LPF (~9.0 kHz) + subtle soft saturation (mono sum into BBD lines)
        const float monoForBbd = 0.5f * (totalLeft + totalRight);
        bbdPreLpfState += PRE_LPF_ALPHA * (monoForBbd - bbdPreLpfState);
        const float preSat = std::tanh(bbdPreLpfState * 1.25f) / 1.25f;

        bbdBuffers[0][static_cast<size_t>(bbdWritePos)] = preSat;
        bbdBuffers[1][static_cast<size_t>(bbdWritePos)] = preSat;
        bbdBuffers[2][static_cast<size_t>(bbdWritePos)] = preSat;

        // 3. 3 parallel short BBD delay lines (~1.5 ms - 3.0 ms) with 120-deg phase spacing
        constexpr float msToSamples = static_cast<float>(NATIVE_RATE) * 0.001f;
        const float mod0 = depth * (0.58f * std::sin(bbdSlowPhase) + 0.14f * std::sin(bbdFastPhase));
        const float mod1 = depth * (0.58f * std::sin(bbdSlowPhase + PHASE_120) + 0.14f * std::sin(bbdFastPhase + PHASE_120));
        const float mod2 = depth * (0.58f * std::sin(bbdSlowPhase + PHASE_240) + 0.14f * std::sin(bbdFastPhase + PHASE_240));

        const float d0 = readBbdLine(0, (BASE_DELAY_MS[0] + mod0) * msToSamples);
        const float d1 = readBbdLine(1, (BASE_DELAY_MS[1] + mod1) * msToSamples);
        const float d2 = readBbdLine(2, (BASE_DELAY_MS[2] + mod2) * msToSamples);

        bbdWritePos = (bbdWritePos + 1) & BBD_BUF_MASK;

        // 4. Stereo output routing: L = Line 1 + part of Line 2; R = Line 3 + inverted Line 2
        const float wetRawL = 0.7071f * d0 + 0.5f * d1;
        const float wetRawR = 0.7071f * d2 - 0.5f * d1;

        // 5. Post-BBD subtle soft saturation + clock-noise removal LPF (~8.8 kHz)
        const float postSatL = std::tanh(wetRawL * 1.15f) / 1.15f;
        const float postSatR = std::tanh(wetRawR * 1.15f) / 1.15f;
        bbdPostLpfL += POST_LPF_ALPHA * (postSatL - bbdPostLpfL);
        bbdPostLpfR += POST_LPF_ALPHA * (postSatR - bbdPostLpfR);

        // 6. Mix Stereo Dry (preserving UNISON stereo image) + Stereo BBD Wet
        outLeft  = softLimit(totalLeft  * 0.70f + bbdPostLpfL * 0.44f * depth);
        outRight = softLimit(totalRight * 0.70f + bbdPostLpfR * 0.44f * depth);
    }
    else
    {
        // Chorus OFF or Depth == 0 -> preserve full stereo UNISON panning
        outLeft  = softLimit(totalLeft);
        outRight = softLimit(totalRight);
    }

    // AMP. AFTER TOUCH RANGE (00..15, Manual p.18-19)
    const int ampRange = effectSettings.ampAfterTouchRange;
    float targetAtGain = 1.0f;
    if (ampRange > 0)
    {
        const float minGain = 1.0f - (static_cast<float>(ampRange) / 15.0f) * 0.75f;
        targetAtGain = minGain + (1.0f - minGain) * effectSettings.afterTouch;
    }
    smoothedAtGain += (targetAtGain - smoothedAtGain) * 0.005f;
    outLeft  *= smoothedAtGain;
    outRight *= smoothedAtGain;
}

void CZ1Engine::loadPreset(int presetIndex)
{
    if (activePresets.empty())
        return;
    currentPresetIndex = std::clamp(presetIndex, 0, static_cast<int>(activePresets.size()) - 1);
    syncDetuneAndVibratoFromPreset();
    applyPresetWaveforms(true);
}

const char* CZ1Engine::getPresetName(int presetIndex) const
{
    if (activePresets.empty())
        return "Unknown";
    const int idx = std::clamp(presetIndex, 0, static_cast<int>(activePresets.size()) - 1);
    return activePresets[idx].name;
}

const char* CZ1Engine::getPresetSlot(int presetIndex) const
{
    if (activePresets.empty())
        return "U-01";
    const int idx = std::clamp(presetIndex, 0, static_cast<int>(activePresets.size()) - 1);
    return activePresets[idx].slot;
}

const CZ1PresetDef& CZ1Engine::getPresetDef(int presetIndex) const
{
    static CZ1PresetDef dummy{};
    if (activePresets.empty())
        return dummy;
    const int idx = std::clamp(presetIndex, 0, static_cast<int>(activePresets.size()) - 1);
    return activePresets[idx];
}

const CZ1PresetDef& CZ1Engine::getCurrentPresetDef() const
{
    return getPresetDef(currentPresetIndex);
}

CZ1PresetDef& CZ1Engine::getCurrentPresetMutable()
{
    static CZ1PresetDef dummy{};
    if (activePresets.empty())
        return dummy;
    const int idx = std::clamp(currentPresetIndex, 0, static_cast<int>(activePresets.size()) - 1);
    return activePresets[idx];
}

const char* CZ1Engine::getWaveformName(uint8_t waveIndex)
{
    static const char* const names[] = {
        "Sawtooth", "Square", "Pulse", "Double Sine",
        "Saw-Pulse", "Reso Saw", "Reso Triangle", "Reso Trapezoid"
    };
    return names[waveIndex & 7];
}

const char* CZ1Engine::getWindowName(uint8_t windowIndex)
{
    static const char* const names[] = {
        "Off", "Sawtooth", "Triangle", "Trapezoid", "Pulse", "Double Saw", "Double Saw", "Double Saw"
    };
    return names[windowIndex & 7];
}

const char* CZ1Engine::getLineModeName(int8_t lineMode)
{
    switch (lineMode)
    {
        case 0: return "LINE 1 (Single Line, 8v)";
        case 1: return "LINE 2 (Single Line, 8v)";
        case 2: return "LINE 1+1' (Detuned Dual, 4v)";
        case 3: return "LINE 1+2' (Distinct Dual, 4v)";
        default: return "LINE 1";
    }
}

void CZ1Engine::setLineSource(int lineIndex, OscSource source)
{
    const size_t idx = static_cast<size_t>(std::clamp(lineIndex, 0, 1));
    lineSources[idx] = source;
}

CZ1Engine::OscSource CZ1Engine::getLineSource(int lineIndex) const
{
    const size_t idx = static_cast<size_t>(std::clamp(lineIndex, 0, 1));
    return lineSources[idx];
}

void CZ1Engine::setLineWavetable(int lineIndex, std::vector<float>&& monoSamples, int numFrames, const std::string& name)
{
    const size_t idx = static_cast<size_t>(std::clamp(lineIndex, 0, 1));
    auto& slot = wavetables[idx];
    const int clampedFrames = std::clamp(numFrames, 0, WAVETABLE_MAX_FRAMES);
    const size_t expectedSamples = static_cast<size_t>(clampedFrames) * static_cast<size_t>(WAVETABLE_FRAME_SIZE);
    if (clampedFrames > 0 && monoSamples.size() >= expectedSamples)
    {
        monoSamples.resize(expectedSamples);
        slot.samples = std::move(monoSamples);
        slot.numFrames = clampedFrames;
        slot.name = name.empty() ? "Wavetable.wav" : name;
        slot.valid = true;
    }
    else
    {
        clearLineWavetable(lineIndex);
    }
}

void CZ1Engine::clearLineWavetable(int lineIndex)
{
    const size_t idx = static_cast<size_t>(std::clamp(lineIndex, 0, 1));
    auto& slot = wavetables[idx];
    slot.samples.clear();
    slot.numFrames = 0;
    slot.name = "No WAV Loaded";
    slot.valid = false;
}

const CZ1Engine::WavetableSlot& CZ1Engine::getLineWavetable(int lineIndex) const
{
    const size_t idx = static_cast<size_t>(std::clamp(lineIndex, 0, 1));
    return wavetables[idx];
}

void CZ1Engine::setWavetablePosition(int lineIndex, float pos0to1)
{
    const size_t idx = static_cast<size_t>(std::clamp(lineIndex, 0, 1));
    wtPositions[idx] = std::clamp(pos0to1, 0.0f, 1.0f);
}

float CZ1Engine::getWavetablePosition(int lineIndex) const
{
    const size_t idx = static_cast<size_t>(std::clamp(lineIndex, 0, 1));
    return wtPositions[idx];
}



