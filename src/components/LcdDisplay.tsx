import React, { useEffect, useRef } from 'react';
import {
  CZ1PresetDef,
  EffectSettings,
  LcdScreenMode,
  SOLO_TRIGGER_MODES,
  UnisonSettings,
  VibratoDef,
  clamp,
} from '../synth/types';
import { InlineNumber } from './InlineNumber';

interface LcdDisplayProps {
  preset: CZ1PresetDef;
  vibrato: VibratoDef;
  effect: EffectSettings;
  unison: UnisonSettings;
  activeVoices: number;
  screen: LcdScreenMode;
  mwPage: number;
  unisonPage: number;
  flashMessage: { line1: string; line2: string } | null;
  onChangeName: (name: string) => void;
  onChangeEffect: (patch: Partial<EffectSettings>) => void;
  onChangeUnison: (patch: Partial<UnisonSettings>) => void;
  onChangeVibrato: (patch: Partial<VibratoDef>) => void;
  onChangeMwPage: (page: number) => void;
  onChangeUnisonPage: (page: number) => void;
  onCloseScreen: () => void;
}

const fmt2 = (n: number) => String(clamp(Math.round(n), 0, 99)).padStart(2, '0');
const VIB_WAVES = ['', 'TRI', 'SAW+', 'SAW-', 'SQR'];

