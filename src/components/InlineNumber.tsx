import React, { useEffect, useRef, useState } from 'react';
import { clamp } from '../synth/types';

export type InlineNumberMode = 'integer' | 'decimal' | 'percent';

interface InlineNumberProps {
  value: number;
  min: number;
  max: number;
  step?: number;
  mode?: InlineNumberMode;
  displayText: string;
  ariaLabel: string;
  disabled?: boolean;
  className?: string;
  inputClassName?: string;
  onChange: (nextVal: number) => void;
}

/**
 * Clickable numeric readout matching the JUCE plugin's inline numeric editor:
 * click to type an exact value, Enter / blur commits & clamps, Escape cancels.
 */
export const InlineNumber: React.FC<InlineNumberProps> = ({
  value,
  min,
  max,
  step = 1,
  mode = 'integer',
  displayText,
  ariaLabel,
  disabled = false,
  className = '',
  inputClassName = '',
  onChange,
}) => {
  const [editing, setEditing] = useState(false);
  const [draft, setDraft] = useState('');
  const inputRef = useRef<HTMLInputElement>(null);

  useEffect(() => {
    if (editing && inputRef.current) {
      inputRef.current.focus();
      inputRef.current.select();
    }
  }, [editing]);

  const startEdit = (e: React.MouseEvent) => {
    e.stopPropagation();
    if (disabled) return;
    if (mode === 'percent') {
      setDraft(String(Math.round(value * 100)));
    } else if (mode === 'decimal') {
      setDraft(value.toFixed(2));
    } else {
      setDraft(String(Math.round(value)));
    }
    setEditing(true);
  };

  const commit = () => {
    setEditing(false);
    const cleaned = draft.trim().replace(/%/g, '');
    if (!/[0-9]/.test(cleaned)) return;
    let parsed = parseFloat(cleaned);
    if (!Number.isFinite(parsed)) return;

    if (mode === 'percent') {
      parsed = parsed / 100;
    }

    const snapped = step > 0 ? Math.round(parsed / step) * step : parsed;
    const clamped = clamp(Number(snapped.toFixed(4)), min, max);
    onChange(clamped);
  };

  if (editing) {
    return (
      <input
        ref={inputRef}
        type="text"
        inputMode="decimal"
        aria-label={ariaLabel}
        value={draft}
        maxLength={6}
        onChange={(e) => {
          const allowed =
            mode === 'percent'
              ? e.target.value.replace(/[^0-9+\-%]/g, '')
              : mode === 'decimal'
                ? e.target.value.replace(/[^0-9.]/g, '')
                : e.target.value.replace(/[^0-9]/g, '');
          setDraft(allowed);
        }}
        onBlur={commit}
        onKeyDown={(e) => {
          e.stopPropagation();
          if (e.key === 'Enter') {
            commit();
          } else if (e.key === 'Escape') {
            setEditing(false);
          }
        }}
        onClick={(e) => e.stopPropagation()}
        className={`rounded border border-cyan-400 bg-[#06202a] px-1 text-center font-lcd text-[#ecfeff] focus:outline-none ${inputClassName}`}
      />
    );
  }

  return (
    <button
      type="button"
      disabled={disabled}
      onClick={startEdit}
      title={disabled ? undefined : `${ariaLabel}: click to type exact value`}
      className={`${disabled ? 'cursor-not-allowed' : 'cursor-text hover:text-cyan-200'} ${className}`}
    >
      {displayText}
    </button>
  );
};
