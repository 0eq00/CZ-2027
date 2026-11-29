import React, { useMemo, useRef, useState } from 'react';
import {
  ActiveEnvelopeKey,
  EnvelopeDef,
  clamp,
  dcaLevelToSysex,
  dcaRateToSysex,
  dcoLevelToSysex,
  dcoRateToSysex,
  dcwLevelToSysex,
  dcwRateToSysex,
  sysexToDcaLevel,
  sysexToDcaRate,
  sysexToDcoLevel,
  sysexToDcoRate,
  sysexToDcwLevel,
  sysexToDcwRate,
} from '../synth/types';
import { InlineNumber } from './InlineNumber';

interface EnvelopeEditorProps {
  activeEnvKey: ActiveEnvelopeKey;
  envelope: EnvelopeDef;
  onSelectEnvKey: (key: ActiveEnvelopeKey) => void;
  onChangeEnvelope: (next: EnvelopeDef) => void;
}

const ENV_TABS: Array<{ key: ActiveEnvelopeKey; label: string }> = [
  { key: 'dco1', label: 'DCO 1' },
  { key: 'dcw1', label: 'DCW 1' },
  { key: 'dca1', label: 'DCA 1' },
  { key: 'dco2', label: 'DCO 2' },
  { key: 'dcw2', label: 'DCW 2' },
  { key: 'dca2', label: 'DCA 2' },
];