export const LcdDisplay: React.FC<LcdDisplayProps> = ({
  preset,
  vibrato,
  effect,
  unison,
  activeVoices,
  screen,
  mwPage,
  unisonPage,
  flashMessage,
  onChangeName,
  onChangeEffect,
  onChangeUnison,
  onChangeVibrato,
  onChangeMwPage,
  onChangeUnisonPage,
  onCloseScreen,
}) => {
  const inputRef = useRef<HTMLInputElement>(null);

  useEffect(() => {
    if (screen === 'name') {
      inputRef.current?.focus();
      inputRef.current?.select();
    }
  }, [screen]);

  const uniTag = unison.voices > 1 ? ` U${unison.voices}` : '';
  const soloModeInfo = SOLO_TRIGGER_MODES[clamp(Math.round(effect.soloTriggerMode ?? 0), 0, 2)];
  const voiceSuffix = effect.soloOn
    ? `/ ${unison.voices} MONO${uniTag} [${soloModeInfo.shortLabel}]`
    : preset.lineMode === 0 || preset.lineMode === 1
      ? `/ 64 SINGLE${uniTag}`
      : `/ 64 DUAL${uniTag}`;

  // Render content for active LCD mode
  const renderBody = () => {
    if (flashMessage) {
      return (
        <div className="flex flex-col justify-center gap-1.5 py-0.5">
          <div className="font-lcd text-[15px] font-bold tracking-[0.22em] text-cyan-200 uppercase">
            {flashMessage.line1}
          </div>
          <div className="font-lcd text-[15px] font-bold tracking-[0.22em] text-cyan-400 uppercase">
            {flashMessage.line2}
          </div>
        </div>
      );
    }

    if (screen === 'name') {
      return (
        <div className="flex flex-col gap-1">
          <div className="flex items-center justify-between">
            <span className="font-lcd text-[13px] font-bold tracking-[0.2em] text-cyan-300">
              NAME {preset.slot}
            </span>
            <button
              type="button"
              onClick={onCloseScreen}
              className="rounded border border-cyan-500/50 bg-cyan-950/60 px-1.5 py-0.5 text-[9px] font-bold tracking-wider text-cyan-200 hover:bg-cyan-900/70 cursor-pointer"
            >
              DONE
            </button>
          </div>
          <input
            ref={inputRef}
            type="text"
            maxLength={16}
            value={preset.name}
            onChange={(e) => onChangeName(e.target.value.toUpperCase().replace(/[^A-Z0-9 .\-/]/g, ''))}
            onKeyDown={(e) => {
              e.stopPropagation();
              if (e.key === 'Enter' || e.key === 'Escape') onCloseScreen();
            }}
            className="w-full rounded border border-cyan-400/60 bg-[#011116] px-2 py-0.5 font-lcd text-[15px] font-bold tracking-[0.2em] text-cyan-100 uppercase focus:outline-none focus:border-cyan-300"
          />
        </div>
      );
    }

    if (screen === 'effect_portamento') {
      return (
        <div className="flex flex-col gap-1">
          <div className="flex items-center justify-between">
            <span className="font-lcd text-[13px] font-bold tracking-[0.18em] text-cyan-300">
              PORTAMENTO
            </span>
            <button
              type="button"
              onClick={onCloseScreen}
              className="text-[9px] font-bold tracking-wider text-cyan-400/80 hover:text-cyan-200 cursor-pointer"
            >
              HOME
            </button>
          </div>
          <div className="flex items-center justify-between gap-2 font-lcd text-[12px] text-cyan-200">
            <div className="flex items-center gap-1.5">
              <span className="text-cyan-400/80">SWEEP:</span>
              <button
                type="button"
                onClick={() => onChangeEffect({ portamentoSweep: effect.portamentoSweep === 0 ? 1 : 0 })}
                className="rounded border border-cyan-500/40 bg-cyan-950/60 px-1.5 py-0.5 text-[11px] hover:bg-cyan-900/60 cursor-pointer"
              >
                {effect.portamentoSweep === 0 ? '0 (FIX)' : '1 (VAR)'}
              </button>
            </div>
            <div className="flex items-center gap-1">
              <span className="text-cyan-400/80">TIME:</span>
              <button
                type="button"
                onClick={() => onChangeEffect({ portamentoTime: clamp(effect.portamentoTime - 5, 0, 99) })}
                className="h-5 w-5 rounded border border-cyan-500/40 bg-cyan-950/60 text-xs hover:bg-cyan-900/60 cursor-pointer"
              >
                -
              </button>
              <span className="w-6 text-center font-bold">{fmt2(effect.portamentoTime)}</span>
              <button
                type="button"
                onClick={() => onChangeEffect({ portamentoTime: clamp(effect.portamentoTime + 5, 0, 99) })}
                className="h-5 w-5 rounded border border-cyan-500/40 bg-cyan-950/60 text-xs hover:bg-cyan-900/60 cursor-pointer"
              >
                +
              </button>
            </div>
          </div>
        </div>
      );
    }

    if (screen === 'effect_glide') {
      const sign = effect.glideNote >= 0 ? '+' : '-';
      return (
        <div className="flex flex-col gap-1">
          <div className="flex items-center justify-between">
            <span className="font-lcd text-[13px] font-bold tracking-[0.18em] text-cyan-300">
              GLIDE
            </span>
            <button
              type="button"
              onClick={onCloseScreen}
              className="text-[9px] font-bold tracking-wider text-cyan-400/80 hover:text-cyan-200 cursor-pointer"
            >
              HOME
            </button>
          </div>
          <div className="flex items-center justify-between gap-2 font-lcd text-[12px] text-cyan-200">
            <div className="flex items-center gap-1">
              <span className="text-cyan-400/80">NOTE:</span>
              <button
                type="button"
                onClick={() => onChangeEffect({ glideNote: clamp(effect.glideNote - 1, -12, 12) })}
                className="h-5 w-5 rounded border border-cyan-500/40 bg-cyan-950/60 text-xs hover:bg-cyan-900/60 cursor-pointer"
              >
                -
              </button>
              <span className="w-8 text-center font-bold">
                {sign}
                {fmt2(Math.abs(effect.glideNote))}
              </span>
              <button
                type="button"
                onClick={() => onChangeEffect({ glideNote: clamp(effect.glideNote + 1, -12, 12) })}
                className="h-5 w-5 rounded border border-cyan-500/40 bg-cyan-950/60 text-xs hover:bg-cyan-900/60 cursor-pointer"
              >
                +
              </button>
            </div>
            <div className="flex items-center gap-1">
              <span className="text-cyan-400/80">TIME:</span>
              <button
                type="button"
                onClick={() => onChangeEffect({ glideTime: clamp(effect.glideTime - 5, 0, 99) })}
                className="h-5 w-5 rounded border border-cyan-500/40 bg-cyan-950/60 text-xs hover:bg-cyan-900/60 cursor-pointer"
              >
                -
              </button>
              <span className="w-6 text-center font-bold">{fmt2(effect.glideTime)}</span>
              <button
                type="button"
                onClick={() => onChangeEffect({ glideTime: clamp(effect.glideTime + 5, 0, 99) })}
                className="h-5 w-5 rounded border border-cyan-500/40 bg-cyan-950/60 text-xs hover:bg-cyan-900/60 cursor-pointer"
              >
                +
              </button>
            </div>
          </div>
        </div>
      );
    }

    if (screen === 'effect_bend') {
      return (
        <div className="flex flex-col gap-1">
          <div className="flex items-center justify-between">
            <span className="font-lcd text-[13px] font-bold tracking-[0.18em] text-cyan-300">
              BEND RANGE
            </span>
            <button
              type="button"
              onClick={onCloseScreen}
              className="text-[9px] font-bold tracking-wider text-cyan-400/80 hover:text-cyan-200 cursor-pointer"
            >
              HOME
            </button>
          </div>
          <div className="flex items-center justify-center gap-2 font-lcd text-[13px] text-cyan-200">
            <span className="text-cyan-400/80">RANGE:</span>
            <button
              type="button"
              onClick={() => onChangeEffect({ bendRange: clamp(effect.bendRange - 1, 0, 12) })}
              className="h-5 w-6 rounded border border-cyan-500/40 bg-cyan-950/60 text-xs hover:bg-cyan-900/60 cursor-pointer"
            >
              -
            </button>
            <span className="w-12 text-center font-bold">±{fmt2(effect.bendRange)} st</span>
            <button
              type="button"
              onClick={() => onChangeEffect({ bendRange: clamp(effect.bendRange + 1, 0, 12) })}
              className="h-5 w-6 rounded border border-cyan-500/40 bg-cyan-950/60 text-xs hover:bg-cyan-900/60 cursor-pointer"
            >
              +
            </button>
          </div>
        </div>
      );
    }

    if (screen === 'effect_mwat') {
      const titles = ['MOD.WHEEL DEPTH', 'MOD.AFTER TOUCH', 'AMP.AFTER TOUCH'];
      const val =
        mwPage === 0
          ? effect.modWheelDepth
          : mwPage === 1
            ? effect.modAfterTouchDepth
            : effect.ampAfterTouchRange;
      const maxVal = mwPage === 2 ? 15 : 99;
      const step = mwPage === 2 ? 1 : 5;
      return (
        <div className="flex flex-col gap-1">
          <div className="flex items-center justify-between">
            <span className="font-lcd text-[12px] font-bold tracking-[0.14em] text-cyan-300">
              {titles[mwPage]}
            </span>
            <div className="flex items-center gap-1.5">
              <button
                type="button"
                onClick={() => onChangeMwPage((mwPage + 1) % 3)}
                className="rounded border border-cyan-500/40 bg-cyan-950/60 px-1.5 py-0.5 text-[9px] font-bold text-cyan-200 hover:bg-cyan-900/60 cursor-pointer"
              >
                PAGE {mwPage + 1}/3
              </button>
              <button
                type="button"
                onClick={onCloseScreen}
                className="text-[9px] font-bold tracking-wider text-cyan-400/80 hover:text-cyan-200 cursor-pointer"
              >
                HOME
              </button>
            </div>
          </div>
          <div className="flex items-center justify-center gap-2 font-lcd text-[13px] text-cyan-200">
            <span className="text-cyan-400/80">{mwPage === 2 ? 'RANGE:' : 'DEPTH:'}</span>
            <button
              type="button"
              onClick={() => {
                const next = clamp(val - step, 0, maxVal);
                if (mwPage === 0) onChangeEffect({ modWheelDepth: next });
                else if (mwPage === 1) onChangeEffect({ modAfterTouchDepth: next });
                else onChangeEffect({ ampAfterTouchRange: next });
              }}
              className="h-5 w-6 rounded border border-cyan-500/40 bg-cyan-950/60 text-xs hover:bg-cyan-900/60 cursor-pointer"
            >
              -
            </button>
            <span className="w-8 text-center font-bold">{fmt2(val)}</span>
            <button
              type="button"
              onClick={() => {
                const next = clamp(val + step, 0, maxVal);
                if (mwPage === 0) onChangeEffect({ modWheelDepth: next });
                else if (mwPage === 1) onChangeEffect({ modAfterTouchDepth: next });
                else onChangeEffect({ ampAfterTouchRange: next });
              }}
              className="h-5 w-6 rounded border border-cyan-500/40 bg-cyan-950/60 text-xs hover:bg-cyan-900/60 cursor-pointer"
            >
              +
            </button>
          </div>
        </div>
      );
    }

    if (screen === 'effect_unison') {
      const page = clamp(unisonPage, 0, 4);
      const isVoices = page === 0;
      const labels = ['VOICES =', 'DETUNE =', 'MIX =', 'SPREAD =', 'WT SPREAD ='];
      const curVal =
        page === 0
          ? clamp(Math.round(unison.voices), 1, 7)
          : page === 1
            ? clamp(Math.round(unison.detune * 99), 0, 99)
            : page === 2
              ? clamp(Math.round(unison.mix * 99), 0, 99)
              : page === 3
                ? clamp(Math.round(unison.spread * 99), 0, 99)
                : clamp(Math.round(unison.wtSpread * 99), 0, 99);
      const minVal = isVoices ? 1 : 0;
      const maxVal = isVoices ? 7 : 99;

      const commitVal = (nextRaw: number) => {
        const next = clamp(Math.round(nextRaw), minVal, maxVal);
        if (page === 0) onChangeUnison({ voices: next });
        else if (page === 1) onChangeUnison({ detune: next / 99 });
        else if (page === 2) onChangeUnison({ mix: next / 99 });
        else if (page === 3) onChangeUnison({ spread: next / 99 });
        else onChangeUnison({ wtSpread: next / 99 });
      };

      return (
        <div className="flex flex-col gap-1">
          <div className="flex items-center justify-between">
            <span className="font-lcd text-[13px] font-bold tracking-[0.2em] text-cyan-300">
              UNISON
            </span>
            <div className="flex items-center gap-1.5">
              <button
                type="button"
                onClick={() => onChangeUnisonPage((page + 1) % 5)}
                className="rounded border border-cyan-500/40 bg-cyan-950/60 px-1.5 py-0.5 text-[9px] font-bold text-cyan-200 hover:bg-cyan-900/60 cursor-pointer"
              >
                PG {page + 1}/5
              </button>
              <button
                type="button"
                onClick={onCloseScreen}
                className="text-[9px] font-bold tracking-wider text-cyan-400/80 hover:text-cyan-200 cursor-pointer"
              >
                HOME
              </button>
            </div>
          </div>
          <div className="flex items-center justify-center gap-2 font-lcd text-[13px] text-cyan-200">
            <span className="text-cyan-400/80">{labels[page]}</span>
            <button
              type="button"
              onClick={(e) => commitVal(curVal - (isVoices ? 1 : e.shiftKey ? 5 : 1))}
              title={isVoices ? 'Decrease Voices' : 'Decrease (Shift: -5)'}
              className="h-5 w-6 rounded border border-cyan-500/40 bg-cyan-950/60 text-xs hover:bg-cyan-900/60 cursor-pointer"
            >
              -
            </button>
            <InlineNumber
              value={curVal}
              min={minVal}
              max={maxVal}
              step={1}
              mode="integer"
              displayText={isVoices ? String(curVal) : fmt2(curVal)}
              ariaLabel={`Unison ${labels[page]}`}
              onChange={commitVal}
              className="flex h-5 w-8 items-center justify-center rounded border border-cyan-500/30 bg-[#01141a] font-lcd text-[13px] font-bold text-cyan-100 hover:border-cyan-400"
              inputClassName="h-5 w-8 text-[12px] font-bold"
            />
            <button
              type="button"
              onClick={(e) => commitVal(curVal + (isVoices ? 1 : e.shiftKey ? 5 : 1))}
              title={isVoices ? 'Increase Voices' : 'Increase (Shift: +5)'}
              className="h-5 w-6 rounded border border-cyan-500/40 bg-cyan-950/60 text-xs hover:bg-cyan-900/60 cursor-pointer"
            >
              +
            </button>
          </div>
        </div>
      );
    }

    if (screen === 'effect_solo') {
      const currentMode = clamp(Math.round(effect.soloTriggerMode ?? 0), 0, 2);
      return (
        <div className="flex flex-col gap-1">
          <div className="flex items-center justify-between">
            <span className="font-lcd text-[13px] font-bold tracking-[0.18em] text-cyan-300">
              SOLO TRIGGER
            </span>
            <button
              type="button"
              onClick={onCloseScreen}
              className="text-[9px] font-bold tracking-wider text-cyan-400/80 hover:text-cyan-200 cursor-pointer"
            >
              HOME
            </button>
          </div>
          <div className="grid grid-cols-3 gap-1.5 font-lcd text-[11px]">
            {SOLO_TRIGGER_MODES.map((m) => {
              const selected = currentMode === m.value;
              return (
                <button
                  key={m.value}
                  type="button"
                  title={m.description}
                  aria-pressed={selected}
                  onClick={() => onChangeEffect({ soloTriggerMode: m.value })}
                  className={`h-5 rounded border px-1 font-bold tracking-wider transition-colors cursor-pointer ${
                    selected
                      ? 'border-cyan-300 bg-cyan-500/25 text-cyan-100 shadow-[0_0_8px_rgba(34,211,238,0.35)]'
                      : 'border-cyan-500/35 bg-cyan-950/50 text-cyan-300/75 hover:border-cyan-400/70 hover:bg-cyan-900/50 hover:text-cyan-100'
                  }`}
                >
                  {m.label}
                </button>
              );
            })}
          </div>
        </div>
      );
    }

    if (screen === 'vibrato') {
      return (
        <div className="flex flex-col gap-1">
          <div className="flex items-center justify-between">
            <span className="font-lcd text-[12px] font-bold tracking-[0.15em] text-cyan-300">
              VIBRATO LFO
            </span>
            <button
              type="button"
              onClick={onCloseScreen}
              className="text-[9px] font-bold tracking-wider text-cyan-400/80 hover:text-cyan-200 cursor-pointer"
            >
              HOME
            </button>
          </div>
          <div className="flex items-center justify-between gap-1 font-lcd text-[11px] text-cyan-200">
            <button
              type="button"
              onClick={() => onChangeVibrato({ wave: (vibrato.wave % 4) + 1 })}
              className="rounded border border-cyan-500/40 bg-cyan-950/60 px-1.5 py-0.5 hover:bg-cyan-900/60 cursor-pointer"
            >
              W:{VIB_WAVES[vibrato.wave]}
            </button>
            <button
              type="button"
              onClick={() => onChangeVibrato({ rate: (vibrato.rate + 8) % 100 })}
              className="rounded border border-cyan-500/40 bg-cyan-950/60 px-1.5 py-0.5 hover:bg-cyan-900/60 cursor-pointer"
            >
              R:{fmt2(vibrato.rate)}
            </button>
            <button
              type="button"
              onClick={() => onChangeVibrato({ delay: (vibrato.delay + 10) % 100 })}
              className="rounded border border-cyan-500/40 bg-cyan-950/60 px-1.5 py-0.5 hover:bg-cyan-900/60 cursor-pointer"
            >
              DL:{fmt2(vibrato.delay)}
            </button>
            <button
              type="button"
              onClick={() => onChangeVibrato({ depth: (vibrato.depth + 8) % 100 })}
              className="rounded border border-cyan-500/40 bg-cyan-950/60 px-1.5 py-0.5 hover:bg-cyan-900/60 cursor-pointer"
            >
              DP:{fmt2(vibrato.depth)}
            </button>
          </div>
        </div>
      );
    }

    return (
      <div className="flex flex-col justify-center gap-1 py-0.5">
        <div className="flex items-center justify-between font-lcd text-[16px] font-bold tracking-[0.26em] text-cyan-300 drop-shadow-[0_0_6px_rgba(34,211,238,0.45)]">
          <span aria-hidden="true">&nbsp;</span>
          <span className="text-cyan-200">{preset.slot}</span>
        </div>
        <div className="font-lcd text-[16px] font-bold tracking-[0.26em] text-cyan-300 drop-shadow-[0_0_6px_rgba(34,211,238,0.45)] truncate uppercase">
          {preset.name || 'INIT TONE'}
        </div>
      </div>
    );
  };

  return (
    <div className="rounded-md border border-[#184b58] bg-gradient-to-b from-[#041d24] to-[#021217] px-3.5 py-2.5 shadow-[inset_0_2px_12px_rgba(0,0,0,0.75)]">
      {renderBody()}
      <div className="mt-1.5 border-t border-cyan-900/40 pt-1 text-center font-lcd text-[10px] tracking-[0.14em] text-cyan-500/75">
        VOICES ACTIVE: {activeVoices} {voiceSuffix}
      </div>
    </div>
  );
};
