// Pure history code shared by History.tsx (no Ray imports, so it can also run in Node for previews).

export const C = { green: '#1d9e75', blue: '#378add', orange: '#ef9f27', muted: '#8e8e93', grid: 'rgba(142,142,147,0.25)' };

export type Row = { t: number; soc: number; flags: number; acIn: number; solarIn: number; acOut: number; dcOut: number; acV: number; dcV: number };

// ---- decoding
const B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
export function b64(s: string): number[] {
  const out: number[] = [];
  let buf = 0;
  let bits = 0;
  for (const ch of s) {
    const v = B64.indexOf(ch);
    if (v < 0) continue;
    buf = (buf << 6) | v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push((buf >> bits) & 0xff);
    }
  }
  return out;
}
const dayStart = (n: number) => new Date(Math.floor(n / 10000), (Math.floor(n / 100) % 100) - 1, n % 100).getTime();
export const ymd = (d: Date) => d.getFullYear() * 10000 + (d.getMonth() + 1) * 100 + d.getDate();

export function parseChunk(v: string, into: Map<number, Row>) {
  const i = v.indexOf(':');
  if (i !== 8) return;
  const day = Number(v.slice(0, 8));
  const b = b64(v.slice(9));
  const t0 = dayStart(day);
  const u16 = (o: number) => b[o] | (b[o + 1] << 8);
  for (let o = 0; o + 16 <= b.length; o += 16) {
    const minute = u16(o);
    if (minute >= 1440) continue;
    into.set(day * 1440 + minute, {
      t: t0 + minute * 60000,
      soc: b[o + 2],
      flags: b[o + 3],
      acIn: u16(o + 4),
      solarIn: u16(o + 6),
      acOut: u16(o + 8),
      dcOut: u16(o + 10),
      acV: u16(o + 12) / 10,
      dcV: u16(o + 14) / 100,
    });
  }
}

// ---- same definitions as the dashboard
export function daysFor(r: string) {
  const now = new Date();
  const list: number[] = [];
  const n = r === 'today' || r === 'yesterday' ? 1 : +r;
  const first = r === 'yesterday' ? 1 : 0;
  for (let i = first; i < first + n; i++) {
    const d = new Date(now);
    d.setDate(now.getDate() - i);
    list.push(ymd(d));
  }
  return list.reverse();
}
export function bucket(rows: Row[], max: number): Row[] {
  if (rows.length <= max) return rows;
  const k = Math.ceil(rows.length / max);
  const out: Row[] = [];
  for (let i = 0; i < rows.length; i += k) {
    const g = rows.slice(i, i + k);
    const o: any = { t: g[0].t, flags: g[0].flags };
    for (const key of ['soc', 'acIn', 'solarIn', 'acOut', 'dcOut', 'acV', 'dcV']) o[key] = g.reduce((s, x: any) => s + x[key], 0) / g.length;
    out.push(o);
  }
  return out;
}
type SetDef = [string, (r: Row) => number, string, 'y' | 'y1' | 'y2'];
export const DEF: Record<string, { title: string; sets: SetDef[]; y: { min?: number; max?: number; unit: string }; y1?: string }> = {
  soc: { title: 'Battery %', sets: [['Battery %', r => r.soc, C.orange, 'y']], y: { min: 0, max: 100, unit: '%' } },
  acIn: {
    title: 'Grid input',
    sets: [
      ['W', r => r.acIn, C.green, 'y'],
      ['V', r => r.acV, C.blue, 'y1'],
      ['A', r => (r.acV > 50 ? r.acIn / r.acV : 0), C.orange, 'y2'],
    ],
    y: { unit: 'W' },
    y1: 'V',
  },
  solarIn: {
    title: 'Solar input',
    sets: [
      ['W', r => r.solarIn, C.green, 'y'],
      ['V', r => r.dcV, C.blue, 'y1'],
      ['A', r => (r.dcV > 1 ? r.solarIn / r.dcV : 0), C.orange, 'y2'],
    ],
    y: { unit: 'W' },
    y1: 'V',
  },
  acOut: {
    title: 'AC output',
    sets: [
      ['W', r => r.acOut, C.green, 'y'],
      // the EB3A does not report output volts/amps: nominal 230 V while AC is on, amps from W / 230 (like Home)
      ['≈V', r => (r.flags & 2 ? 230 : 0), C.blue, 'y1'],
      ['≈A', r => r.acOut / 230, C.orange, 'y2'],
    ],
    y: { unit: 'W' },
    y1: 'V',
  },
  dcOut: {
    title: 'DC + USB output',
    sets: [
      ['W', r => r.dcOut, C.green, 'y'],
      ['≈V', r => (r.flags & 4 ? 12 : 0), C.blue, 'y1'],
      ['≈A', r => r.dcOut / 12, C.orange, 'y2'],
    ],
    y: { unit: 'W' },
    y1: 'V',
  },
  battery: {
    title: 'Battery flow',
    sets: [
      ['Net W (+ charging)', r => r.acIn + r.solarIn - r.acOut - r.dcOut, C.green, 'y'],
      ['Battery %', r => r.soc, C.orange, 'y1'],
    ],
    y: { unit: 'W' },
    y1: '%',
  },
};
function hm(min: number) {
  if (min == null || min < 0) return '';
  const h = Math.floor(min / 60);
  const m = min % 60;
  return h ? `${h} h ${m} min` : `${m} min`;
}
const f1 = (v: number) => (Math.round(v * 10) / 10).toFixed(1);

