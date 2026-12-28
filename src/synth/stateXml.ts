import {
  CZ1PresetDef,
  DEFAULT_EFFECT_SETTINGS,
  DEFAULT_UNISON_SETTINGS,
  DetuneParams,
  EffectSettings,
  EnvelopeDef,
  OscSourceMode,
  PresetLine,
  UnisonSettings,
  VibratoDef,
  clamp,
  clonePreset,
  detuneFromSemitones,
  semitonesFromDetune,
} from './types';
import { createDefaultVibrato, createInitPreset, encodeBankToSyx, formatSlot, parseSyx } from './sysex';

const JUCE_B64_TABLE = '.ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+';

const JUCE_B64_REVERSE: Int8Array = (() => {
  const rev = new Int8Array(128).fill(-1);
  for (let i = 0; i < JUCE_B64_TABLE.length; i++) {
    rev[JUCE_B64_TABLE.charCodeAt(i)] = i;
  }
  return rev;
})();

/**
 * Exact JS port of juce::MemoryBlock::toBase64Encoding() so .xml files saved in
 * the web app can be loaded seamlessly in the JUCE C++ plugin and vice versa.
 */
export function toJuceBase64Encoding(bytes: Uint8Array): string {
  const size = bytes.length;
  const numChars = Math.floor(((size << 3) + 5) / 6);
  const chars = new Array<string>(numChars);

  for (let i = 0; i < numChars; i++) {
    const bitStart = i * 6;
    let val = 0;
    for (let k = 0; k < 6; k++) {
      const bitPos = bitStart + k;
      const byteIdx = bitPos >> 3;
      if (byteIdx < size) {
        if ((bytes[byteIdx] >> (bitPos & 7)) & 1) {
          val |= 1 << k;
        }
      }
    }
    chars[i] = JUCE_B64_TABLE[val];
  }

  return `${size}.${chars.join('')}`;
}

/**
 * Exact JS port of juce::MemoryBlock::fromBase64Encoding(), with a fallback to
 * standard RFC 4648 Base64 if no JUCE "<length>." header is present.
 */
export function fromJuceBase64Encoding(encoded: string): Uint8Array | null {
  const trimmed = encoded.trim();
  if (!trimmed) return null;

  const dotIdx = trimmed.indexOf('.');
  if (dotIdx > 0 && /^\d+$/.test(trimmed.slice(0, dotIdx))) {
    const byteSize = parseInt(trimmed.slice(0, dotIdx), 10);
    if (!Number.isFinite(byteSize) || byteSize <= 0 || byteSize > 16 * 1024 * 1024) {
      return null;
    }

    const payload = trimmed.slice(dotIdx + 1);
    const out = new Uint8Array(byteSize);
    let bitPos = 0;
    const maxBits = byteSize * 8;

    for (let i = 0; i < payload.length && bitPos < maxBits; i++) {
      const code = payload.charCodeAt(i);
      const val = code < 128 ? JUCE_B64_REVERSE[code] : -1;
      if (val < 0) continue;

      for (let k = 0; k < 6 && bitPos < maxBits; k++) {
        if ((val >> k) & 1) {
          out[bitPos >> 3] |= 1 << (bitPos & 7);
        }
        bitPos++;
      }
    }
    return out;
  }

  // Fallback: standard Base64
  try {
    const binary = atob(trimmed);
    const out = new Uint8Array(binary.length);
    for (let i = 0; i < binary.length; i++) {
      out[i] = binary.charCodeAt(i);
    }
    return out;
  } catch {
    return null;
  }
}

export interface CZ1StateSnapshot {
  volume: number;
  chorusEnabled: boolean;
  chorusDepth: number;
  dcw1Offset: number;
  dcw2Offset: number;
  unison: UnisonSettings;
  lineSources: [OscSourceMode, OscSourceMode];
  wtPositions: [number, number];
  wtFilePaths: [string, string];
  effect: EffectSettings;
  bankName: string;
  bankFormat: string;
  currentIdx: number;
  presets: CZ1PresetDef[];
  vibratos: VibratoDef[];
}

export interface CZ1ParsedState {
  volume: number;
  chorusEnabled: boolean;
  chorusDepth: number;
  dcw1Offset: number;
  dcw2Offset: number;
  unison: UnisonSettings;
  lineSources: [OscSourceMode, OscSourceMode];
  wtPositions: [number, number];
  wtFilePaths: [string, string];
  effect: EffectSettings;
  bankName: string;
  bankFormat: string;
  currentIdx: number;
  presets: CZ1PresetDef[];
  vibratos: VibratoDef[];
}

