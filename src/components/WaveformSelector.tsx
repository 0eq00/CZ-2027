import React from 'react';

interface WaveformOption {
  id: number; // 1..8 authentic Casio CZ-1 panel waveforms
  shortLabel: string;
  label: string;
  path: string;
  isReso?: boolean;
}

const WAVE_OPTIONS: WaveformOption[] = [
  {
    id: 1,
    shortLabel: 'SAW',
    label: '1: Sawtooth',
    path: 'M 2 15 L 2 5 L 22 15 L 22 5',
  },
  {
    id: 2,
    shortLabel: 'SQR',
    label: '2: Square',
    path: 'M 2 15 L 2 5 L 12 5 L 12 15 L 22 15 L 22 5',
  },
  {
    id: 3,
    shortLabel: 'PLS',
    label: '3: Pulse',
    path: 'M 2 15 L 2 5 L 7 5 L 7 15 L 17 15 L 17 5 L 22 5 L 22 15',
  },
  {
    id: 4,
    shortLabel: 'D.SIN',
    label: '4: Double Sine',
    path: 'M 2 10 Q 4.5 3 7 10 T 12 10 T 17 10 T 22 10',
  },
  {
    id: 5,
    shortLabel: 'SAW-P',
    label: '5: Saw-Pulse',
    path: 'M 2 15 L 2 5 L 12 15 L 12 5 L 16 5 L 16 15 L 22 15',
  },
  {
    id: 6,
    shortLabel: 'RES I',
    label: '6: Resonance I (Saw Window)',
    path: 'M 2 10 L 4.5 3.5 L 7 16 L 9.5 5.5 L 12 14 L 14.5 7.5 L 17 12.2 L 19.5 9.2 L 22 10',
    isReso: true,
  },
  {
    id: 7,
    shortLabel: 'RES II',
    label: '7: Resonance II (Triangle Window)',
    path: 'M 2 10 L 4.5 8 L 7 13.5 L 9.5 4.5 L 12 16 L 14.5 4.5 L 17 13.5 L 19.5 8 L 22 10',
    isReso: true,
  },
  {
    id: 8,
    shortLabel: 'RES III',
    label: '8: Resonance III (Trapezoid Window)',
    path: 'M 2 10 L 4.5 4 L 7 16 L 9.5 4 L 12 16 L 14.5 5.5 L 17 13.5 L 19.5 8.5 L 22 10',
    isReso: true,
  },
];

interface WaveformRowProps {
  rowLabel: string;
  selectedWave: number; // 1..8 (or 0 for OFF on second wave)
  allowOff?: boolean;
  disableReso?: boolean;
  onSelect: (panelWave: number) => void;
}