export function sumTiles(metric: string, rows: Row[]): [string, string][] {
  if (!rows.length) return [['No data', 'for this period']];
  const wh = (k: keyof Row) => Math.round(rows.reduce((s, r) => s + (r[k] as number), 0) / 60);
  const mins = (k: keyof Row) => Math.min(...rows.map(r => r[k] as number));
  const maxs = (k: keyof Row) => Math.max(...rows.map(r => r[k] as number));
  const avgOn = (k: keyof Row) => {
    const on = rows.filter(r => (r[k] as number) > 0);
    return Math.round(on.reduce((s, r) => s + (r[k] as number), 0) / Math.max(1, on.length));
  };
  const cnt = (f: (r: Row) => boolean) => hm(rows.filter(f).length) || '0 min';
  switch (metric) {
    case 'soc':
      return [['Lowest', `${mins('soc')} %`], ['Highest', `${maxs('soc')} %`], ['On battery', cnt(r => !(r.flags & 1))], ['Samples', String(rows.length)]];
    case 'acIn': {
      const v = rows.filter(r => r.acV > 50).map(r => r.acV);
      return [
        ['Energy in', `${wh('acIn')} Wh`],
        ['Peak', `${maxs('acIn')} W`],
        ['Voltage min / max', v.length ? `${Math.round(Math.min(...v))} / ${Math.round(Math.max(...v))} V` : 'no grid'],
        ['Grid off', cnt(r => !(r.flags & 1))],
      ];
    }
    case 'solarIn':
      return [['Energy in', `${wh('solarIn')} Wh`], ['Peak', `${maxs('solarIn')} W`], ['Max voltage', `${f1(maxs('dcV'))} V`], ['Producing', cnt(r => r.solarIn > 0)]];
    case 'acOut':
      return [['Energy used', `${wh('acOut')} Wh`], ['Peak', `${maxs('acOut')} W`], ['AC on', cnt(r => !!(r.flags & 2))], ['Average when used', `${avgOn('acOut')} W`]];
    case 'dcOut':
      return [['Energy used', `${wh('dcOut')} Wh`], ['Peak', `${maxs('dcOut')} W`], ['DC on', cnt(r => !!(r.flags & 4))], ['Average when used', `${avgOn('dcOut')} W`]];
    default: {
      const ins = wh('acIn') + wh('solarIn');
      const outs = wh('acOut') + wh('dcOut');
      return [
        ['Energy in', `${ins} Wh`],
        ['Energy out', `${outs} Wh`],
        ['Battery start → end', `${rows[0].soc} → ${rows[rows.length - 1].soc} %`],
        ['On battery', cnt(r => !(r.flags & 1))],
      ];
    }
  }
}

