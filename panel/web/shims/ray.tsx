// Browser stand-in for '@ray-js/ray' (only what the home page uses).
import React from 'react';
import { setProp } from './data';

type P = {
  id?: string;
  className?: string;
  style?: any;
  onClick?: (e: any) => void;
  onTouchStart?: (e: any) => void;
  onTouchMove?: (e: any) => void;
  onTouchEnd?: (e: any) => void;
  animation?: any; // from createAnimation().export()
  children?: React.ReactNode;
};

/** "56rpx" -> "28px" (the panel is designed for 750rpx = phone width; the page is ~375px wide) */
export const rpx = (v: any) => (typeof v === 'string' ? v.replace(/(-?\d*\.?\d+)rpx/g, (_, n) => `${Number(n) / 2}px`) : v);
const fixStyle = (s: any) => {
  if (!s) return s;
  const o: any = {};
  Object.keys(s).forEach(k => (o[k] = rpx(s[k])));
  return o;
};

export const View = ({ id, className, style, onClick, onTouchStart, onTouchMove, onTouchEnd, animation, children }: P) => {
  const ref = React.useRef<HTMLDivElement>(null);
  React.useEffect(() => {
    // play the exported steps of createAnimation() with the Web Animations API
    const el = ref.current;
    if (!el || !animation || !animation.steps || !el.animate) return;
    const steps: { transform: string; opacity: number; duration: number }[] = animation.steps;
    const total = steps.reduce((n, x) => n + x.duration, 0) || 1;
    let t = 0;
    const frames = steps.map(x => {
      t += x.duration;
      return { transform: x.transform, opacity: x.opacity, offset: Math.min(1, t / total) };
    });
    frames[0] = { ...frames[0], offset: 0 };
    el.animate(frames, { duration: total, fill: 'forwards', easing: 'linear' });
  }, [animation]);
  return (
  <div
    ref={ref}
    id={id}
    className={className}
    style={fixStyle(style)}
    onClick={onClick}
    onTouchStart={onTouchStart}
    onTouchMove={onTouchMove}
    onTouchEnd={onTouchEnd}
    // mouse = touch on a PC, so the History read-out follows the pointer like the old dashboard
    onMouseMove={onTouchMove}
    onMouseLeave={onTouchEnd}
  >
    {children}
  </div>
  );
};
export const Text = ({ className, style, onClick, children }: P) => (
  <span className={className} style={fixStyle(style)} onClick={onClick}>
    {children}
  </span>
);
export const Image = ({ className, src, mode }: { className?: string; src: string; mode?: string }) => (
  <img className={className} src={src} alt="" style={{ objectFit: mode === 'aspectFit' ? 'contain' : 'cover' }} />
);

/** Stand-in for the mini-app animation API: records translate steps, View plays them (above). */
export function createAnimation(_o?: any) {
  const steps: { transform: string; opacity: number; duration: number }[] = [];
  let x = 0;
  let y = 0;
  let op = 1;
  const a = {
    opacity(v: number) {
      op = v;
      return a;
    },
    translate(nx: number, ny: number) {
      x = nx;
      y = ny;
      return a;
    },
    translateX(nx: number) {
      x = nx;
      return a;
    },
    translateY(ny: number) {
      y = ny;
      return a;
    },
    step(o?: { duration?: number }) {
      steps.push({ transform: `translate(${x}px, ${y}px)`, opacity: op, duration: o?.duration ?? 400 });
      return a;
    },
    export() {
      return { steps: steps.slice() };
    },
  };
  return a;
}

export function createSelectorQuery() {
  let sel = '';
  let cb: ((r: any) => void) | null = null;
  const q = {
    select(s: string) {
      sel = s;
      return q;
    },
    boundingClientRect(f: (r: any) => void) {
      cb = f;
      return q;
    },
    exec() {
      const el = document.querySelector(sel);
      cb?.(el ? el.getBoundingClientRect() : null);
    },
  };
  return q;
}

export function pageScrollTo({ selector, scrollTop }: { selector?: string; scrollTop?: number }) {
  if (selector) document.querySelector(selector)?.scrollIntoView({ behavior: 'smooth', block: 'start' });
  else window.scrollTo(0, scrollTop || 0);
}

// ---- toast / modal
let toastEl: HTMLDivElement | null = null;
export function showToast({ title }: { title: string }) {
  if (!toastEl) {
    toastEl = document.createElement('div');
    toastEl.className = 'toast';
    document.body.appendChild(toastEl);
  }
  toastEl.textContent = title;
  toastEl.classList.add('show');
  setTimeout(() => toastEl && toastEl.classList.remove('show'), 2500);
}
export function showModal(o: { title: string; content?: string; success?: (r: { confirm: boolean }) => void }) {
  const ok = window.confirm(o.content ? `${o.title}\n\n${o.content}` : o.title);
  o.success?.({ confirm: ok });
}

// ---- controls: same call the panel makes, sent to the ESP32 instead of the Tuya cloud
export function publishThingModelMessage(o: { payload: Record<string, any>; fail?: (e: any) => void; success?: () => void }) {
  const [code, value] = Object.entries(o.payload)[0];
  setProp(code, value).then(ok => (ok ? o.success?.() : o.fail?.({ errorMsg: 'ESP32 did not accept it' })));
}

// ---- history: the ESP32 stores the same 16-byte one-minute records the panel decodes from the
// Tuya cloud ("YYYYMMDD:" + base64). Hand them over in that shape, one chunk per day.
const b64 = (buf: ArrayBuffer) => {
  let s = '';
  const u = new Uint8Array(buf);
  for (let i = 0; i < u.length; i++) s += String.fromCharCode(u[i]);
  return btoa(s);
};
export async function getLogInSpecifiedTime(p: { offset: number; startTime?: string }) {
  if (p.offset > 0) return { total: 0, dps: [], hasNext: false };
  const start = Number(p.startTime || 0);
  const days: number[] = (await (await fetch('/api/days', { cache: 'no-store' })).json()).days || [];
  const dps: { value: string }[] = [];
  for (const d of days.slice().sort()) {
    const y = Math.floor(d / 10000);
    const m = Math.floor(d / 100) % 100;
    if (new Date(y, m - 1, d % 100).getTime() + 86400000 < start) continue;
    const buf = await (await fetch(`/api/history?day=${d}`, { cache: 'no-store' })).arrayBuffer();
    if (buf.byteLength) dps.push({ value: `${d}:${b64(buf)}` });
  }
  return { total: dps.length, dps, hasNext: false };
}
