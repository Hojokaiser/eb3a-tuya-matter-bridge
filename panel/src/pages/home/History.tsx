import React, { memo, useEffect, useMemo, useState } from 'react';
import { Text, View, createSelectorQuery, getLogInSpecifiedTime } from '@ray-js/ray';
import styles from './index.module.less';
import { C, PLOT, Row, DEF, bucket, daysFor, lineChart, parseChunk, sumTiles } from './historyCore';

// Port of the ESP32 dashboard's History card (bluetti-tuya-bridge/src/dashboard_html.h).
// Data: DP 127 "history_chunk" = "YYYYMMDD:" + base64 of up to 10 x 16-byte one-minute records, the same
// records the dashboard reads from the ESP32. The Tuya cloud keeps a log of every chunk.

const DP_CHUNK = '127';
/** All records whose chunks were uploaded in the last `days` days (backfilled chunks are newer than their records). */
async function loadRows(devId: string, days: number): Promise<Map<number, Row>> {
  const rows = new Map<number, Row>();
  const start = new Date();
  start.setHours(0, 0, 0, 0);
  start.setDate(start.getDate() - days);
  for (let offset = 0, page = 0; page < 10; page++) {
    const r: any = await getLogInSpecifiedTime({
      devId,
      dpIds: DP_CHUNK,
      offset,
      limit: 1000,
      startTime: String(start.getTime()),
      endTime: String(Date.now() + 60000),
      sortType: 'ASC',
    } as any);
    for (const p of r?.dps || []) parseChunk(String(p.value || ''), rows);
    if (!r?.hasNext) break;
    offset += 1000;
  }
  return rows;
}

// ---- UI
const METRICS: [string, [string, string][]][] = [
  ['Input', [['solarIn', 'Solar'], ['acIn', 'Grid']]],
  ['Battery', [['soc', 'Battery %'], ['battery', 'Battery flow']]],
  ['Output', [['dcOut', 'DC + USB'], ['acOut', 'AC']]],
];
const RANGES: [string, string][] = [
  ['today', 'Today'],
  ['7', '7 days'],
  ['30', '30 days'],
];

const pad2 = (n: number) => `0${n}`.slice(-2);
const fmtVal = (v: number) => (Math.abs(v) >= 100 ? v.toFixed(1) : v.toFixed(2));

/**
 * The line chart plus a read-out like the dashboard's tooltip: move the mouse over it (browser) or
 * touch and drag (phone) to see the time and the values of the nearest point.
 */
