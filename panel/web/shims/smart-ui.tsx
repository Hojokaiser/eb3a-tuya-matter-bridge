// Browser stand-ins for the three '@ray-js/smart-ui' components the page uses.
import React from 'react';
import { rpx } from './ray';

/** SVG mask painted in `color`, like smart-ui's Icon with an SVG data URI. */
export function Icon({ name, size = '32rpx', color = 'currentColor' }: { name: string; size?: string; color?: string }) {
  const s = rpx(size);
  return (
    <span
      style={{
        display: 'inline-block',
        width: s,
        height: s,
        backgroundColor: color,
        WebkitMask: `url("${name}") center / contain no-repeat`,
        mask: `url("${name}") center / contain no-repeat`,
        flex: 'none',
      }}
    />
  );
}

/** Open-bottom arc like smart-ui Circle mode="angle2": 252° from 144° (0.8π to 2.2π). */
export function Circle(p: { percent: number; size?: number; trackWidth?: number; fillColor?: string; trackColor?: string }) {
  const size = p.size ?? 100;
  const w = p.trackWidth ?? 10;
  const r = (size - w) / 2;
  const circ = 2 * Math.PI * r;
  const arc = (circ * 252) / 360;
  const fill = (arc * Math.max(0, Math.min(100, p.percent || 0))) / 100;
  const common = { cx: size / 2, cy: size / 2, r, fill: 'none', strokeWidth: w, strokeLinecap: 'round' as const, transform: `rotate(144 ${size / 2} ${size / 2})` };
  return (
    <svg width={size} height={size} viewBox={`0 0 ${size} ${size}`} style={{ display: 'block' }}>
      <circle {...common} stroke={p.trackColor} strokeDasharray={`${arc} ${circ}`} />
      <circle {...common} stroke={p.fillColor} strokeDasharray={`${fill} ${circ}`} />
    </svg>
  );
}

/** Toggle switch; onChange receives { detail: newValue } like smart-ui. */
export function Switch({ checked, activeColor, onChange }: { checked: boolean; activeColor?: string; onChange?: (e: { detail: boolean }) => void }) {
  return (
    <button
      type="button"
      className={`tgl${checked ? ' on' : ''}`}
      style={checked && activeColor ? { background: activeColor } : undefined}
      aria-pressed={checked}
      onClick={e => {
        e.stopPropagation();
        onChange?.({ detail: !checked });
      }}
    />
  );
}