export const EnvelopeEditor: React.FC<EnvelopeEditorProps> = ({
  activeEnvKey,
  envelope,
  onSelectEnvKey,
  onChangeEnvelope,
}) => {
  const svgRef = useRef<SVGSVGElement>(null);
  const [selectedStep, setSelectedStep] = useState<number>(0);
  const [draggingIdx, setDraggingIdx] = useState<number | null>(null);
  const dragStartRef = useRef<{ x: number; y: number; rate: number; level: number }>({
    x: 0,
    y: 0,
    rate: 50,
    level: 50,
  });

  const kind = activeEnvKey.startsWith('dca') ? 'dca' : activeEnvKey.startsWith('dcw') ? 'dcw' : 'dco';

  const toPanelRate = (b: number) =>
    kind === 'dca' ? sysexToDcaRate(b) : kind === 'dcw' ? sysexToDcwRate(b) : sysexToDcoRate(b);
  const toSysexRate = (r: number) =>
    kind === 'dca' ? dcaRateToSysex(r) : kind === 'dcw' ? dcwRateToSysex(r) : dcoRateToSysex(r);
  const toPanelLevel = (b: number) =>
    kind === 'dca' ? sysexToDcaLevel(b) : kind === 'dcw' ? sysexToDcwLevel(b) : sysexToDcoLevel(b);
  const toSysexLevel = (l: number) =>
    kind === 'dca' ? dcaLevelToSysex(l) : kind === 'dcw' ? dcwLevelToSysex(l) : dcoLevelToSysex(l);

  const width = 400;
  const height = 142;
  const padX = 24;
  const padTop = 24;
  const padBottom = 14;
  const plotW = width - padX * 2;
  const plotH = height - padTop - padBottom;

  const panelSteps = useMemo(
    () =>
      envelope.steps.map((st, i) => ({
        rate: toPanelRate(st.rate),
        level: i === envelope.end ? 0 : toPanelLevel(st.level),
      })),
    [envelope, kind]
  );

  const points = useMemo(() => {
    return panelSteps.map((st, i) => {
      const x = padX + (i / 7) * plotW;
      const y = padTop + (1 - clamp(st.level, 0, 99) / 99) * plotH;
      return { x, y, rate: st.rate, level: st.level, active: i <= envelope.end };
    });
  }, [panelSteps, envelope.end, plotW, plotH]);

  const activePoints = points.slice(0, envelope.end + 1);

  const polylinePath = useMemo(() => {
    if (activePoints.length === 0) return '';
    return activePoints.map((p, i) => `${i === 0 ? 'M' : 'L'} ${p.x.toFixed(1)} ${p.y.toFixed(1)}`).join(' ');
  }, [activePoints]);

  const areaPath = useMemo(() => {
    if (activePoints.length === 0) return '';
    const baseY = padTop + plotH;
    const first = activePoints[0];
    const last = activePoints[activePoints.length - 1];
    return `${polylinePath} L ${last.x.toFixed(1)} ${baseY} L ${first.x.toFixed(1)} ${baseY} Z`;
  }, [polylinePath, activePoints, plotH]);

  const updateStepValues = (idx: number, nextRate: number, nextLevel: number) => {
    const safeRate = clamp(Math.round(nextRate), 0, 99);
    const nextEnd = idx > envelope.end ? idx : envelope.end;
    const safeLevel = idx === nextEnd ? 0 : clamp(Math.round(nextLevel), 0, 99);

    const nextSteps = envelope.steps.map((st, i) =>
      i === idx
        ? {
            ...st,
            rate: toSysexRate(safeRate),
            level: i === nextEnd ? 0 : toSysexLevel(safeLevel),
          }
        : st
    );

    onChangeEnvelope({
      ...envelope,
      end: nextEnd,
      steps: nextSteps,
    });
  };

  const handleNodePointerDown = (idx: number, e: React.PointerEvent<SVGGElement>) => {
    e.stopPropagation();
    e.currentTarget.setPointerCapture(e.pointerId);
    setSelectedStep(idx);
    setDraggingIdx(idx);
    dragStartRef.current = {
      x: e.clientX,
      y: e.clientY,
      rate: panelSteps[idx].rate,
      level: panelSteps[idx].level,
    };
  };

  const handleNodePointerMove = (idx: number, e: React.PointerEvent<SVGGElement>) => {
    if (draggingIdx !== idx) return;
    const dx = e.clientX - dragStartRef.current.x;
    const dy = dragStartRef.current.y - e.clientY;

    const nextRate = clamp(Math.round(dragStartRef.current.rate + dx * 0.6), 0, 99);
    const nextLevel = idx === envelope.end ? 0 : clamp(Math.round(dragStartRef.current.level + dy * 0.85), 0, 99);
    updateStepValues(idx, nextRate, nextLevel);
  };

  const handleNodePointerUp = (idx: number, e: React.PointerEvent<SVGGElement>) => {
    if (draggingIdx !== idx) return;
    if (e.currentTarget.hasPointerCapture(e.pointerId)) {
      e.currentTarget.releasePointerCapture(e.pointerId);
    }
    setDraggingIdx(null);
  };

  const toggleSustainForSelected = () => {
    const st = clamp(selectedStep, 0, envelope.end);
    const nextSus = envelope.sustain === st ? -1 : st;
    onChangeEnvelope({
      ...envelope,
      sustain: nextSus,
      steps: envelope.steps.map((s, i) => ({ ...s, sustain: i === nextSus })),
    });
  };

  const setEndForSelected = () => {
    const st = clamp(selectedStep, 1, 7);
    const nextSus = envelope.sustain > st ? -1 : envelope.sustain;
    onChangeEnvelope({
      ...envelope,
      end: st,
      sustain: nextSus,
      steps: envelope.steps.map((s, i) => ({
        ...s,
        level: i === st ? 0 : s.level,
        sustain: i === nextSus,
      })),
    });
  };

  const selStepData = panelSteps[selectedStep] ?? { rate: 0, level: 0 };
  const isSelEnd = selectedStep === envelope.end;

  return (
    <div className="flex flex-col rounded-md border border-[#232d3d] bg-[#0c1119] p-2.5">
      {/* Header Row */}
      <div className="mb-1.5 flex items-center justify-between gap-1.5">
        <span className="font-display text-[10px] font-bold tracking-[0.12em] text-slate-300 uppercase whitespace-nowrap">
          8-STEP ENVELOPE (RATE / LEVEL)
        </span>
        <div className="flex items-center gap-1">
          <button
            type="button"
            onClick={toggleSustainForSelected}
            title="Toggle CZ-1 Sustain Point on selected step"
            className={`rounded border px-1.5 py-0.5 text-[9px] font-bold tracking-wider transition-colors cursor-pointer ${
              envelope.sustain === selectedStep
                ? 'border-cyan-400 bg-cyan-500/25 text-cyan-200'
                : 'border-[#273346] bg-[#131a25] text-slate-400 hover:text-cyan-300'
            }`}
          >
            SUS
          </button>
          <button
            type="button"
            onClick={setEndForSelected}
            title="Set CZ-1 End Point to selected step"
            className={`rounded border px-1.5 py-0.5 text-[9px] font-bold tracking-wider transition-colors cursor-pointer ${
              envelope.end === selectedStep
                ? 'border-cyan-400 bg-cyan-500/25 text-cyan-200'
                : 'border-[#273346] bg-[#131a25] text-slate-400 hover:text-cyan-300'
            }`}
          >
            END
          </button>
        </div>
      </div>

      {/* 6 Authentic Envelope Target Tabs (DCO1/DCW1/DCA1/DCO2/DCW2/DCA2) */}
      <div className="mb-2 grid grid-cols-6 gap-1 rounded bg-[#080c12] p-0.5 border border-[#1a2230]">
        {ENV_TABS.map((tab) => {
          const isActive = activeEnvKey === tab.key;
          return (
            <button
              key={tab.key}
              type="button"
              onClick={() => {
                onSelectEnvKey(tab.key);
                setSelectedStep(0);
              }}
              className={`rounded py-0.5 text-[9px] font-bold tracking-wider transition-colors cursor-pointer whitespace-nowrap ${
                isActive
                  ? 'bg-cyan-500/25 text-cyan-200 border border-cyan-400/50'
                  : 'text-slate-400 hover:text-slate-200 border border-transparent'
              }`}
            >
              {tab.label}
            </button>
          );
        })}
      </div>

      {/* Interactive SVG Envelope Plot */}
      <div className="relative rounded border border-[#1a2433] bg-[#070d14] overflow-hidden">
        <svg
          ref={svgRef}
          viewBox={`0 0 ${width} ${height}`}
          className="block h-[134px] w-full select-none"
        >
          <defs>
            <linearGradient id="envFillGrad" x1="0" y1="0" x2="0" y2="1">
              <stop offset="0%" stopColor="#22d3ee" stopOpacity="0.28" />
              <stop offset="100%" stopColor="#06b6d4" stopOpacity="0.02" />
            </linearGradient>
          </defs>

          {/* Horizontal Grid Lines */}
          {[0, 0.25, 0.5, 0.75, 1].map((frac, idx) => {
            const y = padTop + frac * plotH;
            return (
              <line
                key={`h-${idx}`}
                x1={8}
                y1={y}
                x2={width - 8}
                y2={y}
                stroke="#162231"
                strokeWidth="1"
              />
            );
          })}

          {/* Vertical Step Grid Lines */}
          {points.map((p, i) => (
            <line
              key={`v-${i}`}
              x1={p.x}
              y1={10}
              x2={p.x}
              y2={height - 6}
              stroke={i === selectedStep ? '#1e3a4c' : '#131d2b'}
              strokeWidth="1"
              strokeDasharray={i === envelope.sustain ? '3 2' : undefined}
            />
          ))}

          {/* Filled area under active curve */}
          {areaPath && <path d={areaPath} fill="url(#envFillGrad)" />}

          {/* Inactive trailing steps line */}
          {envelope.end < 7 && (
            <path
              d={points
                .slice(envelope.end)
                .map((p, i) => `${i === 0 ? 'M' : 'L'} ${p.x.toFixed(1)} ${p.y.toFixed(1)}`)
                .join(' ')}
              fill="none"
              stroke="#243447"
              strokeWidth="1.5"
              strokeDasharray="3 3"
            />
          )}

          {/* Active Envelope Curve */}
          {polylinePath && (
            <path
              d={polylinePath}
              fill="none"
              stroke="#22d3ee"
              strokeWidth="2.2"
              strokeLinejoin="round"
              style={{ filter: 'drop-shadow(0 0 5px rgba(34,211,238,0.65))' }}
            />
          )}

          {/* SUSTAIN Tag */}
          {envelope.sustain >= 0 && envelope.sustain <= envelope.end && (() => {
            const sp = points[envelope.sustain];
            const tagY = Math.max(4, sp.y - 24);
            return (
              <g transform={`translate(${clamp(sp.x, 36, width - 36)}, ${tagY})`}>
                <rect x="-24" y="0" width="48" height="13" rx="2.5" fill="#0891b2" stroke="#67e8f9" strokeWidth="0.8" />
                <text
                  x="0"
                  y="9.5"
                  textAnchor="middle"
                  fill="#ecfeff"
                  fontSize="7.5"
                  fontWeight="700"
                  letterSpacing="0.06em"
                >
                  SUSTAIN
                </text>
              </g>
            );
          })()}

          {/* END Tag */}
          {(() => {
            const ep = points[envelope.end];
            const tagY = Math.max(4, ep.y - 24);
            return (
              <g transform={`translate(${clamp(ep.x, 24, width - 24)}, ${tagY})`}>
                <rect x="-15" y="0" width="30" height="13" rx="2.5" fill="#0e7490" stroke="#67e8f9" strokeWidth="0.8" />
                <text
                  x="0"
                  y="9.5"
                  textAnchor="middle"
                  fill="#ecfeff"
                  fontSize="7.5"
                  fontWeight="700"
                  letterSpacing="0.06em"
                >
                  END
                </text>
              </g>
            );
          })()}

          {/* Draggable Step Nodes 1..8 */}
          {points.map((p, idx) => {
            const isSel = selectedStep === idx;
            const isAct = idx <= envelope.end;
            return (
              <g
                key={idx}
                transform={`translate(${p.x}, ${p.y})`}
                onPointerDown={(e) => handleNodePointerDown(idx, e)}
                onPointerMove={(e) => handleNodePointerMove(idx, e)}
                onPointerUp={(e) => handleNodePointerUp(idx, e)}
                className="cursor-grab active:cursor-grabbing"
              >
                <circle
                  r={isSel ? 11.5 : 9.5}
                  fill={isAct ? (isSel ? '#083344' : '#0b1c26') : '#0f1621'}
                  stroke={isAct ? (isSel ? '#67e8f9' : '#22d3ee') : '#334155'}
                  strokeWidth={isSel ? 2 : 1.5}
                  style={isAct ? { filter: 'drop-shadow(0 0 4px rgba(34,211,238,0.5))' } : undefined}
                />
                <text
                  y="3.2"
                  textAnchor="middle"
                  fill={isAct ? '#cffafe' : '#64748b'}
                  fontSize="9"
                  fontWeight="700"
                  className="pointer-events-none font-lcd"
                >
                  {idx + 1}
                </text>
              </g>
            );
          })}
        </svg>
      </div>

      {/* Authentic CZ-1 Step Readout Matrix (R1/L1 .. R8/L8) */}
      <div className="mt-1.5 grid grid-cols-8 gap-0.5 text-center font-lcd">
        {panelSteps.map((st, idx) => {
          const isSel = idx === selectedStep;
          const isAct = idx <= envelope.end;
          return (
            <button
              key={idx}
              type="button"
              onClick={() => setSelectedStep(idx)}
              className={`flex flex-col items-center rounded py-0.5 transition-colors cursor-pointer ${
                isSel
                  ? 'bg-cyan-950/60 border border-cyan-500/40 text-cyan-200'
                  : isAct
                    ? 'text-slate-300 hover:bg-slate-800/40 border border-transparent'
                    : 'text-slate-600 border border-transparent'
              }`}
            >
              <span className="text-[8.5px] leading-tight text-slate-400">
                R{idx + 1}{' '}
                <span className={isAct ? 'text-cyan-300' : 'text-slate-600'}>
                  {String(st.rate).padStart(2, '0')}
                </span>
              </span>
              <span className="text-[8.5px] leading-tight text-slate-400">
                L{idx + 1}{' '}
                <span className={isAct ? 'text-slate-200' : 'text-slate-600'}>
                  {String(st.level).padStart(2, '0')}
                </span>
              </span>
            </button>
          );
        })}
      </div>

      {/* Selected Step Precision Rate/Level Controls */}
      <div className="mt-1.5 flex items-center justify-between gap-2 rounded border border-[#1a2433] bg-[#080d14] px-2 py-1">
        <span className="font-lcd text-[9.5px] font-bold text-cyan-300 whitespace-nowrap">
          STEP {selectedStep + 1}
        </span>
        <div className="flex flex-1 items-center gap-1.5">
          <span className="font-lcd text-[9px] text-slate-400">RATE</span>
          <input
            type="range"
            aria-label={`Step ${selectedStep + 1} Rate`}
            min={0}
            max={99}
            step={1}
            value={selStepData.rate}
            onChange={(e) => updateStepValues(selectedStep, Number(e.target.value), selStepData.level)}
            className="cz-slider flex-1 min-w-0"
          />
          <InlineNumber
            value={selStepData.rate}
            min={0}
            max={99}
            step={1}
            mode="integer"
            displayText={String(selStepData.rate).padStart(2, '0')}
            ariaLabel={`Step ${selectedStep + 1} Rate`}
            onChange={(v) => updateStepValues(selectedStep, v, selStepData.level)}
            className="w-6 text-right font-lcd text-[9.5px] font-bold text-cyan-200 rounded hover:bg-cyan-950/50"
            inputClassName="h-4 w-7 text-[9.5px] font-bold"
          />
        </div>
        <div className="flex flex-1 items-center gap-1.5">
          <span className="font-lcd text-[9px] text-slate-400">LVL</span>
          <input
            type="range"
            aria-label={`Step ${selectedStep + 1} Level`}
            min={0}
            max={99}
            step={1}
            disabled={isSelEnd}
            value={selStepData.level}
            onChange={(e) => updateStepValues(selectedStep, selStepData.rate, Number(e.target.value))}
            className={`cz-slider flex-1 min-w-0 ${isSelEnd ? 'opacity-40 cursor-not-allowed' : ''}`}
          />
          <InlineNumber
            value={selStepData.level}
            min={0}
            max={99}
            step={1}
            mode="integer"
            disabled={isSelEnd}
            displayText={String(selStepData.level).padStart(2, '0')}
            ariaLabel={`Step ${selectedStep + 1} Level`}
            onChange={(v) => updateStepValues(selectedStep, selStepData.rate, v)}
            className={`w-6 text-right font-lcd text-[9.5px] font-bold rounded ${
              isSelEnd ? 'text-slate-500' : 'text-slate-200 hover:bg-cyan-950/50'
            }`}
            inputClassName="h-4 w-7 text-[9.5px] font-bold"
          />
        </div>
      </div>
    </div>
  );
};
