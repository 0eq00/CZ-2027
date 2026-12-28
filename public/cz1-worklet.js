// license:BSD-3-Clause
// copyright-holders:Devin Acker
// Ported from MAME (upd933.cpp / upd933.h)
// Casio CZ-1 NEC uPD933 Phase Distortion AudioWorkletProcessor
// Direct port of Source/CZ1Engine.cpp (MAME uPD933 algorithms + MN3209 BBD Stereo Chorus)

const NATIVE_RATE = 40000;
const NOTE_SHIFT = 9;
const PITCH_SHIFT = 20;
const PITCH_FINE_SHIFT = 12;
const VOLUME_SHIFT = 12;
const ENV_DCA_SHIFT = 16;
const ENV_DCW_SHIFT = 16;
const ENV_DCO_SHIFT = 11;
const NUM_CHIPS = 16;
const NUM_VOICE_PAIRS = 64;
const WT_FRAME_SIZE = 2048;
const WT_FRAME_MASK = WT_FRAME_SIZE - 1;
const WT_MAX_FRAMES = 256;
const INV_PITCH_SCALE = 1.0 / (1 << PITCH_SHIFT);

function sampleWavetableInterpolated(wt, phaseNorm, position) {
  if (!wt || !wt.samples || wt.numFrames <= 0) return 0.0;
  let p = phaseNorm - Math.floor(phaseNorm);
  if (p < 0.0) p += 1.0;

  const idxF = p * WT_FRAME_SIZE;
  const idx0 = Math.floor(idxF) & WT_FRAME_MASK;
  const idx1 = (idx0 + 1) & WT_FRAME_MASK;
  const fracS = idxF - Math.floor(idxF);

  const clampedPos = position < 0.0 ? 0.0 : position > 1.0 ? 1.0 : position;
  const frameF = clampedPos * (wt.numFrames - 1);
  const f0 = Math.min(Math.floor(frameF), wt.numFrames - 1);
  const f1 = Math.min(f0 + 1, wt.numFrames - 1);
  const fracF = frameF - f0;

  const samples = wt.samples;
  const base0 = f0 * WT_FRAME_SIZE;
  const s0 = samples[base0 + idx0] + fracS * (samples[base0 + idx1] - samples[base0 + idx0]);
  if (f0 === f1 || fracF <= 1e-6) return s0;

  const base1 = f1 * WT_FRAME_SIZE;
  const s1 = samples[base1 + idx0] + fracS * (samples[base1 + idx1] - samples[base1 + idx0]);
  return s0 + fracF * (s1 - s0);
}

// Interleaved dual-line voice pairs across 16 uPD933 chips (64 pairs = 128 oscillators)
const VOICE_PAIRS = [];
for (const [v1, v2] of [[7, 2], [1, 4], [3, 6], [5, 0]]) {
  for (let chipIndex = 0; chipIndex < NUM_CHIPS; chipIndex++) {
    VOICE_PAIRS.push({ chipIndex, v1, v2 });
  }
}

const VOICE_MAP = [5, 0, 7, 2, 1, 4, 3, 6];

// Roland JP-8000 Super SAW inspired symmetric non-linear pitch spacing (outer voices spread wider)
const UNISON_DETUNE_TABLE = [
  [ 0.00,  0.00,  0.00,  0.00,  0.00,  0.00,  0.00],
  [-1.00,  1.00,  0.00,  0.00,  0.00,  0.00,  0.00],
  [-1.00,  0.00,  1.00,  0.00,  0.00,  0.00,  0.00],
  [-1.00, -0.32,  0.32,  1.00,  0.00,  0.00,  0.00],
  [-1.00, -0.42,  0.00,  0.42,  1.00,  0.00,  0.00],
  [-1.00, -0.56, -0.18,  0.18,  0.56,  1.00,  0.00],
  [-1.00, -0.57, -0.18,  0.00,  0.18,  0.57,  1.00],
];

// Alternating L/R stereo pan table so flat & sharp voices balance evenly across left and right
const UNISON_PAN_TABLE = [
  [ 0.00,  0.00,  0.00,  0.00,  0.00,  0.00,  0.00],
  [-1.00,  1.00,  0.00,  0.00,  0.00,  0.00,  0.00],
  [-1.00,  0.00,  1.00,  0.00,  0.00,  0.00,  0.00],
  [-1.00,  0.45, -0.45,  1.00,  0.00,  0.00,  0.00],
  [-1.00,  0.50,  0.00, -0.50,  1.00,  0.00,  0.00],
  [-1.00,  0.60, -0.25,  0.25, -0.60,  1.00,  0.00],
  [-1.00,  0.66, -0.33,  0.00,  0.33, -0.66,  1.00],
];

const kVibDelayWords = [
  0x0000, 0x0001, 0x0002, 0x0003, 0x0004, 0x0005, 0x0006, 0x0007, 0x0008, 0x0009,
  0x000a, 0x000b, 0x000c, 0x000d, 0x000e, 0x000f, 0x0010, 0x0011, 0x0012, 0x0013,
  0x0014, 0x0015, 0x0016, 0x0017, 0x0018, 0x0019, 0x001a, 0x001b, 0x001c, 0x001d,
  0x001e, 0x001f, 0x0021, 0x0023, 0x0025, 0x0027, 0x0029, 0x002b, 0x002d, 0x002f,
  0x0031, 0x0033, 0x0035, 0x0037, 0x0039, 0x003b, 0x003d, 0x003f, 0x0043, 0x0047,
  0x004b, 0x004f, 0x0053, 0x0057, 0x005b, 0x005f, 0x0063, 0x0067, 0x006b, 0x006f,
  0x0073, 0x0077, 0x007b, 0x007f, 0x0087, 0x008f, 0x0097, 0x009f, 0x00a7, 0x00af,
  0x00b7, 0x00bf, 0x00c7, 0x00cf, 0x00d7, 0x00df, 0x00e7, 0x00ef, 0x00f7, 0x00ff,
  0x010f, 0x011f, 0x012f, 0x013f, 0x014f, 0x015f, 0x016f, 0x017f, 0x018f, 0x019f,
  0x01af, 0x01bf, 0x01cf, 0x01df, 0x01ef, 0x01ff, 0x021f, 0x023f, 0x025f, 0x027f,
];

const kVibRateWords = [
  0x0020, 0x0040, 0x0060, 0x0080, 0x00a0, 0x00c0, 0x00e0, 0x0000, 0x0120, 0x0140,
  0x0160, 0x0180, 0x01a0, 0x01c0, 0x01e0, 0x0200, 0x0220, 0x0240, 0x0260, 0x0280,
  0x02a0, 0x02c0, 0x03e0, 0x0300, 0x0320, 0x0340, 0x0360, 0x0380, 0x03a0, 0x03c0,
  0x03e0, 0x0400, 0x0460, 0x04a0, 0x04e0, 0x0520, 0x0560, 0x05a0, 0x05e0, 0x0620,
  0x0660, 0x06a0, 0x06e0, 0x0720, 0x0760, 0x07a0, 0x07e0, 0x0820, 0x08e0, 0x0960,
  0x09e0, 0x0a60, 0x0ae0, 0x0b60, 0x0be0, 0x0c60, 0x0ce0, 0x0d60, 0x0de0, 0x0e60,
  0x0ee0, 0x0f60, 0x0fe0, 0x1060, 0x11e0, 0x12e0, 0x13e0, 0x14e0, 0x15e0, 0x16e0,
  0x17e0, 0x18e0, 0x19e0, 0x1ae0, 0x1be0, 0x1ce0, 0x1de0, 0x1ee0, 0x1fe0, 0x20e0,
  0x23e0, 0x25e0, 0x27e0, 0x29e0, 0x2be0, 0x2de0, 0x2fe0, 0x31e0, 0x33e0, 0x35e0,
  0x37e0, 0x39e0, 0x3be0, 0x3de0, 0x3fe0, 0x41e0, 0x47e0, 0x4be0, 0x4fe0, 0x53e0,
];

const kVibDepthWords = [
  0x0001, 0x0002, 0x0003, 0x0004, 0x0005, 0x0006, 0x0007, 0x0008, 0x0009, 0x000a,
  0x000b, 0x000c, 0x000d, 0x000e, 0x000f, 0x0010, 0x0011, 0x0012, 0x0013, 0x0014,
  0x0015, 0x0016, 0x0017, 0x0018, 0x0019, 0x001a, 0x001b, 0x001c, 0x001d, 0x001e,
  0x001f, 0x0020, 0x0023, 0x0025, 0x0027, 0x0029, 0x002b, 0x002d, 0x002f, 0x0031,
  0x0033, 0x0035, 0x0037, 0x0039, 0x003b, 0x003d, 0x003f, 0x0041, 0x0047, 0x004b,
  0x004f, 0x0053, 0x0057, 0x005b, 0x005f, 0x0063, 0x0067, 0x006b, 0x006f, 0x0073,
  0x0077, 0x007b, 0x007f, 0x0083, 0x008f, 0x0097, 0x009f, 0x00a7, 0x00af, 0x00b7,
  0x00bf, 0x00c7, 0x00cf, 0x00d7, 0x00df, 0x00e7, 0x00ef, 0x00f7, 0x00ff, 0x0107,
  0x011f, 0x012f, 0x013f, 0x014f, 0x015f, 0x016f, 0x017f, 0x018f, 0x019f, 0x01af,
  0x01bf, 0x01cf, 0x01df, 0x01ef, 0x01ff, 0x020f, 0x023f, 0x025f, 0x027f, 0x0300,
];

function clamp(v, lo, hi) {
  return v < lo ? lo : v > hi ? hi : v;
}

function envRate(data) {
  return ((8 | (data & 7)) << (data >> 3)) >>> 0;
}

function softLimit(x) {
  const threshold = 0.85;
  const ax = Math.abs(x);
  if (ax <= threshold) return x;
  const margin = 1.0 - threshold;
  const compressed = threshold + margin * Math.tanh((ax - threshold) / margin);
  return x < 0 ? -compressed : compressed;
}

function getKeyRateOffset(midiNote) {
  if (midiNote <= 36) return 0;
  const x = (midiNote - 36) / 12.0;
  let off = x * x;
  if (x > 2.0) off += Math.pow(x - 2.0, 2.0) * 1.666;
  return Math.min(64, Math.round(off));
}

