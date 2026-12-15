// license:BSD-3-Clause
// copyright-holders:Devin Acker
// Ported from MAME (upd933.cpp / upd933.h)
import { CZ1PresetDef, EffectSettings, OscSourceMode, PresetLine, UnisonSettings, VibratoDef, clamp } from './types';
import { WavetableData, sampleWavetableInterpolated } from './wavetable';

export interface MidiCallbacks {
  onNoteOn: (note: number, velocity: number) => void;
  onNoteOff: (note: number) => void;
  onPitchBend: (bendNorm: number) => void;
  onModWheel: (wheelNorm: number) => void;
  onAfterTouch: (atNorm: number) => void;
  onVoicesChange: (count: number) => void;
}

class CZ1AudioController {
  private ctx: AudioContext | null = null;
  private workletNode: AudioWorkletNode | null = null;
  private analyser: AnalyserNode | null = null;
  private readyPromise: Promise<void> | null = null;
  private isReady = false;
  private pendingMessages: Array<Record<string, unknown>> = [];
  private callbacks: MidiCallbacks | null = null;
  private timeDomainBuf = new Float32Array(2048);

  public setCallbacks(cb: MidiCallbacks) {
    this.callbacks = cb;
  }

  public async ensureStarted(): Promise<void> {
    if (this.ctx && this.ctx.state === 'suspended') {
      await this.ctx.resume();
    }
    if (this.isReady) return;
    if (this.readyPromise) return this.readyPromise;

    this.readyPromise = (async () => {
      const AudioCtx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
      const ctx = new AudioCtx({ latencyHint: 'interactive' });
      this.ctx = ctx;

      if (ctx.state === 'suspended') {
        await ctx.resume();
      }

      const workletUrl = new URL('cz1-worklet.js', document.baseURI).href;
      await ctx.audioWorklet.addModule(workletUrl);

      const node = new AudioWorkletNode(ctx, 'cz1-worklet-processor', {
        numberOfInputs: 0,
        numberOfOutputs: 1,
        outputChannelCount: [2],
      });

      const analyser = ctx.createAnalyser();
      analyser.fftSize = 2048;
      analyser.smoothingTimeConstant = 0.2;

      node.connect(analyser);
      analyser.connect(ctx.destination);

      node.port.onmessage = (ev) => {
        if (ev.data && ev.data.type === 'voices') {
          this.callbacks?.onVoicesChange(ev.data.count);
        }
      };

      this.workletNode = node;
      this.analyser = analyser;
      this.isReady = true;

      for (const msg of this.pendingMessages) {
        node.port.postMessage(msg);
      }
      this.pendingMessages = [];
    })();

    return this.readyPromise;
  }

  private post(msg: Record<string, unknown>) {
    if (this.workletNode && this.isReady) {
      this.workletNode.port.postMessage(msg);
    } else {
      // Coalesce identical non-note messages so queue stays compact
      if (
        msg.type === 'loadPatch' ||
        msg.type === 'setEffect' ||
        msg.type === 'setVolume' ||
        msg.type === 'setChorus' ||
        msg.type === 'setDcwOffset' ||
        msg.type === 'setUnison'
      ) {
        this.pendingMessages = this.pendingMessages.filter((m) => m.type !== msg.type);
      } else if (
        msg.type === 'setLineSource' ||
        msg.type === 'setWavetablePosition' ||
        msg.type === 'setWavetableData'
      ) {
        this.pendingMessages = this.pendingMessages.filter(
          (m) => !(m.type === msg.type && m.lineIndex === msg.lineIndex)
        );
      }
      this.pendingMessages.push(msg);
    }
  }

  public async noteOn(note: number, velocity = 100) {
    await this.ensureStarted();
    this.post({ type: 'noteOn', note, velocity });
  }

  public noteOff(note: number) {
    this.post({ type: 'noteOff', note });
  }

  public allNotesOff() {
    this.post({ type: 'allNotesOff' });
  }

  public loadPatch(preset: CZ1PresetDef, vibrato: VibratoDef, resetEnvelopes = false) {
    this.post({ type: 'loadPatch', preset, vibrato, resetEnvelopes });
  }