// ---- SVG charts (shown as a background image; Chart.js-like look)
const W = 680;
const H = 400;
const L = 56;
const R = 56;
const TOP = 46;
const BOT = 40;
/** Plot area of lineChart as fractions of the chart width (for the touch/mouse read-out). */
export const PLOT = { left: L / W, right: (W - R) / W };
const esc = (s: string) => s.replace(/&/g, '&amp;').replace(/</g, '&lt;');
const svgUri = (body: string) =>
  `url("data:image/svg+xml;charset=utf-8,${encodeURIComponent(
    `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${H}" font-family="-apple-system,Roboto,sans-serif" font-size="20">${body}</svg>`
  )}")`;
function niceStep(v: number) {
  const p = 10 ** Math.floor(Math.log10(v));
  for (const m of [1, 2, 2.5, 5, 10]) if (m * p >= v) return m * p;
  return 10 * p;
}
function niceMax(v: number) {
  if (v <= 0) return 1;
  const p = 10 ** Math.floor(Math.log10(v));
  for (const m of [1, 1.2, 1.5, 2, 2.5, 3, 4, 5, 6, 8, 10]) if (m * p >= v) return m * p;
  return 10 * p;
}
function legend(items: [string, string][]) {
  let total = 0;
  const parts = items.map(([l, c]) => {
    const w = 30 + l.length * 10.5;
    const s = `<rect x="${total}" y="6" width="22" height="16" rx="2" fill="${c}"/><text x="${total + 28}" y="21" fill="${C.muted}">${esc(l)}</text>`;
    total += w + 16;
    return s;
  });
  return `<g transform="translate(${(W - total + 16) / 2},0)">${parts.join('')}</g>`;
}

/** hidden: series labels switched off with the legend chips (the page draws the legend itself). */
// span: the time axis [start, end] in ms: the whole chosen period (today, 7 or 30 days), so the
// axis shows that period even where there's no data yet
export function lineChart(metric: string, pts: Row[], multi: boolean, hidden: string[] = [], span?: [number, number]) {
  const def = { ...DEF[metric], sets: DEF[metric].sets.filter(s => !hidden.includes(s[0])) };
  const x0 = span ? span[0] : pts.length ? pts[0].t : 0;
  const x1 = span ? span[1] : pts.length ? pts[pts.length - 1].t : 1;
  const sx = (t: number) => L + ((t - x0) / Math.max(1, x1 - x0)) * (W - L - R);
  const axes: Record<string, { min: number; max: number }> = {};
  for (const ax of ['y', 'y1', 'y2']) {
    const vals = def.sets.filter(s => s[3] === ax).flatMap(s => pts.map(s[1]));
    if (!vals.length) continue;
    const lo = Math.min(0, ...vals);
    axes[ax] = { min: ax === 'y' && def.y.min != null ? def.y.min : lo, max: ax === 'y' && def.y.max != null ? def.y.max : niceMax(Math.max(...vals)) };
  }
  const sy = (ax: string, v: number) => {
    const a = axes[ax];
    return H - BOT - ((v - a.min) / Math.max(1e-9, a.max - a.min)) * (H - TOP - BOT);
  };
  let g = '';
  // 4, 5 or 6 grid steps: whichever gives round labels (0, 20, 40 … rather than 17, 33, 50 …)
  const ySpan = axes.y ? axes.y.max - axes.y.min : 6;
  const N = [5, 4, 6].find(n => Math.abs(niceStep(ySpan / n) - ySpan / n) < 1e-9) || 5;
  for (let i = 0; i <= N; i++) {
    const y = TOP + (i * (H - TOP - BOT)) / N;
    g += `<line x1="${L}" x2="${W - R}" y1="${y}" y2="${y}" stroke="${C.grid}"/>`;
    const a = axes.y;
    if (a) g += `<text x="${L - 8}" y="${y + 7}" text-anchor="end" fill="${C.muted}">${Math.round(a.max - (i * (a.max - a.min)) / N)}</text>`;
    const b = axes.y1;
    if (b && def.y1) g += `<text x="${W - R + 8}" y="${y + 7}" fill="${C.muted}">${f1(b.max - (i * (b.max - b.min)) / N)}</text>`;
  }
  if (axes.y) g += `<text transform="translate(16,${(H + TOP - BOT) / 2}) rotate(-90)" text-anchor="middle" fill="${C.muted}">${def.y.unit}</text>`;
  if (def.y1 && axes.y1) g += `<text transform="translate(${W - 10},${(H + TOP - BOT) / 2}) rotate(90)" text-anchor="middle" fill="${C.muted}">${def.y1}</text>`;
  for (let i = 0; i <= 4; i++) {
    const t = x0 + (i * (x1 - x0)) / 4;
    const d = new Date(t);
    const lbl = x1 - x0 > 30 * 3600 * 1000 ? `${d.getDate()}/${d.getMonth() + 1}` : `${`0${d.getHours()}`.slice(-2)}:${`0${d.getMinutes()}`.slice(-2)}`;
    g += `<line x1="${sx(t)}" x2="${sx(t)}" y1="${TOP}" y2="${H - BOT}" stroke="${C.grid}"/><text x="${sx(t)}" y="${H - 10}" text-anchor="middle" fill="${C.muted}">${lbl}</text>`;
  }
  // draw the main line (first series, e.g. W) last so it stays on top, like the dashboard
  for (const [, fn, col, ax] of [...def.sets].reverse()) {
    if (!axes[ax] || !pts.length) continue;
    // no line across a stretch without data (bridge off, EB3A asleep): start a new piece there
    const gap = Math.max(20 * 60000, (x1 - x0) / 60);
    const d = pts
      .map((r, i) => `${i && r.t - pts[i - 1].t <= gap ? 'L' : 'M'}${sx(r.t).toFixed(1)} ${sy(ax, fn(r)).toFixed(1)}`)
      .join('');
    g += `<path d="${d}" fill="none" stroke="${col}" stroke-width="2.5" stroke-linejoin="round"/>`;
  }
  return svgUri(g);
}