function getDcwAttackTarget(velocity) {
  const v = clamp(velocity, 0, 127);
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

function getLineLevelAttenuation(lineLevel) {
  const lvl = lineLevel === 0 ? 15 : clamp(lineLevel, 1, 15);
  return (15 - lvl) * 2;
}

function getVelocityAttenuationNorm(velocity) {
  return (127 - getDcwAttackTarget(velocity)) / 39.0;
}

function getDcaVelocityDrop(velocity, dcaVelocity, lineLevel) {
  const lineDrop = getLineLevelAttenuation(lineLevel);
  const velDrop =
    dcaVelocity > 0 ? Math.round(getVelocityAttenuationNorm(velocity) * (5.0 + dcaVelocity * 4.5)) : 0;
  return lineDrop + velDrop;
}

function getDcwVelocityDrop(velocity, dcwVelocity) {
  return dcwVelocity > 0 ? Math.round(getVelocityAttenuationNorm(velocity) * (dcwVelocity * 9.75)) : 0;
}

function getDcoVelocityScale(velocity, dcoVelocity) {
  if (dcoVelocity === 0) return 1.0;
  return Math.max(0.0, 1.0 - getVelocityAttenuationNorm(velocity) * (dcoVelocity / 15.0));
}

function getDurationSecondsForTime(timeVal) {
  if (timeVal <= 0) return 0.0;
  const norm = clamp(timeVal, 0, 99) / 99.0;
  return Math.pow(norm, 2.2) * 4.5 + 0.015;
}

class Envelope {
  constructor() {
    this.direction = 0;
    this.sustain = 1;
    this.irq = 0;
    this.rate = 0;
    this.target = 0;
    this.current = 0;
  }

  update() {
    if (this.current !== this.target) {
      if (!this.direction) {
        if (this.current > this.target || this.target - this.current <= this.rate) {
          this.current = this.target;
        } else {
          this.current = (this.current + this.rate) >>> 0;
        }
      } else {
        if (this.current < this.target || this.current - this.target <= this.rate) {
          this.current = this.target;
        } else {
          this.current = (this.current - this.rate) >>> 0;
        }
      }
    }
    if (!this.sustain && this.current === this.target) {
      this.irq = 1;
      this.sustain = 1;
    }
  }
}

class Voice {
  constructor() {
    this.reset();
  }

  reset() {
    this.wave0 = 0;
    this.wave1 = 0;
    this.window = 0;
    this.ringMod = 0;
    this.pitchMod = 0;
    this.muteOther = 0;
    this.pitch = 0;
    this.position = 0;
    this.pitchStep = 0;
    this.dcwLimit = 0;
    this.pmLevel = 0;
  }
}

class Upd933Chip {
  constructor() {
    this.voices = Array.from({ length: 8 }, () => new Voice());
    this.dca = Array.from({ length: 8 }, () => new Envelope());
    this.dcw = Array.from({ length: 8 }, () => new Envelope());
    this.dco = Array.from({ length: 8 }, () => new Envelope());
    this.regs = new Uint16Array(256);
    this.reset();
  }

  reset() {
    this.sampleCount = 0;
    this.lastSample = 0;
    this.noiseLfsr = 0x12345678;
    this.regs.fill(0);
    for (let i = 0; i < 8; i++) {
      this.voices[i].reset();
      this.dca[i] = new Envelope();
      this.dcw[i] = new Envelope();
      this.dco[i] = new Envelope();
    }
  }

  writeReg(reg, val) {
    const uval = val & 0xffff;
    this.regs[reg & 0xff] = uval;
    const vnum = reg & 7;
    const voice = this.voices[vnum];

    switch (reg >> 3) {
      case 0x0: {
        const env = this.dca[vnum];
        env.direction = (uval >> 15) & 1;
        env.rate = envRate((uval >> 8) & 0x7f);
        env.sustain = (uval >> 7) & 1;
        env.target = ((uval & 0x7f) << (ENV_DCA_SHIFT + 2)) >>> 0;
        env.irq = 0;
        break;
      }
      case 0x2: {
        const env = this.dco[vnum];
        env.direction = (uval >> 15) & 1;
        env.rate = envRate((uval >> 8) & 0x7f);
        env.sustain = (uval >> 7) & 1;
        let t = ((uval & 0x3f) << (ENV_DCO_SHIFT + 5)) >>> 0;
        if ((uval >> 6) & 1) t = (t << 5) >>> 0;
        env.target = t;
        env.irq = 0;
        break;
      }
      case 0x4: {
        const env = this.dcw[vnum];
        env.direction = (uval >> 15) & 1;
        env.rate = envRate((uval >> 8) & 0x7f);
        env.sustain = (uval >> 7) & 1;
        env.target = ((uval & 0x7f) << (ENV_DCW_SHIFT + 3)) >>> 0;
        env.irq = 0;
        break;
      }
      case 0xc:
        voice.pitch = uval;
        break;
      case 0xd:
        voice.wave0 = (uval >> 13) & 7;
        voice.wave1 = (uval >> 9) & 1 ? (uval >> 10) & 7 : voice.wave0;
        voice.window = (uval >> 6) & 7;
        voice.ringMod = (uval >> 5) & 1;
        voice.pitchMod = (uval >> 3) & 3;
        voice.muteOther = (uval >> 2) & 1;
        break;
      case 0x13:
        voice.position = (uval << (PITCH_SHIFT - 4)) >>> 0;
        break;
      case 0x17:
        if (vnum < 4) {
          this.voices[vnum << 1].pmLevel = (uval << 16) >> 16;
        }
        break;
      default:
        break;
    }
  }

  updatePitchStep(vnum, pitchTable, pitchFine) {
    const voice = this.voices[vnum];
    const pitch = (voice.pitch + (this.dco[vnum].current >>> ENV_DCO_SHIFT) + voice.pmLevel) | 0;
    let step = 0;

    if (pitch > 0 && pitch < 0x10000) {
      const note = (pitch >> NOTE_SHIFT) & 0x7f;
      const fine = pitch & ((1 << NOTE_SHIFT) - 1);
      step = pitchTable[note];
      if (fine) {
        step = (step + Math.floor((step >>> PITCH_FINE_SHIFT) * pitchFine[fine])) >>> 0;
      }
    }

    voice.pitchStep = step >>> 0;
    const lim = Math.min(0x400, step >>> (PITCH_SHIFT - 2));
    voice.dcwLimit = 0x400 - lim;
  }

  renderVoiceSample(vnum, cosine, volumeTable, pitchTable, pitchFine, dcwOffset, wtCtx) {
    const voice = this.voices[vnum];
    const pos = (voice.position >>> PITCH_SHIFT) & 0x7ff;
    const waveSel = (voice.position >>> (PITCH_SHIFT + 11)) & 1;

    const kMaxDcwDepth = 1016.0;
    const rawDcw = this.dcw[vnum].current >>> ENV_DCW_SHIFT;
    let modulatedDcw = rawDcw;
    if (dcwOffset !== 0.0) {
      const envDepthNorm = rawDcw / kMaxDcwDepth;
      const clampedDepth = clamp(envDepthNorm + dcwOffset, 0.0, 1.0);
      modulatedDcw = Math.round(clampedDepth * kMaxDcwDepth);
    }

    const ldcw = modulatedDcw < voice.dcwLimit ? modulatedDcw : voice.dcwLimit;
    const pivot = 0x400 > ldcw ? 0x400 - ldcw : 1;
    const activeWave = (waveSel === 0 ? voice.wave0 : voice.wave1) & 7;

    const volume = this.dca[vnum].current >>> ENV_DCA_SHIFT;
    const volGain = volume < 0x200 ? volumeTable[volume] : volumeTable[0x1ff];

    let sample = 0;
    const useWavetable = !!(wtCtx && wtCtx.enabled && wtCtx.slot && wtCtx.slot.numFrames > 0);

    if (useWavetable) {
      // Preserve all 20 fractional bits of voice.position for alias-clean continuous PD phase
      const posF = (voice.position & 0x7fffffff) * INV_PITCH_SCALE;
      const pivotF = pivot;
      let phaseF = 0.0;

      switch (activeWave) {
        case 0: // Sawtooth
          phaseF = posF < pivotF
            ? (posF * 1024.0) / pivotF
            : 1024.0 + ((posF - pivotF) * 1024.0) / (2048.0 - pivotF);
          break;
        case 1: { // Square
          const halfOffset = posF >= 1024.0 ? 1024.0 : 0.0;
          const p10 = posF - halfOffset;
          const ph10 = p10 < pivotF ? (p10 * 1024.0) / pivotF : 1023.0;
          phaseF = halfOffset + ph10;
          break;
        }
        case 2: // Pulse
          phaseF = posF < pivotF * 2.0 ? (posF * 2048.0) / (pivotF * 2.0) : 2047.0;
          break;
        case 3: // Silent
          phaseF = 0.0;
          break;
        case 4: // Double sine
          phaseF = posF < pivotF
            ? (posF * 2048.0) / pivotF
            : ((posF - pivotF) * 2048.0) / (2048.0 - pivotF);
          break;
        case 5: // Saw pulse
          if (posF < 1024.0) phaseF = posF;
          else if (posF < pivotF + 1024.0) phaseF = 1024.0 + ((posF - 1024.0) * 1024.0) / pivotF;
          else phaseF = 2047.0;
          break;
        case 6: // Resonance
          phaseF = (posF * (1.0 + ldcw / 64.0)) % 2048.0;
          break;
        case 7: { // Double pulse
          const p10 = posF >= 1024.0 ? posF - 1024.0 : posF;
          phaseF = p10 < pivotF ? (p10 * 1024.0) / pivotF : 2047.0;
          break;
        }
      }

      let winNorm = 0.0;
      switch (voice.window & 7) {
        case 0:
          break;
        case 1:
          winNorm = posF * (1.0 / 2048.0);
          break;
        case 2:
          winNorm = posF < 1024.0 ? 1.0 - posF * (1.0 / 1024.0) : (posF - 1024.0) * (1.0 / 1024.0);
          break;
        case 3:
          if (posF >= 1024.0) winNorm = (posF - 1024.0) * (1.0 / 1024.0);
          break;
        case 4:
          winNorm = posF < 1024.0 ? posF * (1.0 / 1024.0) : 1.0;
          break;
        default: {
          const p10 = posF >= 1024.0 ? posF - 1024.0 : posF;
          winNorm = 1.0 - p10 * (1.0 / 1024.0);
          break;
        }
      }

      let wtVal = 0.0;
      if (activeWave !== 3) {
        // Align -90 deg (+0.75 mod 1) so standard sin(2*pi*p) wavetables match CZ -cos(2*pi*p) phase
        const phaseNorm = phaseF * (1.0 / 2048.0) + 0.75;
        wtVal = sampleWavetableInterpolated(wtCtx.slot, phaseNorm, wtCtx.position);
      }
      if (winNorm > 0.0) {
        wtVal *= 1.0 - winNorm;
      }

      // Bipolar wavetable in [-1, 1] scaled by volGain * 0.5 matches cosine DCA gain staging exactly with zero DC offset
      sample = Math.round(wtVal * (volGain * 0.5));
    } else {
      let phase = 0;
      let win = 0;

      switch (activeWave) {
        case 0: // Sawtooth
          if (pos < pivot) phase = ((pos * 0x400) / pivot) | 0;
          else phase = (0x400 + ((pos - pivot) * 0x400) / (0x800 - pivot)) | 0;
          break;
        case 1: { // Square
          const p10 = pos & 0x3ff;
          phase = p10 < pivot ? ((p10 * 0x400) / pivot) | 0 : 0x3ff;
          phase |= pos & 0x400;
          break;
        }
        case 2: // Pulse
          if (pos < pivot * 2) phase = ((pos * 0x800) / (pivot * 2)) | 0;
          else phase = 0x7ff;
          break;
        case 3: // Silent
          break;
        case 4: // Double sine
          if (pos < pivot) phase = ((pos * 0x800) / pivot) | 0;
          else phase = (((pos - pivot) * 0x800) / (0x800 - pivot)) | 0;
          break;
        case 5: // Saw pulse
          if (pos < 0x400) phase = pos;
          else if (pos < pivot + 0x400) phase = (0x400 + (((pos & 0x3ff) * 0x400) / pivot)) | 0;
          else phase = 0x7ff;
          break;
        case 6: // Resonance
          phase = (pos + ((pos * ldcw) >> 6)) & 0x7ff;
          break;
        case 7: // Double pulse
          if ((pos & 0x3ff) < pivot) phase = (((pos & 0x3ff) * 0x400) / pivot) | 0;
          else phase = 0x7ff;
          break;
      }

      switch (voice.window & 7) {
        case 0:
          break;
        case 1:
          win = pos;
          break;
        case 2:
          win = (pos & 0x3ff) * 2;
          if (pos < 0x400) win ^= 0x7fe;
          break;
        case 3:
          if (pos >= 0x400) win = (pos & 0x3ff) * 2;
          break;
        case 4:
          win = pos < 0x400 ? pos * 2 : 0x7ff;
          break;
        default:
          win = (0x3ff ^ (pos & 0x3ff)) * 2;
          break;
      }

      sample = cosine[phase & 0x7ff];
      if (win) sample = Math.trunc((sample * (0x800 - win)) / 0x800);
      sample = ((sample * volGain) >> VOLUME_SHIFT) - (volGain >> 1);
    }

    if (voice.ringMod) {
      sample = Math.trunc((sample * this.lastSample) / 0x1000);
    }

    if (voice.muteOther) {
      sample = sample - this.lastSample;
    }

    // Clamp to int16 range
    sample = (sample << 16) >> 16;

    const oldDco = this.dco[vnum].current;
    const oldPm = voice.pmLevel;

    this.dca[vnum].update();
    this.dcw[vnum].update();
    this.dco[vnum].update();

    if (!(this.sampleCount & 7)) {
      switch (voice.pitchMod & 3) {
        default:
          voice.pmLevel = 0;
          break;
        case 2:
          voice.pmLevel = this.lastSample;
          break;
        case 3: {
          let lfsr = this.noiseLfsr >>> 0;
          lfsr = (lfsr ^ (lfsr << 13)) >>> 0;
          lfsr = (lfsr ^ (lfsr >>> 17)) >>> 0;
          lfsr = (lfsr ^ (lfsr << 5)) >>> 0;
          this.noiseLfsr = lfsr;
          voice.pmLevel = lfsr & 1 ? 32 << NOTE_SHIFT : 0;
          break;
        }
      }
    }

    if (((oldDco ^ this.dco[vnum].current) >>> ENV_DCO_SHIFT) || oldPm !== voice.pmLevel) {
      this.updatePitchStep(vnum, pitchTable, pitchFine);
    }

    voice.position = (voice.position + voice.pitchStep) >>> 0;
    this.lastSample = sample;
    return sample;
  }

  renderChipSample(cosine, volumeTable, pitchTable, pitchFine, dcw1Offset, dcw2Offset, wtCtx1, wtCtx2) {
    let total = 0;
    for (let i = 0; i < 8; i++) {
      const v = VOICE_MAP[i];
      const isLine1 = (v & 1) !== 0;
      const dcwOffset = isLine1 ? dcw1Offset : dcw2Offset;
      const wtCtx = isLine1 ? wtCtx1 : wtCtx2;
      total += this.renderVoiceSample(v, cosine, volumeTable, pitchTable, pitchFine, dcwOffset, wtCtx);
    }
    this.sampleCount = (this.sampleCount + 1) >>> 0;
    return total / 32768.0;
  }
}

function createNoteVoice() {
  return {
    midiNote: -1,
    line1Note: 60,
    line2Note: 60,
    velocity: 0,
    active: false,
    pairIndex: 0,
    chipIndex: 0,
    v1: 7,
    v2: 2,
    line1: { dcaStage: 0, dcwStage: 0, dcoStage: 0, finished: false },
    line2: { dcaStage: 0, dcwStage: 0, dcoStage: 0, finished: false },
    isReleased: false,
    keyHeld: false,
    keyRateOffset: 0,
    noteOnCounter: 0,
    vibratoPhase: 0.0,
    vibratoDelayCounter: 0,
    currentVibPitchOffset: 0,
    currentPitchUnits: 0x6a00,
    targetPitchUnits: 0x6a00,
    pitchGlideStep: 0.0,
    // Super SAW UNISON per-voice parameters
    unisonIndex: 0,
    unisonCount: 1,
    unisonPitchOffset: 0,
    unisonGain: 1.0,
    panL: 1.0,
    panR: 1.0,
    wtPositionOffset: 0.0,
  };
}

class CZ1WorkletProcessor extends AudioWorkletProcessor {
  constructor() {
    super();

    this.cosineTable = new Uint16Array(0x800);
    this.pitchTable = new Uint32Array(0x80);
    this.pitchFine = new Uint16Array(0x200);
    this.volumeTable = new Uint16Array(0x200);
    this.initTables();

    this.chips = Array.from({ length: NUM_CHIPS }, () => new Upd933Chip());
    this.allocatedVoices = Array.from({ length: NUM_VOICE_PAIRS }, () => createNoteVoice());
    this.globalNoteCounter = 0;
    this.heldNotes = [];

    this.sustainPedal = false;
    this.masterVolume = 0.85;
    this.chorusEnabled = true;
    this.chorusDepth = 0.4;
    this.dcw1DepthOffset = 0.0;
    this.dcw2DepthOffset = 0.0;
    this.smoothedDcw1DepthOffset = 0.0;
    this.smoothedDcw2DepthOffset = 0.0;
    this.smoothedAtGain = 1.0;

    // Roland JP-8000 Super SAW inspired UNISON state
    this.unisonVoices = 1;
    this.unisonDetune = 0.25;
    this.unisonMix = 0.75;
    this.unisonSpread = 0.50;
    this.unisonWtSpread = 0.0;
    this.unisonPhaseSeed = 0x12345678;

    // Per-line independent Oscillator Source & External Wavetable state (Line 1 = [0], Line 2 = [1])
    this.lineSources = ['sine', 'sine'];
    this.wavetables = [null, null];
    this.wtPositions = [0.0, 0.0];
    this.smoothedWtPositions = [0.0, 0.0];
    this.wtCtx1 = { enabled: false, slot: null, position: 0.0 };
    this.wtCtx2 = { enabled: false, slot: null, position: 0.0 };

    // Analog BBD Stereo Chorus (MN3209 x 3)
    this.bbdBuffers = [new Float32Array(512), new Float32Array(512), new Float32Array(512)];
    this.bbdWritePos = 0;
    this.bbdSlowPhase = 0.0;
    this.bbdFastPhase = 0.0;
    this.bbdPreLpfState = 0.0;
    this.bbdPostLpfL = 0.0;
    this.bbdPostLpfR = 0.0;

    this.preLpfAlpha = 1.0 - Math.exp((-2.0 * Math.PI * 9000.0) / NATIVE_RATE);
    this.postLpfAlpha = 1.0 - Math.exp((-2.0 * Math.PI * 8800.0) / NATIVE_RATE);

    this.lastPortamentoPitchUnits = 0x6a00;
    this.hasLastPortamentoPitch = false;

    this.effectSettings = {
      modulationOn: true,
      portamentoOn: false,
      glideOn: false,
      soloOn: false,
      soloTriggerMode: 0, // 0=Continue (legacy), 1=Legato (Single Trigger), 2=Hard Retrigger
      portamentoSweep: 0,
      portamentoTime: 24,
      glideNote: -2,
      glideTime: 20,
      bendRange: 2,
      modWheelDepth: 55,
      modAfterTouchDepth: 50,
      ampAfterTouchRange: 0,
      pitchBend: 0.0,
      modWheel: 0.0,
      afterTouch: 0.0,
    };

    this.currentVibrato = { wave: 1, delay: 0, rate: 50, depth: 0 };
    this.currentPreset = this.makeFallbackPreset();

    // Cubic Hermite Resampler state (40,000 Hz -> sampleRate)
    this.ratio = NATIVE_RATE / sampleRate;
    this.phase = 0.0;
    this.hL0 = 0; this.hL1 = 0; this.hL2 = 0; this.hL3 = 0;
    this.hR0 = 0; this.hR1 = 0; this.hR2 = 0; this.hR3 = 0;
    this.tmpSample = [0, 0];

    this.voiceReportCounter = 0;
    this.lastReportedVoices = -1;

    this.applyPresetWaveforms(true);

    this.port.onmessage = (ev) => this.handleMessage(ev.data);
  }

  initTables() {
    for (let i = 0; i < 0x800; i++) {
      this.cosineTable[i] = Math.round((0xfff * (1.0 - Math.cos((2.0 * Math.PI * i) / 0x7ff))) / 2.0);
    }
    for (let i = 0; i < 0x80; i++) {
      const freq = 442.0 * Math.pow(2.0, (i - 62) / 12.0);
      this.pitchTable[i] = Math.floor((1 << PITCH_SHIFT) * ((freq * 0x800) / 40000.0)) >>> 0;
    }
    for (let i = 0; i < 0x200; i++) {
      this.pitchFine[i] = Math.floor((1 << PITCH_FINE_SHIFT) * (Math.pow(2.0, i / (12.0 * 0x200)) - 1.0));
    }
    this.volumeTable[0] = 0;
    for (let i = 1; i < 0x200; i++) {
      this.volumeTable[i] = Math.floor(Math.pow(2 << VOLUME_SHIFT, i / 0x1ff));
    }
  }

  makeFallbackPreset() {
    const mkLine = () => ({
      rawWord: 0,
      wave1: 0,
      wave2: 0,
      window: 0,
      modulation: 0,
      lineLevel: 15,
      dcaKeyFollow: 0,
      dcwKeyFollow: 0,
      dcaVelocity: 0,
      dcwVelocity: 0,
      dcoVelocity: 0,
      dco: { end: 1, sustain: 0, steps: Array.from({ length: 8 }, (_, s) => ({ rate: 64, level: 0, sustain: s === 0 })) },
      dcw: { end: 1, sustain: 0, steps: Array.from({ length: 8 }, (_, s) => ({ rate: s === 0 ? 127 : 68, level: s === 0 ? 127 : 0, sustain: s === 0 })) },
      dca: { end: 1, sustain: 0, steps: Array.from({ length: 8 }, (_, s) => ({ rate: s === 0 ? 119 : 60, level: s === 0 ? 127 : 0, sustain: s === 0 })) },
    });
    return {
      index: 0,
      slot: 'A-1',
      name: 'INIT TONE',
      lineMode: 0,
      octave: 0,
      detuneSemitones: 0,
      lines: [mkLine(), mkLine()],
    };
  }

  handleMessage(msg) {
    if (!msg || !msg.type) return;
    switch (msg.type) {
      case 'noteOn':
        this.noteOn(msg.note, msg.velocity ?? 100);
        break;
      case 'noteOff':
        this.noteOff(msg.note);
        break;
      case 'allNotesOff':
        this.allNotesOff();
        break;
      case 'loadPatch':
        if (msg.preset) this.currentPreset = msg.preset;
        if (msg.vibrato) this.currentVibrato = msg.vibrato;
        this.applyPresetWaveforms(!!msg.resetEnvelopes);
        break;
      case 'setEffect':
        this.setEffectSettings({ ...this.effectSettings, ...msg.effect });
        break;
      case 'setVolume':
        this.masterVolume = clamp(msg.volume, 0.0, 1.0);
        break;
      case 'setChorus':
        if (msg.enabled !== undefined) this.chorusEnabled = !!msg.enabled;
        if (msg.depth !== undefined) this.chorusDepth = clamp(msg.depth, 0.0, 1.0);
        break;
      case 'setDcwOffset':
        if (msg.dcw1 !== undefined) this.dcw1DepthOffset = clamp(msg.dcw1, -1.0, 1.0);
        if (msg.dcw2 !== undefined) this.dcw2DepthOffset = clamp(msg.dcw2, -1.0, 1.0);
        break;
      case 'setLineSource': {
        const idx = msg.lineIndex === 1 ? 1 : 0;
        this.lineSources[idx] = msg.source === 'wavetable' ? 'wavetable' : 'sine';
        break;
      }
      case 'setWavetablePosition': {
        const idx = msg.lineIndex === 1 ? 1 : 0;
        this.wtPositions[idx] = clamp(Number(msg.position) || 0.0, 0.0, 1.0);
        break;
      }
      case 'setWavetableData': {
        const idx = msg.lineIndex === 1 ? 1 : 0;
        const samples = msg.samples instanceof Float32Array ? msg.samples : null;
        const numFrames = clamp(Math.floor(Number(msg.numFrames) || 0), 0, WT_MAX_FRAMES);
        if (samples && numFrames > 0 && samples.length >= numFrames * WT_FRAME_SIZE) {
          this.wavetables[idx] = { samples, numFrames };
        } else {
          this.wavetables[idx] = null;
        }
        break;
      }
      case 'setUnison': {
        let needsLiveUpdate = false;
        if (msg.voices !== undefined) {
          this.unisonVoices = clamp(Math.round(Number(msg.voices) || 1), 1, 7);
        }
        if (msg.detune !== undefined) {
          const next = clamp(Number(msg.detune) || 0.0, 0.0, 1.0);
          if (Math.abs(next - this.unisonDetune) > 1e-6) {
            this.unisonDetune = next;
            needsLiveUpdate = true;
          }
        }
        if (msg.mix !== undefined) {
          const next = clamp(Number(msg.mix) || 0.0, 0.0, 1.0);
          if (Math.abs(next - this.unisonMix) > 1e-6) {
            this.unisonMix = next;
            needsLiveUpdate = true;
          }
        }
        if (msg.spread !== undefined) {
          const next = clamp(Number(msg.spread) || 0.0, 0.0, 1.0);
          if (Math.abs(next - this.unisonSpread) > 1e-6) {
            this.unisonSpread = next;
            needsLiveUpdate = true;
          }
        }
        if (msg.wtSpread !== undefined) {
          const next = clamp(Number(msg.wtSpread) || 0.0, 0.0, 1.0);
          if (Math.abs(next - this.unisonWtSpread) > 1e-6) {
            this.unisonWtSpread = next;
            needsLiveUpdate = true;
          }
        }
        if (needsLiveUpdate) this.updateActiveUnisonVoices();
        break;
      }
      case 'cc':
        this.handleControlChange(msg.controller, msg.value);
        break;
      default:
        break;
    }
  }

  setEffectSettings(next) {
    if (next.portamentoOn && next.glideOn) {
      if (!this.effectSettings.portamentoOn) next.glideOn = false;
      else next.portamentoOn = false;
    }
    if (next.soloOn && !this.effectSettings.soloOn) {
      const keepCount = clamp(this.unisonVoices, 1, 7);
      for (let i = keepCount; i < NUM_VOICE_PAIRS; i++) {
        if (this.allocatedVoices[i].active) {
          this.silenceVoicePair(i);
        }
      }
      if (this.heldNotes.length > 1) {
        this.heldNotes = [this.heldNotes[this.heldNotes.length - 1]];
      }
    }
    next.soloTriggerMode = clamp(
      Math.round(
        next.soloTriggerMode !== undefined
          ? Number(next.soloTriggerMode) || 0
          : this.effectSettings.soloTriggerMode
      ),
      0,
      2
    );
    this.effectSettings = next;
  }

  handleControlChange(controller, value) {
    if (controller === 64) {
      this.setSustainPedal(value >= 64);
    } else if (controller === 1) {
      this.effectSettings.modWheel = clamp(value / 127.0, 0.0, 1.0);
    } else if (controller === 5) {
      this.effectSettings.portamentoTime = clamp(Math.round((value / 127.0) * 99.0), 0, 99);
    } else if (controller === 65) {
      this.setEffectSettings({ ...this.effectSettings, portamentoOn: value >= 64, glideOn: value >= 64 ? false : this.effectSettings.glideOn });
    }
  }

  setSustainPedal(down) {
    this.sustainPedal = down;
    if (!down) {
      for (const v of this.allocatedVoices) {
        if (v.active && !v.isReleased && !v.keyHeld) {
          this.triggerVoiceRelease(v);
        }
      }
    }
  }

  applyPresetWaveforms(resetEnvelopes) {
    const preset = this.currentPreset;
    const lineMode = preset.lineMode;
    const wordLine1 = preset.lines[0].rawWord;
    const wordLine2 = lineMode === 2 ? preset.lines[0].rawWord : preset.lines[1].rawWord;

    const isRingMod = ((wordLine1 >> 5) & 1) !== 0;
    const pitchMod = (wordLine1 >> 3) & 3;
    const isNoiseMod = pitchMod === 3;

    const regWordV1 = wordLine1 & 0xffc0;
    const regWordV2 =
      ((wordLine2 & 0xffc0) |
        (isRingMod ? 0x20 : 0) |
        (pitchMod === 2 ? 0x10 : 0) |
        (isNoiseMod ? 0x18 : 0) |
        (wordLine1 & 0x04)) &
      0xffff;

    for (let i = 0; i < NUM_VOICE_PAIRS; i++) {
      const p = VOICE_PAIRS[i];
      const chip = this.chips[p.chipIndex];
      chip.writeReg(0x68 + p.v1, regWordV1);
      chip.writeReg(0x68 + p.v2, regWordV2);
      if (resetEnvelopes) {
        chip.writeReg(0x00 + p.v1, 0xff80);
        chip.writeReg(0x00 + p.v2, 0xff80);
        chip.writeReg(0x20 + p.v1, 0x7f80);
        chip.writeReg(0x20 + p.v2, 0x7f80);
        chip.writeReg(0x10 + p.v1, 0x7f80);
        chip.writeReg(0x10 + p.v2, 0x7f80);
      }
    }
  }

  writeDcaStep(chip, vnum, envDef, stage, dcaDrop, keyFollow, note, isReleased) {
    let target = 0;
    let rate = 0;
    let sus = 0;

    if (stage >= envDef.end) {
      target = 0;
      const step = envDef.steps[Math.min(stage, 7)];
      rate = step.rate ? step.rate : 67;
      sus = 0;
    } else {
      const step = envDef.steps[stage];
      target = step.level > 0 ? clamp(step.level - dcaDrop, 0, 127) : 0;
      rate = step.rate;
      sus = stage === envDef.sustain && !isReleased ? 1 : 0;
    }

    if (keyFollow > 0) {
      const baseOffset = getKeyRateOffset(note);
      const rateOffset = Math.round(baseOffset * (keyFollow / 9.0));
      rate = clamp(rate + rateOffset, 0, 127);
    }
    rate = clamp(rate, 0, 127);

    const currentVal = chip.dca[vnum].current >>> (ENV_DCA_SHIFT + 2);
    const dir = target < currentVal ? 1 : 0;
    const regWord = ((dir << 15) | (rate << 8) | (sus << 7) | (target & 0x7f)) & 0xffff;
    chip.writeReg(0x00 + vnum, regWord);
  }

  writeDcwStep(chip, vnum, envDef, stage, dcwDrop, keyFollow, note, isReleased) {
    let target = 0;
    let rate = 0;
    let sus = 0;

    if (stage >= envDef.end) {
      target = 0;
      const step = envDef.steps[Math.min(stage, 7)];
      rate = step.rate;
      sus = isReleased ? 1 : 0;
    } else {
      const step = envDef.steps[stage];
      target = step.level > 0 ? clamp(step.level - dcwDrop, 0, 127) : 0;
      rate = step.rate;
      sus = stage === envDef.sustain && !isReleased ? 1 : 0;
    }

    if (keyFollow > 0) {
      const baseOffset = getKeyRateOffset(note);
      const dcwRateOffset = Math.round(baseOffset * (keyFollow / 18.0));
      rate = clamp(rate + dcwRateOffset, 0, 127);

      if (note > 36) {
        const kfRatio = keyFollow / 9.0;
        const noteRatio = clamp((note - 36) / 72.0, 0.0, 1.0);
        const rollOff = Math.max(0.05, 1.0 - kfRatio * noteRatio * 0.85);
        target = clamp(Math.round(target * rollOff), 0, 127);
      }
    }
    rate = clamp(rate, 0, 127);

    const currentVal = chip.dcw[vnum].current >>> (ENV_DCW_SHIFT + 3);
    const dir = target < currentVal ? 1 : 0;
    const regWord = ((dir << 15) | (rate << 8) | (sus << 7) | (target & 0x7f)) & 0xffff;
    chip.writeReg(0x20 + vnum, regWord);
  }

  writeDcoStep(chip, vnum, envDef, stage, velScale, isReleased) {
    let target = 0;
    let rate = 0;
    let sus = 0;

    if (stage >= envDef.end) {
      target = 0;
      const step = envDef.steps[Math.min(stage, 7)];
      rate = step.rate;
      sus = isReleased ? 1 : 0;
    } else {
      const step = envDef.steps[stage];
      const rawLvl = step.level & 0x7f;
      const bit6 = (rawLvl >> 6) & 1;
      const units = rawLvl & 0x3f;
      const scaledUnits = clamp(Math.round(units * velScale), 0, 63);
      target = scaledUnits | (bit6 ? 0x40 : 0);
      rate = step.rate;
      sus = stage === envDef.sustain && !isReleased ? 1 : 0;
    }

    rate = clamp(rate, 0, 127);
    let targetPitch = ((target & 0x3f) << (ENV_DCO_SHIFT + 5)) >>> 0;
    if ((target >> 6) & 1) targetPitch = (targetPitch << 5) >>> 0;

    const currentVal = chip.dco[vnum].current;
    const dir = targetPitch < currentVal ? 1 : 0;
    const regWord = ((dir << 15) | (rate << 8) | (sus << 7) | (target & 0x7f)) & 0xffff;
    chip.writeReg(0x10 + vnum, regWord);
  }

  silenceVoicePair(pairIdx) {
    if (pairIdx < 0 || pairIdx >= NUM_VOICE_PAIRS) return;
    const v = this.allocatedVoices[pairIdx];
    const p = VOICE_PAIRS[pairIdx];
    const chip = this.chips[p.chipIndex];
    chip.writeReg(0x00 + p.v1, 0xff80);
    chip.writeReg(0x00 + p.v2, 0xff80);
    chip.writeReg(0x20 + p.v1, 0x7f80);
    chip.writeReg(0x20 + p.v2, 0x7f80);
    chip.writeReg(0x10 + p.v1, 0x7f80);
    chip.writeReg(0x10 + p.v2, 0x7f80);
    chip.dca[p.v1].current = 0;
    chip.dca[p.v2].current = 0;
    v.active = false;
    v.isReleased = false;
    v.keyHeld = false;
    v.midiNote = -1;
  }

  computeUnisonVoiceParams(unisonIdx, unisonCount, outVoice) {
    const n = clamp(unisonCount, 1, 7);
    const idx = clamp(unisonIdx, 0, n - 1);

    if (n <= 1) {
      outVoice.unisonPitchOffset = 0;
      outVoice.panL = 1.0;
      outVoice.panR = 1.0;
      outVoice.wtPositionOffset = 0.0;
      outVoice.unisonGain = 1.0;
      return;
    }

    const detNorm = clamp(this.unisonDetune, 0.0, 1.0);
    const maxCents = Math.pow(detNorm, 1.8) * 80.0;
    const voiceCents = UNISON_DETUNE_TABLE[n - 1][idx] * maxCents;
    outVoice.unisonPitchOffset = Math.round((voiceCents / 100.0) * 512.0);

    const pan = UNISON_PAN_TABLE[n - 1][idx] * clamp(this.unisonSpread, 0.0, 1.0);
    const angle = (pan + 1.0) * (Math.PI * 0.25);
    const SQRT2 = 1.41421356237;
    outVoice.panL = Math.cos(angle) * SQRT2;
    outVoice.panR = Math.sin(angle) * SQRT2;

    const linNorm = (2.0 * idx) / (n - 1) - 1.0;
    outVoice.wtPositionOffset = linNorm * 0.5 * clamp(this.unisonWtSpread, 0.0, 1.0);

    // JP-8000 Super SAW MIX (side-voice volume balance) with RMS power normalization
    const mix = clamp(this.unisonMix, 0.0, 1.0);
    if (n === 2) {
      outVoice.unisonGain = 0.70710678;
    } else if ((n & 1) !== 0) {
      const isCenter = idx === (n - 1) >> 1;
      const wCenter = 1.0 - 0.45 * mix;
      const wSide = mix;
      const rmsNorm = 1.0 / Math.sqrt(wCenter * wCenter + (n - 1) * wSide * wSide);
      outVoice.unisonGain = (isCenter ? wCenter : wSide) * rmsNorm;
    } else {
      const half = n >> 1;
      const isInner = idx === half - 1 || idx === half;
      const wInner = 1.0 - 0.45 * mix;
      const wOuter = mix;
      const rmsNorm = 1.0 / Math.sqrt(2.0 * wInner * wInner + (n - 2) * wOuter * wOuter);
      outVoice.unisonGain = (isInner ? wInner : wOuter) * rmsNorm;
    }
  }

  updateActiveUnisonVoices() {
    for (let i = 0; i < NUM_VOICE_PAIRS; i++) {
      const v = this.allocatedVoices[i];
      if (v.active && v.unisonCount > 1) {
        this.computeUnisonVoiceParams(v.unisonIndex, v.unisonCount, v);
      }
    }
  }

  findVoiceToAllocate(midiNote, excludeMask) {
    for (let i = 0; i < NUM_VOICE_PAIRS; i++) {
      if (!excludeMask[i] && this.allocatedVoices[i].active && this.allocatedVoices[i].midiNote === midiNote) return i;
    }
    for (let i = 0; i < NUM_VOICE_PAIRS; i++) {
      if (!excludeMask[i] && !this.allocatedVoices[i].active) return i;
    }
    let bestReleasingIdx = -1;
    let lowestDca = 0xffffffff;
    for (let i = 0; i < NUM_VOICE_PAIRS; i++) {
      const v = this.allocatedVoices[i];
      if (!excludeMask[i] && v.isReleased) {
        const chip = this.chips[v.chipIndex];
        const curLevel = chip.dca[v.v1].current;
        if (curLevel < lowestDca) {
          lowestDca = curLevel;
          bestReleasingIdx = i;
        }
      }
    }
    if (bestReleasingIdx !== -1) return bestReleasingIdx;

    let bestPedalIdx = -1;
    let oldestPedalTime = Infinity;
    for (let i = 0; i < NUM_VOICE_PAIRS; i++) {
      const v = this.allocatedVoices[i];
      if (!excludeMask[i] && v.active && !v.isReleased && !v.keyHeld) {
        if (v.noteOnCounter < oldestPedalTime) {
          oldestPedalTime = v.noteOnCounter;
          bestPedalIdx = i;
        }
      }
    }
    if (bestPedalIdx !== -1) return bestPedalIdx;

    let oldestIdx = -1;
    let oldestTime = Infinity;
    for (let i = 0; i < NUM_VOICE_PAIRS; i++) {
      if (!excludeMask[i] && this.allocatedVoices[i].noteOnCounter < oldestTime) {
        oldestTime = this.allocatedVoices[i].noteOnCounter;
        oldestIdx = i;
      }
    }
    return oldestIdx >= 0 ? oldestIdx : 0;
  }

  allocateUnisonVoices(midiNote, count) {
    const excludeMask = new Uint8Array(NUM_VOICE_PAIRS);
    const outIndices = new Array(count);
    for (let u = 0; u < count; u++) {
      const idx = this.findVoiceToAllocate(midiNote, excludeMask);
      outIndices[u] = idx;
      excludeMask[idx] = 1;
    }
    for (let i = 0; i < NUM_VOICE_PAIRS; i++) {
      if (!excludeMask[i] && this.allocatedVoices[i].active && this.allocatedVoices[i].midiNote === midiNote) {
        this.silenceVoicePair(i);
      }
    }
    return outIndices;
  }

  noteOn(midiNote, velocity) {
    const wasLegato = this.heldNotes.length > 0;
    this.heldNotes = this.heldNotes.filter((n) => n !== midiNote);
    this.heldNotes.push(midiNote);
    this.triggerVoiceNoteOn(midiNote, velocity, wasLegato);
  }

  triggerVoiceNoteOn(midiNote, velocity, wasLegato) {
    const count = clamp(this.unisonVoices, 1, 7);
    let voiceIndices = null;
    let prevMonoPitchUnits = this.lastPortamentoPitchUnits;
    let hasPrevPitch = this.hasLastPortamentoPitch;

    if (this.effectSettings.soloOn) {
      if (this.allocatedVoices[0].active) {
        prevMonoPitchUnits = this.allocatedVoices[0].currentPitchUnits;
        hasPrevPitch = true;
      }
      voiceIndices = Array.from({ length: count }, (_, u) => u);
      for (let i = count; i < NUM_VOICE_PAIRS; i++) {
        if (this.allocatedVoices[i].active) {
          this.silenceVoicePair(i);
        }
      }
    } else {
      voiceIndices = this.allocateUnisonVoices(midiNote, count);
    }

    const preset = this.currentPreset;
    const baseOctShift = preset.octave * 12 * 512;
    const keyShift = (midiNote - 60) * 512;
    const targetBasePitch = clamp(0x6a00 + keyShift + baseOctShift, 0, 0xffff);

    let startPitchUnits = targetBasePitch;
    let pitchGlideStep = 0.0;

    if (this.effectSettings.glideOn && this.effectSettings.glideTime > 0 && this.effectSettings.glideNote !== 0) {
      startPitchUnits = clamp(Math.round(targetBasePitch) + this.effectSettings.glideNote * 512, 0, 0xffff);
      const glideSec = getDurationSecondsForTime(this.effectSettings.glideTime);
      if (glideSec > 0.0) {
        pitchGlideStep = Math.abs(targetBasePitch - startPitchUnits) / (glideSec * NATIVE_RATE);
      }
    } else if (this.effectSettings.portamentoOn && this.effectSettings.portamentoTime > 0) {
      const allowPort = this.effectSettings.soloOn ? wasLegato : true;
      if (allowPort && hasPrevPitch) {
        startPitchUnits = prevMonoPitchUnits;
        const portSec = getDurationSecondsForTime(this.effectSettings.portamentoTime);
        if (portSec > 0.0 && Math.abs(targetBasePitch - startPitchUnits) > 0.001) {
          if (this.effectSettings.portamentoSweep === 0) {
            pitchGlideStep = Math.abs(targetBasePitch - startPitchUnits) / (portSec * NATIVE_RATE);
          } else {
            pitchGlideStep = (12.0 * 512.0) / (portSec * NATIVE_RATE);
          }
        }
      }
    }

    this.lastPortamentoPitchUnits = startPitchUnits;
    this.hasLastPortamentoPitch = true;

    const vel = clamp(velocity, 1, 127);
    const groupNoteCounter = ++this.globalNoteCounter;
    const kOffset = getKeyRateOffset(midiNote);

    const lineMode = preset.lineMode;
    const lineDef1 = preset.lines[0];
    const lineDef2 = lineMode === 2 ? preset.lines[0] : preset.lines[1];
    const hasLine1 = lineMode !== 1;
    const hasLine2 = lineMode !== 0;

    const bendShift = Math.round(this.effectSettings.pitchBend * this.effectSettings.bendRange * 512.0);
    const detuneShift = Math.round(preset.detuneSemitones * 512.0);

    const dcaDrop1 = getDcaVelocityDrop(vel, lineDef1.dcaVelocity, lineDef1.lineLevel);
    const dcwDrop1 = getDcwVelocityDrop(vel, lineDef1.dcwVelocity);
    const velScaleDco1 = getDcoVelocityScale(vel, lineDef1.dcoVelocity);

    const dcaDrop2 = getDcaVelocityDrop(vel, lineDef2.dcaVelocity, lineDef2.lineLevel);
    const dcwDrop2 = getDcwVelocityDrop(vel, lineDef2.dcwVelocity);
    const velScaleDco2 = getDcoVelocityScale(vel, lineDef2.dcoVelocity);

    const line1Note = clamp(midiNote + preset.octave * 12, 0, 127);
    const line2Note = clamp(Math.round(midiNote + preset.octave * 12 + preset.detuneSemitones), 0, 127);

    // Advance per-note LCG phase seed so unison attacks avoid coherent click / phaser burst
    this.unisonPhaseSeed = (Math.imul(this.unisonPhaseSeed, 1664525) + 1013904223) >>> 0;
    const noteBasePhase = (this.unisonPhaseSeed >>> 17) & 0x7fff;

    const soloMode = this.effectSettings.soloOn
      ? clamp(Math.round(Number(this.effectSettings.soloTriggerMode) || 0), 0, 2)
      : 0;
    let isLegatoPitchOnly = false;
    if (this.effectSettings.soloOn && soloMode === 1 && wasLegato) {
      let allVoicesSounding = true;
      for (let u = 0; u < count; u++) {
        const v = this.allocatedVoices[voiceIndices[u]];
        if (!v.active || v.isReleased) {
          allVoicesSounding = false;
          break;
        }
      }
      isLegatoPitchOnly = allVoicesSounding;
    }

    for (let u = 0; u < count; u++) {
      const idx = voiceIndices[u];
      const voice = this.allocatedVoices[idx];

      if (isLegatoPitchOnly) {
        voice.midiNote = midiNote;
        voice.keyHeld = true;
        voice.noteOnCounter = groupNoteCounter;
        voice.currentPitchUnits = startPitchUnits;
        voice.targetPitchUnits = targetBasePitch;
        voice.pitchGlideStep = pitchGlideStep;
        voice.keyRateOffset = kOffset;
        voice.line1Note = line1Note;
        voice.line2Note = line2Note;
        voice.unisonIndex = u;
        voice.unisonCount = count;
        this.computeUnisonVoiceParams(u, count, voice);

        const v1 = voice.v1;
        const v2 = voice.v2;
        const chip = this.chips[voice.chipIndex];

        const basePitch = clamp(
          Math.round(startPitchUnits) + bendShift + voice.currentVibPitchOffset + voice.unisonPitchOffset,
          0,
          0xffff
        );
        const line2Pitch = clamp(basePitch + detuneShift, 0, 0xffff);

        chip.writeReg(0x60 + v1, basePitch);
        chip.writeReg(0x60 + v2, hasLine2 ? line2Pitch : basePitch);
        chip.updatePitchStep(v1, this.pitchTable, this.pitchFine);
        chip.updatePitchStep(v2, this.pitchTable, this.pitchFine);
        continue;
      }

      voice.midiNote = midiNote;
      voice.velocity = vel;
      voice.active = true;
      voice.pairIndex = idx;
      voice.chipIndex = VOICE_PAIRS[idx].chipIndex;
      voice.v1 = VOICE_PAIRS[idx].v1;
      voice.v2 = VOICE_PAIRS[idx].v2;
      voice.line1 = { dcaStage: 0, dcwStage: 0, dcoStage: 0, finished: false };
      voice.line2 = { dcaStage: 0, dcwStage: 0, dcoStage: 0, finished: false };
      voice.isReleased = false;
      voice.keyHeld = true;
      voice.noteOnCounter = groupNoteCounter;
      voice.vibratoPhase = 0.0;
      voice.vibratoDelayCounter = 0;
      voice.currentVibPitchOffset = 0;
      voice.currentPitchUnits = startPitchUnits;
      voice.targetPitchUnits = targetBasePitch;
      voice.pitchGlideStep = pitchGlideStep;
      voice.keyRateOffset = kOffset;
      voice.line1Note = line1Note;
      voice.line2Note = line2Note;
      voice.unisonIndex = u;
      voice.unisonCount = count;
      this.computeUnisonVoiceParams(u, count, voice);

      const v1 = voice.v1;
      const v2 = voice.v2;
      const chip = this.chips[voice.chipIndex];

      const basePitch = clamp(Math.round(startPitchUnits) + bendShift + voice.unisonPitchOffset, 0, 0xffff);
      const line2Pitch = clamp(basePitch + detuneShift, 0, 0xffff);

      chip.voices[v1].pmLevel = 0;
      chip.voices[v2].pmLevel = 0;

      if (this.effectSettings.soloOn && soloMode === 2) {
        chip.dca[v1].current = 0;
        chip.dcw[v1].current = 0;
        chip.dco[v1].current = 0;
        chip.dca[v2].current = 0;
        chip.dcw[v2].current = 0;
        chip.dco[v2].current = 0;
      }

      chip.writeReg(0x60 + v1, basePitch);
      chip.writeReg(0x60 + v2, hasLine2 ? line2Pitch : basePitch);

      chip.updatePitchStep(v1, this.pitchTable, this.pitchFine);
      chip.updatePitchStep(v2, this.pitchTable, this.pitchFine);

      if (count > 1) {
        const phaseSpread = (noteBasePhase + Math.floor((u * 0x8000) / count)) & 0x7fff;
        const phaseV1 = (0x0080 + phaseSpread) & 0x7fff;
        const phaseV2 = (phaseSpread + 0x2000 * (u & 1)) & 0x7fff;
        chip.writeReg(0x98 + v1, phaseV1);
        chip.writeReg(0x98 + v2, phaseV2);
      } else {
        chip.writeReg(0x98 + v1, 0x0080);
        chip.writeReg(0x98 + v2, 0x0000);
      }

      if (hasLine1) {
        this.writeDcaStep(chip, v1, lineDef1.dca, 0, dcaDrop1, lineDef1.dcaKeyFollow, line1Note, false);
        this.writeDcwStep(chip, v1, lineDef1.dcw, 0, dcwDrop1, lineDef1.dcwKeyFollow, line1Note, false);
        this.writeDcoStep(chip, v1, lineDef1.dco, 0, velScaleDco1, false);
      } else {
        chip.writeReg(0x00 + v1, 0xff80);
        chip.dca[v1].current = 0;
        voice.line1.finished = true;
      }

      if (hasLine2) {
        this.writeDcaStep(chip, v2, lineDef2.dca, 0, dcaDrop2, lineDef2.dcaKeyFollow, line2Note, false);
        this.writeDcwStep(chip, v2, lineDef2.dcw, 0, dcwDrop2, lineDef2.dcwKeyFollow, line2Note, false);
        this.writeDcoStep(chip, v2, lineDef2.dco, 0, velScaleDco2, false);
      } else {
        chip.writeReg(0x00 + v2, 0xff80);
        chip.dca[v2].current = 0;
        voice.line2.finished = true;
      }
    }
  }

  triggerVoiceRelease(v) {
    if (!v.active || v.isReleased) return;
    v.isReleased = true;

    const preset = this.currentPreset;
    const lineMode = preset.lineMode;
    const lineDef1 = preset.lines[0];
    const lineDef2 = lineMode === 2 ? preset.lines[0] : preset.lines[1];
    const hasLine1 = lineMode !== 1;
    const hasLine2 = lineMode !== 0;

    const v1 = v.v1;
    const v2 = v.v2;
    const chip = this.chips[v.chipIndex];
    const vel = v.velocity;

    const dcaDrop1 = getDcaVelocityDrop(vel, lineDef1.dcaVelocity, lineDef1.lineLevel);
    const dcwDrop1 = getDcwVelocityDrop(vel, lineDef1.dcwVelocity);
    const velScaleDco1 = getDcoVelocityScale(vel, lineDef1.dcoVelocity);

    const dcaDrop2 = getDcaVelocityDrop(vel, lineDef2.dcaVelocity, lineDef2.lineLevel);
    const dcwDrop2 = getDcwVelocityDrop(vel, lineDef2.dcwVelocity);
    const velScaleDco2 = getDcoVelocityScale(vel, lineDef2.dcoVelocity);

    if (hasLine1 && !v.line1.finished) {
      if (lineDef1.dca.sustain !== -1) {
        if (v.line1.dcaStage <= lineDef1.dca.sustain) v.line1.dcaStage = lineDef1.dca.sustain + 1;
      } else v.line1.dcaStage = lineDef1.dca.end;
      if (v.line1.dcaStage > lineDef1.dca.end) v.line1.dcaStage = lineDef1.dca.end;
      this.writeDcaStep(chip, v1, lineDef1.dca, v.line1.dcaStage, dcaDrop1, lineDef1.dcaKeyFollow, v.line1Note, true);

      if (lineDef1.dcw.sustain !== -1) {
        if (v.line1.dcwStage <= lineDef1.dcw.sustain) v.line1.dcwStage = lineDef1.dcw.sustain + 1;
      } else v.line1.dcwStage = lineDef1.dcw.end;
      if (v.line1.dcwStage > lineDef1.dcw.end) v.line1.dcwStage = lineDef1.dcw.end;
      this.writeDcwStep(chip, v1, lineDef1.dcw, v.line1.dcwStage, dcwDrop1, lineDef1.dcwKeyFollow, v.line1Note, true);

      if (lineDef1.dco.sustain !== -1) {
        if (v.line1.dcoStage <= lineDef1.dco.sustain) v.line1.dcoStage = lineDef1.dco.sustain + 1;
      } else v.line1.dcoStage = lineDef1.dco.end;
      if (v.line1.dcoStage > lineDef1.dco.end) v.line1.dcoStage = lineDef1.dco.end;
      this.writeDcoStep(chip, v1, lineDef1.dco, v.line1.dcoStage, velScaleDco1, true);
    }

    if (hasLine2 && !v.line2.finished) {
      if (lineDef2.dca.sustain !== -1) {
        if (v.line2.dcaStage <= lineDef2.dca.sustain) v.line2.dcaStage = lineDef2.dca.sustain + 1;
      } else v.line2.dcaStage = lineDef2.dca.end;
      if (v.line2.dcaStage > lineDef2.dca.end) v.line2.dcaStage = lineDef2.dca.end;
      this.writeDcaStep(chip, v2, lineDef2.dca, v.line2.dcaStage, dcaDrop2, lineDef2.dcaKeyFollow, v.line2Note, true);

      if (lineDef2.dcw.sustain !== -1) {
        if (v.line2.dcwStage <= lineDef2.dcw.sustain) v.line2.dcwStage = lineDef2.dcw.sustain + 1;
      } else v.line2.dcwStage = lineDef2.dcw.end;
      if (v.line2.dcwStage > lineDef2.dcw.end) v.line2.dcwStage = lineDef2.dcw.end;
      this.writeDcwStep(chip, v2, lineDef2.dcw, v.line2.dcwStage, dcwDrop2, lineDef2.dcwKeyFollow, v.line2Note, true);

      if (lineDef2.dco.sustain !== -1) {
        if (v.line2.dcoStage <= lineDef2.dco.sustain) v.line2.dcoStage = lineDef2.dco.sustain + 1;
      } else v.line2.dcoStage = lineDef2.dco.end;
      if (v.line2.dcoStage > lineDef2.dco.end) v.line2.dcoStage = lineDef2.dco.end;
      this.writeDcoStep(chip, v2, lineDef2.dco, v.line2.dcoStage, velScaleDco2, true);
    }
  }

  noteOff(midiNote) {
    this.heldNotes = this.heldNotes.filter((n) => n !== midiNote);

    if (this.effectSettings.soloOn) {
      const monoVoice = this.allocatedVoices[0];
      if (monoVoice.active && monoVoice.midiNote === midiNote && !monoVoice.isReleased) {
        if (this.heldNotes.length > 0) {
          const prevNote = this.heldNotes[this.heldNotes.length - 1];
          this.triggerVoiceNoteOn(prevNote, monoVoice.velocity, true);
          return;
        }
        for (const v of this.allocatedVoices) {
          if (v.active && v.midiNote === midiNote && !v.isReleased) {
            v.keyHeld = false;
            if (!this.sustainPedal) this.triggerVoiceRelease(v);
          }
        }
      }
      return;
    }

    for (const v of this.allocatedVoices) {
      if (v.active && v.midiNote === midiNote && !v.isReleased) {
        v.keyHeld = false;
        if (!this.sustainPedal) this.triggerVoiceRelease(v);
      }
    }
  }

  allNotesOff() {
    this.heldNotes = [];
    this.sustainPedal = false;
    for (const v of this.allocatedVoices) {
      if (v.active && !v.isReleased) {
        v.keyHeld = false;
        this.triggerVoiceRelease(v);
      }
    }
  }

  processEnvelopeSequencer() {
    const preset = this.currentPreset;
    const lineMode = preset.lineMode;
    const lineDef1 = preset.lines[0];
    const lineDef2 = lineMode === 2 ? preset.lines[0] : preset.lines[1];
    const hasLine1 = lineMode !== 1;
    const hasLine2 = lineMode !== 0;

    for (let i = 0; i < NUM_VOICE_PAIRS; i++) {
      const v = this.allocatedVoices[i];
      if (!v.active) continue;

      const v1 = v.v1;
      const v2 = v.v2;
      const chip = this.chips[v.chipIndex];
      const vel = v.velocity;
      const note = v.midiNote;
      const isReleased = v.isReleased;

      const dcaDrop1 = getDcaVelocityDrop(vel, lineDef1.dcaVelocity, lineDef1.lineLevel);
      const dcwDrop1 = getDcwVelocityDrop(vel, lineDef1.dcwVelocity);
      const velScaleDco1 = getDcoVelocityScale(vel, lineDef1.dcoVelocity);

      const dcaDrop2 = getDcaVelocityDrop(vel, lineDef2.dcaVelocity, lineDef2.lineLevel);
      const dcwDrop2 = getDcwVelocityDrop(vel, lineDef2.dcwVelocity);
      const velScaleDco2 = getDcoVelocityScale(vel, lineDef2.dcoVelocity);

      const baseOctShift = preset.octave * 12 * 512;
      const keyShift = (note - 60) * 512;
      v.targetPitchUnits = clamp(0x6a00 + keyShift + baseOctShift, 0, 0xffff);

      if (v.currentPitchUnits !== v.targetPitchUnits) {
        if (v.pitchGlideStep <= 0.0) v.currentPitchUnits = v.targetPitchUnits;
        else if (v.currentPitchUnits < v.targetPitchUnits) {
          v.currentPitchUnits = Math.min(v.targetPitchUnits, v.currentPitchUnits + v.pitchGlideStep);
        } else {
          v.currentPitchUnits = Math.max(v.targetPitchUnits, v.currentPitchUnits - v.pitchGlideStep);
        }
      }

      if (v.noteOnCounter === this.globalNoteCounter) {
        this.lastPortamentoPitchUnits = v.currentPitchUnits;
        this.hasLastPortamentoPitch = true;
      }

      // Vibrato LFO
      let vibDepthIdx = clamp(this.currentVibrato.depth, 0, 99);
      if (this.effectSettings.modulationOn) {
        const mwDepth = Math.round(this.effectSettings.modWheel * this.effectSettings.modWheelDepth);
        const atDepth = Math.round(this.effectSettings.afterTouch * this.effectSettings.modAfterTouchDepth);
        const effDepth = Math.max(mwDepth, atDepth);
        if (effDepth > vibDepthIdx) vibDepthIdx = clamp(effDepth, 0, 99);
      }

      if (vibDepthIdx === 0) {
        v.currentVibPitchOffset = 0;
      } else if ((chip.sampleCount & 63) === 0) {
        const dIdx = clamp(this.currentVibrato.delay, 0, 99);
        const rIdx = clamp(this.currentVibrato.rate, 0, 99);
        const delaySteps = kVibDelayWords[dIdx] * 8;
        if (v.vibratoDelayCounter < delaySteps) {
          v.vibratoDelayCounter++;
          v.currentVibPitchOffset = 0;
        } else {
          const rateHz = kVibRateWords[rIdx] * (NATIVE_RATE / 16777216.0);
          v.vibratoPhase = (v.vibratoPhase + rateHz * (64.0 / NATIVE_RATE)) % 1.0;
          let lfo = 0.0;
          switch (this.currentVibrato.wave) {
            case 1:
              lfo = 1.0 - 4.0 * Math.abs(v.vibratoPhase - 0.5);
              break;
            case 2:
              lfo = v.vibratoPhase * 2.0 - 1.0;
              break;
            case 3:
              lfo = 1.0 - v.vibratoPhase * 2.0;
              break;
            default:
              lfo = v.vibratoPhase < 0.5 ? 1.0 : -1.0;
              break;
          }
          const maxCents = (kVibDepthWords[vibDepthIdx] / 768.0) * 200.0;
          v.currentVibPitchOffset = Math.round(((lfo * maxCents) / 100.0) * 512.0);
        }
      }

      const bendShift = Math.round(this.effectSettings.pitchBend * this.effectSettings.bendRange * 512.0);
      const nextV1Pitch = clamp(
        Math.round(v.currentPitchUnits) + bendShift + v.currentVibPitchOffset + v.unisonPitchOffset,
        0,
        0xffff
      );
      if (chip.voices[v1].pitch !== nextV1Pitch) {
        chip.voices[v1].pitch = nextV1Pitch;
        chip.updatePitchStep(v1, this.pitchTable, this.pitchFine);
      }
      if (hasLine2) {
        const detuneShift = Math.round(preset.detuneSemitones * 512.0);
        const nextV2Pitch = clamp(nextV1Pitch + detuneShift, 0, 0xffff);
        if (chip.voices[v2].pitch !== nextV2Pitch) {
          chip.voices[v2].pitch = nextV2Pitch;
          chip.updatePitchStep(v2, this.pitchTable, this.pitchFine);
        }
      }

      // Line 1 progression
      if (hasLine1 && !v.line1.finished) {
        if (chip.dca[v1].current === chip.dca[v1].target) {
          if (v.line1.dcaStage === lineDef1.dca.sustain && !isReleased) {
            // hold
          } else if (v.line1.dcaStage < lineDef1.dca.end) {
            v.line1.dcaStage++;
            this.writeDcaStep(chip, v1, lineDef1.dca, v.line1.dcaStage, dcaDrop1, lineDef1.dcaKeyFollow, v.line1Note, isReleased);
          } else if (chip.dca[v1].current === 0) {
            v.line1.finished = true;
            chip.writeReg(0x00 + v1, 0xff80);
          }
        }
        if (chip.dcw[v1].current === chip.dcw[v1].target) {
          if (!(v.line1.dcwStage === lineDef1.dcw.sustain && !isReleased) && v.line1.dcwStage < lineDef1.dcw.end) {
            v.line1.dcwStage++;
            this.writeDcwStep(chip, v1, lineDef1.dcw, v.line1.dcwStage, dcwDrop1, lineDef1.dcwKeyFollow, v.line1Note, isReleased);
          }
        }
        if (chip.dco[v1].current === chip.dco[v1].target) {
          if (!(v.line1.dcoStage === lineDef1.dco.sustain && !isReleased) && v.line1.dcoStage < lineDef1.dco.end) {
            v.line1.dcoStage++;
            this.writeDcoStep(chip, v1, lineDef1.dco, v.line1.dcoStage, velScaleDco1, isReleased);
          }
        }
      }

      // Line 2 progression
      if (hasLine2 && !v.line2.finished) {
        if (chip.dca[v2].current === chip.dca[v2].target) {
          if (v.line2.dcaStage === lineDef2.dca.sustain && !isReleased) {
            // hold
          } else if (v.line2.dcaStage < lineDef2.dca.end) {
            v.line2.dcaStage++;
            this.writeDcaStep(chip, v2, lineDef2.dca, v.line2.dcaStage, dcaDrop2, lineDef2.dcaKeyFollow, v.line2Note, isReleased);
          } else if (chip.dca[v2].current === 0) {
            v.line2.finished = true;
            chip.writeReg(0x00 + v2, 0xff80);
          }
        }
        if (chip.dcw[v2].current === chip.dcw[v2].target) {
          if (!(v.line2.dcwStage === lineDef2.dcw.sustain && !isReleased) && v.line2.dcwStage < lineDef2.dcw.end) {
            v.line2.dcwStage++;
            this.writeDcwStep(chip, v2, lineDef2.dcw, v.line2.dcwStage, dcwDrop2, lineDef2.dcwKeyFollow, v.line2Note, isReleased);
          }
        }
        if (chip.dco[v2].current === chip.dco[v2].target) {
          if (!(v.line2.dcoStage === lineDef2.dco.sustain && !isReleased) && v.line2.dcoStage < lineDef2.dco.end) {
            v.line2.dcoStage++;
            this.writeDcoStep(chip, v2, lineDef2.dco, v.line2.dcoStage, velScaleDco2, isReleased);
          }
        }
      }

      if ((!hasLine1 || v.line1.finished) && (!hasLine2 || v.line2.finished)) {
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

  readBbdLine(lineIndex, delaySamples) {
    const intDelay = Math.floor(delaySamples);
    const frac = delaySamples - intDelay;
    const idx0 = (this.bbdWritePos - intDelay + 512) & 511;
    const idx1 = (this.bbdWritePos - intDelay - 1 + 512) & 511;
    const buf = this.bbdBuffers[lineIndex];
    return buf[idx0] + frac * (buf[idx1] - buf[idx0]);
  }

  renderNativeSample(out) {
    this.processEnvelopeSequencer();

    const kDcwSmoothAlpha = 0.005;
    if (Math.abs(this.dcw1DepthOffset - this.smoothedDcw1DepthOffset) < 1e-6) {
      this.smoothedDcw1DepthOffset = this.dcw1DepthOffset;
    } else {
      this.smoothedDcw1DepthOffset += (this.dcw1DepthOffset - this.smoothedDcw1DepthOffset) * kDcwSmoothAlpha;
    }

    if (Math.abs(this.dcw2DepthOffset - this.smoothedDcw2DepthOffset) < 1e-6) {
      this.smoothedDcw2DepthOffset = this.dcw2DepthOffset;
    } else {
      this.smoothedDcw2DepthOffset += (this.dcw2DepthOffset - this.smoothedDcw2DepthOffset) * kDcwSmoothAlpha;
    }

    const effDcw1 = this.smoothedDcw1DepthOffset;
    const effDcw2 = this.currentPreset.lineMode === 2 ? this.smoothedDcw1DepthOffset : this.smoothedDcw2DepthOffset;

    // Smooth per-line Wavetable Frame Position to eliminate zipper noise during morphing
    for (let l = 0; l < 2; l++) {
      const diff = this.wtPositions[l] - this.smoothedWtPositions[l];
      if (Math.abs(diff) < 1e-6) {
        this.smoothedWtPositions[l] = this.wtPositions[l];
      } else {
        this.smoothedWtPositions[l] += diff * kDcwSmoothAlpha;
      }
    }

    const mirrorL1 = this.currentPreset.lineMode === 2;
    this.wtCtx1.slot = this.wavetables[0];
    this.wtCtx1.enabled = this.lineSources[0] === 'wavetable' && this.wtCtx1.slot !== null;

    const l2Idx = mirrorL1 ? 0 : 1;
    this.wtCtx2.slot = this.wavetables[l2Idx];
    this.wtCtx2.enabled = this.lineSources[l2Idx] === 'wavetable' && this.wtCtx2.slot !== null;

    let totalLeft = 0.0;
    let totalRight = 0.0;

    // Render each active voice pair (v1 before v2 to preserve Ring Mod / Noise Mod / Mute Other)
    // with per-voice stereo panning, unison gain normalization (1 / sqrt(N)), and wavetable spread.
    for (let i = 0; i < NUM_VOICE_PAIRS; i++) {
      const v = this.allocatedVoices[i];
      if (!v.active) continue;

      const chip = this.chips[v.chipIndex];
      this.wtCtx1.position = clamp(this.smoothedWtPositions[0] + v.wtPositionOffset, 0.0, 1.0);
      this.wtCtx2.position = clamp(this.smoothedWtPositions[l2Idx] + v.wtPositionOffset, 0.0, 1.0);

      const s1 = chip.renderVoiceSample(
        v.v1,
        this.cosineTable,
        this.volumeTable,
        this.pitchTable,
        this.pitchFine,
        effDcw1,
        this.wtCtx1
      );
      const s2 = chip.renderVoiceSample(
        v.v2,
        this.cosineTable,
        this.volumeTable,
        this.pitchTable,
        this.pitchFine,
        effDcw2,
        this.wtCtx2
      );

      const pairSample = ((s1 + s2) / 32768.0) * v.unisonGain * 1.45;
      totalLeft += pairSample * v.panL;
      totalRight += pairSample * v.panR;
    }

    for (let c = 0; c < NUM_CHIPS; c++) {
      this.chips[c].sampleCount = (this.chips[c].sampleCount + 1) >>> 0;
    }

    let outL = 0.0;
    let outR = 0.0;
    const depth = clamp(this.chorusDepth, 0.0, 1.0);

    if (this.chorusEnabled && depth > 0.0) {
      const TWO_PI = 2.0 * Math.PI;
      const PHASE_120 = TWO_PI / 3.0;
      const PHASE_240 = (2.0 * TWO_PI) / 3.0;

      this.bbdSlowPhase += (TWO_PI * 0.56) / NATIVE_RATE;
      if (this.bbdSlowPhase >= TWO_PI) this.bbdSlowPhase -= TWO_PI;
      this.bbdFastPhase += (TWO_PI * 7.14) / NATIVE_RATE;
      if (this.bbdFastPhase >= TWO_PI) this.bbdFastPhase -= TWO_PI;

      const monoForBbd = 0.5 * (totalLeft + totalRight);
      this.bbdPreLpfState += this.preLpfAlpha * (monoForBbd - this.bbdPreLpfState);
      const preSat = Math.tanh(this.bbdPreLpfState * 1.25) / 1.25;

      this.bbdBuffers[0][this.bbdWritePos] = preSat;
      this.bbdBuffers[1][this.bbdWritePos] = preSat;
      this.bbdBuffers[2][this.bbdWritePos] = preSat;

      const msToSamples = NATIVE_RATE * 0.001;
      const mod0 = depth * (0.58 * Math.sin(this.bbdSlowPhase) + 0.14 * Math.sin(this.bbdFastPhase));
      const mod1 = depth * (0.58 * Math.sin(this.bbdSlowPhase + PHASE_120) + 0.14 * Math.sin(this.bbdFastPhase + PHASE_120));
      const mod2 = depth * (0.58 * Math.sin(this.bbdSlowPhase + PHASE_240) + 0.14 * Math.sin(this.bbdFastPhase + PHASE_240));

      const d0 = this.readBbdLine(0, (2.2 + mod0) * msToSamples);
      const d1 = this.readBbdLine(1, (2.25 + mod1) * msToSamples);
      const d2 = this.readBbdLine(2, (2.3 + mod2) * msToSamples);

      this.bbdWritePos = (this.bbdWritePos + 1) & 511;

      const wetRawL = 0.7071 * d0 + 0.5 * d1;
      const wetRawR = 0.7071 * d2 - 0.5 * d1;

      const postSatL = Math.tanh(wetRawL * 1.15) / 1.15;
      const postSatR = Math.tanh(wetRawR * 1.15) / 1.15;
      this.bbdPostLpfL += this.postLpfAlpha * (postSatL - this.bbdPostLpfL);
      this.bbdPostLpfR += this.postLpfAlpha * (postSatR - this.bbdPostLpfR);

      outL = softLimit(totalLeft * 0.7 + this.bbdPostLpfL * 0.44 * depth);
      outR = softLimit(totalRight * 0.7 + this.bbdPostLpfR * 0.44 * depth);
    } else {
      outL = softLimit(totalLeft);
      outR = softLimit(totalRight);
    }

    const ampRange = this.effectSettings.ampAfterTouchRange;
    let targetAtGain = 1.0;
    if (ampRange > 0) {
      const minGain = 1.0 - (ampRange / 15.0) * 0.75;
      targetAtGain = minGain + (1.0 - minGain) * this.effectSettings.afterTouch;
    }
    this.smoothedAtGain += (targetAtGain - this.smoothedAtGain) * 0.005;

    out[0] = outL * this.smoothedAtGain;
    out[1] = outR * this.smoothedAtGain;
  }

  hermite(y0, y1, y2, y3, t) {
    const c0 = y1;
    const c1 = 0.5 * (y2 - y0);
    const c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
    const c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
  }

  process(_inputs, outputs) {
    const output = outputs[0];
    if (!output || output.length === 0) return true;
    const left = output[0];
    const right = output[1] || output[0];
    const len = left.length;
    const vol = this.masterVolume;

    for (let i = 0; i < len; i++) {
      while (this.phase >= 1.0) {
        this.phase -= 1.0;
        this.renderNativeSample(this.tmpSample);
        this.hL0 = this.hL1; this.hL1 = this.hL2; this.hL2 = this.hL3; this.hL3 = this.tmpSample[0];
        this.hR0 = this.hR1; this.hR1 = this.hR2; this.hR2 = this.hR3; this.hR3 = this.tmpSample[1];
      }
      left[i] = this.hermite(this.hL0, this.hL1, this.hL2, this.hL3, this.phase) * vol;
      if (right !== left) {
        right[i] = this.hermite(this.hR0, this.hR1, this.hR2, this.hR3, this.phase) * vol;
      }
      this.phase += this.ratio;
    }

    this.voiceReportCounter += len;
    if (this.voiceReportCounter >= 2048) {
      this.voiceReportCounter = 0;
      let activeCount = 0;
      for (let i = 0; i < NUM_VOICE_PAIRS; i++) {
        if (this.allocatedVoices[i].active) activeCount++;
      }
      if (activeCount !== this.lastReportedVoices) {
        this.lastReportedVoices = activeCount;
        this.port.postMessage({ type: 'voices', count: activeCount });
      }
    }

    return true;
  }
}

registerProcessor('cz1-worklet-processor', CZ1WorkletProcessor);
