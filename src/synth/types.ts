export interface EnvelopeStepDef {
  rate: number; // 0..127 raw hardware byte
  level: number; // 0..127 raw hardware byte
  sustain: boolean;
}

export interface EnvelopeDef {
  end: number; // 0..7
  sustain: number; // -1 for none, 0..7
  steps: EnvelopeStepDef[]; // length 8
}

export interface PresetLine {
  rawWord: number; // uint16
  wave1: number; // 0..7 chip wave
  wave2: number; // 0..7 chip wave
  window: number; // 0..7 chip window
  modulation: number; // 0..7
  lineLevel: number; // 1..15
  dcaKeyFollow: number; // 0..9
  dcwKeyFollow: number; // 0..9
  dcaVelocity: number; // 0..15
  dcwVelocity: number; // 0..15
  dcoVelocity: number; // 0..15
  dco: EnvelopeDef;
  dcw: EnvelopeDef;
  dca: EnvelopeDef;
}

export interface CZ1PresetDef {
  index: number;
  slot: string;
  name: string;
  lineMode: number; // 0=LINE 1, 1=LINE 2, 2=LINE 1+1', 3=LINE 1+2'
  octave: number; // -1, 0, +1
  detuneSemitones: number;
  lines: [PresetLine, PresetLine];
}

export interface VibratoDef {
  wave: number; // 1=Tri, 2=SawUp, 3=SawDown, 4=Square
  delay: number; // 0..99
  rate: number; // 0..99
  depth: number; // 0..99
}

export interface DetuneParams {
  sign: number; // +1 or -1
  oct: number; // 0..3
  note: number; // 0..11
  fine: number; // 0..60
}

export interface EffectSettings {
  modulationOn: boolean;
  portamentoOn: boolean;
  glideOn: boolean;
  soloOn: boolean;
  soloTriggerMode: number; // 0=Continue (legacy), 1=Legato (Single Trigger), 2=Hard Retrigger
  portamentoSweep: number; // 0=fixed time, 1=variable time
  portamentoTime: number; // 0..99
  glideNote: number; // -12..+12
  glideTime: number; // 0..99
  bendRange: number; // 0..12
  modWheelDepth: number; // 0..99
  modAfterTouchDepth: number; // 0..99
  ampAfterTouchRange: number; // 0..15
  pitchBend: number; // -1..+1
  modWheel: number; // 0..1
  afterTouch: number; // 0..1
}

export interface UnisonSettings {
  voices: number; // 1..7
  detune: number; // 0.0..1.0
  mix: number; // 0.0..1.0
  spread: number; // 0.0..1.0
  wtSpread: number; // 0.0..1.0
}

export type ActiveEnvelopeKey = 'dco1' | 'dcw1' | 'dca1' | 'dco2' | 'dcw2' | 'dca2';

export type OscSourceMode = 'sine' | 'wavetable';

export type LcdScreenMode =
  | 'default'
  | 'name'
  | 'effect_portamento'
  | 'effect_glide'
  | 'effect_bend'
  | 'effect_mwat'
  | 'effect_unison'
  | 'effect_solo'
  | 'vibrato';

export const SOLO_TRIGGER_MODES = [
  {
    value: 0,
    label: 'CONTINUE',
    shortLabel: 'CONT',
    description: '現実装: 現在のエンベロープレベルからStep 0へ継続遷移',
  },
  {
    value: 1,
    label: 'LEGATO',
    shortLabel: 'LEGA',
    description: 'シングル・トリガー: エンベロープと位相を維持してピッチのみ更新',
  },
  {
    value: 2,
    label: 'RETRIG',
    shortLabel: 'RETR',
    description: 'ハード再トリガー: 常に0からエンベロープを明確に再トリガー',
  },
] as const;

export const DEFAULT_UNISON_SETTINGS: UnisonSettings = {
  voices: 1,
  detune: 0.25,
  mix: 0.75,
  spread: 0.5,
  wtSpread: 0.0,
};