function escapeXmlAttr(value: string): string {
  return value
    .replace(/&/g, '&amp;')
    .replace(/"/g, '&quot;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;');
}

function boolAttr(b: boolean): string {
  return b ? '1' : '0';
}

function envelopesEqual(a: EnvelopeDef, b: EnvelopeDef): boolean {
  if (a.end !== b.end || a.sustain !== b.sustain) return false;
  for (let i = 0; i < 8; i++) {
    if (
      a.steps[i].rate !== b.steps[i].rate ||
      a.steps[i].level !== b.steps[i].level ||
      a.steps[i].sustain !== b.steps[i].sustain
    ) {
      return false;
    }
  }
  return true;
}

function linesEqual(a: PresetLine, b: PresetLine): boolean {
  return (
    a.rawWord === b.rawWord &&
    a.wave1 === b.wave1 &&
    a.wave2 === b.wave2 &&
    a.window === b.window &&
    a.modulation === b.modulation &&
    a.lineLevel === b.lineLevel &&
    a.dcaKeyFollow === b.dcaKeyFollow &&
    a.dcwKeyFollow === b.dcwKeyFollow &&
    a.dcaVelocity === b.dcaVelocity &&
    a.dcwVelocity === b.dcwVelocity &&
    a.dcoVelocity === b.dcoVelocity &&
    envelopesEqual(a.dco, b.dco) &&
    envelopesEqual(a.dcw, b.dcw) &&
    envelopesEqual(a.dca, b.dca)
  );
}

function presetsEqual(a: CZ1PresetDef, b: CZ1PresetDef): boolean {
  return (
    a.lineMode === b.lineMode &&
    a.octave === b.octave &&
    Math.abs(a.detuneSemitones - b.detuneSemitones) < 1e-6 &&
    a.name === b.name &&
    linesEqual(a.lines[0], b.lines[0]) &&
    linesEqual(a.lines[1], b.lines[1])
  );
}

function isInitBankExcept(
  presets: CZ1PresetDef[],
  vibratos: VibratoDef[],
  bankName: string,
  skipIdx: number
): boolean {
  if (presets.length !== 64 || vibratos.length !== 64 || bankName !== 'Init Bank (64 Slots)') {
    return false;
  }
  const defVib = createDefaultVibrato();
  for (let i = 0; i < 64; i++) {
    if (i === skipIdx) continue;
    const init = createInitPreset(i);
    if (!presetsEqual(presets[i], init)) return false;
    const v = vibratos[i];
    if (
      v.wave !== defVib.wave ||
      v.delay !== defVib.delay ||
      v.rate !== defVib.rate ||
      v.depth !== defVib.depth
    ) {
      return false;
    }
  }
  return true;
}

function serializeEnvelopeXml(tagName: string, env: EnvelopeDef, indent: string): string {
  const lines: string[] = [];
  lines.push(`${indent}<${tagName} end="${env.end}" sustain="${env.sustain}">`);
  for (let s = 0; s < 8; s++) {
    const st = env.steps[s];
    lines.push(
      `${indent}  <Step index="${s}" rate="${st.rate}" level="${st.level}" sustain="${boolAttr(st.sustain)}"/>`
    );
  }
  lines.push(`${indent}</${tagName}>`);
  return lines.join('\n');
}

function serializeLineXml(index: number, line: PresetLine, indent: string): string {
  const attrs = [
    `index="${index}"`,
    `rawWord="${line.rawWord}"`,
    `wave1="${line.wave1}"`,
    `wave2="${line.wave2}"`,
    `window="${line.window}"`,
    `modulation="${line.modulation}"`,
    `lineLevel="${line.lineLevel}"`,
    `dcaKeyFollow="${line.dcaKeyFollow}"`,
    `dcwKeyFollow="${line.dcwKeyFollow}"`,
    `dcaVelocity="${line.dcaVelocity}"`,
    `dcwVelocity="${line.dcwVelocity}"`,
    `dcoVelocity="${line.dcoVelocity}"`,
  ].join(' ');

  return [
    `${indent}<Line ${attrs}>`,
    serializeEnvelopeXml('DCO', line.dco, `${indent}  `),
    serializeEnvelopeXml('DCW', line.dcw, `${indent}  `),
    serializeEnvelopeXml('DCA', line.dca, `${indent}  `),
    `${indent}</Line>`,
  ].join('\n');
}

/**
 * Serializes the full synthesizer state into the exact <CZ1State version="2"> XML
 * format produced by CZ1AudioProcessor::getStateInformation() / savePresetXmlToFile().
 */
export function serializeStateToXml(state: CZ1StateSnapshot): string {
  const safeIdx = clamp(state.currentIdx, 0, Math.max(0, state.presets.length - 1));
  const preset = state.presets[safeIdx] ?? createInitPreset(0);
  const vib = state.vibratos[safeIdx] ?? createDefaultVibrato();
  const det = detuneFromSemitones(preset.detuneSemitones);

  const wt1Src = state.lineSources[0] === 'wavetable' ? 1 : 0;
  const wt2Src = state.lineSources[1] === 'wavetable' ? 1 : 0;

  const initBank = isInitBankExcept(state.presets, state.vibratos, state.bankName, safeIdx);
  let syxAttr = '';
  if (!initBank && state.presets.length > 0) {
    const syxBytes = encodeBankToSyx(state.presets, state.vibratos);
    if (syxBytes.length > 0) {
      syxAttr = ` syxBase64="${toJuceBase64Encoding(syxBytes)}"`;
    }
  }

  const eff = state.effect;

  const uni = state.unison ?? DEFAULT_UNISON_SETTINGS;
  const uniVoices = clamp(Math.round(uni.voices), 1, 7);
  const uniDetune = clamp(uni.detune, 0, 1);
  const uniMix = clamp(uni.mix, 0, 1);
  const uniSpread = clamp(uni.spread, 0, 1);
  const uniWtSpread = clamp(uni.wtSpread, 0, 1);

  return [
    '<?xml version="1.0" encoding="UTF-8"?>',
    '',
    `<CZ1State version="2" masterVolume="${state.volume}" chorusEnabled="${boolAttr(state.chorusEnabled)}" chorusDepth="${state.chorusDepth}" dcw1DepthOffset="${state.dcw1Offset}" dcw2DepthOffset="${state.dcw2Offset}" unisonVoices="${uniVoices}" unisonDetune="${uniDetune}" unisonMix="${uniMix}" unisonSpread="${uniSpread}" unisonWtSpread="${uniWtSpread}">`,
    '  <CZ1Params>',
    `    <PARAM id="volume" value="${state.volume}"/>`,
    `    <PARAM id="chorus" value="${boolAttr(state.chorusEnabled)}"/>`,
    `    <PARAM id="chorusDepth" value="${state.chorusDepth}"/>`,
    `    <PARAM id="dcw1DepthOffset" value="${state.dcw1Offset}"/>`,
    `    <PARAM id="dcw2DepthOffset" value="${state.dcw2Offset}"/>`,
    `    <PARAM id="wt1Source" value="${wt1Src}"/>`,
    `    <PARAM id="wt2Source" value="${wt2Src}"/>`,
    `    <PARAM id="wt1Position" value="${state.wtPositions[0]}"/>`,
    `    <PARAM id="wt2Position" value="${state.wtPositions[1]}"/>`,
    `    <PARAM id="unisonVoices" value="${uniVoices}"/>`,
    `    <PARAM id="unisonDetune" value="${uniDetune}"/>`,
    `    <PARAM id="unisonMix" value="${uniMix}"/>`,
    `    <PARAM id="unisonSpread" value="${uniSpread}"/>`,
    `    <PARAM id="unisonWtSpread" value="${uniWtSpread}"/>`,
    '  </CZ1Params>',
    `  <Wavetables wt1Source="${wt1Src}" wt2Source="${wt2Src}" wt1Position="${state.wtPositions[0]}" wt2Position="${state.wtPositions[1]}" wt1FilePath="${escapeXmlAttr(state.wtFilePaths[0])}" wt2FilePath="${escapeXmlAttr(state.wtFilePaths[1])}"/>`,
    `  <EffectSettings modulationOn="${boolAttr(eff.modulationOn)}" portamentoOn="${boolAttr(eff.portamentoOn)}" glideOn="${boolAttr(eff.glideOn)}" soloOn="${boolAttr(eff.soloOn)}" soloTriggerMode="${clamp(Math.round(eff.soloTriggerMode ?? 0), 0, 2)}" portamentoSweep="${eff.portamentoSweep}" portamentoTime="${eff.portamentoTime}" glideNote="${eff.glideNote}" glideTime="${eff.glideTime}" bendRange="${eff.bendRange}" modWheelDepth="${eff.modWheelDepth}" modAfterTouchDepth="${eff.modAfterTouchDepth}" ampAfterTouchRange="${eff.ampAfterTouchRange}"/>`,
    `  <Bank name="${escapeXmlAttr(state.bankName)}" format="${escapeXmlAttr(state.bankFormat)}" currentPresetIndex="${safeIdx}" isInitBank="${boolAttr(initBank)}"${syxAttr}/>`,
    `  <CurrentPatch index="${safeIdx}" slot="${escapeXmlAttr(preset.slot)}" name="${escapeXmlAttr(preset.name)}" lineMode="${preset.lineMode}" octave="${preset.octave}" detuneSemitones="${preset.detuneSemitones}">`,
    `    <Vibrato wave="${vib.wave}" delay="${vib.delay}" rate="${vib.rate}" depth="${vib.depth}"/>`,
    `    <Detune sign="${det.sign}" oct="${det.oct}" note="${det.note}" fine="${det.fine}"/>`,
    serializeLineXml(0, preset.lines[0], '    '),
    serializeLineXml(1, preset.lines[1], '    '),
    '  </CurrentPatch>',
    '</CZ1State>',
    '',
  ].join('\n');
}

function getIntAttr(el: Element, name: string, fallback: number): number {
  const raw = el.getAttribute(name);
  if (raw === null) return fallback;
  const n = parseInt(raw, 10);
  return Number.isFinite(n) ? n : fallback;
}

function getFloatAttr(el: Element, name: string, fallback: number): number {
  const raw = el.getAttribute(name);
  if (raw === null) return fallback;
  const n = parseFloat(raw);
  return Number.isFinite(n) ? n : fallback;
}

function getBoolAttr(el: Element, name: string, fallback: boolean): boolean {
  const raw = el.getAttribute(name);
  if (raw === null) return fallback;
  const lower = raw.trim().toLowerCase();
  if (lower === '1' || lower === 'true' || lower === 'yes') return true;
  if (lower === '0' || lower === 'false' || lower === 'no') return false;
  return fallback;
}

function findDirectChild(parent: Element, tagName: string): Element | null {
  for (let i = 0; i < parent.children.length; i++) {
    if (parent.children[i].tagName === tagName) return parent.children[i];
  }
  return null;
}

function deserializeEnvelopeXml(envEl: Element | null, base: EnvelopeDef): EnvelopeDef {
  if (!envEl) return base;
  const next: EnvelopeDef = {
    end: clamp(getIntAttr(envEl, 'end', base.end), 0, 7),
    sustain: clamp(getIntAttr(envEl, 'sustain', base.sustain), -1, 7),
    steps: base.steps.map((s) => ({ ...s })),
  };

  for (let i = 0; i < envEl.children.length; i++) {
    const stEl = envEl.children[i];
    if (stEl.tagName !== 'Step') continue;
    const idx = getIntAttr(stEl, 'index', -1);
    if (idx >= 0 && idx < 8) {
      next.steps[idx] = {
        rate: clamp(getIntAttr(stEl, 'rate', next.steps[idx].rate), 0, 127),
        level: clamp(getIntAttr(stEl, 'level', next.steps[idx].level), 0, 127),
        sustain: getBoolAttr(stEl, 'sustain', next.steps[idx].sustain),
      };
    }
  }

  return next;
}

function deserializeLineXml(lineEl: Element | null, base: PresetLine): PresetLine {
  if (!lineEl) return base;
  return {
    rawWord: clamp(getIntAttr(lineEl, 'rawWord', base.rawWord), 0, 65535),
    wave1: clamp(getIntAttr(lineEl, 'wave1', base.wave1), 0, 7),
    wave2: clamp(getIntAttr(lineEl, 'wave2', base.wave2), 0, 7),
    window: clamp(getIntAttr(lineEl, 'window', base.window), 0, 7),
    modulation: clamp(getIntAttr(lineEl, 'modulation', base.modulation), 0, 7),
    lineLevel: clamp(getIntAttr(lineEl, 'lineLevel', base.lineLevel), 1, 15),
    dcaKeyFollow: clamp(getIntAttr(lineEl, 'dcaKeyFollow', base.dcaKeyFollow), 0, 9),
    dcwKeyFollow: clamp(getIntAttr(lineEl, 'dcwKeyFollow', base.dcwKeyFollow), 0, 9),
    dcaVelocity: clamp(getIntAttr(lineEl, 'dcaVelocity', base.dcaVelocity), 0, 15),
    dcwVelocity: clamp(getIntAttr(lineEl, 'dcwVelocity', base.dcwVelocity), 0, 15),
    dcoVelocity: clamp(getIntAttr(lineEl, 'dcoVelocity', base.dcoVelocity), 0, 15),
    dco: deserializeEnvelopeXml(findDirectChild(lineEl, 'DCO'), base.dco),
    dcw: deserializeEnvelopeXml(findDirectChild(lineEl, 'DCW'), base.dcw),
    dca: deserializeEnvelopeXml(findDirectChild(lineEl, 'DCA'), base.dca),
  };
}

/**
 * Parses a JUCE <CZ1State> (or legacy <CZ1Params>) XML document back into full
 * web synthesizer state.
 */
export function parseStateFromXml(xmlText: string, currentState: CZ1StateSnapshot): CZ1ParsedState | null {
  const parser = new DOMParser();
  const doc = parser.parseFromString(xmlText, 'application/xml');
  if (doc.getElementsByTagName('parsererror').length > 0) {
    return null;
  }

  const root = doc.documentElement;
  if (!root) return null;

  const isNewRoot = root.tagName === 'CZ1State';
  const isLegacyRoot = root.tagName === 'CZ1Params';
  if (!isNewRoot && !isLegacyRoot) {
    return null;
  }

  // 1. APVTS Parameters
  const apvtsEl = isNewRoot ? findDirectChild(root, 'CZ1Params') : root;
  const apvtsMap = new Map<string, string>();
  if (apvtsEl) {
    for (let i = 0; i < apvtsEl.children.length; i++) {
      const child = apvtsEl.children[i];
      if (child.tagName === 'PARAM') {
        const id = child.getAttribute('id');
        const val = child.getAttribute('value');
        if (id && val !== null) apvtsMap.set(id, val);
      }
    }
  }

  const readApvtsFloat = (id: string, attrFallback: string, defaultVal: number, min: number, max: number) => {
    const raw = apvtsMap.get(id);
    if (raw !== undefined) {
      const n = parseFloat(raw);
      if (Number.isFinite(n)) return clamp(n, min, max);
    }
    if (root.hasAttribute(attrFallback)) {
      return clamp(getFloatAttr(root, attrFallback, defaultVal), min, max);
    }
    return defaultVal;
  };

  const readApvtsBool = (id: string, attrFallback: string, defaultVal: boolean) => {
    const raw = apvtsMap.get(id);
    if (raw !== undefined) {
      const n = parseFloat(raw);
      if (Number.isFinite(n)) return n > 0.5;
      const lower = raw.trim().toLowerCase();
      if (lower === 'true' || lower === 'yes') return true;
      if (lower === 'false' || lower === 'no') return false;
    }
    if (root.hasAttribute(attrFallback)) {
      return getBoolAttr(root, attrFallback, defaultVal);
    }
    return defaultVal;
  };

  const volume = readApvtsFloat('volume', 'masterVolume', 0.85, 0, 1);
  const chorusEnabled = readApvtsBool('chorus', 'chorusEnabled', true);
  const chorusDepth = readApvtsFloat('chorusDepth', 'chorusDepth', 0.4, 0, 1);
  const dcw1Offset = readApvtsFloat('dcw1DepthOffset', 'dcw1DepthOffset', 0, -1, 1);
  const dcw2Offset = readApvtsFloat('dcw2DepthOffset', 'dcw2DepthOffset', 0, -1, 1);
  const unison: UnisonSettings = {
    voices: Math.round(readApvtsFloat('unisonVoices', 'unisonVoices', DEFAULT_UNISON_SETTINGS.voices, 1, 7)),
    detune: readApvtsFloat('unisonDetune', 'unisonDetune', DEFAULT_UNISON_SETTINGS.detune, 0, 1),
    mix: readApvtsFloat('unisonMix', 'unisonMix', DEFAULT_UNISON_SETTINGS.mix, 0, 1),
    spread: readApvtsFloat('unisonSpread', 'unisonSpread', DEFAULT_UNISON_SETTINGS.spread, 0, 1),
    wtSpread: readApvtsFloat('unisonWtSpread', 'unisonWtSpread', DEFAULT_UNISON_SETTINGS.wtSpread, 0, 1),
  };

  // Wavetables metadata
  const wtEl = isNewRoot ? findDirectChild(root, 'Wavetables') : null;
  const wt1SrcNum = apvtsMap.has('wt1Source')
    ? parseFloat(apvtsMap.get('wt1Source')!)
    : wtEl
      ? getIntAttr(wtEl, 'wt1Source', 0)
      : 0;
  const wt2SrcNum = apvtsMap.has('wt2Source')
    ? parseFloat(apvtsMap.get('wt2Source')!)
    : wtEl
      ? getIntAttr(wtEl, 'wt2Source', 0)
      : 0;
  const wt1Pos = apvtsMap.has('wt1Position')
    ? clamp(parseFloat(apvtsMap.get('wt1Position')!) || 0, 0, 1)
    : wtEl
      ? clamp(getFloatAttr(wtEl, 'wt1Position', 0), 0, 1)
      : 0;
  const wt2Pos = apvtsMap.has('wt2Position')
    ? clamp(parseFloat(apvtsMap.get('wt2Position')!) || 0, 0, 1)
    : wtEl
      ? clamp(getFloatAttr(wtEl, 'wt2Position', 0), 0, 1)
      : 0;

  const lineSources: [OscSourceMode, OscSourceMode] = [
    wt1SrcNum > 0.5 ? 'wavetable' : 'sine',
    wt2SrcNum > 0.5 ? 'wavetable' : 'sine',
  ];
  const wtPositions: [number, number] = [wt1Pos, wt2Pos];
  const wtFilePaths: [string, string] = [
    wtEl?.getAttribute('wt1FilePath') ?? '',
    wtEl?.getAttribute('wt2FilePath') ?? '',
  ];

  // 2. Effect Settings
  const effEl = isNewRoot ? findDirectChild(root, 'EffectSettings') : root;
  const effect: EffectSettings = {
    ...DEFAULT_EFFECT_SETTINGS,
    ...(effEl
      ? {
          modulationOn: getBoolAttr(effEl, 'modulationOn', DEFAULT_EFFECT_SETTINGS.modulationOn),
          portamentoOn: getBoolAttr(effEl, 'portamentoOn', DEFAULT_EFFECT_SETTINGS.portamentoOn),
          glideOn: getBoolAttr(effEl, 'glideOn', DEFAULT_EFFECT_SETTINGS.glideOn),
          soloOn: getBoolAttr(effEl, 'soloOn', DEFAULT_EFFECT_SETTINGS.soloOn),
          soloTriggerMode: clamp(getIntAttr(effEl, 'soloTriggerMode', DEFAULT_EFFECT_SETTINGS.soloTriggerMode), 0, 2),
          portamentoSweep: clamp(getIntAttr(effEl, 'portamentoSweep', DEFAULT_EFFECT_SETTINGS.portamentoSweep), 0, 1),
          portamentoTime: clamp(getIntAttr(effEl, 'portamentoTime', DEFAULT_EFFECT_SETTINGS.portamentoTime), 0, 99),
          glideNote: clamp(getIntAttr(effEl, 'glideNote', DEFAULT_EFFECT_SETTINGS.glideNote), -12, 12),
          glideTime: clamp(getIntAttr(effEl, 'glideTime', DEFAULT_EFFECT_SETTINGS.glideTime), 0, 99),
          bendRange: clamp(getIntAttr(effEl, 'bendRange', DEFAULT_EFFECT_SETTINGS.bendRange), 0, 12),
          modWheelDepth: clamp(getIntAttr(effEl, 'modWheelDepth', DEFAULT_EFFECT_SETTINGS.modWheelDepth), 0, 99),
          modAfterTouchDepth: clamp(
            getIntAttr(effEl, 'modAfterTouchDepth', DEFAULT_EFFECT_SETTINGS.modAfterTouchDepth),
            0,
            99
          ),
          ampAfterTouchRange: clamp(
            getIntAttr(effEl, 'ampAfterTouchRange', DEFAULT_EFFECT_SETTINGS.ampAfterTouchRange),
            0,
            15
          ),
        }
      : {}),
  };

  // 3. Bank & Selected Preset Program
  let presets = currentState.presets.map((p) => clonePreset(p));
  let vibratos = currentState.vibratos.map((v) => ({ ...v }));
  let bankName = currentState.bankName;
  let bankFormat = currentState.bankFormat;
  let currentIdx = currentState.currentIdx;

  const bankEl = isNewRoot ? findDirectChild(root, 'Bank') : null;
  if (bankEl) {
    bankName = bankEl.getAttribute('name') || 'Init Bank (64 Slots)';
    bankFormat = bankEl.getAttribute('format') || 'CZ-1 (144 bytes)';
    const savedIdx = getIntAttr(bankEl, 'currentPresetIndex', 0);

    let loadedCustom = false;
    const syxB64 = bankEl.getAttribute('syxBase64');
    if (syxB64) {
      const syxBytes = fromJuceBase64Encoding(syxB64);
      if (syxBytes && syxBytes.length >= 128) {
        const parsed = parseSyx(syxBytes, bankName);
        if (parsed.success && parsed.presets.length > 0) {
          presets = parsed.presets;
          vibratos = parsed.vibratos;
          loadedCustom = true;
        }
      }
    }

    if (!loadedCustom) {
      presets = Array.from({ length: 64 }, (_, i) => createInitPreset(i));
      vibratos = Array.from({ length: 64 }, () => createDefaultVibrato());
    }

    currentIdx = clamp(savedIdx, 0, Math.max(0, presets.length - 1));
  }

  // 4. CurrentPatch full lossless state
  const patchEl = isNewRoot ? findDirectChild(root, 'CurrentPatch') : null;
  if (patchEl) {
    const patchIdx = clamp(getIntAttr(patchEl, 'index', currentIdx), 0, Math.max(0, presets.length - 1));
    currentIdx = patchIdx;

    const basePreset = clonePreset(presets[patchIdx] ?? createInitPreset(patchIdx));
    const baseVib = { ...(vibratos[patchIdx] ?? createDefaultVibrato()) };

    if (patchEl.hasAttribute('slot')) {
      basePreset.slot = patchEl.getAttribute('slot') || formatSlot(patchIdx);
    }
    if (patchEl.hasAttribute('name')) {
      basePreset.name = (patchEl.getAttribute('name') ?? '').slice(0, 16);
    }
    basePreset.lineMode = clamp(getIntAttr(patchEl, 'lineMode', basePreset.lineMode), 0, 3);
    basePreset.octave = clamp(getIntAttr(patchEl, 'octave', basePreset.octave), -1, 1);
    basePreset.detuneSemitones = getFloatAttr(patchEl, 'detuneSemitones', basePreset.detuneSemitones);

    const vibEl = findDirectChild(patchEl, 'Vibrato');
    if (vibEl) {
      baseVib.wave = clamp(getIntAttr(vibEl, 'wave', baseVib.wave), 1, 4);
      baseVib.delay = clamp(getIntAttr(vibEl, 'delay', baseVib.delay), 0, 99);
      baseVib.rate = clamp(getIntAttr(vibEl, 'rate', baseVib.rate), 0, 99);
      baseVib.depth = clamp(getIntAttr(vibEl, 'depth', baseVib.depth), 0, 99);
    }

    const detEl = findDirectChild(patchEl, 'Detune');
    if (detEl) {
      const det: DetuneParams = {
        sign: getIntAttr(detEl, 'sign', 1) < 0 ? -1 : 1,
        oct: clamp(getIntAttr(detEl, 'oct', 0), 0, 3),
        note: clamp(getIntAttr(detEl, 'note', 0), 0, 11),
        fine: clamp(getIntAttr(detEl, 'fine', 0), 0, 60),
      };
      basePreset.detuneSemitones = semitonesFromDetune(det);
    }

    for (let i = 0; i < patchEl.children.length; i++) {
      const lineEl = patchEl.children[i];
      if (lineEl.tagName !== 'Line') continue;
      const lIdx = getIntAttr(lineEl, 'index', -1);
      if (lIdx === 0 || lIdx === 1) {
        basePreset.lines[lIdx] = deserializeLineXml(lineEl, basePreset.lines[lIdx]);
      }
    }

    presets[patchIdx] = basePreset;
    vibratos[patchIdx] = baseVib;
  }

  return {
    volume,
    chorusEnabled,
    chorusDepth,
    dcw1Offset,
    dcw2Offset,
    unison,
    lineSources,
    wtPositions,
    wtFilePaths,
    effect,
    bankName,
    bankFormat,
    currentIdx,
    presets,
    vibratos,
  };
}
