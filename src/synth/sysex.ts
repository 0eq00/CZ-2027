import { CZ1PresetDef, EnvelopeDef, PresetLine, VibratoDef, clamp } from './types';

export const kVibDelayWords: number[] = [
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

export const kVibRateWords: number[] = [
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

export const kVibDepthWords: number[] = [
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

export function formatSlot(index: number): string {
  if (index < 208) {
    const bankLetter = String.fromCharCode(65 + Math.floor(index / 8));
    const toneNum = (index % 8) + 1;
    return `${bankLetter}-${toneNum}`;
  }
  return `P${String(index + 1).padStart(3, '0')}`;
}

export function createInitLine(): PresetLine {
  return {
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
    dco: {
      end: 1,
      sustain: 0,
      steps: Array.from({ length: 8 }, (_, s) => ({
        rate: 64,
        level: 0,
        sustain: s === 0,
      })),
    },
    dcw: {
      end: 1,
      sustain: 0,
      steps: Array.from({ length: 8 }, (_, s) => ({
        rate: s === 0 ? 127 : 68,
        level: s === 0 ? 127 : 0,
        sustain: s === 0,
      })),
    },
    dca: {
      end: 1,
      sustain: 0,
      steps: Array.from({ length: 8 }, (_, s) => ({
        rate: s === 0 ? 119 : 60,
        level: s === 0 ? 127 : 0,
        sustain: s === 0,
      })),
    },
  };
}

export function createInitPreset(index: number): CZ1PresetDef {
  return {
    index,
    slot: formatSlot(index),
    name: 'INIT TONE',
    lineMode: 0,
    octave: 0,
    detuneSemitones: 0,
    lines: [createInitLine(), createInitLine()],
  };
}

export function createDefaultVibrato(): VibratoDef {
  return { wave: 1, delay: 0, rate: 50, depth: 0 };
}

function decodeNibbles(nibbles: Uint8Array, offset: number, nibbleCount: number): Uint8Array {
  const out = new Uint8Array(nibbleCount >> 1);
  for (let i = 0; i < out.length; i++) {
    const low = nibbles[offset + i * 2] & 0x0f;
    const high = nibbles[offset + i * 2 + 1] & 0x0f;
    out[i] = low | (high << 4);
  }
  return out;
}

function decodeEnvelope(rawBytes: Uint8Array, lineOffset: number, envOffset: number): EnvelopeDef {
  const header = rawBytes[lineOffset + envOffset];
  const end = header & 0x07;
  let sustain = -1;
  const steps = [];

  for (let s = 0; s < 8; s++) {
    const rByte = rawBytes[lineOffset + envOffset + 1 + s * 2];
    const lByte = rawBytes[lineOffset + envOffset + 1 + s * 2 + 1];
    const isSus = (lByte & 0x80) !== 0;
    if (isSus && sustain === -1) sustain = s;
    steps.push({
      rate: rByte & 0x7f,
      level: lByte & 0x7f,
      sustain: isSus,
    });
  }

  return { end, sustain, steps };
}

function decodeLine(rawBytes: Uint8Array, offset: number, is144: boolean): PresetLine {
  const rawWord = ((rawBytes[offset] << 8) | rawBytes[offset + 1]) & 0xffff;
  const wave1 = (rawWord >> 13) & 7;
  const hasWave2 = ((rawWord >> 9) & 1) !== 0;
  const wave2 = hasWave2 ? (rawWord >> 10) & 7 : wave1;
  const window = (rawWord >> 6) & 7;
  const modulation = (rawWord >> 3) & 7;
  const lineLevel = is144 ? clamp(15 - (rawBytes[offset + 2] >> 4), 1, 15) : 15;
  const dcaKeyFollow = rawBytes[offset + 2] & 0x0f;
  const dcwKeyFollow = rawBytes[offset + 4] & 0x0f;

  const dcaVelocity = is144 ? rawBytes[offset + 6] >> 4 : 0;
  const dcwVelocity = is144 ? rawBytes[offset + 23] >> 4 : 0;
  const dcoVelocity = is144 ? rawBytes[offset + 40] >> 4 : 0;

  return {
    rawWord,
    wave1,
    wave2,
    window,
    modulation,
    lineLevel,
    dcaKeyFollow,
    dcwKeyFollow,
    dcaVelocity,
    dcwVelocity,
    dcoVelocity,
    dca: decodeEnvelope(rawBytes, offset, 6),
    dcw: decodeEnvelope(rawBytes, offset, 23),
    dco: decodeEnvelope(rawBytes, offset, 40),
  };
}

export function decodeVibrato(rawBytes: Uint8Array): VibratoDef {
  let wave = 1;
  if (rawBytes[4] & 0x20) wave = 3;
  else if (rawBytes[4] & 0x04) wave = 2;
  else if (rawBytes[4] & 0x02) wave = 4;

  return {
    wave,
    delay: clamp(rawBytes[5], 0, 99),
    rate: clamp(rawBytes[8], 0, 99),
    depth: clamp(rawBytes[11], 0, 99),
  };
}

export function decodeCZPatch(rawBytes: Uint8Array, index: number, slotOverride?: string): CZ1PresetDef {
  const is144 = rawBytes.length >= 144;
  const slot = slotOverride || formatSlot(index);

  let name = '';
  if (is144) {
    for (let i = 0; i < 16; i++) {
      const c = rawBytes[128 + i];
      if (c >= 32 && c <= 126) name += String.fromCharCode(c);
      else break;
    }
    name = name.trimEnd();
  }
  if (!name) name = `CZ TONE ${index + 1}`;

  const lineMode = rawBytes[0] & 3;
  const octCode = (rawBytes[0] >> 2) & 3;
  const octave = octCode === 2 ? -1 : octCode === 1 ? 1 : 0;

  const detuneSign = rawBytes[1] & 1 ? -1 : 1;
  const detuneFine = rawBytes[2] >> 2;
  const detuneNote = rawBytes[3];
  const detuneSemitones = detuneSign * (detuneNote + detuneFine / 64);

  return {
    index,
    slot,
    name,
    lineMode,
    octave,
    detuneSemitones,
    lines: [decodeLine(rawBytes, 14, is144), decodeLine(rawBytes, 71, is144)],
  };
}

export function encodeCZPatchTo144Bytes(preset: CZ1PresetDef, vib: VibratoDef = createDefaultVibrato()): Uint8Array {
  const bytes = new Uint8Array(144);
  const octCode = preset.octave === 1 ? 1 : preset.octave === -1 ? 2 : 0;
  bytes[0] = (preset.lineMode & 3) | (octCode << 2);

  bytes[1] = preset.detuneSemitones < 0 ? 1 : 0;
  const absSt = Math.abs(preset.detuneSemitones);
  const totalNote = clamp(Math.floor(absSt + 1e-4), 0, 47);
  let hwFine = clamp(Math.round((absSt - totalNote) * 60), 0, 60);
  if (hwFine >= 48) hwFine += 3;
  else if (hwFine >= 32) hwFine += 2;
  else if (hwFine >= 16) hwFine += 1;
  bytes[2] = (hwFine & 0x3f) << 2;
  bytes[3] = totalNote;

  const vibFlag = vib.wave === 2 ? 0x04 : vib.wave === 3 ? 0x20 : vib.wave === 4 ? 0x02 : 0x08;
  bytes[4] = vibFlag;
  const dIdx = clamp(vib.delay, 0, 99);
  const rIdx = clamp(vib.rate, 0, 99);
  const depIdx = clamp(vib.depth, 0, 99);
  bytes[5] = dIdx;
  bytes[6] = kVibDelayWords[dIdx] & 0xff;
  bytes[7] = (kVibDelayWords[dIdx] >> 8) & 0xff;
  bytes[8] = rIdx;
  bytes[9] = kVibRateWords[rIdx] & 0xff;
  bytes[10] = (kVibRateWords[rIdx] >> 8) & 0xff;
  bytes[11] = depIdx;
  bytes[12] = kVibDepthWords[depIdx] & 0xff;
  bytes[13] = (kVibDepthWords[depIdx] >> 8) & 0xff;

  const writeLine = (offset: number, line: PresetLine) => {
    bytes[offset] = (line.rawWord >> 8) & 0xff;
    bytes[offset + 1] = line.rawWord & 0xff;
    const lvl = line.lineLevel === 0 ? 15 : clamp(line.lineLevel, 1, 15);
    const lvlNib = clamp(15 - lvl, 0, 15);
    bytes[offset + 2] = (lvlNib << 4) | (line.dcaKeyFollow & 0x0f);
    bytes[offset + 3] = 0;
    bytes[offset + 4] = line.dcwKeyFollow & 0x0f;
    bytes[offset + 5] = 0;

    const writeEnv = (envOff: number, env: EnvelopeDef, vel: number) => {
      bytes[offset + envOff] = ((vel & 0x0f) << 4) | (env.end & 0x07);
      for (let s = 0; s < 8; s++) {
        const st = env.steps[s];
        const isSus = env.sustain === s || (env.sustain === -1 && st.sustain);
        bytes[offset + envOff + 1 + s * 2] = st.rate & 0x7f;
        bytes[offset + envOff + 1 + s * 2 + 1] = (st.level & 0x7f) | (isSus ? 0x80 : 0);
      }
    };

    writeEnv(6, line.dca, line.dcaVelocity);
    writeEnv(23, line.dcw, line.dcwVelocity);
    writeEnv(40, line.dco, line.dcoVelocity);
  };

  writeLine(14, preset.lines[0]);
  writeLine(71, preset.lines[1]);

  const pname = preset.name.padEnd(16, ' ').slice(0, 16);
  for (let i = 0; i < 16; i++) {
    const ch = pname.charCodeAt(i);
    bytes[128 + i] = ch >= 32 && ch <= 126 ? ch : 32;
  }

  return bytes;
}

export function encodeBankToSyx(presets: CZ1PresetDef[], vibratos: VibratoDef[]): Uint8Array {
  const out = new Uint8Array(presets.length * 296);
  let cursor = 0;

  for (let i = 0; i < presets.length; i++) {
    const vib = vibratos[i] || createDefaultVibrato();
    const raw144 = encodeCZPatchTo144Bytes(presets[i], vib);
    const slotByte = (0x20 + i) & 0x7f;

    out[cursor++] = 0xf0;
    out[cursor++] = 0x44;
    out[cursor++] = 0x00;
    out[cursor++] = 0x00;
    out[cursor++] = 0x70;
    out[cursor++] = 0x20;
    out[cursor++] = slotByte;

    for (let b = 0; b < 144; b++) {
      out[cursor++] = raw144[b] & 0x0f;
      out[cursor++] = (raw144[b] >> 4) & 0x0f;
    }
    out[cursor++] = 0xf7;
  }

  return out;
}

export interface SysExParseResult {
  success: boolean;
  format: string;
  bankName: string;
  presets: CZ1PresetDef[];
  vibratos: VibratoDef[];
  errorMessage?: string;
}

export function parseSyx(data: Uint8Array, fileName = 'bank.syx'): SysExParseResult {
  const res: SysExParseResult = {
    success: false,
    format: 'Unknown',
    bankName: fileName,
    presets: [],
    vibratos: [],
  };

  if (data.length < 128) {
    res.errorMessage = 'File is too small. Casio CZ patches require at least 128 bytes.';
    return res;
  }

  let pos = 0;
  let foundSysex = false;
  let any144 = false;
  let any128 = false;

  while (pos < data.length) {
    if (data[pos] === 0xf0) {
      let end = pos + 1;
      while (end < data.length && data[end] !== 0xf7) end++;

      if (end < data.length && data[end] === 0xf7) {
        foundSysex = true;
        const msgLen = end - pos + 1;
        const msgStart = pos;
        pos = end + 1;

        if (msgLen >= 8 && data[msgStart + 1] === 0x44) {
          const patchIdx = res.presets.length;
          let nibbleOffset = -1;
          let nibbleCount = 0;
          let is144 = false;

          if (msgLen === 264 || msgLen === 265) {
            nibbleOffset = msgStart + 7;
            nibbleCount = 256;
            is144 = false;
          } else if (msgLen === 296 || msgLen === 297) {
            nibbleOffset = msgStart + 7;
            nibbleCount = 288;
            is144 = true;
          } else if (msgLen >= 8 + 288) {
            nibbleOffset = msgStart + msgLen - 1 - 288;
            nibbleCount = 288;
            is144 = true;
          } else if (msgLen >= 8 + 256) {
            nibbleOffset = msgStart + msgLen - 1 - 256;
            nibbleCount = 256;
            is144 = false;
          }

          if (nibbleOffset >= 0 && (nibbleCount === 256 || nibbleCount === 288)) {
            if (is144) any144 = true;
            else any128 = true;

            const rawBytes = decodeNibbles(data, nibbleOffset, nibbleCount);
            res.presets.push(decodeCZPatch(rawBytes, patchIdx, formatSlot(patchIdx)));
            res.vibratos.push(decodeVibrato(rawBytes));
          }
        }
        continue;
      }
    }
    pos++;
  }

  if (!foundSysex && res.presets.length === 0) {
    if (data.length % 144 === 0) {
      any144 = true;
      const count = data.length / 144;
      for (let i = 0; i < count; i++) {
        const rawBytes = data.subarray(i * 144, (i + 1) * 144);
        res.presets.push(decodeCZPatch(rawBytes, i, formatSlot(i)));
        res.vibratos.push(decodeVibrato(rawBytes));
      }
    } else if (data.length % 128 === 0) {
      any128 = true;
      const count = data.length / 128;
      for (let i = 0; i < count; i++) {
        const rawBytes = data.subarray(i * 128, (i + 1) * 128);
        res.presets.push(decodeCZPatch(rawBytes, i, formatSlot(i)));
        res.vibratos.push(decodeVibrato(rawBytes));
      }
    }
  }

  if (res.presets.length === 0) {
    res.errorMessage = 'No valid Casio CZ-1 or CZ-101 SysEx tone data was found in this file.';
    return res;
  }

  res.format = any144 && any128 ? 'Mixed CZ Banks' : any144 ? 'CZ-1 (144 bytes)' : 'CZ-101 (128 bytes)';
  res.success = true;
  return res;
}
