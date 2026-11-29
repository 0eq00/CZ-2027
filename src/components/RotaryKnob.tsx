import React, { useCallback, useRef, useState } from 'react';
import { clamp } from '../synth/types';
import { InlineNumber } from './InlineNumber';

interface RotaryKnobProps {
  label: string;
  sublabel?: string;
  value: number;
  min: number;
  max: number;
  step?: number;
  defaultValue?: number;
  bipolar?: boolean;
  size?: number;
  displayValue?: string;
  onChange: (val: number) => void;
  disabled?: boolean;
}

export const RotaryKnob: React.FC<RotaryKnobProps> = ({
  label,
  sublabel,
  value,
  min,
  max,
  step = 1,
  defaultValue,
  bipolar = false,
  size = 44,
  displayValue,
  onChange,
  disabled = false,
}) => {
  const [dragging, setDragging] = useState(false);
  const startYRef = useRef(0);
  const startValRef = useRef(value);

  const norm = max === min ? 0 : clamp((value - min) / (max - min), 0, 1);
  const startAngle = -135;
  const endAngle = 135;
  const angle = startAngle + norm * (endAngle - startAngle);

  const r = size * 0.41;
  const cx = size / 2;
  const cy = size / 2;

  const polar = (deg: number) => {
    const rad = ((deg - 90) * Math.PI) / 180;
    return { x: cx + r * Math.cos(rad), y: cy + r * Math.sin(rad) };
  };

  const describeArc = (a0: number, a1: number) => {
    if (Math.abs(a1 - a0) < 0.5) return '';
    const s = Math.min(a0, a1);
    const e = Math.max(a0, a1);
    const p0 = polar(s);
    const p1 = polar(e);
    const largeArc = e - s > 180 ? 1 : 0;
    return `M ${p0.x.toFixed(2)} ${p0.y.toFixed(2)} A ${r.toFixed(2)} ${r.toFixed(2)} 0 ${largeArc} 1 ${p1.x.toFixed(2)} ${p1.y.toFixed(2)}`;
  };

  const trackPath = describeArc(startAngle, endAngle);
  const zeroAngle = bipolar ? startAngle + ((0 - min) / (max - min)) * (endAngle - startAngle) : startAngle;
  const activePath = describeArc(zeroAngle, angle);

  const commit = useCallback(
    (raw: number) => {
      const snapped = step >= 1 ? Math.round(raw / step) * step : Math.round(raw / step) * step;
      const clamped = clamp(Number(snapped.toFixed(4)), min, max);
      onChange(clamped);
    },
    [min, max, step, onChange]
  );

  const handlePointerDown = (e: React.PointerEvent<HTMLDivElement>) => {
    if (disabled) return;
    e.currentTarget.setPointerCapture(e.pointerId);
    setDragging(true);
    startYRef.current = e.clientY;
    startValRef.current = value;
  };

  const handlePointerMove = (e: React.PointerEvent<HTMLDivElement>) => {
    if (!dragging || disabled) return;
    const dy = startYRef.current - e.clientY;
    const sensitivity = e.shiftKey ? 360 : 130;
    const delta = (dy / sensitivity) * (max - min);
    commit(startValRef.current + delta);
  };

  const handlePointerUp = (e: React.PointerEvent<HTMLDivElement>) => {
    if (!dragging) return;
    if (e.currentTarget.hasPointerCapture(e.pointerId)) {
      e.currentTarget.releasePointerCapture(e.pointerId);
    }
    setDragging(false);
  };

  const handleWheel = (e: React.WheelEvent<HTMLDivElement>) => {
    if (disabled) return;
    e.preventDefault();
    const dir = e.deltaY < 0 ? 1 : -1;
    const inc = step >= 1 ? step : (max - min) / 40;
    commit(value + dir * inc);
  };

  const handleDoubleClick = () => {
    if (disabled) return;
    if (defaultValue !== undefined) {
      onChange(defaultValue);
    } else if (bipolar) {
      onChange(0);
    } else {
      onChange(min);
    }
  };

  const pointerRad = ((angle - 90) * Math.PI) / 180;
  const px1 = cx + size * 0.14 * Math.cos(pointerRad);
  const py1 = cy + size * 0.14 * Math.sin(pointerRad);
  const px2 = cx + size * 0.29 * Math.cos(pointerRad);
  const py2 = cy + size * 0.29 * Math.sin(pointerRad);

  const shownValue =
    displayValue ?? (step < 1 ? value.toFixed(2) : String(Math.round(value)));

  return (
    <div
      className={`group relative flex flex-col items-center select-none ${disabled ? 'opacity-45' : ''}`}
      title={`${label}: ${shownValue} (Drag vertically, scroll, double-click to reset, or click value to type)`}
    >
      <div
        role="slider"
        tabIndex={disabled ? -1 : 0}
        aria-label={label}
        aria-valuemin={min}
        aria-valuemax={max}
        aria-valuenow={value}
        onPointerDown={handlePointerDown}
        onPointerMove={handlePointerMove}
        onPointerUp={handlePointerUp}
        onWheel={handleWheel}
        onDoubleClick={handleDoubleClick}
        onKeyDown={(e) => {
          if (disabled) return;
          if (e.key === 'ArrowUp' || e.key === 'ArrowRight') {
            e.preventDefault();
            commit(value + step);
          } else if (e.key === 'ArrowDown' || e.key === 'ArrowLeft') {
            e.preventDefault();
            commit(value - step);
          }
        }}
        className="relative cursor-ns-resize rounded-full focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-cyan-400/70"
        style={{ width: size, height: size }}
      >
        <svg width={size} height={size} viewBox={`0 0 ${size} ${size}`}>
          {/* Outer subtle track */}
          <path
            d={trackPath}
            fill="none"
            stroke="#222d3d"
            strokeWidth="3"
            strokeLinecap="round"
          />
          {/* Glowing Cyan Active Arc */}
          {activePath && (
            <path
              d={activePath}
              fill="none"
              stroke={dragging ? '#67e8f9' : '#22d3ee'}
              strokeWidth="3"
              strokeLinecap="round"
              style={{ filter: 'drop-shadow(0 0 4px rgba(34,211,238,0.55))' }}
            />
          )}
          {/* Metallic Dark Cap */}
          <circle
            cx={cx}
            cy={cy}
            r={size * 0.31}
            fill="#151b26"
            stroke={dragging ? '#38bdf8' : '#2f3b4f'}
            strokeWidth="1.25"
          />
          <circle
            cx={cx}
            cy={cy}
            r={size * 0.26}
            fill="url(#knobGrad)"
          />
          <defs>
            <radialGradient id="knobGrad" cx="35%" cy="30%" r="70%">
              <stop offset="0%" stopColor="#2a3446" />
              <stop offset="100%" stopColor="#0f141d" />
            </radialGradient>
          </defs>
          {/* Indicator Notch */}
          <line
            x1={px1}
            y1={py1}
            x2={px2}
            y2={py2}
            stroke={dragging ? '#a5f3fc' : '#38bdf8'}
            strokeWidth="2"
            strokeLinecap="round"
          />
        </svg>
      </div>

      <span className="mt-0.5 text-[9px] font-semibold tracking-wider text-slate-400 leading-tight text-center uppercase whitespace-nowrap">
        {label}
      </span>
      <InlineNumber
        value={value}
        min={min}
        max={max}
        step={step}
        mode={step < 1 ? 'decimal' : 'integer'}
        displayText={shownValue}
        ariaLabel={label}
        disabled={disabled}
        onChange={commit}
        className="font-lcd text-[9.5px] font-bold text-cyan-300/90 leading-tight px-1 rounded hover:bg-cyan-950/50"
        inputClassName="h-[15px] w-10 text-[9.5px] font-bold"
      />
      {sublabel && (
        <span className="text-[8px] font-lcd text-slate-500 leading-none mt-0.5">{sublabel}</span>
      )}
    </div>
  );
};