function ChartReadout({
  metric,
  pts,
  multi,
  image,
  hidden,
  span,
}: {
  metric: string;
  pts: Row[];
  multi: boolean;
  image: string;
  hidden: string[];
  span: [number, number]; // the chart's time axis (same as lineChart)
}) {
  const [sel, setSel] = useState<number | null>(null);
  const [box, setBox] = useState<{ left: number; width: number } | null>(null);
  useEffect(() => setSel(null), [metric, pts]);

  const measure = () =>
    new Promise<{ left: number; width: number } | null>(resolve => {
      if (box) return resolve(box);
      createSelectorQuery()
        .select('#hchart')
        .boundingClientRect((r: any) => {
          const b = r ? { left: r.left, width: r.width } : null;
          setBox(b);
          resolve(b);
        })
        .exec();
      return undefined;
    });

  const onMove = async (e: any) => {
    const t = (e.touches && e.touches[0]) || (e.changedTouches && e.changedTouches[0]) || e.detail || e;
    const x = t.clientX ?? t.pageX ?? t.x;
    const b = await measure();
    if (!b || x == null || !pts.length) return;
    const f = (x - b.left) / b.width;
    const p = (f - PLOT.left) / (PLOT.right - PLOT.left);
    const [t0, t1] = span;
    const target = t0 + Math.max(0, Math.min(1, p)) * (t1 - t0);
    let best = 0;
    for (let i = 1; i < pts.length; i++) if (Math.abs(pts[i].t - target) < Math.abs(pts[best].t - target)) best = i;
    setSel(best);
  };

  const r = sel != null ? pts[sel] : null;
  const [t0, t1] = span;
  const xPct = r ? (PLOT.left + ((r.t - t0) / Math.max(1, t1 - t0)) * (PLOT.right - PLOT.left)) * 100 : 0;
  const d = r ? new Date(r.t) : null;
  const when = d ? `${multi ? `${d.getDate()}/${d.getMonth() + 1} ` : ''}${pad2(d.getHours())}:${pad2(d.getMinutes())}` : '';

  return (
    <View
      id="hchart"
      className={styles.chart}
      style={{ backgroundImage: image, position: 'relative' }}
      onTouchStart={onMove}
      onTouchMove={onMove}
      onTouchEnd={() => setSel(null)}
    >
      {r ? (
        <View>
          <View className={styles.cursor} style={{ left: `${xPct}%` }} />
          <View className={styles.tip} style={xPct > 55 ? { right: `${100 - xPct + 2}%` } : { left: `${xPct + 2}%` }}>
            <Text className={styles.tipTime}>{when}</Text>
            {DEF[metric].sets.filter(s => !hidden.includes(s[0])).map(([label, fn, col]) => (
              <View key={label} className={styles.tipRow}>
                <View className={styles.tipDot} style={{ backgroundColor: col }} />
                <Text>
                  {label}: {fmtVal(fn(r))}
                </Text>
              </View>
            ))}
          </View>
        </View>
      ) : null}
    </View>
  );
}