  public setEffect(effect: Partial<EffectSettings>) {
    this.post({ type: 'setEffect', effect });
  }

  public setVolume(volume: number) {
    this.post({ type: 'setVolume', volume });
  }

  public setChorus(enabled: boolean, depth: number) {
    this.post({ type: 'setChorus', enabled, depth });
  }

  public setDcwOffset(dcw1: number, dcw2: number) {
    this.post({ type: 'setDcwOffset', dcw1, dcw2 });
  }

  public setUnison(unison: Partial<UnisonSettings>) {
    this.post({ type: 'setUnison', ...unison });
  }

  public setLineSource(lineIndex: 0 | 1, source: OscSourceMode) {
    this.post({ type: 'setLineSource', lineIndex, source });
  }

  public setWavetablePosition(lineIndex: 0 | 1, position: number) {
    this.post({ type: 'setWavetablePosition', lineIndex, position: clamp(position, 0, 1) });
  }

  public setWavetableData(lineIndex: 0 | 1, wt: WavetableData | null) {
    if (!wt) {
      this.post({ type: 'setWavetableData', lineIndex, samples: null, numFrames: 0 });
      return;
    }
    this.post({
      type: 'setWavetableData',
      lineIndex,
      samples: wt.samples,
      numFrames: wt.numFrames,
    });
  }

  public sendCC(controller: number, value: number) {
    this.post({ type: 'cc', controller, value });
  }

  public getLiveWaveform(): Float32Array | null {
    if (!this.analyser || !this.isReady) return null;
    this.analyser.getFloatTimeDomainData(this.timeDomainBuf);
    let peak = 0;
    for (let i = 0; i < this.timeDomainBuf.length; i++) {
      const a = Math.abs(this.timeDomainBuf[i]);
      if (a > peak) peak = a;
    }
    if (peak < 0.0025) return null;
    return this.timeDomainBuf;
  }

  public async initWebMidi(): Promise<string[]> {
    if (typeof navigator === 'undefined' || !('requestMIDIAccess' in navigator)) {
      return [];
    }
    try {
      const access = await navigator.requestMIDIAccess();
      const names: string[] = [];
      const bindInput = (input: MIDIInput) => {
        names.push(input.name || 'MIDI Device');
        input.onmidimessage = (e: MIDIMessageEvent) => {
          const data = e.data;
          if (!data || data.length < 2) return;
          const status = data[0] & 0xf0;
          const d1 = data[1];
          const d2 = data.length > 2 ? data[2] : 0;

          if (status === 0x90 && d2 > 0) {
            this.callbacks?.onNoteOn(d1, d2);
          } else if (status === 0x80 || (status === 0x90 && d2 === 0)) {
            this.callbacks?.onNoteOff(d1);
          } else if (status === 0xb0) {
            this.sendCC(d1, d2);
            if (d1 === 1) this.callbacks?.onModWheel(d2 / 127);
          } else if (status === 0xe0) {
            const val14 = d1 | (d2 << 7);
            const bendNorm = (val14 - 8192) / 8192;
            this.callbacks?.onPitchBend(clamp(bendNorm, -1, 1));
          } else if (status === 0xd0) {
            this.callbacks?.onAfterTouch(d1 / 127);
          }
        };
      };

      access.inputs.forEach(bindInput);
      access.onstatechange = () => {
        access.inputs.forEach(bindInput);
      };
      return names;
    } catch {
      return [];
    }
  }
}

export const cz1Audio = new CZ1AudioController();