export const DEFAULT_EFFECT_SETTINGS: EffectSettings = {
  modulationOn: true,
  portamentoOn: false,
  glideOn: false,
  soloOn: false,
  soloTriggerMode: 0,
  portamentoSweep: 0,
  portamentoTime: 24,
  glideNote: -2,
  glideTime: 20,
  bendRange: 2,
  modWheelDepth: 55,
  modAfterTouchDepth: 50,
  ampAfterTouchRange: 0,
  pitchBend: 0,
  modWheel: 0,
  afterTouch: 0,
};

export function clamp(val: number, min: number, max: number): number {
  return Math.max(min, Math.min(max, val));
}

// Hardware <-> Panel 0..99 envelope conversions (exact match to PluginEditor.cpp)
export function sysexToDcaRate(b: number): number {
  return b === 0 ? 0 : b >= 119 ? 99 : Math.min(99, Math.floor((b * 99) / 119) + 1);
}
export function dcaRateToSysex(r: number): number {
  const c = clamp(Math.round(r), 0, 99);
  return c === 0 ? 0 : c >= 99 ? 119 : clamp(Math.floor((c * 119) / 99), 1, 118);
}
export function sysexToDcaLevel(b: number): number {
  return b === 0 ? 0 : clamp(b - 28, 0, 99);
}
export function dcaLevelToSysex(l: number): number {
  const c = clamp(Math.round(l), 0, 99);
  return c === 0 ? 0 : clamp(c + 28, 29, 127);
}

export function sysexToDcwRate(b: number): number {
  return b <= 8 ? 0 : b >= 127 ? 99 : Math.min(99, Math.floor(((b - 8) * 99) / 119) + 1);
}
export function dcwRateToSysex(r: number): number {
  const c = clamp(Math.round(r), 0, 99);
  return c === 0 ? 8 : c >= 99 ? 127 : clamp(8 + Math.floor((c * 119) / 99), 9, 126);
}
export function sysexToDcwLevel(b: number): number {
  return b === 0 ? 0 : Math.min(99, Math.floor((b * 99) / 127) + 1);
}
export function dcwLevelToSysex(l: number): number {
  const c = clamp(Math.round(l), 0, 99);
  return c === 0 ? 0 : c >= 99 ? 127 : clamp(Math.floor((c * 127) / 99), 1, 126);
}

export function sysexToDcoRate(b: number): number {
  return b === 0 ? 0 : b >= 127 ? 99 : Math.min(99, Math.floor((b * 99) / 127) + 1);
}
export function dcoRateToSysex(r: number): number {
  const c = clamp(Math.round(r), 0, 99);
  return c === 0 ? 0 : c >= 99 ? 127 : clamp(Math.floor((c * 127) / 99), 1, 126);
}
export function sysexToDcoLevel(b: number): number {
  return b > 63 ? clamp(b - 4, 0, 99) : clamp(b, 0, 99);
}
export function dcoLevelToSysex(l: number): number {
  const c = clamp(Math.round(l), 0, 99);
  return c >= 64 ? Math.min(103, c + 4) : c;
}

export function chipWaveToPanelWave(chipWave: number, windowIdx: number): number {
  switch (chipWave & 7) {
    case 0:
      return 1; // Sawtooth
    case 1:
      return 2; // Square
    case 2:
      return 3; // Pulse
    case 4:
      return 4; // Double Sine
    case 5:
      return 5; // Saw-Pulse
    case 6:
      if (windowIdx === 2) return 7; // Reso Triangle
      if (windowIdx === 3) return 8; // Reso Trapezoid
      return 6; // Reso Saw
    default:
      return 1;
  }
}