function HistoryCard({
  devId,
  metric,
  onMetric: setMetric,
}: {
  devId?: string;
  metric: string;
  onMetric: (m: string) => void;
}) {
  // legend chips switch lines on/off, like tapping the legend on the old dashboard
  const [hidden, setHidden] = useState<string[]>([]);
  const [open, setOpen] = useState(false);
  useEffect(() => setHidden([]), [metric]);
  const [range, setRange] = useState('today');
  const [all, setAll] = useState<Map<number, Row> | null>(null);
  const [error, setError] = useState('');
  const [reload, setReload] = useState(0); // bumped by the Refresh button
  const [busy, setBusy] = useState(false);
  const [loadedAt, setLoadedAt] = useState('');

  useEffect(() => {
    if (!devId) return undefined;
    let alive = true;
    const load = () => {
      setBusy(true);
      return loadRows(devId, 31)
        .then(m => {
          if (!alive) return;
          setAll(m);
          setError('');
          const d = new Date();
          setLoadedAt(`${pad2(d.getHours())}:${pad2(d.getMinutes())}`);
        })
        .catch(() => alive && setError('History is not available from the Tuya cloud right now.'))
        .then(() => alive && setBusy(false));
    };
    load();
    const timer = setInterval(load, 10 * 60 * 1000);
    return () => {
      alive = false;
      clearInterval(timer);
    };
  }, [devId, reload]);

  // Everything below is recomputed only when the data, metric or range change. The charts are big
  // SVG strings; rebuilding them on every live update (every few seconds) flooded the app's render
  // channel, which froze scrolling and taps.
  const view = useMemo(() => {
    const byDay = (list: number[]) => {
      if (!all) return [] as Row[];
      const set = new Set(list);
      return [...all.entries()]
        .filter(([k]) => set.has(Math.floor(k / 1440)))
        .sort((x, y) => x[0] - y[0])
        .map(([, r]) => r);
    };
    const days = daysFor(range);
    // time axis: midnight of the first day of the period .. now (7 days = 7 days, even before there's data)
    const first = days[0];
    const span: [number, number] = [new Date(Math.floor(first / 10000), (Math.floor(first / 100) % 100) - 1, first % 100).getTime(), Date.now()];
    const rows = byDay(days);
    const pts = bucket(rows, 240);
    const note = !all
      ? error || 'Loading…'
      : rows.length
      ? `${rows.length} one-minute samples${pts.length < rows.length ? `, averaged to ${pts.length} points` : ''}`
      : 'No samples for this period yet. The bridge sends them to Tuya every 10 minutes.';

    return {
      tiles: sumTiles(metric, rows),
      note,
      pts,
      multi: days.length > 1,
      span,
      line: pts.length ? lineChart(metric, pts, days.length > 1, hidden, span) : '',
    };
  }, [all, error, metric, range, hidden]);
  const { tiles, note } = view;

  return (
    <View id="history">
      <View className={styles.card}>
        {/* metric picker, folded to one line until tapped */}
        <View className={styles.foldHead} onClick={() => setOpen(o => !o)}>
          <Text className={styles.muted}>Showing</Text>
          <Text className={styles.foldTitle}>
            {DEF[metric].title} {open ? '▴' : '▾'}
          </Text>
        </View>
        {open
          ? METRICS.map(([group, items]) => (
              <View key={group}>
                <Text className={styles.group}>{group}</Text>
                <View className={styles.pills}>
                  {items.map(([k, label]) => (
                    <View
                      key={k}
                      className={`${styles.pill} ${k === metric ? styles.pillSel : ''}`}
                      onClick={() => {
                        setMetric(k);
                        setOpen(false);
                      }}
                    >
                      <Text>{label}</Text>
                    </View>
                  ))}
                </View>
              </View>
            ))
          : null}
        <View className={styles.sep} />
        <View className={styles.pills}>
          {RANGES.map(([k, label]) => (
            <View key={k} className={`${styles.pill} ${styles.pill4} ${k === range ? styles.pillSel : ''}`} onClick={() => setRange(k)}>
              <Text>{label}</Text>
            </View>
          ))}
        </View>
        <View className={styles.tiles}>
          {tiles.map(([l, v]) => (
            <View key={l} className={styles.tile}>
              <Text className={styles.hint}>{l}</Text>
              <Text className={styles.fw}>{v}</Text>
            </View>
          ))}
        </View>
        {view.pts.length ? (
          <View className={styles.legend}>
            {DEF[metric].sets.map(([label, , col]) => {
              const off = hidden.includes(label);
              return (
                <View
                  key={label}
                  className={off ? `${styles.legendItem} ${styles.legendOff}` : styles.legendItem}
                  style={off ? undefined : { borderColor: col }}
                  onClick={() => setHidden(h => (off ? h.filter(x => x !== label) : [...h, label]))}
                >
                  <View className={styles.legendSw} style={off ? undefined : { backgroundColor: col }}>
                    <View className={off ? styles.legendKnob : `${styles.legendKnob} ${styles.legendKnobOn}`} />
                  </View>
                  <Text>{label}</Text>
                </View>
              );
            })}
          </View>
        ) : null}
        {view.line ? <ChartReadout metric={metric} pts={view.pts} multi={view.multi} image={view.line} hidden={hidden} span={view.span} /> : null}
        {view.pts.length ? null : <Text className={styles.hint}>{note}</Text>}
        {/* the bridge uploads history every 10 minutes; pull the newest now instead of waiting */}
        <View className={styles.statusRow} style={{ alignItems: 'center', marginTop: '8rpx' }}>
          <Text className={styles.hint} style={{ margin: 0 }}>
            {busy ? 'Updating…' : loadedAt ? `Updated ${loadedAt} · new data every 10 min` : ''}
          </Text>
          <View className={styles.pill} style={{ flex: 'none', padding: '12rpx 28rpx' }} onClick={() => !busy && setReload(x => x + 1)}>
            <Text>↻ Refresh</Text>
          </View>
        </View>
      </View>

    </View>
  );
}

// memo: the live values on the home page change every few seconds; History only depends on devId
export const History = memo(HistoryCard);
export default History;