export const WaveformRow: React.FC<WaveformRowProps> = ({
  rowLabel,
  selectedWave,
  allowOff = false,
  disableReso = false,
  onSelect,
}) => {
  return (
    <div className="flex flex-col gap-1">
      <div className="flex items-center justify-between">
        <span className="font-display text-[9.5px] font-bold tracking-[0.12em] text-slate-400 uppercase">
          {rowLabel}
        </span>
        {allowOff && (
          <button
            type="button"
            onClick={() => onSelect(0)}
            className={`rounded border px-1.5 py-[1px] font-lcd text-[8.5px] font-bold tracking-wider transition-colors cursor-pointer ${
              selectedWave === 0
                ? 'border-cyan-400/70 bg-cyan-950/60 text-cyan-200'
                : 'border-[#253042] bg-[#10151f] text-slate-500 hover:text-slate-300'
            }`}
          >
            OFF
          </button>
        )}
      </div>

      <div className="grid grid-cols-8 gap-1">
        {WAVE_OPTIONS.map((w) => {
          const isActive = selectedWave === w.id;
          const isDisabled = Boolean(disableReso && w.isReso);
          return (
            <div key={w.id} className="flex flex-col items-center gap-0.5">
              <div
                className={`h-[3px] w-full rounded-xs transition-all ${
                  isActive
                    ? 'bg-cyan-400 shadow-[0_0_7px_rgba(34,211,238,0.85)]'
                    : 'bg-[#1a2230]'
                }`}
              />
              <button
                type="button"
                disabled={isDisabled}
                onClick={() => {
                  if (allowOff && isActive) onSelect(0);
                  else onSelect(w.id);
                }}
                title={
                  isDisabled
                    ? `${w.label} (Hardware limit: only one Resonance waveform per DCO)`
                    : `${w.label}${allowOff ? ' (click active to set OFF)' : ''}`
                }
                className={`flex h-9 w-full flex-col items-center justify-center gap-0.5 rounded border px-0.5 transition-all focus-visible:outline-none focus-visible:ring-1 focus-visible:ring-cyan-400 ${
                  isDisabled
                    ? 'border-[#1b2230] bg-[#0b0f17] text-slate-700 cursor-not-allowed opacity-45'
                    : isActive
                      ? 'border-cyan-400/80 bg-cyan-950/55 text-cyan-200 shadow-[inset_0_0_10px_rgba(34,211,238,0.22)] cursor-pointer'
                      : 'border-[#253042] bg-[#10151f] text-slate-400 hover:border-slate-500 hover:text-slate-200 cursor-pointer'
                }`}
              >
                <svg viewBox="0 0 24 20" className="h-3.5 w-5" fill="none">
                  <path
                    d={w.path}
                    stroke="currentColor"
                    strokeWidth="1.6"
                    strokeLinecap="round"
                    strokeLinejoin="round"
                  />
                </svg>
                <span className="font-lcd text-[7.5px] leading-none tracking-tight">
                  {w.shortLabel}
                </span>
              </button>
            </div>
          );
        })}
      </div>
    </div>
  );
};

interface VibratoWaveSelectorProps {
  wave: number; // 1=Tri, 2=SawUp, 3=SawDown, 4=Square
  onSelect: (wave: number) => void;
}

const VIB_WAVE_OPTIONS = [
  { id: 1, label: 'Triangle', short: 'TRI', path: 'M 2 10 L 7 4 L 17 16 L 22 10' },
  { id: 2, label: 'Saw Up', short: 'SAW+', path: 'M 2 15 L 12 5 L 12 15 L 22 5' },
  { id: 3, label: 'Saw Down', short: 'SAW-', path: 'M 2 5 L 12 15 L 12 5 L 22 15' },
  { id: 4, label: 'Square', short: 'SQR', path: 'M 2 15 L 2 5 L 12 5 L 12 15 L 22 15 L 22 5' },
];

export const VibratoWaveSelector: React.FC<VibratoWaveSelectorProps> = ({ wave, onSelect }) => {
  return (
    <div className="grid grid-cols-4 gap-1">
      {VIB_WAVE_OPTIONS.map((opt) => {
        const isActive = wave === opt.id;
        return (
          <button
            key={opt.id}
            type="button"
            onClick={() => onSelect(opt.id)}
            title={`Vibrato LFO: ${opt.label}`}
            className={`flex h-7 items-center justify-center gap-1 rounded border px-1 transition-all cursor-pointer focus-visible:outline-none focus-visible:ring-1 focus-visible:ring-cyan-400 ${
              isActive
                ? 'border-cyan-400/80 bg-cyan-950/55 text-cyan-200 shadow-[inset_0_0_8px_rgba(34,211,238,0.2)]'
                : 'border-[#253042] bg-[#10151f] text-slate-400 hover:border-slate-500 hover:text-slate-200'
            }`}
          >
            <svg viewBox="0 0 24 20" className="h-3.5 w-4 shrink-0" fill="none">
              <path
                d={opt.path}
                stroke="currentColor"
                strokeWidth="1.6"
                strokeLinecap="round"
                strokeLinejoin="round"
              />
            </svg>
            <span className="font-lcd text-[8px] font-bold tracking-tight">{opt.short}</span>
          </button>
        );
      })}
    </div>
  );
};