// Compute exact NEC uPD933 Phase Distortion waveform shape for static/editing Waveform Monitor
// Supports both traditional Internal Cosine and external Serum/Vital Wavetable with frame morphing
export function computePdPreviewSamples(
  line: PresetLine,
  dcwDepthOffset: number,
  sampleCount = 256,
  cycles = 2,
  oscSource: OscSourceMode = 'sine',
  wavetable: WavetableData | null = null,
  wtPosition = 0
): Float32Array {
  const out = new Float32Array(sampleCount);

  // Use peak level of DCW envelope + offset to illustrate current distortion depth
  let peakLevel = 0;
  for (let s = 0; s <= line.dcw.end && s < 8; s++) {
    if (line.dcw.steps[s].level > peakLevel) peakLevel = line.dcw.steps[s].level;
  }
  const rawDcw = clamp(Math.round((peakLevel / 127) * 1016 + dcwDepthOffset * 1016), 0, 1016);
  const ldcw = clamp(rawDcw, 0, 960);
  const pivot = 0x400 > ldcw ? 0x400 - ldcw : 1;

  const hasW2 = ((line.rawWord >> 9) & 1) !== 0;
  const wave0 = line.wave1 & 7;
  const wave1 = hasW2 ? line.wave2 & 7 : wave0;
  const winType = line.window & 7;
  const useWt = oscSource === 'wavetable' && wavetable !== null && wavetable.numFrames > 0;

  for (let i = 0; i < sampleCount; i++) {
    const totalPos = (i / sampleCount) * cycles * 2048;
    const cycleIdx = Math.floor(totalPos / 2048) & 1;
    const posF = totalPos % 2048;
    const pos = Math.floor(posF) & 0x7ff;
    const activeWave = cycleIdx === 0 ? wave0 : wave1;

    let phase = 0;
    switch (activeWave) {
      case 0: // Sawtooth
        phase = posF < pivot ? (posF * 1024) / pivot : 1024 + ((posF - pivot) * 1024) / (2048 - pivot);
        break;
      case 1: { // Square
        const halfOffset = posF >= 1024 ? 1024 : 0;
        const p10 = posF - halfOffset;
        const ph10 = p10 < pivot ? (p10 * 1024) / pivot : 1023;
        phase = halfOffset + ph10;
        break;
      }
      case 2: // Pulse
        phase = posF < pivot * 2 ? (posF * 2048) / (pivot * 2) : 2047;
        break;
      case 3:
        phase = 0;
        break;
      case 4: // Double Sine
        phase = posF < pivot ? (posF * 2048) / pivot : ((posF - pivot) * 2048) / (2048 - pivot);
        break;
      case 5: // Saw Pulse
        if (posF < 1024) phase = posF;
        else if (posF < pivot + 1024) phase = 1024 + ((posF - 1024) * 1024) / pivot;
        else phase = 2047;
        break;
      case 6: // Resonance
        phase = (posF * (1.0 + ldcw / 64.0)) % 2048;
        break;
      case 7: { // Double pulse
        const p10 = posF >= 1024 ? posF - 1024 : posF;
        phase = p10 < pivot ? (p10 * 1024) / pivot : 2047;
        break;
      }
    }

    if (useWt && wavetable) {
      let winNorm = 0;
      switch (winType) {
        case 0:
          break;
        case 1:
          winNorm = posF / 2048;
          break;
        case 2:
          winNorm = posF < 1024 ? 1.0 - posF / 1024 : (posF - 1024) / 1024;
          break;
        case 3:
          if (posF >= 1024) winNorm = (posF - 1024) / 1024;
          break;
        case 4:
          winNorm = posF < 1024 ? posF / 1024 : 1.0;
          break;
        default: {
          const p10 = posF >= 1024 ? posF - 1024 : posF;
          winNorm = 1.0 - p10 / 1024;
          break;
        }
      }

      // Align -90 deg (+0.75 mod 1) so standard sin(2*pi*p) wavetables match CZ -cos(2*pi*p) phase
      const phaseNorm = phase / 2048 + 0.75;
      let val = activeWave === 3 ? 0 : sampleWavetableInterpolated(wavetable, phaseNorm, wtPosition);
      if (winNorm > 0) val *= 1.0 - winNorm;
      out[i] = clamp(val, -1.0, 1.0);
    } else {
      let win = 0;
      switch (winType) {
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

      const cosineVal = (1.0 - Math.cos((2.0 * Math.PI * (Math.floor(phase) & 0x7ff)) / 2047)) / 2.0;
      const windowed = win ? cosineVal * ((2048 - win) / 2048) : cosineVal;
      out[i] = windowed * 2.0 - 1.0;
    }
  }

  return out;
}