export function panelWaveToChip(panelWave: number): { wave: number; win: number; isReso: boolean } {
  switch (panelWave) {
    case 1:
      return { wave: 0, win: 0, isReso: false };
    case 2:
      return { wave: 1, win: 0, isReso: false };
    case 3:
      return { wave: 2, win: 0, isReso: false };
    case 4:
      return { wave: 4, win: 0, isReso: false };
    case 5:
      return { wave: 5, win: 0, isReso: false };
    case 6:
      return { wave: 6, win: 1, isReso: true };
    case 7:
      return { wave: 6, win: 2, isReso: true };
    case 8:
      return { wave: 6, win: 3, isReso: true };
    default:
      return { wave: 0, win: 0, isReso: false };
  }
}

export function updateLineRawWord(
  line: PresetLine,
  w1Panel: number,
  w2Panel: number,
  ringMod: boolean,
  noiseMod: boolean,
  windowOverride?: number
): PresetLine {
  const c1 = panelWaveToChip(w1Panel);
  const hasW2 = w2Panel > 0;
  const c2 = hasW2 ? panelWaveToChip(w2Panel) : { wave: c1.wave, win: 0, isReso: false };
  const win =
    windowOverride !== undefined
      ? clamp(windowOverride, 0, 5)
      : c1.isReso
        ? c1.win
        : c2.isReso
          ? c2.win
          : 0;
  const modBits = ringMod ? 0x20 : noiseMod ? 0x18 : 0x00;

  const rawWord =
    (((c1.wave & 7) << 13) |
      (((hasW2 ? c2.wave : 0) & 7) << 10) |
      (hasW2 ? 1 << 9 : 0) |
      ((win & 7) << 6) |
      modBits) &
    0xffff;

  return {
    ...line,
    wave1: c1.wave,
    wave2: hasW2 ? c2.wave : c1.wave,
    window: win,
    modulation: ringMod ? 4 : noiseMod ? 3 : 0,
    rawWord,
  };
}

export function getLineModeName(lineMode: number): string {
  switch (lineMode) {
    case 0:
      return 'LINE 1 (Single Line, 8v)';
    case 1:
      return 'LINE 2 (Single Line, 8v)';
    case 2:
      return "LINE 1+1' (Detuned Dual, 4v)";
    case 3:
      return "LINE 1+2' (Distinct Dual, 4v)";
    default:
      return 'LINE 1';
  }
}

export function getPanelWaveName(panelWave: number): string {
  const names = [
    'Off',
    'Sawtooth',
    'Square',
    'Pulse',
    'Double Sine',
    'Saw-Pulse',
    'Reso Saw',
    'Reso Tri',
    'Reso Trap',
  ];
  return names[clamp(panelWave, 0, 8)];
}

export function detuneFromSemitones(detuneSemitones: number): DetuneParams {
  const sign = detuneSemitones < 0 ? -1 : 1;
  const absSt = Math.abs(detuneSemitones);
  const totalNote = Math.floor(absSt + 1e-4);
  const oct = clamp(Math.floor(totalNote / 12), 0, 3);
  const note = clamp(totalNote % 12, 0, 11);
  const fine = clamp(Math.round((absSt - totalNote) * 60), 0, 60);
  return { sign, oct, note, fine };
}

export function semitonesFromDetune(det: DetuneParams): number {
  const totalCoarse = det.oct * 12 + det.note;
  return det.sign * (totalCoarse + det.fine / 60);
}

export function clonePreset(p: CZ1PresetDef): CZ1PresetDef {
  return {
    ...p,
    lines: [cloneLine(p.lines[0]), cloneLine(p.lines[1])],
  };
}

export function cloneLine(l: PresetLine): PresetLine {
  return {
    ...l,
    dco: { ...l.dco, steps: l.dco.steps.map((s) => ({ ...s })) },
    dcw: { ...l.dcw, steps: l.dcw.steps.map((s) => ({ ...s })) },
    dca: { ...l.dca, steps: l.dca.steps.map((s) => ({ ...s })) },
  };
}
