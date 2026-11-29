import React, { useCallback, useMemo, useRef } from 'react';

interface PianoKeyboardProps {
  activeNotes: Set<number>;
  onNoteOn: (note: number, velocity: number) => void;
  onNoteOff: (note: number) => void;
}

const START_MIDI = 12; // C0
const END_MIDI = 96; // C7 (85 keys, matching C0..C7)

const BLACK_NOTE_OFFSETS = new Set([1, 3, 6, 8, 10]);

interface KeyInfo {
  midi: number;
  isBlack: boolean;
  label?: string;
  whiteIndex: number; // position among white keys
}

export const PianoKeyboard: React.FC<PianoKeyboardProps> = ({
  activeNotes,
  onNoteOn,
  onNoteOff,
}) => {
  const pointerDownRef = useRef(false);
  const currentPointerNoteRef = useRef<number | null>(null);

  const { whiteKeys, blackKeys } = useMemo(() => {
    const whites: KeyInfo[] = [];
    const blacks: KeyInfo[] = [];
    let whiteIdx = 0;

    for (let midi = START_MIDI; midi <= END_MIDI; midi++) {
      const pc = midi % 12;
      const isBlack = BLACK_NOTE_OFFSETS.has(pc);
      if (isBlack) {
        blacks.push({ midi, isBlack: true, whiteIndex: whiteIdx - 1 });
      } else {
        const oct = Math.floor(midi / 12) - 1;
        whites.push({
          midi,
          isBlack: false,
          label: pc === 0 ? `C${oct}` : undefined,
          whiteIndex: whiteIdx,
        });
        whiteIdx++;
      }
    }
    return { whiteKeys: whites, blackKeys: blacks };
  }, []);

  const calcVelocity = (e: React.PointerEvent<HTMLButtonElement>) => {
    const rect = e.currentTarget.getBoundingClientRect();
    const relY = Math.max(0.15, Math.min(1, (e.clientY - rect.top) / rect.height));
    return Math.round(62 + relY * 62);
  };

  const triggerNote = useCallback(
    (midi: number, velocity: number) => {
      if (currentPointerNoteRef.current === midi) return;
      if (currentPointerNoteRef.current !== null) {
        onNoteOff(currentPointerNoteRef.current);
      }
      currentPointerNoteRef.current = midi;
      onNoteOn(midi, velocity);
    },
    [onNoteOn, onNoteOff]
  );

  const releaseCurrent = useCallback(() => {
    pointerDownRef.current = false;
    if (currentPointerNoteRef.current !== null) {
      onNoteOff(currentPointerNoteRef.current);
      currentPointerNoteRef.current = null;
    }
  }, [onNoteOff]);

  const whiteCount = whiteKeys.length;

  return (
    <div
      className="relative w-full select-none overflow-hidden rounded-b-md border-t border-[#2b3444] bg-[#0c0f15] px-1 pt-1 pb-1.5"
      onPointerUp={releaseCurrent}
      onPointerLeave={releaseCurrent}
      onPointerCancel={releaseCurrent}
    >
      <div className="relative flex h-[92px] w-full">
        {/* White Keys */}
        {whiteKeys.map((k) => {
          const isActive = activeNotes.has(k.midi);
          return (
            <button
              key={k.midi}
              type="button"
              aria-label={`MIDI Note ${k.midi}`}
              onPointerDown={(e) => {
                e.preventDefault();
                pointerDownRef.current = true;
                triggerNote(k.midi, calcVelocity(e));
              }}
              onPointerEnter={(e) => {
                if (pointerDownRef.current) {
                  triggerNote(k.midi, calcVelocity(e));
                }
              }}
              className={`relative flex-1 h-full border-r border-slate-300/90 last:border-r-0 rounded-b-[3px] transition-colors cursor-pointer focus:outline-none ${
                isActive
                  ? 'bg-gradient-to-b from-cyan-300 to-cyan-100 shadow-[inset_0_-3px_8px_rgba(6,182,212,0.45)]'
                  : 'bg-gradient-to-b from-[#eef2f6] via-white to-[#e6ebf1] hover:from-cyan-50 hover:to-slate-100'
              }`}
            >
              {k.label && (
                <span
                  className={`pointer-events-none absolute bottom-1 left-1/2 -translate-x-1/2 font-lcd text-[9px] font-bold ${
                    isActive ? 'text-cyan-950' : 'text-slate-600'
                  }`}
                >
                  {k.label}
                </span>
              )}
            </button>
          );
        })}

        {/* Black Keys Overlay */}
        {blackKeys.map((k) => {
          const isActive = activeNotes.has(k.midi);
          const leftPct = ((k.whiteIndex + 0.66) / whiteCount) * 100;
          const widthPct = (0.68 / whiteCount) * 100;
          return (
            <button
              key={k.midi}
              type="button"
              aria-label={`MIDI Note ${k.midi}`}
              onPointerDown={(e) => {
                e.preventDefault();
                e.stopPropagation();
                pointerDownRef.current = true;
                triggerNote(k.midi, calcVelocity(e));
              }}
              onPointerEnter={(e) => {
                if (pointerDownRef.current) {
                  e.stopPropagation();
                  triggerNote(k.midi, calcVelocity(e));
                }
              }}
              style={{ left: `${leftPct}%`, width: `${widthPct}%` }}
              className={`absolute top-0 z-10 h-[60%] rounded-b-[3px] border border-t-0 border-black/80 transition-colors cursor-pointer focus:outline-none ${
                isActive
                  ? 'bg-gradient-to-b from-cyan-500 to-cyan-700 shadow-[0_0_10px_rgba(34,211,238,0.65)]'
                  : 'bg-gradient-to-b from-[#1c222d] via-[#11151d] to-[#080a0f] hover:from-[#293242] shadow-[0_3px_4px_rgba(0,0,0,0.65)]'
              }`}
            />
          );
        })}
      </div>
    </div>
  );
};
