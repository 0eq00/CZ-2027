import React, { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { ChevronDown, Check } from 'lucide-react';
import {
  ActiveEnvelopeKey,
  CZ1PresetDef,
  DEFAULT_EFFECT_SETTINGS,
  DEFAULT_UNISON_SETTINGS,
  EffectSettings,
  LcdScreenMode,
  OscSourceMode,
  SOLO_TRIGGER_MODES,
  UnisonSettings,
  VibratoDef,
  chipWaveToPanelWave,
  clamp,
  cloneLine,
  clonePreset,
  detuneFromSemitones,
  getLineModeName,
  getPanelWaveName,
  semitonesFromDetune,
  updateLineRawWord,
} from './synth/types';
import { createDefaultVibrato, createInitPreset, encodeBankToSyx, parseSyx } from './synth/sysex';
import { cz1Audio } from './synth/audioController';
import { WavetableData, parseWavetableArrayBuffer } from './synth/wavetable';
import { parseStateFromXml, serializeStateToXml } from './synth/stateXml';
import { Cz1Logo } from './components/Cz1Logo';
import { InlineNumber } from './components/InlineNumber';
import { RotaryKnob } from './components/RotaryKnob';
import { VibratoWaveSelector, WaveformRow } from './components/WaveformSelector';
import { LcdDisplay } from './components/LcdDisplay';
import { EnvelopeEditor } from './components/EnvelopeEditor';
import { WaveformMonitor } from './components/WaveformMonitor';
import { PianoKeyboard } from './components/PianoKeyboard';

// Computer keyboard -> MIDI note mapping (2 octaves, C3..E5)
const KEY_TO_MIDI: Record<string, number> = {
  z: 48, s: 49, x: 50, d: 51, c: 52, v: 53, g: 54, b: 55, h: 56, n: 57, j: 58, m: 59,
  ',': 60,
  q: 60, '2': 61, w: 62, '3': 63, e: 64, r: 65, '5': 66, t: 67, '6': 68, y: 69, '7': 70, u: 71,
  i: 72, '9': 73, o: 74, '0': 75, p: 76,
};

function createInitBank(): { presets: CZ1PresetDef[]; vibratos: VibratoDef[] } {
  return {
    presets: Array.from({ length: 64 }, (_, i) => createInitPreset(i)),
    vibratos: Array.from({ length: 64 }, () => createDefaultVibrato()),
  };
}

export function App() {
  const initialBank = useMemo(() => createInitBank(), []);
  const [presets, setPresets] = useState<CZ1PresetDef[]>(initialBank.presets);
  const [vibratos, setVibratos] = useState<VibratoDef[]>(initialBank.vibratos);
  const [bankName, setBankName] = useState<string>('Init Bank (64 Slots)');
  const [bankFormat, setBankFormat] = useState<string>('CZ-1 (144 bytes)');
  const [currentIdx, setCurrentIdx] = useState<number>(0);

  const [volume, setVolume] = useState<number>(0.85);
  const [chorusEnabled, setChorusEnabled] = useState<boolean>(true);
  const [chorusDepth, setChorusDepth] = useState<number>(0.4);
  const [dcw1Offset, setDcw1Offset] = useState<number>(0.0);
  const [dcw2Offset, setDcw2Offset] = useState<number>(0.0);
  const [effect, setEffect] = useState<EffectSettings>(DEFAULT_EFFECT_SETTINGS);
  const [unison, setUnison] = useState<UnisonSettings>(DEFAULT_UNISON_SETTINGS);

  // Independent per-line Oscillator Source & Wavetable state (Line 1 = [0], Line 2 = [1])
  const [lineSources, setLineSources] = useState<[OscSourceMode, OscSourceMode]>(['sine', 'sine']);
  const [wavetables, setWavetables] = useState<[WavetableData | null, WavetableData | null]>([null, null]);
  const [wtPositions, setWtPositions] = useState<[number, number]>([0.0, 0.0]);

  const [activeEnvKey, setActiveEnvKey] = useState<ActiveEnvelopeKey>('dcw1');
  const [editingLine, setEditingLine] = useState<0 | 1>(0);
  const [lcdScreen, setLcdScreen] = useState<LcdScreenMode>('default');
  const [mwPage, setMwPage] = useState<number>(0);
  const [unisonPage, setUnisonPage] = useState<number>(0);
  const [activeVoices, setActiveVoices] = useState<number>(0);
  const [activeNotes, setActiveNotes] = useState<Set<number>>(() => new Set());
  const [flashMsg, setFlashMsg] = useState<{ line1: string; line2: string } | null>(null);
  const [isDraggingSyx, setIsDraggingSyx] = useState<boolean>(false);

  const fileInputRef = useRef<HTMLInputElement>(null);
  const xmlInputRef = useRef<HTMLInputElement>(null);
  const flashTimerRef = useRef<number | null>(null);
  const pressedKeysRef = useRef<Set<string>>(new Set());

  const currentPreset = presets[currentIdx] ?? presets[0];
  const currentVibrato = vibratos[currentIdx] ?? createDefaultVibrato();
  const currentLine = currentPreset.lines[editingLine];
  const detuneParams = useMemo(
    () => detuneFromSemitones(currentPreset.detuneSemitones),
    [currentPreset.detuneSemitones]
  );

  const triggerFlash = useCallback((line1: string, line2: string, ms = 1600) => {
    setFlashMsg({ line1, line2 });
    if (flashTimerRef.current) window.clearTimeout(flashTimerRef.current);
    flashTimerRef.current = window.setTimeout(() => setFlashMsg(null), ms);
  }, []);

  // Push initial state and changes to AudioWorklet
  useEffect(() => {
    cz1Audio.loadPatch(currentPreset, currentVibrato, false);
  }, [currentPreset, currentVibrato]);

  useEffect(() => {
    cz1Audio.setVolume(volume);
  }, [volume]);

  useEffect(() => {
    cz1Audio.setChorus(chorusEnabled, chorusDepth);
  }, [chorusEnabled, chorusDepth]);

  useEffect(() => {
    cz1Audio.setDcwOffset(dcw1Offset, dcw2Offset);
  }, [dcw1Offset, dcw2Offset]);

  useEffect(() => {
    cz1Audio.setEffect(effect);
  }, [effect]);

  useEffect(() => {
    cz1Audio.setUnison(unison);
  }, [unison]);

  // Sync per-line oscillator source, wavetable data, and frame morph position to AudioWorklet
  useEffect(() => {
    cz1Audio.setLineSource(0, lineSources[0]);
    cz1Audio.setLineSource(1, lineSources[1]);
  }, [lineSources]);

  useEffect(() => {
    cz1Audio.setWavetablePosition(0, wtPositions[0]);
    cz1Audio.setWavetablePosition(1, wtPositions[1]);
  }, [wtPositions]);

  useEffect(() => {
    cz1Audio.setWavetableData(0, wavetables[0]);
    cz1Audio.setWavetableData(1, wavetables[1]);
  }, [wavetables]);

  const handleNoteOn = useCallback((note: number, velocity = 104) => {
    cz1Audio.noteOn(note, velocity);
    setActiveNotes((prev) => {
      const next = new Set(prev);
      next.add(note);
      return next;
    });
  }, []);

  const handleNoteOff = useCallback((note: number) => {
    cz1Audio.noteOff(note);
    setActiveNotes((prev) => {
      if (!prev.has(note)) return prev;
      const next = new Set(prev);
      next.delete(note);
      return next;
    });
  }, []);

  // Bind AudioWorklet voice notifications + Web MIDI
  useEffect(() => {
    cz1Audio.setCallbacks({
      onNoteOn: (n, v) => handleNoteOn(n, v),
      onNoteOff: (n) => handleNoteOff(n),
      onPitchBend: (b) => setEffect((prev) => ({ ...prev, pitchBend: b })),
      onModWheel: (m) => setEffect((prev) => ({ ...prev, modWheel: m })),
      onAfterTouch: (a) => setEffect((prev) => ({ ...prev, afterTouch: a })),
      onVoicesChange: (count) => setActiveVoices(count),
    });
    cz1Audio.initWebMidi();
  }, [handleNoteOn, handleNoteOff]);

  // Computer keyboard playing (disabled while renaming patch)
  useEffect(() => {
    const onKeyDown = (e: KeyboardEvent) => {
      if (lcdScreen === 'name') return;
      if (e.target instanceof HTMLInputElement || e.target instanceof HTMLSelectElement) return;
      if (e.repeat || e.metaKey || e.ctrlKey || e.altKey) return;
      const key = e.key.toLowerCase();
      const midi = KEY_TO_MIDI[key];
      if (midi !== undefined && !pressedKeysRef.current.has(key)) {
        pressedKeysRef.current.add(key);
        handleNoteOn(midi, 108);
      }
    };
    const onKeyUp = (e: KeyboardEvent) => {
      const key = e.key.toLowerCase();
      const midi = KEY_TO_MIDI[key];
      if (midi !== undefined && pressedKeysRef.current.has(key)) {
        pressedKeysRef.current.delete(key);
        handleNoteOff(midi);
      }
    };
    const onBlur = () => {
      pressedKeysRef.current.clear();
      cz1Audio.allNotesOff();
      setActiveNotes(new Set());
    };
    window.addEventListener('keydown', onKeyDown);
    window.addEventListener('keyup', onKeyUp);
    window.addEventListener('blur', onBlur);
    return () => {
      window.removeEventListener('keydown', onKeyDown);
      window.removeEventListener('keyup', onKeyUp);
      window.removeEventListener('blur', onBlur);
    };
  }, [lcdScreen, handleNoteOn, handleNoteOff]);

  // Patch mutation helpers
  const updateCurrentPreset = useCallback(
    (updater: (p: CZ1PresetDef) => CZ1PresetDef) => {
      setPresets((prev) => {
        const next = [...prev];
        next[currentIdx] = updater(clonePreset(prev[currentIdx]));
        return next;
      });
    },
    [currentIdx]
  );

  const updateCurrentVibrato = useCallback(
    (patch: Partial<VibratoDef>) => {
      setVibratos((prev) => {
        const next = [...prev];
        next[currentIdx] = { ...(prev[currentIdx] ?? createDefaultVibrato()), ...patch };
        return next;
      });
    },
    [currentIdx]
  );

  const updateEffect = useCallback((patch: Partial<EffectSettings>) => {
    setEffect((prev) => {
      const next = { ...prev, ...patch };
      if (patch.portamentoOn && next.glideOn) next.glideOn = false;
      if (patch.glideOn && next.portamentoOn) next.portamentoOn = false;
      return next;
    });
  }, []);

  const updateUnison = useCallback((patch: Partial<UnisonSettings>) => {
    setUnison((prev) => ({
      voices: patch.voices !== undefined ? clamp(Math.round(patch.voices), 1, 7) : prev.voices,
      detune: patch.detune !== undefined ? clamp(patch.detune, 0, 1) : prev.detune,
      mix: patch.mix !== undefined ? clamp(patch.mix, 0, 1) : prev.mix,
      spread: patch.spread !== undefined ? clamp(patch.spread, 0, 1) : prev.spread,
      wtSpread: patch.wtSpread !== undefined ? clamp(patch.wtSpread, 0, 1) : prev.wtSpread,
    }));
  }, []);

  // Preset Selection
  const handleSelectPreset = (idx: number) => {
    const safeIdx = clamp(idx, 0, presets.length - 1);
    setCurrentIdx(safeIdx);
    setLcdScreen('default');
    cz1Audio.loadPatch(presets[safeIdx], vibratos[safeIdx] ?? createDefaultVibrato(), true);
  };

  // Line Select cycle: 1 (0) -> 2 (1) -> 1+2' (3) -> 1+1' (2) -> 1 (0)
  const handleLineSelect = () => {
    updateCurrentPreset((p) => {
      const nextMode = p.lineMode === 0 ? 1 : p.lineMode === 1 ? 3 : p.lineMode === 3 ? 2 : 0;
      p.lineMode = nextMode;
      if (nextMode === 0 || nextMode === 1) {
        const l1 = p.lines[0];
        const w1 = chipWaveToPanelWave(l1.wave1, l1.window);
        const hasW2 = ((l1.rawWord >> 9) & 1) !== 0;
        const w2 = hasW2 ? chipWaveToPanelWave(l1.wave2, l1.window) : 0;
        p.lines[0] = updateLineRawWord(l1, w1, w2, false, false);
      }
      return p;
    });
  };

  const isRingMod = ((currentPreset.lines[0].rawWord >> 5) & 1) !== 0;
  const isNoiseMod = ((currentPreset.lines[0].rawWord >> 3) & 3) === 3;
  const isDualMode = currentPreset.lineMode === 2 || currentPreset.lineMode === 3;

  const handleToggleRing = () => {
    if (!isDualMode) {
      triggerFlash('RING MODULATION', "SET 1+2' OR 1+1'");
      return;
    }
    updateCurrentPreset((p) => {
      const l1 = p.lines[0];
      const w1 = chipWaveToPanelWave(l1.wave1, l1.window);
      const hasW2 = ((l1.rawWord >> 9) & 1) !== 0;
      const w2 = hasW2 ? chipWaveToPanelWave(l1.wave2, l1.window) : 0;
      p.lines[0] = updateLineRawWord(l1, w1, w2, !isRingMod, false);
      return p;
    });
  };

  const handleToggleNoise = () => {
    if (!isDualMode) {
      triggerFlash('NOISE MODULATION', "SET 1+2' OR 1+1'");
      return;
    }
    updateCurrentPreset((p) => {
      const l1 = p.lines[0];
      const w1 = chipWaveToPanelWave(l1.wave1, l1.window);
      const hasW2 = ((l1.rawWord >> 9) & 1) !== 0;
      const w2 = hasW2 ? chipWaveToPanelWave(l1.wave2, l1.window) : 0;
      p.lines[0] = updateLineRawWord(l1, w1, w2, false, !isNoiseMod);
      return p;
    });
  };

  const handleParamCopy = () => {
    const src = editingLine;
    const dst: 0 | 1 = src === 0 ? 1 : 0;
    updateCurrentPreset((p) => {
      p.lines[dst] = cloneLine(p.lines[src]);
      return p;
    });
    triggerFlash('PARAM COPIED', `LINE ${src + 1} -> LINE ${dst + 1}`);
  };

  const handleInitPatch = () => {
    const init = createInitPreset(currentIdx);
    init.slot = currentPreset.slot;
    setPresets((prev) => {
      const next = [...prev];
      next[currentIdx] = init;
      return next;
    });
    setVibratos((prev) => {
      const next = [...prev];
      next[currentIdx] = createDefaultVibrato();
      return next;
    });
    setDcw1Offset(0);
    setDcw2Offset(0);
    triggerFlash('INITIALIZE', 'TONE COMPLETED!');
  };

  const handleInitBank = () => {
    const { presets: nextPresets, vibratos: nextVibs } = createInitBank();
    setPresets(nextPresets);
    setVibratos(nextVibs);
    setBankName('Init Bank (64 Slots)');
    setBankFormat('CZ-1 (144 bytes)');
    setCurrentIdx(0);
    setLcdScreen('default');
    cz1Audio.loadPatch(nextPresets[0], nextVibs[0], true);
    triggerFlash('INIT BANK', '64 INIT TONES');
  };

  // Load .SYX / .BIN
  const loadSyxBytes = useCallback(
    (bytes: Uint8Array, fileName: string) => {
      const res = parseSyx(bytes, fileName);
      if (!res.success || res.presets.length === 0) {
        triggerFlash('SYSEX ERROR', 'INVALID CZ FILE', 2200);
        return;
      }
      setPresets(res.presets);
      setVibratos(res.vibratos);
      setBankName(fileName);
      setBankFormat(res.format);
      setCurrentIdx(0);
      setLcdScreen('default');
      cz1Audio.loadPatch(res.presets[0], res.vibratos[0] ?? createDefaultVibrato(), true);
      triggerFlash('SYSEX LOADED', `${res.presets.length} TONES READY`, 2000);
    },
    [triggerFlash]
  );

  const handleFileChange = (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (!file) return;
    file.arrayBuffer().then((buf) => loadSyxBytes(new Uint8Array(buf), file.name));
    e.target.value = '';
  };

  // Load / Save .XML Preset (100% compatible with JUCE plugin getStateInformation / setStateInformation)
  const handleLoadXmlFile = useCallback(
    (file: File) => {
      file
        .text()
        .then((xmlText) => {
          const parsed = parseStateFromXml(xmlText, {
            volume,
            chorusEnabled,
            chorusDepth,
            dcw1Offset,
            dcw2Offset,
            unison,
            lineSources,
            wtPositions,
            wtFilePaths: [wavetables[0]?.name ?? '', wavetables[1]?.name ?? ''],
            effect,
            bankName,
            bankFormat,
            currentIdx,
            presets,
            vibratos,
          });

          if (!parsed) {
            triggerFlash('LOAD ERROR', 'INVALID XML FILE', 2200);
            return;
          }

          setVolume(parsed.volume);
          setChorusEnabled(parsed.chorusEnabled);
          setChorusDepth(parsed.chorusDepth);
          setDcw1Offset(parsed.dcw1Offset);
          setDcw2Offset(parsed.dcw2Offset);
          setUnison(parsed.unison);
          setEffect(parsed.effect);
          setPresets(parsed.presets);
          setVibratos(parsed.vibratos);
          setBankName(parsed.bankName);
          setBankFormat(parsed.bankFormat);
          setCurrentIdx(parsed.currentIdx);
          setLineSources(parsed.lineSources);
          setWtPositions(parsed.wtPositions);
          setLcdScreen('default');

          const activeP = parsed.presets[parsed.currentIdx] ?? parsed.presets[0];
          const activeV = parsed.vibratos[parsed.currentIdx] ?? createDefaultVibrato();
          cz1Audio.loadPatch(activeP, activeV, true);

          const shortName = file.name.replace(/\.xml$/i, '').toUpperCase().slice(0, 16);
          triggerFlash('PRESET LOADED', shortName || 'XML PRESET', 2000);
        })
        .catch(() => {
          triggerFlash('LOAD ERROR', 'INVALID XML FILE', 2200);
        });
    },
    [
      volume,
      chorusEnabled,
      chorusDepth,
      dcw1Offset,
      dcw2Offset,
      unison,
      lineSources,
      wtPositions,
      wavetables,
      effect,
      bankName,
      bankFormat,
      currentIdx,
      presets,
      vibratos,
      triggerFlash,
    ]
  );

  const handleXmlFileChange = (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (!file) return;
    handleLoadXmlFile(file);
    e.target.value = '';
  };

  const handleSaveXml = () => {
    const xmlStr = serializeStateToXml({
      volume,
      chorusEnabled,
      chorusDepth,
      dcw1Offset,
      dcw2Offset,
      unison,
      lineSources,
      wtPositions,
      wtFilePaths: [wavetables[0]?.name ?? '', wavetables[1]?.name ?? ''],
      effect,
      bankName,
      bankFormat,
      currentIdx,
      presets,
      vibratos,
    });

    const legalBase = currentPreset.name
      .trim()
      .replace(/[\\/:*?"<>|]/g, '_')
      .replace(/^\.+/, '')
      .trim();
    const baseName = legalBase || 'CZ-2027_Preset';
    const fileName = `${baseName}.xml`;

    const blob = new Blob([xmlStr], { type: 'application/xml;charset=utf-8' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = fileName;
    document.body.appendChild(a);
    a.click();
    a.remove();
    URL.revokeObjectURL(url);
    triggerFlash('PRESET SAVED!', baseName.toUpperCase().slice(0, 16), 2000);
  };

  // Per-line Wavetable handlers (Line 1 and Line 2 are completely independent)
  const handleChangeLineSource = useCallback((lineIdx: 0 | 1, source: OscSourceMode) => {
    setLineSources((prev) => (lineIdx === 0 ? [source, prev[1]] : [prev[0], source]));
  }, []);

  const handleChangeWtPosition = useCallback((lineIdx: 0 | 1, position: number) => {
    const clamped = clamp(position, 0, 1);
    setWtPositions((prev) => (lineIdx === 0 ? [clamped, prev[1]] : [prev[0], clamped]));
  }, []);

  const handleLoadWavFile = useCallback(
    (lineIdx: 0 | 1, file: File) => {
      file
        .arrayBuffer()
        .then((buf) => {
          const wt = parseWavetableArrayBuffer(buf, file.name);
          setWavetables((prev) => (lineIdx === 0 ? [wt, prev[1]] : [prev[0], wt]));
          setLineSources((prev) => (lineIdx === 0 ? ['wavetable', prev[1]] : [prev[0], 'wavetable']));
          const shortName = file.name.replace(/\.wav$/i, '').toUpperCase().slice(0, 10);
          triggerFlash(`L${lineIdx + 1} WT LOADED`, `${shortName} ${wt.numFrames}F`, 2000);
        })
        .catch(() => {
          triggerFlash('WAV LOAD ERROR', 'INVALID WAV FILE', 2200);
        });
    },
    [triggerFlash]
  );

  const handleSelectEditingLine = useCallback((lIdx: 0 | 1) => {
    setEditingLine(lIdx);
    setActiveEnvKey((prev) => {
      const base = prev.slice(0, 3);
      return `${base}${lIdx + 1}` as ActiveEnvelopeKey;
    });
  }, []);

  const handleSaveSyx = () => {
    const bytes = encodeBankToSyx(presets, vibratos);
    const blob = new Blob([bytes.buffer as ArrayBuffer], { type: 'application/octet-stream' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = 'CZ1_Bank.syx';
    document.body.appendChild(a);
    a.click();
    a.remove();
    URL.revokeObjectURL(url);
    triggerFlash('BANK SAVED!', 'CZ1_BANK.SYX');
  };

  // Active envelope getter & setter
  const activeEnvelope = useMemo(() => {
    const lineIdx = activeEnvKey.endsWith('2') ? 1 : 0;
    const line = currentPreset.lines[lineIdx];
    if (activeEnvKey.startsWith('dco')) return line.dco;
    if (activeEnvKey.startsWith('dcw')) return line.dcw;
    return line.dca;
  }, [currentPreset, activeEnvKey]);

  const handleChangeActiveEnvelope = useCallback(
    (nextEnv: typeof activeEnvelope) => {
      const lineIdx = activeEnvKey.endsWith('2') ? 1 : 0;
      const kind = activeEnvKey.startsWith('dco')
        ? 'dco'
        : activeEnvKey.startsWith('dcw')
          ? 'dcw'
          : 'dca';
      updateCurrentPreset((p) => {
        p.lines[lineIdx][kind] = nextEnv;
        return p;
      });
    },
    [activeEnvKey, updateCurrentPreset]
  );

  // Waveform selection for active editing line (authentic 8 Casio CZ waveforms + hardware reso constraint)
  const w1Panel = chipWaveToPanelWave(currentLine.wave1, currentLine.window);
  const hasW2 = ((currentLine.rawWord >> 9) & 1) !== 0;
  const w2Panel = hasW2 ? chipWaveToPanelWave(currentLine.wave2, currentLine.window) : 0;

  const handleSelectWave1 = (panelWave: number) => {
    updateCurrentPreset((p) => {
      const l = p.lines[editingLine];
      const ring = editingLine === 0 ? isRingMod : false;
      const noise = editingLine === 0 ? isNoiseMod : false;
      const nextW2 = panelWave >= 6 && w2Panel >= 6 ? 0 : w2Panel;
      p.lines[editingLine] = updateLineRawWord(l, panelWave, nextW2, ring, noise);
      return p;
    });
  };

  const handleSelectWave2 = (panelWave: number) => {
    updateCurrentPreset((p) => {
      const l = p.lines[editingLine];
      const ring = editingLine === 0 ? isRingMod : false;
      const noise = editingLine === 0 ? isNoiseMod : false;
      const safeW2 = w1Panel >= 6 && panelWave >= 6 ? 0 : panelWave;
      p.lines[editingLine] = updateLineRawWord(l, w1Panel, safeW2, ring, noise);
      return p;
    });
  };

  // Line sounding status helper for clear visual feedback when editing Line 1 vs Line 2
  const isEditingLineSounding =
    editingLine === 0
      ? currentPreset.lineMode !== 1
      : currentPreset.lineMode === 1 || currentPreset.lineMode === 3;

  const lineStatusNote =
    editingLine === 1 && currentPreset.lineMode === 0
      ? 'MUTED IN LINE 1 MODE'
      : editingLine === 1 && currentPreset.lineMode === 2
        ? "MIRRORS LINE 1 IN 1+1'"
        : editingLine === 0 && currentPreset.lineMode === 1
          ? 'MUTED IN LINE 2 MODE'
          : null;

  const bendSt = effect.pitchBend * effect.bendRange;
  const modWheelDisplay = String(Math.round(effect.modWheel * 99)).padStart(2, '0');
  const detuneSignChar = detuneParams.sign < 0 ? '-' : '+';

  return (
    <div
      className="min-h-screen w-full bg-[#070a10] text-slate-100 flex items-center justify-center p-2 sm:p-3"
      onDragOver={(e) => {
        e.preventDefault();
        setIsDraggingSyx(true);
      }}
      onDragLeave={(e) => {
        if (e.currentTarget === e.target) setIsDraggingSyx(false);
      }}
      onDrop={(e) => {
        e.preventDefault();
        setIsDraggingSyx(false);
        const file = e.dataTransfer.files?.[0];
        if (!file) return;
        if (/\.(syx|bin)$/i.test(file.name)) {
          file.arrayBuffer().then((buf) => loadSyxBytes(new Uint8Array(buf), file.name));
        } else if (/\.xml$/i.test(file.name)) {
          handleLoadXmlFile(file);
        } else if (/\.wav$/i.test(file.name)) {
          handleLoadWavFile(editingLine, file);
        }
      }}
    >
      {/* Hidden SysEx File Input */}
      <input
        ref={fileInputRef}
        type="file"
        accept=".syx,.bin,.SYX,.BIN"
        onChange={handleFileChange}
        className="hidden"
      />

      {/* Hidden XML Preset File Input */}
      <input
        ref={xmlInputRef}
        type="file"
        accept=".xml,.XML,application/xml,text/xml"
        onChange={handleXmlFileChange}
        className="hidden"
      />

      {/* Main Hardware Synth Chassis */}
      <div className="relative w-full max-w-[1420px] rounded-xl border border-[#232c3d] bg-[#0e121a] shadow-[0_24px_70px_rgba(0,0,0,0.85)] overflow-hidden">
        {/* Signature CZ-1 Top Hairline Accent */}
        <div className="h-[3px] w-full bg-gradient-to-r from-[#dc2626] via-[#0284c7] to-[#22d3ee]" />

        {/* TOP HEADER BAR */}
        <header className="flex flex-wrap items-center justify-between gap-3 border-b border-[#1e2635] bg-[#0b0f16] px-4 py-3">
          {/* Left: Outlined Geometric CZ-2027 Logo */}
          <div className="flex items-center gap-3 shrink-0">
            <Cz1Logo className="h-7 w-auto" />
          </div>

          {/* Center: Preset Selector + SysEx & XML Preset Controls */}
          <div className="flex flex-wrap items-end gap-1.5">
            <div className="flex flex-col gap-1 mr-1">
              <span className="font-display text-[10px] font-bold tracking-[0.1em] text-cyan-400 uppercase whitespace-nowrap">
                PRESET ({presets.length} TONES · {bankFormat})
              </span>
              <div className="relative">
                <select
                  aria-label="Select Preset Tone"
                  value={currentIdx}
                  onChange={(e) => handleSelectPreset(Number(e.target.value))}
                  className="h-8 w-[240px] sm:w-[276px] appearance-none rounded border border-cyan-500/70 bg-[#0c1119] pl-3 pr-8 font-lcd text-[13px] font-semibold tracking-wider text-slate-100 focus:outline-none focus:ring-1 focus:ring-cyan-400 cursor-pointer"
                >
                  {presets.map((p, idx) => (
                    <option key={idx} value={idx} className="bg-[#0e131d] text-slate-100">
                      {p.slot}  {p.name}
                    </option>
                  ))}
                </select>
                <ChevronDown className="pointer-events-none absolute right-2.5 top-1/2 h-4 w-4 -translate-y-1/2 text-cyan-400" />
              </div>
            </div>

            <button
              type="button"
              onClick={() => fileInputRef.current?.click()}
              className="h-8 rounded border border-cyan-500/60 bg-[#0d2d37] px-2.5 text-[11px] font-bold tracking-wider text-cyan-200 hover:bg-[#12414f] transition-colors whitespace-nowrap shrink-0 cursor-pointer"
            >
              Load .SYX
            </button>

            <button
              type="button"
              onClick={handleSaveSyx}
              className="h-8 rounded border border-emerald-500/60 bg-[#0c3329] px-2.5 text-[11px] font-bold tracking-wider text-emerald-200 hover:bg-[#114a3b] transition-colors whitespace-nowrap shrink-0 cursor-pointer"
            >
              Save .SYX
            </button>

            <button
              type="button"
              onClick={() => xmlInputRef.current?.click()}
              title="Load Preset (.xml)"
              className="h-8 ml-0.5 rounded border border-sky-400/50 bg-[#15253d] px-3 text-[11px] font-bold tracking-wider text-sky-200 hover:bg-[#1c3354] transition-colors whitespace-nowrap shrink-0 cursor-pointer"
            >
              Load
            </button>

            <button
              type="button"
              onClick={handleSaveXml}
              title="Save Preset (.xml)"
              className="h-8 rounded border border-amber-400/50 bg-[#2b210f] px-3 text-[11px] font-bold tracking-wider text-amber-200 hover:bg-[#3d2f16] transition-colors whitespace-nowrap shrink-0 cursor-pointer"
            >
              Save
            </button>

            <button
              type="button"
              onClick={handleInitBank}
              className="h-8 ml-0.5 rounded border border-[#323d52] bg-[#1a202c] px-2.5 text-[11px] font-bold tracking-wider text-slate-200 hover:bg-[#242c3d] transition-colors whitespace-nowrap shrink-0 cursor-pointer"
            >
              Init Bank
            </button>
          </div>

          {/* Right: Master Volume */}
          <div className="flex flex-col gap-1 min-w-[168px]">
            <span className="font-display text-[10px] font-bold tracking-[0.12em] text-slate-300 uppercase">
              VOLUME
            </span>
            <div className="flex items-center gap-2">
              <input
                type="range"
                aria-label="Master Volume"
                min={0}
                max={1}
                step={0.01}
                value={volume}
                onChange={(e) => setVolume(Number(e.target.value))}
                onDoubleClick={() => setVolume(0.85)}
                className="cz-slider flex-1 min-w-[100px]"
                style={{ '--thumb-color': '#22d3ee', '--thumb-glow': 'rgba(34,211,238,0.6)' } as React.CSSProperties}
              />
              <InlineNumber
                value={volume}
                min={0}
                max={1}
                step={0.01}
                mode="decimal"
                displayText={volume.toFixed(2)}
                ariaLabel="Master Volume"
                onChange={setVolume}
                className="flex h-7 w-12 items-center justify-center rounded border border-[#2a3447] bg-[#0b1018] font-lcd text-[12px] font-bold text-cyan-200 hover:border-cyan-500/60"
                inputClassName="h-7 w-12 text-[12px] font-bold"
              />
            </div>
          </div>
        </header>

        {/* MAIN 3-COLUMN CONSOLE BODY */}
        <main className="grid grid-cols-1 lg:grid-cols-[198px_minmax(340px,405px)_1fr] gap-3 p-3">
          {/* COLUMN 1: EFFECT PANEL (Authentic CZ-1 Effect & Performance Section) */}
          <section className="flex flex-col gap-2.5 rounded-lg border border-[#232c3d] bg-[#131822] p-2.5">
            <div className="w-fit rounded-xs bg-black px-3 py-0.5 font-display text-[10.5px] font-bold tracking-[0.16em] text-white uppercase">
              EFFECT
            </div>

            {/* 2x2 Effect Parameter Matrix */}
            <div className="grid grid-cols-2 gap-2 rounded-md border border-[#222b3a] bg-[#0d1118] p-2">
              {(
                [
                  { id: 'effect_portamento', label: 'PORTA-\nMENTO', active: lcdScreen === 'effect_portamento' },
                  { id: 'effect_glide', label: 'GLIDE', active: lcdScreen === 'effect_glide' },
                  { id: 'effect_bend', label: 'BEND\nRANGE', active: lcdScreen === 'effect_bend' },
                  { id: 'effect_mwat', label: 'M.WHEEL\n/A.TOUCH', active: lcdScreen === 'effect_mwat' },
                ] as const
              ).map((item) => (
                <div key={item.id} className="flex flex-col items-center gap-1">
                  <div
                    className={`h-[4px] w-7 rounded-xs transition-all ${
                      item.active
                        ? 'bg-red-500 shadow-[0_0_8px_rgba(239,68,68,0.85)]'
                        : 'bg-[#2c191d] border border-[#43262b]'
                    }`}
                  />
                  <button
                    type="button"
                    onClick={() =>
                      setLcdScreen((cur) => (cur === item.id ? 'default' : item.id))
                    }
                    className={`flex h-12 w-full items-center justify-center rounded border px-1 text-center font-display text-[9.5px] font-bold leading-tight tracking-wider whitespace-pre-line transition-colors cursor-pointer ${
                      item.active
                        ? 'border-cyan-400/70 bg-[#1e293b] text-white'
                        : 'border-[#2c3648] bg-[#171d29] text-slate-200 hover:border-slate-500 hover:bg-[#1e2636]'
                    }`}
                  >
                    {item.label}
                  </button>
                </div>
              ))}

              {/* Full-width Super SAW UNISON Button + Status LED */}
              <div className="col-span-2 flex flex-col items-center gap-1 pt-0.5">
                <div
                  className={`h-[4px] w-10 rounded-xs transition-all ${
                    lcdScreen === 'effect_unison'
                      ? 'bg-red-500 shadow-[0_0_8px_rgba(239,68,68,0.85)]'
                      : unison.voices > 1
                        ? 'bg-cyan-400 shadow-[0_0_8px_rgba(34,211,238,0.85)]'
                        : 'bg-[#2c191d] border border-[#43262b]'
                  }`}
                />
                <button
                  type="button"
                  onClick={() => {
                    if (lcdScreen === 'effect_unison') {
                      setUnisonPage((p) => (p + 1) % 5);
                    } else {
                      setUnisonPage(0);
                      setLcdScreen('effect_unison');
                    }
                  }}
                  className={`flex h-9 w-full items-center justify-center gap-1.5 rounded border px-2 text-center font-display text-[10px] font-bold tracking-[0.16em] transition-colors cursor-pointer ${
                    lcdScreen === 'effect_unison'
                      ? 'border-cyan-400/70 bg-[#1e293b] text-white'
                      : unison.voices > 1
                        ? 'border-cyan-500/45 bg-[#12222d] text-cyan-200 hover:border-cyan-400'
                        : 'border-[#2c3648] bg-[#171d29] text-slate-200 hover:border-slate-500 hover:bg-[#1e2636]'
                  }`}
                >
                  <span>UNISON</span>
                  {unison.voices > 1 && (
                    <span className="font-lcd text-[9.5px] font-bold text-cyan-300">
                      x{unison.voices}
                    </span>
                  )}
                </button>
              </div>
            </div>

            {/* Vertical Performance Toggles + Analog BBD Chorus Depth */}
            <div className="flex flex-1 flex-col justify-between gap-2 rounded-md border border-[#222b3a] bg-[#0d1118] p-2.5">
              <div className="flex flex-col gap-2.5">
                {/* SOLO Toggle + LCD Trigger Mode Shortcut */}
                <div className="flex items-center justify-between gap-1.5">
                  <button
                    type="button"
                    role="checkbox"
                    aria-checked={effect.soloOn}
                    onClick={() => {
                      const nextSolo = !effect.soloOn;
                      updateEffect({ soloOn: nextSolo });
                      if (nextSolo) {
                        setLcdScreen('effect_solo');
                      } else if (lcdScreen === 'effect_solo') {
                        setLcdScreen('default');
                      }
                    }}
                    className="flex items-center gap-2.5 text-left group cursor-pointer focus:outline-none"
                  >
                    <span
                      className={`flex h-4 w-4 shrink-0 items-center justify-center rounded-[3px] border transition-colors ${
                        effect.soloOn
                          ? 'border-cyan-400 bg-cyan-500/20 text-cyan-300 shadow-[0_0_6px_rgba(34,211,238,0.35)]'
                          : 'border-[#334155] bg-[#111722] text-transparent group-hover:border-slate-400'
                      }`}
                    >
                      <Check className="h-3 w-3 stroke-[3]" />
                    </span>
                    <span className="font-display text-[11px] font-semibold tracking-wider text-slate-200 group-hover:text-white whitespace-nowrap">
                      SOLO
                    </span>
                  </button>
                  {effect.soloOn && (() => {
                    const curMode = SOLO_TRIGGER_MODES[clamp(Math.round(effect.soloTriggerMode ?? 0), 0, 2)];
                    const isEditing = lcdScreen === 'effect_solo';
                    return (
                      <button
                        type="button"
                        title={`SOLO Trigger Mode: ${curMode.label} (${curMode.description})`}
                        onClick={() =>
                          setLcdScreen((cur) => (cur === 'effect_solo' ? 'default' : 'effect_solo'))
                        }
                        className={`rounded border px-1.5 py-0.5 font-lcd text-[9.5px] font-bold tracking-wider transition-colors cursor-pointer ${
                          isEditing
                            ? 'border-cyan-300 bg-cyan-500/25 text-cyan-100 shadow-[0_0_6px_rgba(34,211,238,0.4)]'
                            : 'border-cyan-500/45 bg-[#10202a] text-cyan-300 hover:border-cyan-400 hover:text-cyan-100'
                        }`}
                      >
                        {curMode.shortLabel}
                      </button>
                    );
                  })()}
                </div>

                {(
                  [
                    {
                      label: 'MODULATION',
                      checked: effect.modulationOn,
                      onToggle: () => updateEffect({ modulationOn: !effect.modulationOn }),
                    },
                    {
                      label: 'PORTAMENTO',
                      checked: effect.portamentoOn,
                      onToggle: () => updateEffect({ portamentoOn: !effect.portamentoOn }),
                    },
                    {
                      label: 'GLIDE',
                      checked: effect.glideOn,
                      onToggle: () => updateEffect({ glideOn: !effect.glideOn }),
                    },
                    {
                      label: 'STEREO CHORUS',
                      checked: chorusEnabled,
                      onToggle: () => setChorusEnabled((v) => !v),
                    },
                  ] as const
                ).map((item) => (
                  <button
                    key={item.label}
                    type="button"
                    role="checkbox"
                    aria-checked={item.checked}
                    onClick={item.onToggle}
                    className="flex items-center gap-2.5 text-left group cursor-pointer focus:outline-none"
                  >
                    <span
                      className={`flex h-4 w-4 shrink-0 items-center justify-center rounded-[3px] border transition-colors ${
                        item.checked
                          ? 'border-cyan-400 bg-cyan-500/20 text-cyan-300 shadow-[0_0_6px_rgba(34,211,238,0.35)]'
                          : 'border-[#334155] bg-[#111722] text-transparent group-hover:border-slate-400'
                      }`}
                    >
                      <Check className="h-3 w-3 stroke-[3]" />
                    </span>
                    <span className="font-display text-[11px] font-semibold tracking-wider text-slate-200 group-hover:text-white whitespace-nowrap">
                      {item.label}
                    </span>
                  </button>
                ))}
              </div>

              {/* Chorus Depth Slider */}
              <div className="mt-2 border-t border-[#1c2433] pt-2.5">
                <span className="block font-display text-[9.5px] font-bold tracking-[0.12em] text-slate-400 uppercase mb-1.5">
                  CHORUS DEPTH
                </span>
                <div className="flex items-center gap-2">
                  <input
                    type="range"
                    aria-label="Chorus Depth"
                    min={0}
                    max={1}
                    step={0.01}
                    value={chorusDepth}
                    onChange={(e) => setChorusDepth(Number(e.target.value))}
                    onDoubleClick={() => setChorusDepth(0.4)}
                    className="cz-slider flex-1 min-w-0"
                  />
                  <InlineNumber
                    value={chorusDepth}
                    min={0}
                    max={1}
                    step={0.01}
                    mode="decimal"
                    displayText={chorusDepth.toFixed(2)}
                    ariaLabel="Chorus Depth"
                    onChange={setChorusDepth}
                    className="flex h-6 w-10 shrink-0 items-center justify-center rounded border border-[#2a3447] bg-[#0a0f16] font-lcd text-[11px] font-bold text-cyan-200 hover:border-cyan-500/60"
                    inputClassName="h-6 w-10 text-[11px] font-bold"
                  />
                </div>
              </div>
            </div>
          </section>

          {/* COLUMN 2: LCD + 8-STEP ENVELOPE EDITOR + PHASE DISTORTION WAVEFORM MONITOR */}
          <section className="flex flex-col gap-2.5 rounded-lg border border-[#232c3d] bg-[#131822] p-2.5">
            <LcdDisplay
              preset={currentPreset}
              vibrato={currentVibrato}
              effect={effect}
              unison={unison}
              activeVoices={activeVoices}
              screen={lcdScreen}
              mwPage={mwPage}
              unisonPage={unisonPage}
              flashMessage={flashMsg}
              onChangeName={(name) => updateCurrentPreset((p) => ({ ...p, name }))}
              onChangeEffect={updateEffect}
              onChangeUnison={updateUnison}
              onChangeVibrato={updateCurrentVibrato}
              onChangeMwPage={setMwPage}
              onChangeUnisonPage={setUnisonPage}
              onCloseScreen={() => setLcdScreen('default')}
            />

            <EnvelopeEditor
              activeEnvKey={activeEnvKey}
              envelope={activeEnvelope}
              onSelectEnvKey={(k) => {
                setActiveEnvKey(k);
                setEditingLine(k.endsWith('2') ? 1 : 0);
              }}
              onChangeEnvelope={handleChangeActiveEnvelope}
            />

            <WaveformMonitor
              activeLine={currentLine}
              editingLine={editingLine}
              lineMode={currentPreset.lineMode}
              dcwDepthOffset={
                editingLine === 0
                  ? dcw1Offset
                  : currentPreset.lineMode === 2
                    ? dcw1Offset
                    : dcw2Offset
              }
              lineSources={lineSources}
              wavetables={wavetables}
              wtPositions={wtPositions}
              onSelectEditingLine={handleSelectEditingLine}
              onChangeLineSource={handleChangeLineSource}
              onChangeWtPosition={handleChangeWtPosition}
              onLoadWavFile={handleLoadWavFile}
            />
          </section>

          {/* COLUMN 3: AUTHENTIC CASIO CZ-1 PARAMETER MATRIX */}
          <section className="flex flex-col gap-2.5 rounded-lg border border-[#232c3d] bg-[#131822] p-2.5">
            {/* Parameter Header Row */}
            <div className="flex flex-wrap items-center justify-between gap-2">
              <div className="flex items-center gap-2">
                <div className="rounded-xs bg-black px-3 py-0.5 font-display text-[10.5px] font-bold tracking-[0.16em] text-white uppercase">
                  PARAMETER
                </div>
                {/* Edit Focus Switcher: LINE 1 vs LINE 2 */}
                <div className="flex items-center rounded border border-[#263042] bg-[#0c1119] p-0.5">
                  {([0, 1] as const).map((lIdx) => (
                    <button
                      key={lIdx}
                      type="button"
                      onClick={() => {
                        setEditingLine(lIdx);
                        setActiveEnvKey((prev) => {
                          const base = prev.slice(0, 3);
                          return `${base}${lIdx + 1}` as ActiveEnvelopeKey;
                        });
                      }}
                      className={`rounded-xs px-2.5 py-0.5 font-display text-[9.5px] font-bold tracking-wider transition-colors cursor-pointer whitespace-nowrap ${
                        editingLine === lIdx
                          ? 'bg-cyan-500/25 text-cyan-200 border border-cyan-400/50'
                          : 'text-slate-400 hover:text-slate-200 border border-transparent'
                      }`}
                    >
                      LINE {lIdx + 1}
                    </button>
                  ))}
                </div>
                {lineStatusNote && (
                  <span className="font-lcd text-[9.5px] text-amber-300/80 whitespace-nowrap">
                    ({lineStatusNote})
                  </span>
                )}
              </div>
              <span className="font-lcd text-[11px] font-medium text-slate-400 whitespace-nowrap">
                {getLineModeName(currentPreset.lineMode)}
              </span>
            </div>

            {/* Top Tone-Structure Hardware Switch Bar */}
            <div className="flex flex-wrap items-end justify-between gap-2 rounded-md border border-[#222b3a] bg-[#0e131c] px-2.5 py-2">
              <div className="flex flex-wrap items-end gap-2">
                {/* NAME */}
                <div className="flex flex-col items-center gap-1">
                  <div
                    className={`h-[4px] w-6 rounded-xs ${
                      lcdScreen === 'name'
                        ? 'bg-red-500 shadow-[0_0_8px_rgba(239,68,68,0.85)]'
                        : 'bg-[#2c191d] border border-[#43262b]'
                    }`}
                  />
                  <button
                    type="button"
                    onClick={() => setLcdScreen((s) => (s === 'name' ? 'default' : 'name'))}
                    className="h-9 w-13 rounded border border-[#2f3a4e] bg-[#181f2c] font-display text-[9.5px] font-bold tracking-wider text-slate-200 hover:border-cyan-400/60 hover:text-white cursor-pointer"
                  >
                    NAME
                  </button>
                </div>

                {/* LINE SELECT + 4 Mode LEDs */}
                <div className="flex flex-col items-center gap-1">
                  <div className="flex items-center gap-1.5">
                    {[
                      { mode: 0, lbl: '1' },
                      { mode: 1, lbl: '2' },
                      { mode: 3, lbl: "1+2'" },
                      { mode: 2, lbl: "1+1'" },
                    ].map((m) => (
                      <div key={m.lbl} className="flex flex-col items-center">
                        <div
                          className={`h-[4px] w-4 rounded-xs ${
                            currentPreset.lineMode === m.mode
                              ? 'bg-red-500 shadow-[0_0_8px_rgba(239,68,68,0.9)]'
                              : 'bg-[#2c191d] border border-[#43262b]'
                          }`}
                        />
                        <span className="mt-0.5 font-lcd text-[8px] font-bold text-slate-400">
                          {m.lbl}
                        </span>
                      </div>
                    ))}
                  </div>
                  <button
                    type="button"
                    onClick={handleLineSelect}
                    className="h-8 w-[88px] rounded border border-[#2f3a4e] bg-[#181f2c] font-display text-[9.5px] font-bold leading-tight tracking-wider text-slate-200 hover:border-cyan-400/60 hover:text-white cursor-pointer"
                  >
                    LINE SELECT
                  </button>
                </div>

                {/* MODULATION Box (RING + NOISE) */}
                <div className="flex flex-col items-center rounded border border-[#2b3547] bg-[#101621] px-2 pt-0.5 pb-1.5">
                  <span className="font-display text-[8px] font-bold tracking-[0.16em] text-slate-400 uppercase mb-1">
                    MODULATION
                  </span>
                  <div className="flex items-center gap-1.5">
                    <div className="flex flex-col items-center gap-1">
                      <div
                        className={`h-[4px] w-6 rounded-xs ${
                          isRingMod
                            ? 'bg-red-500 shadow-[0_0_8px_rgba(239,68,68,0.9)]'
                            : 'bg-[#2c191d] border border-[#43262b]'
                        }`}
                      />
                      <button
                        type="button"
                        onClick={handleToggleRing}
                        className="h-7 w-12 rounded border border-[#2f3a4e] bg-[#181f2c] font-display text-[9.5px] font-bold tracking-wider text-slate-200 hover:border-cyan-400/60 hover:text-white cursor-pointer"
                      >
                        RING
                      </button>
                    </div>
                    <div className="flex flex-col items-center gap-1">
                      <div
                        className={`h-[4px] w-6 rounded-xs ${
                          isNoiseMod
                            ? 'bg-red-500 shadow-[0_0_8px_rgba(239,68,68,0.9)]'
                            : 'bg-[#2c191d] border border-[#43262b]'
                        }`}
                      />
                      <button
                        type="button"
                        onClick={handleToggleNoise}
                        className="h-7 w-12 rounded border border-[#2f3a4e] bg-[#181f2c] font-display text-[9.5px] font-bold tracking-wider text-slate-200 hover:border-cyan-400/60 hover:text-white cursor-pointer"
                      >
                        NOISE
                      </button>
                    </div>
                  </div>
                </div>

                {/* OCTAVE (Authentic Tone-Wide -1 / 0 / +1 Selector) */}
                <div className="flex flex-col items-center rounded border border-[#2b3547] bg-[#101621] px-2 pt-0.5 pb-1.5">
                  <span className="font-display text-[8px] font-bold tracking-[0.16em] text-slate-400 uppercase mb-1">
                    OCTAVE
                  </span>
                  <div className="flex items-center gap-1">
                    {([-1, 0, 1] as const).map((oct) => {
                      const active = currentPreset.octave === oct;
                      return (
                        <div key={oct} className="flex flex-col items-center gap-1">
                          <div
                            className={`h-[4px] w-5 rounded-xs ${
                              active
                                ? 'bg-red-500 shadow-[0_0_8px_rgba(239,68,68,0.9)]'
                                : 'bg-[#2c191d] border border-[#43262b]'
                            }`}
                          />
                          <button
                            type="button"
                            onClick={() => updateCurrentPreset((p) => ({ ...p, octave: oct }))}
                            className={`h-7 w-8 rounded border font-lcd text-[10px] font-bold transition-colors cursor-pointer ${
                              active
                                ? 'border-cyan-400/70 bg-cyan-950/50 text-cyan-200'
                                : 'border-[#2f3a4e] bg-[#181f2c] text-slate-300 hover:border-slate-500'
                            }`}
                          >
                            {oct > 0 ? '+1' : String(oct)}
                          </button>
                        </div>
                      );
                    })}
                  </div>
                </div>
              </div>

              {/* Utility Buttons: PARAM COPY + INIT */}
              <div className="flex items-end gap-1.5">
                <div className="flex flex-col items-center gap-1">
                  <div className="h-[4px] w-6 rounded-xs bg-[#2c2519] border border-[#473c26]" />
                  <button
                    type="button"
                    onClick={handleParamCopy}
                    title={`Copy Line ${editingLine + 1} parameters to Line ${editingLine === 0 ? 2 : 1}`}
                    className="h-9 w-[66px] rounded border border-[#2f3a4e] bg-[#181f2c] font-display text-[9px] font-bold leading-tight tracking-wider text-slate-200 hover:border-amber-400/60 hover:text-white cursor-pointer"
                  >
                    PARAM
                    <br />
                    COPY
                  </button>
                </div>

                <div className="flex flex-col items-center gap-1">
                  <div className="h-[4px] w-6 rounded-xs bg-[#2c2519] border border-[#473c26]" />
                  <button
                    type="button"
                    onClick={handleInitPatch}
                    title="Initialize current tone to default CZ-1 sawtooth"
                    className="h-9 w-13 rounded border border-[#2f3a4e] bg-[#181f2c] font-display text-[9.5px] font-bold tracking-wider text-slate-200 hover:border-amber-400/60 hover:text-white cursor-pointer"
                  >
                    INIT
                  </button>
                </div>
              </div>
            </div>

            {/* AUTHENTIC CASIO CZ-1 PARAMETER GRID */}
            <div className="grid flex-1 grid-cols-1 xl:grid-cols-[1.28fr_1fr] gap-2.5">
              {/* LEFT SUB-COLUMN: ACTIVE LINE VOICE ARCHITECTURE (DCO -> DCW -> DCA) */}
              <div
                className={`flex flex-col justify-between gap-2.5 rounded-md border border-[#222b3a] bg-[#0e131c] p-2.5 transition-opacity ${
                  isEditingLineSounding ? 'opacity-100' : 'opacity-75'
                }`}
              >
                {/* 1. DCO SECTION (Authentic Wave 1 + Wave 2 + DCO Velocity) */}
                <div>
                  <div className="mb-2 flex items-center justify-between border-b border-[#1d2636] pb-1">
                    <div className="flex items-center gap-2">
                      <span className="font-display text-[11px] font-bold tracking-[0.14em] text-slate-200">
                        DCO {editingLine + 1}
                      </span>
                      <span className="font-lcd text-[9.5px] text-cyan-300/85">
                        {getPanelWaveName(w1Panel)}
                        {w2Panel > 0 ? ` + ${getPanelWaveName(w2Panel)}` : ''}
                      </span>
                    </div>
                    <button
                      type="button"
                      onClick={() => setActiveEnvKey(editingLine === 0 ? 'dco1' : 'dco2')}
                      className={`rounded border px-1.5 py-0.5 font-lcd text-[8.5px] font-bold tracking-wider transition-colors cursor-pointer ${
                        activeEnvKey === (editingLine === 0 ? 'dco1' : 'dco2')
                          ? 'border-cyan-400/70 bg-cyan-500/20 text-cyan-200'
                          : 'border-[#273346] bg-[#131a25] text-cyan-400/80 hover:text-cyan-200'
                      }`}
                    >
                      DCO ENV
                    </button>
                  </div>

                  {/* Authentic 8-Waveform Selectors for First & Second Waveforms */}
                  <div className="space-y-2.5">
                    <WaveformRow
                      rowLabel="WAVEFORM 1 (FIRST)"
                      selectedWave={w1Panel}
                      onSelect={handleSelectWave1}
                    />
                    <WaveformRow
                      rowLabel="WAVEFORM 2 (SECOND)"
                      selectedWave={w2Panel}
                      allowOff
                      disableReso={w1Panel >= 6}
                      onSelect={handleSelectWave2}
                    />
                  </div>

                  {/* Authentic DCO Velocity Control (the sole non-envelope DCO line parameter on CZ-1) */}
                  <div className="mt-2.5 flex items-center justify-between gap-3 rounded border border-[#1b2434] bg-[#0a0f17] px-3 py-1.5">
                    <div className="flex flex-col">
                      <span className="font-display text-[9.5px] font-bold tracking-[0.12em] text-slate-300 uppercase">
                        DCO PITCH ENV VELOCITY
                      </span>
                      <span className="font-lcd text-[9px] text-slate-500">
                        Scales DCO {editingLine + 1} 8-step pitch envelope by key velocity
                      </span>
                    </div>
                    <RotaryKnob
                      label="VELOCITY"
                      value={currentLine.dcoVelocity}
                      min={0}
                      max={15}
                      defaultValue={0}
                      size={40}
                      onChange={(v) =>
                        updateCurrentPreset((p) => {
                          p.lines[editingLine].dcoVelocity = v;
                          return p;
                        })
                      }
                    />
                  </div>
                </div>

                {/* 2. DCW & DCA SIDE-BY-SIDE (100% Authentic Casio CZ-1 Parameters) */}
                <div className="grid grid-cols-1 sm:grid-cols-2 gap-2.5 border-t border-[#1d2636] pt-2.5">
                  {/* DCW Section */}
                  <div className="flex flex-col justify-between rounded border border-[#1d2636] bg-[#0b1018] p-2">
                    <div className="mb-2 flex items-center justify-between">
                      <span className="font-display text-[11px] font-bold tracking-[0.14em] text-slate-200">
                        DCW {editingLine + 1}
                      </span>
                      <button
                        type="button"
                        onClick={() => setActiveEnvKey(editingLine === 0 ? 'dcw1' : 'dcw2')}
                        className={`rounded border px-1.5 py-0.5 font-lcd text-[8.5px] font-bold tracking-wider transition-colors cursor-pointer ${
                          activeEnvKey === (editingLine === 0 ? 'dcw1' : 'dcw2')
                            ? 'border-cyan-400/70 bg-cyan-500/20 text-cyan-200'
                            : 'border-[#273346] bg-[#131a25] text-cyan-400/80 hover:text-cyan-200'
                        }`}
                      >
                        DCW ENV
                      </button>
                    </div>
                    <div className="grid grid-cols-2 gap-2 py-1">
                      <RotaryKnob
                        label="KEY FOLLOW"
                        value={currentLine.dcwKeyFollow}
                        min={0}
                        max={9}
                        defaultValue={0}
                        size={44}
                        onChange={(v) =>
                          updateCurrentPreset((p) => {
                            p.lines[editingLine].dcwKeyFollow = v;
                            return p;
                          })
                        }
                      />
                      <RotaryKnob
                        label="VELOCITY"
                        value={currentLine.dcwVelocity}
                        min={0}
                        max={15}
                        defaultValue={0}
                        size={44}
                        onChange={(v) =>
                          updateCurrentPreset((p) => {
                            p.lines[editingLine].dcwVelocity = v;
                            return p;
                          })
                        }
                      />
                    </div>
                  </div>

                  {/* DCA Section */}
                  <div className="flex flex-col justify-between rounded border border-[#1d2636] bg-[#0b1018] p-2">
                    <div className="mb-2 flex items-center justify-between">
                      <span className="font-display text-[11px] font-bold tracking-[0.14em] text-slate-200">
                        DCA {editingLine + 1}
                      </span>
                      <button
                        type="button"
                        onClick={() => setActiveEnvKey(editingLine === 0 ? 'dca1' : 'dca2')}
                        className={`rounded border px-1.5 py-0.5 font-lcd text-[8.5px] font-bold tracking-wider transition-colors cursor-pointer ${
                          activeEnvKey === (editingLine === 0 ? 'dca1' : 'dca2')
                            ? 'border-cyan-400/70 bg-cyan-500/20 text-cyan-200'
                            : 'border-[#273346] bg-[#131a25] text-cyan-400/80 hover:text-cyan-200'
                        }`}
                      >
                        DCA ENV
                      </button>
                    </div>
                    <div className="grid grid-cols-3 gap-1 py-1">
                      <RotaryKnob
                        label="LEVEL"
                        value={currentLine.lineLevel}
                        min={1}
                        max={15}
                        defaultValue={15}
                        size={42}
                        onChange={(v) =>
                          updateCurrentPreset((p) => {
                            p.lines[editingLine].lineLevel = v;
                            return p;
                          })
                        }
                      />
                      <RotaryKnob
                        label="VELOCITY"
                        value={currentLine.dcaVelocity}
                        min={0}
                        max={15}
                        defaultValue={5}
                        size={42}
                        onChange={(v) =>
                          updateCurrentPreset((p) => {
                            p.lines[editingLine].dcaVelocity = v;
                            return p;
                          })
                        }
                      />
                      <RotaryKnob
                        label="KEY FOLLOW"
                        value={currentLine.dcaKeyFollow}
                        min={0}
                        max={9}
                        defaultValue={0}
                        size={42}
                        onChange={(v) =>
                          updateCurrentPreset((p) => {
                            p.lines[editingLine].dcaKeyFollow = v;
                            return p;
                          })
                        }
                      />
                    </div>
                  </div>
                </div>
              </div>

              {/* RIGHT SUB-COLUMN: TONE-WIDE SHARED SECTIONS (DETUNE + VIBRATO + DCW DEPTH OFFSET) */}
              <div className="flex flex-col justify-between gap-2.5 rounded-md border border-[#222b3a] bg-[#0e131c] p-2.5">
                {/* 1. DETUNE (Authentic CZ-1: SIGN +/-, OCTAVE 0-3, NOTE 0-11, FINE 00-60) */}
                <div className={!isDualMode ? 'opacity-55' : ''}>
                  <div className="mb-2 flex items-center justify-between border-b border-[#1d2636] pb-1">
                    <div className="flex items-center gap-2">
                      <span className="font-display text-[11px] font-bold tracking-[0.14em] text-slate-200 uppercase">
                        DETUNE
                      </span>
                      <span className="font-lcd text-[9.5px] text-cyan-300/85">
                        {detuneSignChar}
                        {detuneParams.oct}o {String(detuneParams.note).padStart(2, '0')}st{' '}
                        {String(detuneParams.fine).padStart(2, '0')}f
                      </span>
                    </div>

                    {/* Authentic + / - Sign Toggle */}
                    <div className="flex items-center rounded border border-[#273346] bg-[#090d14] p-0.5">
                      {([1, -1] as const).map((s) => (
                        <button
                          key={s}
                          type="button"
                          onClick={() =>
                            updateCurrentPreset((p) => ({
                              ...p,
                              detuneSemitones: semitonesFromDetune({ ...detuneParams, sign: s }),
                            }))
                          }
                          className={`h-5 w-6 rounded-xs font-lcd text-[11px] font-bold transition-colors cursor-pointer ${
                            detuneParams.sign === s
                              ? 'bg-cyan-500/25 text-cyan-200 border border-cyan-400/60'
                              : 'text-slate-500 hover:text-slate-200 border border-transparent'
                          }`}
                        >
                          {s > 0 ? '+' : '-'}
                        </button>
                      ))}
                    </div>
                  </div>

                  <div className="grid grid-cols-3 gap-2">
                    <RotaryKnob
                      label="OCTAVE"
                      value={detuneParams.oct}
                      min={0}
                      max={3}
                      defaultValue={0}
                      displayValue={`${detuneSignChar}${detuneParams.oct}`}
                      size={44}
                      onChange={(v) =>
                        updateCurrentPreset((p) => ({
                          ...p,
                          detuneSemitones: semitonesFromDetune({ ...detuneParams, oct: v }),
                        }))
                      }
                    />
                    <RotaryKnob
                      label="NOTE"
                      value={detuneParams.note}
                      min={0}
                      max={11}
                      defaultValue={0}
                      displayValue={`${detuneSignChar}${String(detuneParams.note).padStart(2, '0')}`}
                      size={44}
                      onChange={(v) =>
                        updateCurrentPreset((p) => ({
                          ...p,
                          detuneSemitones: semitonesFromDetune({ ...detuneParams, note: v }),
                        }))
                      }
                    />
                    <RotaryKnob
                      label="FINE"
                      value={detuneParams.fine}
                      min={0}
                      max={60}
                      defaultValue={0}
                      displayValue={`${detuneSignChar}${String(detuneParams.fine).padStart(2, '0')}`}
                      size={44}
                      onChange={(v) =>
                        updateCurrentPreset((p) => ({
                          ...p,
                          detuneSemitones: semitonesFromDetune({ ...detuneParams, fine: v }),
                        }))
                      }
                    />
                  </div>
                </div>

                {/* 2. VIBRATO (Authentic CZ-1 Tone-Wide LFO: WAVE, DELAY, RATE, DEPTH) */}
                <div className="border-t border-[#1d2636] pt-2.5">
                  <div className="mb-2 flex items-center justify-between">
                    <span className="font-display text-[11px] font-bold tracking-[0.14em] text-slate-200 uppercase">
                      VIBRATO
                    </span>
                    <button
                      type="button"
                      onClick={() => setLcdScreen((s) => (s === 'vibrato' ? 'default' : 'vibrato'))}
                      className="font-lcd text-[9px] text-cyan-400/80 hover:text-cyan-200 cursor-pointer"
                    >
                      LCD VIEW
                    </button>
                  </div>

                  <div className="mb-2.5">
                    <VibratoWaveSelector
                      wave={currentVibrato.wave}
                      onSelect={(w) => updateCurrentVibrato({ wave: w })}
                    />
                  </div>

                  <div className="grid grid-cols-3 gap-2">
                    <RotaryKnob
                      label="DELAY"
                      value={currentVibrato.delay}
                      min={0}
                      max={99}
                      defaultValue={0}
                      size={42}
                      onChange={(v) => updateCurrentVibrato({ delay: v })}
                    />
                    <RotaryKnob
                      label="RATE"
                      value={currentVibrato.rate}
                      min={0}
                      max={99}
                      defaultValue={50}
                      size={42}
                      onChange={(v) => updateCurrentVibrato({ rate: v })}
                    />
                    <RotaryKnob
                      label="DEPTH"
                      value={currentVibrato.depth}
                      min={0}
                      max={99}
                      defaultValue={0}
                      size={42}
                      onChange={(v) => updateCurrentVibrato({ depth: v })}
                    />
                  </div>
                </div>

                {/* 3. DCW DEPTH OFFSET (Plugin Real-Time Timbre Macros for Line 1 & Line 2) */}
                <div className="border-t border-[#1d2636] pt-2.5">
                  <div className="mb-2 flex items-center justify-between">
                    <span className="font-display text-[10.5px] font-bold tracking-[0.14em] text-slate-200 uppercase">
                      DCW DEPTH OFFSET
                    </span>
                    <button
                      type="button"
                      onClick={() => {
                        setDcw1Offset(0);
                        setDcw2Offset(0);
                      }}
                      className="font-lcd text-[9px] text-slate-400 hover:text-cyan-300 cursor-pointer"
                    >
                      ZERO
                    </button>
                  </div>

                  <div className="space-y-2">
                    <div className="flex items-center gap-2">
                      <span className="w-11 font-display text-[9.5px] font-bold tracking-wider text-slate-300">
                        DCW 1
                      </span>
                      <input
                        type="range"
                        aria-label="DCW 1 Depth Offset"
                        min={-1}
                        max={1}
                        step={0.01}
                        value={dcw1Offset}
                        onChange={(e) => setDcw1Offset(Number(e.target.value))}
                        onDoubleClick={() => setDcw1Offset(0)}
                        className="cz-slider flex-1 min-w-0"
                      />
                      <InlineNumber
                        value={dcw1Offset}
                        min={-1}
                        max={1}
                        step={0.01}
                        mode="percent"
                        displayText={`${dcw1Offset >= 0 ? '+' : ''}${Math.round(dcw1Offset * 100)}%`}
                        ariaLabel="DCW 1 Depth Offset"
                        onChange={setDcw1Offset}
                        className="w-11 text-right font-lcd text-[10px] font-bold text-cyan-300 rounded hover:bg-cyan-950/50"
                        inputClassName="h-5 w-11 text-[10px] font-bold"
                      />
                    </div>

                    <div
                      className={`flex items-center gap-2 ${
                        currentPreset.lineMode === 2 ? 'opacity-50' : ''
                      }`}
                    >
                      <span className="w-11 font-display text-[9.5px] font-bold tracking-wider text-slate-300">
                        DCW 2
                      </span>
                      <input
                        type="range"
                        aria-label="DCW 2 Depth Offset"
                        min={-1}
                        max={1}
                        step={0.01}
                        disabled={currentPreset.lineMode === 2}
                        value={currentPreset.lineMode === 2 ? dcw1Offset : dcw2Offset}
                        onChange={(e) => setDcw2Offset(Number(e.target.value))}
                        onDoubleClick={() => setDcw2Offset(0)}
                        className="cz-slider flex-1 min-w-0"
                      />
                      <InlineNumber
                        value={currentPreset.lineMode === 2 ? dcw1Offset : dcw2Offset}
                        min={-1}
                        max={1}
                        step={0.01}
                        mode="percent"
                        disabled={currentPreset.lineMode === 2}
                        displayText={`${(currentPreset.lineMode === 2 ? dcw1Offset : dcw2Offset) >= 0 ? '+' : ''}${Math.round((currentPreset.lineMode === 2 ? dcw1Offset : dcw2Offset) * 100)}%`}
                        ariaLabel="DCW 2 Depth Offset"
                        onChange={setDcw2Offset}
                        className="w-11 text-right font-lcd text-[10px] font-bold text-cyan-300 rounded hover:bg-cyan-950/50"
                        inputClassName="h-5 w-11 text-[10px] font-bold"
                      />
                    </div>
                  </div>
                </div>
              </div>
            </div>
          </section>
        </main>

        {/* PERFORMANCE CONTROL STRIP (PITCH BEND / MOD WHEEL / AFTER TOUCH) */}
        <div className="mx-3 mb-2.5 grid grid-cols-1 md:grid-cols-3 gap-3 rounded-md border border-[#232c3d] bg-[#131822] px-3.5 py-2">
          {/* Pitch Bend (spring return on release) */}
          <div className="flex items-center gap-3 md:border-r md:border-[#222b3a] md:pr-3">
            <span className="font-display text-[10px] font-bold tracking-[0.12em] text-slate-300 uppercase whitespace-nowrap w-20">
              PITCH BEND
            </span>
            <input
              type="range"
              aria-label="Pitch Bend"
              min={-1}
              max={1}
              step={0.01}
              value={effect.pitchBend}
              onChange={(e) => updateEffect({ pitchBend: Number(e.target.value) })}
              onPointerUp={() => updateEffect({ pitchBend: 0 })}
              onKeyUp={() => updateEffect({ pitchBend: 0 })}
              className="cz-slider flex-1"
              style={{ '--thumb-color': '#22d3ee', '--thumb-glow': 'rgba(34,211,238,0.65)' } as React.CSSProperties}
            />
            <span className="font-lcd text-[11px] font-bold text-cyan-300 w-14 text-right whitespace-nowrap">
              {bendSt >= 0 ? '+' : ''}
              {bendSt.toFixed(1)} st
            </span>
          </div>

          {/* Mod Wheel */}
          <div className="flex items-center gap-3 md:border-r md:border-[#222b3a] md:pr-3">
            <span
              className={`font-display text-[10px] font-bold tracking-[0.12em] uppercase whitespace-nowrap w-20 ${
                effect.modulationOn ? 'text-slate-300' : 'text-slate-500'
              }`}
            >
              MOD WHEEL
            </span>
            <input
              type="range"
              aria-label="Modulation Wheel"
              min={0}
              max={1}
              step={0.01}
              value={effect.modWheel}
              onChange={(e) => updateEffect({ modWheel: Number(e.target.value) })}
              className="cz-slider flex-1"
              style={{ '--thumb-color': '#fbbf24', '--thumb-glow': 'rgba(251,191,36,0.65)' } as React.CSSProperties}
            />
            <span
              className={`font-lcd text-[11px] font-bold w-16 text-right whitespace-nowrap ${
                effect.modulationOn ? 'text-amber-300' : 'text-slate-500'
              }`}
            >
              {modWheelDisplay}
              {effect.modulationOn ? '' : ' (OFF)'}
            </span>
          </div>

          {/* After Touch */}
          <div className="flex items-center gap-2.5">
            <span className="font-display text-[10px] font-bold tracking-[0.12em] text-slate-300 uppercase whitespace-nowrap w-22">
              AFTER TOUCH
            </span>
            <input
              type="range"
              aria-label="After Touch"
              min={0}
              max={1}
              step={0.01}
              value={effect.afterTouch}
              onChange={(e) => updateEffect({ afterTouch: Number(e.target.value) })}
              className="cz-slider flex-1"
              style={{ '--thumb-color': '#34d399', '--thumb-glow': 'rgba(52,211,153,0.65)' } as React.CSSProperties}
            />
            <span className="font-lcd text-[11px] font-bold text-emerald-300 w-7 text-right">
              {Math.round(effect.afterTouch * 127)}
            </span>
            <button
              type="button"
              onClick={() => updateEffect({ afterTouch: 0 })}
              title="Reset After Touch to 0"
              className="flex h-6 w-6 items-center justify-center rounded border border-[#313d52] bg-[#181f2c] font-lcd text-[10px] font-bold text-slate-200 hover:border-emerald-400/60 hover:text-emerald-200 cursor-pointer"
            >
              0
            </button>
          </div>
        </div>

        {/* BOTTOM PLAYABLE 7-OCTAVE KEYBOARD */}
        <div className="px-3 pb-2.5">
          <PianoKeyboard
            activeNotes={activeNotes}
            onNoteOn={handleNoteOn}
            onNoteOff={handleNoteOff}
          />
        </div>

        {/* Drag-and-Drop .SYX / .XML / .WAV Overlay */}
        {isDraggingSyx && (
          <div className="pointer-events-none absolute inset-0 z-50 flex items-center justify-center bg-[#021920]/85 border-2 border-dashed border-cyan-400 rounded-xl">
            <div className="text-center">
              <div className="font-display text-2xl font-bold tracking-[0.18em] text-cyan-300">
                DROP .SYX / .BIN BANK, .XML PRESET OR .WAV WAVETABLE
              </div>
              <div className="mt-1 font-lcd text-xs text-cyan-200/80">
                .SYX/.BIN loads CZ-1/CZ-101 Banks · .XML loads CZ-2027 Preset · .WAV loads Serum/Vital Wavetable into LINE {editingLine + 1}
              </div>
            </div>
          </div>
        )}
      </div>
    </div>
  );
}

export default App;