export function barChart(labels: string[], series: [string, number[], string][]) {
  const pos = labels.map((_, i) => series.reduce((s, [, v]) => s + Math.max(0, v[i]), 0));
  const neg = labels.map((_, i) => series.reduce((s, [, v]) => s + Math.min(0, v[i]), 0));
  // round steps (0, 20, 40 …): 5 steps above zero, as many below as the "used" bars need
  const step = niceStep(Math.max(1, ...pos) / 5);
  const max = step * 5;
  const min = -step * Math.ceil(Math.max(0, ...neg.map(v => -v)) / step);
  const sy = (v: number) => H - BOT - ((v - min) / (max - min)) * (H - TOP - BOT);
  let g = legend(series.map(s => [s[0], s[2]]));
  for (let v = max; v >= min - 1e-9; v -= step) {
    g += `<line x1="${L}" x2="${W - 16}" y1="${sy(v)}" y2="${sy(v)}" stroke="${C.grid}"/><text x="${L - 8}" y="${sy(v) + 7}" text-anchor="end" fill="${C.muted}">${Math.round(v)}</text>`;
  }
  const slot = (W - L - 16) / Math.max(1, labels.length);
  labels.forEach((lbl, i) => {
    const x = L + i * slot + slot * 0.15;
    const w = slot * 0.7;
    let up = 0;
    let down = 0;
    for (const [, v, col] of series) {
      const val = v[i];
      if (val >= 0) {
        g += `<rect x="${x}" y="${sy(up + val)}" width="${w}" height="${sy(up) - sy(up + val)}" fill="${col}"/>`;
        up += val;
      } else {
        g += `<rect x="${x}" y="${sy(down)}" width="${w}" height="${sy(down + val) - sy(down)}" fill="${col}"/>`;
        down += val;
      }
    }
    g += `<text x="${x + w / 2}" y="${H - 10}" text-anchor="middle" fill="${C.muted}">${lbl}</text>`;
  });
  return svgUri(g);
}

