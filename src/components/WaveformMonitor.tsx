import React, { useEffect, useRef, useState } from 'react';
import { Upload } from 'lucide-react';
import { OscSourceMode, PresetLine } from '../synth/types';
import { WavetableData } from '../synth/wavetable';
import { computePdPreviewSamples, cz1Audio } from '../synth/audioController';
import { RotaryKnob } from './RotaryKnob';

interface WaveformMonitorProps {
  activeLine: PresetLine;
  editingLine: 0 | 1;
  lineMode: number;
  dcwDepthOffset: number;
  lineSources: [OscSourceMode, OscSourceMode];
  wavetables: [WavetableData | null, WavetableData | null];
  wtPositions: [number, number];
  onSelectEditingLine: (lineIdx: 0 | 1) => void;
  onChangeLineSource: (lineIdx: 0 | 1, source: OscSourceMode) => void;
  onChangeWtPosition: (lineIdx: 0 | 1, position: number) => void;
  onLoadWavFile: (lineIdx: 0 | 1, file: File) => void;
}

export const WaveformMonitor: React.FC<WaveformMonitorProps> = ({
  activeLine,
  editingLine,
  lineMode,
  dcwDepthOffset,
  lineSources,
  wavetables,
  wtPositions,
  onSelectEditingLine,
  onChangeLineSource,
  onChangeWtPosition,
  onLoadWavFile,
}) => {
  const canvasRef = useRef<HTMLCanvasElement>(null);
  const wavInputRef = useRef<HTMLInputElement>(null);
  const [mode, setMode] = useState<'auto' | 'pd'>('auto');

  const mirrorsLine1 = editingLine === 1 && lineMode === 2;
  const effLineIdx: 0 | 1 = mirrorsLine1 ? 0 : editingLine;
  const activeSource = lineSources[effLineIdx];
  const activeWt = wavetables[effLineIdx];
  const activePos = wtPositions[effLineIdx];
  const isWtActive = activeSource === 'wavetable';
  const hasLoadedWt = activeWt !== null && activeWt.numFrames > 0;
  const useWtColor = isWtActive && hasLoadedWt;

  useEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;

    let rafId = 0;
    let smoothedLivePeak = 0.08;
    const staticPreview = computePdPreviewSamples(
      activeLine,
      dcwDepthOffset,
      256,
      2,
      activeSource,
      activeWt,
      activePos
    );

    const draw = () => {
      const dpr = window.devicePixelRatio || 1;
      const rect = canvas.getBoundingClientRect();
      const targetW = Math.max(100, Math.floor(rect.width * dpr));
      const targetH = Math.max(60, Math.floor(rect.height * dpr));
      if (canvas.width !== targetW || canvas.height !== targetH) {
        canvas.width = targetW;
        canvas.height = targetH;
      }

      const w = canvas.width;
      const h = canvas.height;
      ctx.clearRect(0, 0, w, h);

      // Background
      ctx.fillStyle = '#070d14';
      ctx.fillRect(0, 0, w, h);

      // Calibrated Oscilloscope Grid
      ctx.strokeStyle = '#132030';
      ctx.lineWidth = 1;
      const vCols = 8;
      const hRows = 4;
      for (let i = 1; i < vCols; i++) {
        const x = Math.round((w / vCols) * i) + 0.5;
        ctx.beginPath();
        ctx.moveTo(x, 0);
        ctx.lineTo(x, h);
        ctx.stroke();
      }
      for (let j = 1; j < hRows; j++) {
        const y = Math.round((h / hRows) * j) + 0.5;
        ctx.beginPath();
        ctx.moveTo(0, y);
        ctx.lineTo(w, y);
        ctx.stroke();
      }

      // Center zero line
      ctx.strokeStyle = '#1b2f44';
      ctx.beginPath();
      ctx.moveTo(0, Math.round(h / 2) + 0.5);
      ctx.lineTo(w, Math.round(h / 2) + 0.5);
      ctx.stroke();

      const live = mode === 'auto' ? cz1Audio.getLiveWaveform() : null;
      let samples: Float32Array;
      let startIdx = 0;
      let sampleCount = 256;
      let liveMean = 0;
      let autoGain = 0.92;

      if (live) {
        samples = live;
        sampleCount = Math.min(512, live.length);
        for (let i = 0; i < live.length; i++) liveMean += live[i];
        liveMean /= live.length;

        let livePeak = 0;
        for (let i = 0; i < live.length; i++) {
          const a = Math.abs(live[i] - liveMean);
          if (a > livePeak) livePeak = a;
        }
        const coeff = livePeak > smoothedLivePeak ? 0.55 : 0.12;
        smoothedLivePeak += coeff * (livePeak - smoothedLivePeak);
        const refPeak = Math.max(livePeak, smoothedLivePeak, 0.03);
        autoGain = Math.max(0.9, Math.min(18.0, 0.9 / refPeak));

        for (let i = 1; i < live.length - sampleCount; i++) {
          if (live[i - 1] - liveMean <= 0 && live[i] - liveMean > 0) {
            startIdx = i;
            break;
          }
        }
      } else {
        smoothedLivePeak = 0.08;
        samples = staticPreview;
        startIdx = 0;
        sampleCount = staticPreview.length;
      }

      const midY = h * 0.5;
      const ampY = h * 0.44;

      // Subtle filled gradient under trace
      const grad = ctx.createLinearGradient(0, midY - ampY, 0, midY + ampY);
      if (useWtColor) {
        grad.addColorStop(0, 'rgba(232, 121, 249, 0.24)');
        grad.addColorStop(0.5, 'rgba(232, 121, 249, 0.04)');
        grad.addColorStop(1, 'rgba(232, 121, 249, 0.16)');
      } else {
        grad.addColorStop(0, 'rgba(34, 211, 238, 0.22)');
        grad.addColorStop(0.5, 'rgba(34, 211, 238, 0.04)');
        grad.addColorStop(1, 'rgba(34, 211, 238, 0.16)');
      }

      ctx.beginPath();
      for (let i = 0; i < sampleCount; i++) {
        const x = (i / (sampleCount - 1)) * w;
        const centered = live ? samples[startIdx + i] - liveMean : samples[startIdx + i];
        const val = Math.max(-1.0, Math.min(1.0, centered * autoGain));
        const y = midY - val * ampY;
        if (i === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      }

      // Glow stroke
      ctx.save();
      ctx.strokeStyle = useWtColor ? '#e879f9' : '#22d3ee';
      ctx.lineWidth = 2 * dpr;
      ctx.shadowColor = useWtColor ? 'rgba(232, 121, 249, 0.8)' : 'rgba(34, 211, 238, 0.8)';
      ctx.shadowBlur = 7 * dpr;
      ctx.stroke();
      ctx.restore();

      // Fill towards center line
      ctx.lineTo(w, midY);
      ctx.lineTo(0, midY);
      ctx.closePath();
      ctx.fillStyle = grad;
      ctx.fill();

      rafId = requestAnimationFrame(draw);
    };

    rafId = requestAnimationFrame(draw);
    return () => cancelAnimationFrame(rafId);
  }, [activeLine, dcwDepthOffset, mode, activeSource, activeWt, activePos, useWtColor]);

  const currentFrameNumber =
    activeWt && activeWt.numFrames > 0
      ? Math.min(
          activeWt.numFrames,
          Math.max(1, Math.round(activePos * (activeWt.numFrames - 1)) + 1)
        )
      : 0;

  const frameSublabel =
    activeWt && activeWt.numFrames > 0
      ? `F${String(currentFrameNumber).padStart(3, '0')}/${activeWt.numFrames}`
      : '---';

  const l1Tag = lineSources[0] === 'wavetable' ? 'L1:WT' : 'L1:SINE';
  const l2Tag =
    lineMode === 2 ? 'L2=L1' : lineSources[1] === 'wavetable' ? 'L2:WT' : 'L2:SINE';

  return (
    <div className="flex flex-col rounded-md border border-[#232d3d] bg-[#0c1119] p-2.5">
      {/* Hidden WAV File Input */}
      <input
        ref={wavInputRef}
        type="file"
        accept=".wav,.WAV,audio/wav"
        onChange={(e) => {
          const file = e.target.files?.[0];
          if (file) onLoadWavFile(editingLine, file);
          e.target.value = '';
        }}
        className="hidden"
      />

      {/* Monitor Header */}
      <div className="mb-1.5 flex items-center justify-between gap-1.5">
        <span className="font-display text-[9.5px] font-bold tracking-[0.11em] text-slate-300 uppercase whitespace-nowrap">
          PHASE DISTORTION WAVEFORM MONITOR
        </span>
        <div className="flex items-center gap-1 shrink-0">
          <div className="flex items-center rounded border border-[#243043] bg-[#090e16] p-[1px]">
            {([0, 1] as const).map((idx) => (
              <button
                key={idx}
                type="button"
                onClick={() => onSelectEditingLine(idx)}
                className={`rounded-xs px-1.5 py-[1px] font-lcd text-[8.5px] font-bold transition-colors cursor-pointer ${
                  editingLine === idx
                    ? 'bg-cyan-500/25 text-cyan-300'
                    : 'text-slate-400 hover:text-slate-200'
                }`}
              >
                L{idx + 1}
              </button>
            ))}
          </div>
          <button
            type="button"
            onClick={() => setMode((m) => (m === 'auto' ? 'pd' : 'auto'))}
            title="Switch between Live Oscilloscope (auto) and Static PD Shape Preview"
            className="rounded border border-[#263346] bg-[#121a26] px-1.5 py-0.5 font-lcd text-[8.5px] font-bold text-slate-300 hover:border-cyan-500/50 hover:text-cyan-300 cursor-pointer"
          >
            {mode === 'auto' ? 'LIVE' : 'SHAPE'}
          </button>
        </div>
      </div>

      {/* Oscilloscope / PD Shape Display */}
      <div className="relative h-[82px] w-full overflow-hidden rounded border border-[#1a2433]">
        <canvas ref={canvasRef} className="block h-full w-full" />
      </div>

      {/* Oscillator Source Switch & Per-Line Wavetable Morph Controls */}
      <div className="mt-2 flex items-center justify-between gap-2 rounded border border-[#1e2838] bg-[#090e16] px-2 py-1.5">
        <div className="flex min-w-0 flex-1 flex-col gap-1.5">
          {/* Source Selector + Load WAV Row */}
          <div className="flex items-center gap-1">
            <div className="flex flex-1 items-center rounded border border-[#263246] bg-[#0d1420] p-[2px]">
              <button
                type="button"
                disabled={mirrorsLine1}
                onClick={() => onChangeLineSource(editingLine, 'sine')}
                className={`flex-1 rounded-xs px-1.5 py-1 font-display text-[8.5px] font-bold tracking-wider transition-colors whitespace-nowrap ${
                  mirrorsLine1 ? 'cursor-not-allowed opacity-50' : 'cursor-pointer'
                } ${
                  !isWtActive
                    ? 'bg-cyan-500/25 text-cyan-200 border border-cyan-400/50'
                    : 'text-slate-400 hover:text-slate-200 border border-transparent'
                }`}
              >
                INT (SINE)
              </button>
              <button
                type="button"
                disabled={mirrorsLine1}
                onClick={() => onChangeLineSource(editingLine, 'wavetable')}
                className={`flex-1 rounded-xs px-1.5 py-1 font-display text-[8.5px] font-bold tracking-wider transition-colors whitespace-nowrap ${
                  mirrorsLine1 ? 'cursor-not-allowed opacity-50' : 'cursor-pointer'
                } ${
                  isWtActive
                    ? 'bg-fuchsia-500/25 text-fuchsia-200 border border-fuchsia-400/60'
                    : 'text-slate-400 hover:text-slate-200 border border-transparent'
                }`}
              >
                WAVETABLE
              </button>
            </div>

            <button
              type="button"
              disabled={mirrorsLine1}
              onClick={() => wavInputRef.current?.click()}
              title={`Load Serum/Vital mono .WAV wavetable (2048 samples/frame, up to 256 frames) into Line ${editingLine + 1}`}
              className={`flex items-center gap-1 rounded border border-cyan-500/50 bg-[#0d2d37] px-2 py-1 font-display text-[8.5px] font-bold tracking-wider text-cyan-200 hover:bg-[#12414f] transition-colors whitespace-nowrap shrink-0 ${
                mirrorsLine1 ? 'cursor-not-allowed opacity-45' : 'cursor-pointer'
              }`}
            >
              <Upload className="h-2.5 w-2.5" />
              LOAD .WAV
            </button>
          </div>

          {/* Loaded Wavetable Readout + Dual-Line Source Summary */}
          <div className="flex items-center justify-between gap-1.5 rounded border border-[#1a2333] bg-[#060a10] px-2 py-1">
            <div className="flex min-w-0 items-center gap-1.5">
              <span
                className={`truncate font-lcd text-[9px] font-semibold ${
                  mirrorsLine1
                    ? 'text-amber-300/85'
                    : activeWt
                      ? 'text-fuchsia-300'
                      : 'text-slate-500'
                }`}
                title={
                  activeWt
                    ? `${activeWt.name} (${activeWt.numFrames} frames × 2048 samples)`
                    : 'No WAV loaded'
                }
              >
                {mirrorsLine1
                  ? "1+1' MIRRORS LINE 1"
                  : activeWt
                    ? `${activeWt.name} (${activeWt.numFrames}F)`
                    : 'NO WAV LOADED'}
              </span>
            </div>
            <span className="shrink-0 font-lcd text-[8.5px] font-bold text-cyan-400/80 whitespace-nowrap">
              {l1Tag} · {l2Tag}
            </span>
          </div>
        </div>

        {/* Wavetable Frame Position Morph Knob */}
        <div className="shrink-0 border-l border-[#1c2638] pl-2">
          <RotaryKnob
            label="WT POS"
            value={activePos}
            min={0}
            max={1}
            step={0.005}
            defaultValue={0}
            size={38}
            disabled={!isWtActive || mirrorsLine1}
            displayValue={activePos.toFixed(2)}
            sublabel={frameSublabel}
            onChange={(val) => onChangeWtPosition(editingLine, val)}
          />
        </div>
      </div>
    </div>
  );
};
