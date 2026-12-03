// Schedule tab: switching AC, DC + USB and the light by time, battery level, grid power or a countdown,
// carried out by the bridge itself (so it works with the app closed). The whole list travels as one
// text value, DP 133 "schedules" - format in the bridge's src/schedule.h:
//   "group,when,days,action,enabled,guard,last;..."
//   when = HHMM | B<NN | B>NN | G0 | G1 | S0 | S1 | T<epoch>, days = bit mask (bit 0 = Monday),
//   guard = min battery % for switching on (0 = none), last = "<epoch>:ok|low|miss" (set by the bridge)
import React, { useEffect, useRef, useState } from 'react';
import { Input, Text, View, createSelectorQuery, showModal } from '@ray-js/ray';
import { Circle, Icon, Switch } from '@ray-js/smart-ui';
import * as ic from '../../res/icons';
import styles from './index.module.less';
import { BatteryRing, CardHead } from './ui';

const BLUE = '#007aff';
const RED = '#e24b4a'; // same colours as the Home battery ring
const ORANGE = '#ef9f27';
const GREEN = '#1d9e75';
const MAX_PER_GROUP = 8;
const GUARD_DEFAULT = 20; // % - a sensible floor for the EB3A's LiFePO4 battery

type Group = 'ac' | 'dc' | 'light';
type Kind = 'time' | 'below' | 'above' | 'gridLost' | 'gridBack' | 'solarLost' | 'solarBack' | 'timer';
export type Entry = {
  group: Group;
  kind: Kind;
  hour: number;
  minute: number;
  level: number; // battery %, for below / above
  at: number; // timer end, epoch seconds
  days: number;
  action: string;
  enabled: boolean;
  guard: number; // 0 = no battery guard
  lastAt: number;
  last: '' | 'ok' | 'low' | 'miss';
};

const GROUPS: { key: Group; name: string; icon: string; actions: [string, string][] }[] = [
  { key: 'ac', name: 'AC', icon: ic.plug, actions: [['on', 'On'], ['off', 'Off']] },
  { key: 'dc', name: 'DC + USB', icon: ic.usb, actions: [['on', 'On'], ['off', 'Off']] },
  { key: 'light', name: 'Light', icon: ic.bulb, actions: [['low', 'Low'], ['high', 'High'], ['sos', 'SOS'], ['off', 'Off']] },
];
const DAY_NAMES = ['Mo', 'Tu', 'We', 'Th', 'Fr', 'Sa', 'Su'];
const EVERY_DAY = 127;
const WEEKDAYS = 31;
const WEEKEND = 96;

const cx = (...c: (string | false | undefined)[]) => c.filter(Boolean).join(' ');
const two = (n: number) => (n < 10 ? `0${n}` : `${n}`);
const hm = (d: Date) => `${two(d.getHours())}:${two(d.getMinutes())}`;
const nowS = () => Math.floor(Date.now() / 1000);

// "59:12" or "1:05:09" until epoch `at`
export function countdown(at: number): string {
  const s = Math.max(0, at - nowS());
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  return h ? `${h}:${two(m)}:${two(s % 60)}` : `${m}:${two(s % 60)}`;
}

// The running countdown timer of one output (ac / dc / light), if any.
export function timerFor(text: string, group: string): Entry | null {
  return parse(text).find(e => e.kind === 'timer' && e.enabled && e.group === group && e.at > nowS()) || null;
}

// Re-renders every second while `on`, for live countdowns.
export function useSecondTick(on: boolean) {
  const [, tick] = useState(0);
  useEffect(() => {
    if (!on) return undefined;
    const t = setInterval(() => tick(x => x + 1), 1000);
    return () => clearInterval(t);
  }, [on]);
}

// ------------------------------------------------------------------ text <-> entries
export function parse(text: string): Entry[] {
  const out: Entry[] = [];
  (text || '').split(';').forEach(item => {
    const f = item.split(',');
    if (f.length !== 5 && f.length !== 7) return;
    const w = f[1];
    const e: Entry = {
      group: f[0] as Group,
      kind: 'time',
      hour: 0,
      minute: 0,
      level: 20,
      at: 0,
      days: Number(f[2]) || 0,
      action: f[3],
      enabled: f[4] === '1',
      guard: Number(f[5]) || 0,
      lastAt: 0,
      last: '',
    };
    if (/^\d{4}$/.test(w)) {
      e.hour = Math.floor(Number(w) / 100);
      e.minute = Number(w) % 100;
    } else if (/^B[<>]\d+$/.test(w)) {
      e.kind = w[1] === '<' ? 'below' : 'above';
      e.level = Number(w.slice(2));
    } else if (w === 'G0' || w === 'G1') {
      e.kind = w === 'G0' ? 'gridLost' : 'gridBack';
    } else if (w === 'S0' || w === 'S1') {
      e.kind = w === 'S0' ? 'solarLost' : 'solarBack';
    } else if (/^T\d+$/.test(w)) {
      e.kind = 'timer';
      e.at = Number(w.slice(1));
    } else return;
    const m = /^(\d+):(ok|low|miss)$/.exec(f[6] || '');
    if (m) {
      e.lastAt = Number(m[1]);
      e.last = m[2] as Entry['last'];
    }
    out.push(e);
  });
  return out;
}

function whenCode(e: Entry) {
  switch (e.kind) {
    case 'below': return `B<${e.level}`;
    case 'above': return `B>${e.level}`;
    case 'gridLost': return 'G0';
    case 'gridBack': return 'G1';
    case 'solarLost': return 'S0';
    case 'solarBack': return 'S1';
    case 'timer': return `T${e.at}`;
    default: return `${two(e.hour)}${two(e.minute)}`;
  }
}

export function format(list: Entry[]): string {
  return list
    .map(e => `${e.group},${whenCode(e)},${e.days},${e.action},${e.enabled ? 1 : 0},${e.guard},${e.last ? `${e.lastAt}:${e.last}` : ''}`)
    .join(';');
}

// ------------------------------------------------------------------ wording
export function daysText(d: number): string {
  if (!d) return 'Once';
  if (d === EVERY_DAY) return 'Every day';
  if (d === WEEKDAYS) return 'Weekdays';
  if (d === WEEKEND) return 'Weekend';
  return DAY_NAMES.filter((_, i) => d & (1 << i)).join(', ') || 'No days';
}

function actionText(g: Group, a: string) {
  return GROUPS.find(x => x.key === g)?.actions.find(x => x[0] === a)?.[1] || a;
}

const switchesOn = (e: Entry) => e.action !== 'off';
const guardApplies = (e: Entry) => switchesOn(e) && e.kind !== 'below';

function whenText(e: Entry) {
  switch (e.kind) {
    case 'below': return `Battery ≤ ${e.level}%`;
    case 'above': return `Battery ≥ ${e.level}%`;
    case 'gridLost': return 'Grid goes off';
    case 'gridBack': return 'Grid comes on';
    case 'solarLost': return 'Solar stops';
    case 'solarBack': return 'Solar starts';
    case 'timer': {
      return `${actionText(e.group, e.action)} in ${countdown(e.at)}`;
    }
    default: return `${two(e.hour)}:${two(e.minute)}`;
  }
}

function dayWord(d: Date) {
  const today = new Date();
  const tomorrow = new Date(today.getTime() + 86400000);
  if (d.toDateString() === today.toDateString()) return 'today';
  if (d.toDateString() === tomorrow.toDateString()) return 'tomorrow';
  return DAY_NAMES[(d.getDay() + 6) % 7];
}

// Next time a time entry or timer runs (phone clock = bridge clock), or null.
export function nextRun(e: Entry): Date | null {
  if (!e.enabled) return null;
  if (e.kind === 'timer') return e.at > nowS() ? new Date(e.at * 1000) : null;
  if (e.kind !== 'time') return null;
  const now = new Date();
  for (let k = 0; k < 8; k++) {
    const d = new Date(now.getFullYear(), now.getMonth(), now.getDate() + k, e.hour, e.minute);
    if (d > now && (!e.days || e.days & (1 << ((d.getDay() + 6) % 7)))) return d;
  }
  return null;
}

function lastText(e: Entry): { text: string; color?: string } | null {
  if (!e.last || !e.lastAt) return null;
  const d = new Date(e.lastAt * 1000);
  const when = `${dayWord(d) === 'today' ? '' : `${dayWord(d)} `}${hm(d)}`;
  if (e.last === 'ok') return { text: `Last ran ${when} ✓`, color: GREEN };
  if (e.last === 'low') return { text: `Skipped ${when} – battery below ${e.guard}%`, color: ORANGE };
  return { text: `Missed ${when} – no Bluetooth (EB3A asleep?)`, color: RED };
}

// Same output, same trigger, a shared day: a duplicate or a contradiction, so saving is blocked.
export function findClash(list: Entry[], d: Entry, skip: number): string {
  for (let k = 0; k < list.length; k++) {
    const x = list[k];
    if (k === skip || x.group !== d.group) continue;
    if (d.kind === 'timer' && x.kind === 'timer') return 'A timer is already set for this output – change or delete that one.';
    if (x.kind !== d.kind || d.kind === 'timer') continue;
    if (d.kind === 'time' && (x.hour !== d.hour || x.minute !== d.minute)) continue;
    if ((d.kind === 'below' || d.kind === 'above') && x.level !== d.level) continue;
    const both = (x.days || EVERY_DAY) & (d.days || EVERY_DAY); // "once" (0) can fall on any day
    if (!both || (!x.enabled && !x.days)) continue; // a "once" that already ran (switched off) doesn't clash
    const shared = !x.days || !d.days ? 'the same day' : daysText(both);
    return x.action === d.action
      ? `Already set: ${whenText(x)} ${actionText(x.group, x.action)} on ${shared}.`
      : `Clashes with ${whenText(x)} ${actionText(x.group, x.action)} on ${shared} – both can't run at once. Change the time, level or days.`;
  }
  return '';
}

// ------------------------------------------------------------------ small controls
const SOFT = 'rgba(128,128,128,0.12)';
const TINT = 'rgba(0,122,255,0.12)';
const MUTED_ICON = 'var(--app-B1-N3, #6e6e73)';
const WHEN_H = '300rpx'; // the "When" area keeps (at least) one height, so Next below doesn't jump much

function Seg<T extends string | number>({ options, value, onChange }: { options: [T, string][]; value: T; onChange: (v: T) => void }) {
  return (
    <View className={styles.seg} style={{ marginTop: '20rpx' }}>
      {options.map(([v, label]) => (
        <View key={String(v)} className={cx(styles.segBtn, v === value && styles.segSel)} onClick={() => onChange(v)}>
          <Text>{label}</Text>
        </View>
      ))}
    </View>
  );
}

// Big output tiles (icon above the name). Once one is picked they fold into a single line;
// tap the line to change it.
function Tiles({ value, onChange, startOpen, counts, alwaysOpen }: { value: Group; onChange: (g: Group) => void; startOpen?: boolean; counts?: Record<string, number>; alwaysOpen?: boolean }) {
  const [open, setOpen] = useState(!!startOpen || !!alwaysOpen);
  const cur = GROUPS.find(g => g.key === value)!;
  if (!open)
    // folded: one row like the other folds (icon + name, arrow); tap to pick another output
    return (
      <View className={styles.foldRow} style={{ padding: '14rpx 0' }} onClick={() => setOpen(true)}>
        <View className={styles.foldLeft}>
          <Icon name={cur.icon} size="44rpx" color={BLUE} />
          <Text className={styles.foldName}>{cur.name}</Text>
        </View>
        <View className={styles.foldLeft}>
          <Text className={styles.foldSum}>Change</Text>
          <Text className={styles.chev}>▾</Text>
        </View>
      </View>
    );
  return (
    <View style={{ display: 'flex', gap: '20rpx', justifyContent: 'center', marginTop: '8rpx' }}>
      {GROUPS.map(g => {
        const sel = g.key === value;
        return (
          <View
            key={g.key}
            onClick={() => {
              onChange(g.key);
              if (!alwaysOpen) setOpen(false);
            }}
            className={cx(styles.segBtn, sel && styles.segSel)}
            style={{ margin: 0, height: 'auto', padding: '20rpx 0 16rpx', flexDirection: 'column', gap: '8rpx' }}
          >
            {/* an icon button: the same colours, background and text as every other button, only taller */}
            <Icon name={g.icon} size="56rpx" color={sel ? '#ffffff' : MUTED_ICON} />
            <Text>{g.name}</Text>
            {counts ? (
              <Text className={styles.hint}>
                {counts[g.key] ? `${counts[g.key]} set` : 'none'}
              </Text>
            ) : null}
          </View>
        );
      })}
    </View>
  );
}

// Two-sided switch: "Off (o) On", "Falls to (o) Rises to". The active side is bold and blue.
function TwoWay(props: { left: string; right: string; value: boolean; onChange: (v: boolean) => void; label?: string; leftIcon?: string; rightIcon?: string }) {
  const { left, right, value, onChange, label } = props;
  const side = (on: boolean) => ({ fontSize: '30rpx', fontWeight: on ? 600 : 400, color: on ? BLUE : undefined, opacity: on ? 1 : 0.5 } as any);
  const word = (on: boolean, text: string, icon: string | undefined, pick: boolean) => (
    <View style={{ display: 'flex', alignItems: 'center', gap: '8rpx', opacity: on ? 1 : 0.5 }} onClick={() => onChange(pick)}>
      {icon && !pick ? <Icon name={icon} size="40rpx" color={on ? BLUE : MUTED_ICON} /> : null}
      <Text style={{ ...side(on), opacity: 1 }}>{text}</Text>
      {icon && pick ? <Icon name={icon} size="40rpx" color={on ? BLUE : MUTED_ICON} /> : null}
    </View>
  );
  return (
    <View className={styles.line} style={{ alignItems: 'center', marginTop: '12rpx' }}>
      {label ? <Text className={styles.label} style={{ flex: 1 }}>{label}</Text> : <View style={{ flex: 1 }} />}
      <View style={{ display: 'flex', alignItems: 'center', gap: '16rpx' }}>
        {word(!value, left, props.leftIcon, false)}
        <Switch checked={value} activeColor={BLUE} onChange={ev => onChange(!!ev.detail)} />
        {word(value, right, props.rightIcon, true)}
      </View>
      <View style={{ flex: label ? 0 : 1 }} />
    </View>
  );
}

// A labelled On/Off switch row ("For", "After timer").
function OnOffRow({ label, hint, on, onChange, first }: { label: string; hint?: string; on: boolean; onChange: (v: boolean) => void; first?: boolean }) {
  return (
    <View className={cx(styles.line, first && styles.lineFirst)} style={{ marginTop: first ? 0 : '16rpx', alignItems: 'center' }}>
      <View style={{ flex: 1 }}>
        <Text className={styles.label}>{label}</Text>
        {hint ? (
          <Text className={styles.hint} style={{ display: 'block' }}>
            {hint}
          </Text>
        ) : null}
      </View>
      <Text style={{ marginRight: '16rpx', fontWeight: 600, color: on ? BLUE : undefined }}>{on ? 'On' : 'Off'}</Text>
      <Switch checked={on} activeColor={BLUE} onChange={ev => onChange(!!ev.detail)} />
    </View>
  );
}

const pointY = (e: any) => {
  const d = e.detail && typeof e.detail === 'object' ? e.detail : null; // Ray tap events carry x / y here
  const t = (e.touches && e.touches[0]) || (e.changedTouches && e.changedTouches[0]) || d || e;
  return { x: t.clientX ?? t.pageX ?? t.x, y: t.clientY ?? t.pageY ?? t.y };
};
// mouse moves only count while the button is held (the page build maps mouse moves to touch moves)
const dragging = (e: any) => !(e.type === 'mousemove' && !(e.buttons & 1));

// Drum column: swipe up/down (or drag with the mouse) to change, tap the dim numbers above/below.
function Wheel({ value, max, label, onChange, selected, onSelect, onTyped, onDone }: { value: number; max: number; label: string; onChange: (v: number) => void; selected?: boolean; onSelect?: () => void; onTyped?: (v: number, digits: number) => void; onDone?: () => void }) {
  const ref = useRef<{ y: number | null; v: number }>({ y: null, v: value });
  const wrap = (v: number) => ((v % (max + 1)) + max + 1) % (max + 1);
  const STEP = 22; // px per number
  const move = (e: any) => {
    if (!dragging(e)) {
      ref.current.y = null;
      return;
    }
    const { y } = pointY(e);
    if (y == null) return;
    if (ref.current.y == null) {
      ref.current = { y, v: value };
      return;
    }
    const n = Math.round((ref.current.y - y) / STEP); // finger up = bigger number, like a phone clock
    const v = wrap(ref.current.v + n);
    if (v !== value) onChange(v);
  };
  const end = () => (ref.current.y = null);
  const small = { fontSize: '36rpx', opacity: 0.35, lineHeight: '52rpx', fontVariantNumeric: 'tabular-nums' } as any;
  return (
    <View style={{ display: 'flex', flexDirection: 'column', alignItems: 'center', touchAction: 'none', userSelect: 'none', padding: '0 12rpx' } as any}
      onTouchStart={move} onTouchMove={move} onTouchEnd={end}>
      <Text style={small} onClick={() => onChange(wrap(value - 1))}>{two(wrap(value - 1))}</Text>
      <View onClick={selected ? undefined : onSelect} style={{ borderRadius: '16rpx', padding: '0 8rpx', backgroundColor: selected ? TINT : 'transparent', borderBottom: `4rpx solid ${selected ? BLUE : 'transparent'}` }}>
        {selected ? (
          <Input
            type="number"
            focus
            maxlength={2}
            value=""
            placeholder={two(value)}
            style={{ fontSize: '84rpx', color: BLUE, lineHeight: '100rpx', height: '100rpx', width: '110rpx', textAlign: 'center', fontVariantNumeric: 'tabular-nums' } as any}
            onInput={(e: any) => {
              const t = String((e && e.detail && e.detail.value) || '').replace(/\D/g, '').slice(0, 2);
              if (t) onTyped?.(Math.min(max, Number(t)), t.length);
            }}
            onBlur={() => onDone?.()}
            onConfirm={() => onDone?.()}
          />
        ) : (
          <Text style={{ fontSize: '84rpx', color: BLUE, lineHeight: '100rpx', fontVariantNumeric: 'tabular-nums' } as any}>{two(value)}</Text>
        )}
      </View>
      <Text style={small} onClick={() => onChange(wrap(value + 1))}>{two(wrap(value + 1))}</Text>
      <Text className={styles.hint}>{label}</Text>
    </View>
  );
}

// Swipeable digits plus a keypad. Tap a column (hours / minutes / seconds) and type: "2","0" sets 20
// and moves on to the next column. A first digit that can't start a valid number (e.g. 3 for hours)
// is taken on its own. Swiping a column also selects it.
// keypadOnTap: the keypad shows only after tapping hours or minutes (tap again to hide), so the
// schedule editor fits a phone screen; swiping the wheels works either way.
function TimeEntry(props: { values: number[]; maxes: number[]; labels: string[]; onChange: (v: number[]) => void; keypadOnTap?: boolean }) {
  const [sel, setSel] = useState(-1); // the column being typed, -1 = none
  const setCol = (i: number, v: number) => props.onChange(props.values.map((y, k) => (k === i ? v : y)));
  return (
    <View>
      <View style={{ display: 'flex', justifyContent: 'center', alignItems: 'flex-start', marginTop: '12rpx' }}>
        {props.values.map((v, i) => (
          <React.Fragment key={i}>
            {i ? <Text style={{ fontSize: '84rpx', color: BLUE, lineHeight: '100rpx', marginTop: '52rpx' }}>:</Text> : null}
            <Wheel
              value={v}
              max={props.maxes[i]}
              label={props.labels[i]}
              selected={sel === i}
              onSelect={() => setSel(i)}
              onChange={x => setCol(i, x)}
              onTyped={(x, digits) => {
                setCol(i, x);
                // two digits (or no second digit possible): on to the next column, or done
                if (digits === 2 || x * 10 > props.maxes[i]) setSel(i < props.values.length - 1 ? i + 1 : -1);
              }}
              onDone={() => setSel(s0 => (s0 === i ? -1 : s0))}
            />
          </React.Fragment>
        ))}
      </View>
    </View>
  );
}

// Battery % as the Home page arc: drag along the arc (or tap it) to set it, or swipe the big
// number up/down for single steps (e.g. 51%). Used for battery triggers and the battery guard.
function ArcSlider(props: { id: string; value: number; onChange: (v: number) => void; caption: string; min: number; max: number; size?: number }) {
  const { value, onChange, min, max } = props;
  const box = useRef<{ left: number; top: number; width: number; height: number } | null>(null);
  const drag = useRef<{ mode: 'arc' | 'num' | null; y: number; v: number }>({ mode: null, y: 0, v: value });
  const clamp = (v: number) => Math.max(min, Math.min(max, v));
  const measure = () =>
    new Promise<any>(resolve => {
      createSelectorQuery()
        .select(`#${props.id}`)
        .boundingClientRect((r: any) => {
          box.current = r ? { left: r.left, top: r.top, width: r.width, height: r.height } : null;
          resolve(box.current);
        })
        .exec();
    });
  const handle = async (e: any, start: boolean) => {
    if (!dragging(e)) {
      drag.current.mode = null;
      return;
    }
    const { x, y } = pointY(e);
    if (x == null || y == null) return;
    const b = start || !box.current ? await measure() : box.current;
    if (!b) return;
    const cx0 = b.left + b.width / 2;
    const cy0 = b.top + b.height / 2;
    if (start || drag.current.mode == null) {
      // inside the ring = swipe the number; on the ring = drag along the arc
      const r = Math.hypot(x - cx0, y - cy0);
      drag.current = { mode: r < b.width * 0.3 ? 'num' : 'arc', y, v: value };
    }
    if (drag.current.mode === 'num') {
      const v = clamp(drag.current.v + Math.round((drag.current.y - y) / 12)); // finger up = higher
      if (v !== value) onChange(v);
      return;
    }
    // the arc runs clockwise from 144° (bottom left) through the top to 36° (bottom right): 252°
    const a = (Math.atan2(y - cy0, x - cx0) * 180) / Math.PI;
    const rel = (((a - 144) % 360) + 360) % 360;
    const f = rel <= 252 ? rel / 252 : rel < 306 ? 1 : 0; // in the bottom gap: nearest end
    const v = clamp(Math.round(f * 100));
    if (v !== value) onChange(v);
  };
  const end = () => (drag.current.mode = null);
  const small = { fontSize: '30rpx', opacity: 0.35, lineHeight: '40rpx' } as any;
  return (
    <View style={{ display: 'flex', justifyContent: 'center', marginTop: '16rpx' }}>
      <View
        id={props.id}
        style={{ position: 'relative', touchAction: 'none', userSelect: 'none' } as any}
        onTouchStart={(e: any) => handle(e, true)}
        onTouchMove={(e: any) => handle(e, false)}
        onTouchEnd={end}
        onClick={(e: any) => handle(e, true).then(end)}
      >
        <BatteryRing percent={value} />
        <View style={{ position: 'absolute', top: 0, bottom: 0, left: 0, right: 0, display: 'flex', flexDirection: 'column', alignItems: 'center', justifyContent: 'center' } as any}>
          <Text style={small} onClick={() => onChange(clamp(value + 1))}>{value < max ? value + 1 : ' '}</Text>
          <Text className={styles.pct} style={{ margin: 0 }}>
            {value}
            <Text className={styles.pctU}>%</Text>
          </Text>
          <Text style={small} onClick={() => onChange(clamp(value - 1))}>{value > min ? value - 1 : ' '}</Text>
        </View>
      </View>
    </View>
  );
}

// Solar or grid, then goes off / comes on - two switches like Falls to / Rises to.
function PowerPick({ kind, onChange }: { kind: Kind; onChange: (k: Kind) => void }) {
  const grid = kind === 'gridLost' || kind === 'gridBack';
  const on = kind === 'gridBack' || kind === 'solarBack';
  const make = (g: boolean, o: boolean): Kind => (g ? (o ? 'gridBack' : 'gridLost') : o ? 'solarBack' : 'solarLost');
  return (
    <View style={{ marginTop: '8rpx' }}>
      <TwoWay left="Solar" right="Grid" leftIcon={ic.solarPanel} rightIcon={ic.buildingFactory2} value={grid} onChange={g => onChange(make(g, on))} />
      <TwoWay left="Goes off" right="Comes on" value={on} onChange={o => onChange(make(grid, o))} />
      <View style={{ display: 'flex', justifyContent: 'center', alignItems: 'center', gap: '16rpx', marginTop: '48rpx' }}>
        <Icon name={grid ? ic.buildingFactory2 : ic.solarPanel} size="96rpx" color={BLUE} />
        <Text style={{ fontSize: '40rpx' }}>{grid ? 'Grid' : 'Solar'} {on ? 'comes on' : 'goes off'}</Text>
      </View>
    </View>
  );
}

// Repeat: tap the days (Mo–Su), evenly spaced across the card. A blue ring goes round Mon–Fri
// (weekdays), Sat–Sun (weekend) or all seven (every day). Under it a blue drop-down (like the Save
// button) for Once / Every day / Weekdays / Weekend, so you don't have to tap days off one by one.
function Days({ value, onChange, unset, onPreset }: { value: number; onChange: (d: number) => void; unset?: boolean; onPreset?: () => void }) {
  const [open, setOpen] = useState(false);
  const every = value === EVERY_DAY;
  const wd = !every && (value & WEEKDAYS) === WEEKDAYS;
  const we = !every && (value & WEEKEND) === WEEKEND;
  const presets: [number, string][] = [
    [0, 'Once'],
    [EVERY_DAY, 'Every day'],
    [WEEKDAYS, 'Weekdays'],
    [WEEKEND, 'Weekend'],
  ];
  const custom = !presets.some(([v]) => v === value);
  const ring = (flex: number, on: boolean): any => ({
    flex,
    margin: '0 3rpx',
    borderRadius: '50rpx',
    border: `3rpx solid ${on ? BLUE : 'transparent'}`,
  });
  return (
    <View style={{ padding: '4rpx 0 8rpx' }}>
      <View
        className={styles.pill}
        onClick={() => setOpen(o => !o)}
        style={{ position: 'relative', textAlign: 'center', backgroundColor: BLUE, borderColor: 'transparent', color: '#ffffff', fontWeight: 600, marginBottom: '12rpx' }}
      >
        <Text>{unset ? 'Choose' : daysText(value)}</Text>
        <Text style={{ position: 'absolute', right: '32rpx' }}>{open ? '▴' : '▾'}</Text>
      </View>
      {open
        ? presets.map(([v, label]) => (
            <View
              key={label}
              onClick={() => {
                onChange(v);
                setOpen(false);
                onPreset?.();
              }}
              style={{ display: 'flex', alignItems: 'center', justifyContent: 'center', gap: '10rpx', padding: '20rpx 8rpx', borderTop: '2rpx solid rgba(128,128,128,0.12)' }}
            >
              {!unset && v === value ? <Icon name={ic.check} size="32rpx" color={BLUE} /> : null}
              <Text style={{ fontSize: '30rpx', color: !unset && v === value ? BLUE : undefined, fontWeight: !unset && v === value ? 600 : 400 }}>{label}</Text>
            </View>
          )).concat(
            <View
              key="custom"
              onClick={() => setOpen(false)}
              style={{ display: 'flex', alignItems: 'center', justifyContent: 'center', gap: '10rpx', padding: '20rpx 8rpx', borderTop: '2rpx solid rgba(128,128,128,0.12)' }}
            >
              {custom ? <Icon name={ic.check} size="32rpx" color={BLUE} /> : null}
              <Text style={{ fontSize: '30rpx', color: custom ? BLUE : undefined, fontWeight: custom ? 600 : 400 }}>Choose days…</Text>
            </View>,
          )
        : null}
      {/* seven equal slots; the rings are drawn on a layer behind them so the spacing stays even.
          Hidden while the list is open. */}
      {open ? null : (
      <View style={{ position: 'relative', display: 'flex', padding: '10rpx 0' }}>
        <View style={{ position: 'absolute', left: 0, right: 0, top: 0, bottom: 0, display: 'flex' }}>
          {every ? (
            <View style={ring(1, true)} />
          ) : (
            <>
              <View style={ring(5, wd)} />
              <View style={ring(2, we)} />
            </>
          )}
        </View>
        {DAY_NAMES.map((n, i) => {
          const on = !!(value & (1 << i));
          return (
            <View key={n} style={{ flex: 1, display: 'flex', justifyContent: 'center', position: 'relative' }}>
              <View
                onClick={() => onChange(value ^ (1 << i))}
                style={{
                  width: '66rpx',
                  height: '66rpx',
                  borderRadius: '33rpx',
                  display: 'flex',
                  alignItems: 'center',
                  justifyContent: 'center',
                  backgroundColor: on ? BLUE : SOFT,
                  color: on ? '#ffffff' : undefined,
                  fontSize: '24rpx',
                  fontWeight: 600,
                }}
              >
                <Text>{n}</Text>
              </View>
            </View>
          );
        })}
      </View>
      )}
    </View>
  );
}

// A section that folds into a full-width bar (centred text) showing the current choice, like the
// output picker. Tap the bar, or the section title, to open / close it.
function Fold2(props: { title: string; summary: string; open: boolean; onToggle: () => void; icon?: string; waiting?: boolean; first?: boolean; children: React.ReactNode }) {
  // one step of the flow: the shared card header (icon, title, value, arrow); tap it to open or close
  return (
    <View style={props.first ? undefined : { borderTop: '2rpx solid rgba(128,128,128,0.15)', marginTop: '16rpx' }}>
      <View style={{ padding: '22rpx 0' }}>
      <CardHead icon={props.icon || ic.clock} title={props.title} dim={props.waiting} onClick={props.waiting ? undefined : props.onToggle}>
        {props.open ? null : (
          <Text className={styles.foldSum} style={{ textAlign: 'right' }}>
            {props.summary}
          </Text>
        )}
        {props.waiting ? null : <Text className={styles.chev}>{props.open ? '▴' : '▾'}</Text>}
      </CardHead>
      </View>
      {props.open ? <View style={{ paddingBottom: '8rpx' }}>{props.children}</View> : null}
    </View>
  );
}

const Section = ({ children }: { children: React.ReactNode }) => (
  <Text className={styles.hint} style={{ display: 'block', margin: '28rpx 0 0' }}>
    {children}
  </Text>
);

function Warn({ text }: { text: string }) {
  return (
    <View style={{ display: 'flex', alignItems: 'flex-start', gap: '10rpx', marginTop: '20rpx' }}>
      <Icon name={ic.alertTriangle} size="34rpx" color={ORANGE} />
      <Text className={styles.hint} style={{ color: ORANGE }}>
        {text}
      </Text>
    </View>
  );
}

// ------------------------------------------------------------------ schedule editor (full screen)
// The editor is a short flow: output (on/off) → When → Repeat → Battery guard. A new schedule starts
// with nothing chosen and only the first step open; each finished step folds into its summary row and
// the next one opens. Tap a finished row to change it. Editing an existing schedule: all rows folded.
type Step = 'action' | 'when' | 'repeat' | 'guard';
function Editor(props: { list: Entry[]; index: number; start: Entry; onSave: (list: Entry[]) => void; onClose: () => void; live: Live; onNow: (g: Group, action: string) => void }) {
  const [d, setD] = useState<Entry>(props.start);
  const set = (p: Partial<Entry>) => setD(x => ({ ...x, ...p }));
  const def = GROUPS.find(g => g.key === d.group)!;
  const whenGroup = d.kind === 'below' || d.kind === 'above' ? 'battery' : d.kind === 'time' ? 'time' : d.kind === 'timer' ? 'timer' : 'power';
  const isNew = props.index < 0;
  // Timer: "In" = do it later and leave it; "For" = do it now and switch back afterwards
  const [timerFor, setTimerFor] = useState(false);
  const [tHm, setTHm] = useState([0, 15]);
  const [done, setDone] = useState<Record<Step, boolean>>({ action: !isNew, when: !isNew, repeat: !isNew, guard: !isNew });
  const [groupPicked, setGroupPicked] = useState(!isNew); // a new schedule starts with no output chosen
  const [whenPicked, setWhenPicked] = useState(!isNew); // Time / Battery / Solar-grid tapped
  const [daysTouched, setDaysTouched] = useState(!isNew); // a day circle tapped
  const [open, setOpen] = useState<Step | null>(isNew ? 'action' : null);
  const [showWhy, setShowWhy] = useState(false);

  const isTimer = d.kind === 'timer';
  const steps: Step[] = isTimer ? ['action', 'when'] : guardApplies(d) ? ['action', 'when', 'repeat', 'guard'] : ['action', 'when', 'repeat'];
  const finish = (st: Step) => {
    const nd = { ...done, [st]: true };
    setDone(nd);
    setOpen(steps.find(x => !nd[x]) || null); // the next open step, or all folded
  };
  const reachable = (st: Step) => steps.slice(0, steps.indexOf(st)).every(x => done[x]);
  const allDone = steps.every(x => done[x]);
  const clash = allDone ? findClash(props.list, d, props.index) : '';
  const canSave = allDone && !clash;
  const save = () => {
    if (!canSave) {
      setShowWhy(true);
      return;
    }
    if (isTimer) {
      const secs = tHm[0] * 3600 + tHm[1] * 60;
      if (timerFor) props.onNow(d.group, d.action); // now; the timer switches it back
      const t: Entry = { ...d, kind: 'timer', at: nowS() + secs, days: 0, enabled: true, guard: 0, action: timerFor ? opposite(d.action) : d.action };
      props.onSave([...props.list, t]);
      return;
    }
    props.onSave(isNew ? [...props.list, d] : props.list.map((x, k) => (k === props.index ? d : x)));
  };
  // the light goes back to the mode it had (or Low); AC / DC simply flip
  const opposite = (a: string) =>
    d.group === 'light' ? (a !== 'off' ? 'off' : props.live.light && props.live.light !== 'off' ? props.live.light : 'low') : a === 'on' ? 'off' : 'on';
  const dur = `${tHm[0] ? `${tHm[0]} h ` : ''}${tHm[1]} min`;
  const timerSentence = () => {
    const what = `${def.name} ${actionWord(d.action).toLowerCase()}`;
    return timerFor ? `${what} now, back to ${actionWord(opposite(d.action)).toLowerCase()} after ${dur}` : `${what} in ${dur}, then it stays that way`;
  };
  const toggle = (st: Step) => setOpen(o => (o === st ? null : st));
  const next = (st: Step) => (
    <View className={styles.pill} style={{ backgroundColor: BLUE, borderColor: 'transparent', color: '#ffffff', fontWeight: 600, margin: '20rpx 0 0' }} onClick={() => finish(st)}>
      <Text>Next</Text>
    </View>
  );
  const actionWord = (a: string) => def.actions.find(x => x[0] === a)?.[1] || a;
  const daysUnset = !done.repeat && !daysTouched;

  return (
    <View className={styles.card}>
      {/* 1. the output itself: its icon and name, Off / On (light: its modes) as buttons */}
      <Fold2
        first
        title={groupPicked ? def.name : 'Output'}
        icon={groupPicked ? def.icon : ic.plug}
        summary={done.action ? actionWord(d.action) : ''}
        open={open === 'action'}
        onToggle={() => toggle('action')}
      >
        {/* which output (none chosen for a new schedule); picking another one asks for its action again */}
        <Tiles
          alwaysOpen
          value={(groupPicked ? d.group : '') as Group}
          onChange={g => {
            setGroupPicked(true);
            if (g === d.group) return;
            set({ group: g, action: GROUPS.find(x => x.key === g)!.actions[0][0], guard: GUARD_DEFAULT });
            setDone(x => ({ ...x, action: false }));
          }}
        />
        {!groupPicked ? null : d.group === 'light' ? (
          <Seg
            options={def.actions}
            value={done.action ? d.action : ''}
            onChange={action => {
              set({ action, guard: action === 'off' ? 0 : d.guard || GUARD_DEFAULT });
              finish('action');
            }}
          />
        ) : (
          <View>
            <TwoWay left="Off" right="On" value={d.action === 'on'} onChange={on => set({ action: on ? 'on' : 'off', guard: on ? d.guard || GUARD_DEFAULT : 0 })} />
            {next('action')}
          </View>
        )}
      </Fold2>

      {/* 2. when: pick Time / Battery / Solar-grid, set it, Next */}
      <Fold2 title="When" icon={ic.clock} summary={done.when ? (isTimer ? `${timerFor ? 'For' : 'In'} ${dur}` : whenText(d)) : ''} open={open === 'when'} waiting={!reachable('when')} onToggle={() => toggle('when')}>
        <Seg
          options={[
            ['time', 'Time'],
            ['battery', 'Battery'],
            ['power', 'Power'],
            ...(isNew ? ([['timer', 'Timer']] as [string, string][]) : []),
          ]}
          value={whenPicked ? whenGroup : ''}
          onChange={v => {
            setWhenPicked(true);
            set(v === 'battery' ? { kind: 'below', level: 20 } : v === 'power' ? { kind: 'gridLost' } : v === 'timer' ? { kind: 'timer' } : { kind: 'time' });
          }}
        />
        {whenPicked ? (
          <View>
            <View style={{ minHeight: WHEN_H }}>
              {d.kind === 'time' ? (
                <TimeEntry keypadOnTap values={[d.hour, d.minute]} maxes={[23, 59]} labels={['Hours', 'Minutes']} onChange={([hour, minute]) => set({ hour, minute })} />
              ) : null}
              {whenGroup === 'battery' ? (
                <View>
                  <TwoWay left="Falls to" right="Rises to" value={d.kind === 'above'} onChange={up => set({ kind: up ? 'above' : 'below', level: up ? 100 : 20 })} />
                  <ArcSlider id="trigarc" value={d.level} min={1} max={100} onChange={level => set({ level })} caption={d.kind === 'below' ? 'falls to' : 'rises to'} />
                </View>
              ) : null}
              {whenGroup === 'power' ? <PowerPick kind={d.kind} onChange={kind => set({ kind })} /> : null}
              {isTimer ? (
                <View>
                  <TwoWay left="In" right="For" value={timerFor} onChange={setTimerFor} />
                  <TimeEntry keypadOnTap values={tHm} maxes={[23, 59]} labels={['Hours', 'Minutes']} onChange={setTHm} />
                  <Text className={styles.hint} style={{ display: 'block', textAlign: 'center', marginTop: '8rpx' }}>
                    {timerSentence()}
                  </Text>
                </View>
              ) : null}
            </View>
            {next('when')}
          </View>
        ) : null}
      </Fold2>

      {/* 3. repeat: a choice from the drop-down moves on by itself; your own days need Next */}
      {isTimer ? null : (
      <Fold2 title="Repeat" icon={ic.repeat} summary={done.repeat ? daysText(d.days) : ''} open={open === 'repeat'} waiting={!reachable('repeat')} onToggle={() => toggle('repeat')}>
        <Days
          value={daysUnset ? 0 : d.days}
          unset={daysUnset}
          onChange={days => {
            set({ days });
            setDaysTouched(true);
          }}
        />
        {!daysUnset ? next('repeat') : null}
      </Fold2>
      )}

      {/* 4. battery guard (only when it can apply): Off finishes, On shows the level and Next */}
      {guardApplies(d) && !isTimer ? (
        <Fold2
          title="Battery guard"
          icon={ic.shield}
          summary={done.guard ? (d.guard ? `Skip below ${d.guard}%` : 'Off') : ''}
          open={open === 'guard'}
          waiting={!reachable('guard')}
          onToggle={() => toggle('guard')}
        >
          <TwoWay left="Off" right="On" value={!!d.guard} onChange={on => set({ guard: on ? d.guard || GUARD_DEFAULT : 0 })} />
          {d.guard ? <ArcSlider id="guardarc" value={d.guard} min={5} max={90} onChange={guard => set({ guard })} caption="skip below" /> : null}
          {next('guard')}
        </Fold2>
      ) : null}

      {done.repeat && !d.days ? (
        <Text className={styles.hint} style={{ display: 'block', margin: '8rpx 0 0' }}>
          Runs once at its next chance, then switches itself off (tick it again to reuse it).
        </Text>
      ) : null}
      {clash ? <Warn text={clash} /> : null}
      {!canSave && showWhy && clash ? <Warn text={`Can't save yet: ${clash}`} /> : null}

      <View style={{ display: 'flex', gap: '20rpx', marginTop: '32rpx' }}>
        <View className={styles.pill} onClick={props.onClose}>
          <Text>Cancel</Text>
        </View>
        {allDone ? (
          <View className={styles.pill} style={{ backgroundColor: canSave ? BLUE : 'rgba(128,128,128,0.3)', borderColor: 'transparent', color: '#ffffff', fontWeight: 600 }} onClick={save}>
            <Text>Save</Text>
          </View>
        ) : null}
      </View>

      {props.index >= 0 ? (
        <View className={styles.pill} style={{ marginTop: '32rpx', color: RED }} onClick={() => props.onSave(props.list.filter((_, k) => k !== props.index))}>
          <Text>Delete schedule</Text>
        </View>
      ) : null}
    </View>
  );
}

function TimerView(props: { group: Group; list: Entry[]; live: Live; onSave: (list: Entry[]) => void; onNow: (g: Group, action: string) => void; onClose?: () => void }) {
  const group = props.group;
  const isOn = (g: Group) => (g === 'light' ? !!props.live.light && props.live.light !== 'off' : !!props.live[g]);
  // "For" = what the output does while the timer runs (starts as it is now);
  // "After timer" = what happens at 0 (starts as the opposite)
  const [forOn, setForOn] = useState(isOn(group));
  const [afterOn, setAfterOn] = useState(!isOn(group));
  const [hms, setHms] = useState([0, 15, 0]);
  const [total, setTotal] = useState<Record<string, number>>({}); // seconds at start, for the ring
  const running = props.list.findIndex(e => e.kind === 'timer' && e.group === group && e.at > nowS());
  useSecondTick(running >= 0);

  useEffect(() => {
    // another output picked above: start from what that one is doing now
    setForOn(isOn(group));
    setAfterOn(!isOn(group));
  }, [group]);
  // the light switches back to the mode it had (or Low)
  const lightOn = props.live.light && props.live.light !== 'off' ? props.live.light : 'low';
  const actionOf = (on: boolean) => (group === 'light' ? (on ? lightOn : 'off') : on ? 'on' : 'off');
  const name = GROUPS.find(g => g.key === group)!.name;

  if (running >= 0) {
    const t = props.list[running];
    const left = Math.max(0, t.at - nowS());
    const full = Math.max(left, total[group] || left);
    const pct = full ? Math.round((left / full) * 100) : 0;
    return (
      <View className={styles.card} style={{ textAlign: 'center' }}>
        <View style={{ display: 'flex', justifyContent: 'center', marginTop: '16rpx' }}>
          <View style={{ position: 'relative' } as any}>
            <Circle percent={pct} size={220} trackWidth={10} mode="angle" round fillColor={BLUE} trackColor="rgba(128,128,128,0.22)" maskColor="rgba(0,0,0,0)" />
            <View style={{ position: 'absolute', top: 0, bottom: 0, left: 0, right: 0, display: 'flex', flexDirection: 'column', alignItems: 'center', justifyContent: 'center' } as any}>
              <Text style={{ fontSize: '72rpx', fontVariantNumeric: 'tabular-nums' } as any}>{countdown(t.at)}</Text>
              <Text className={styles.hint}>
                {name} {actionText(t.group, t.action).toLowerCase()} at {hm(new Date(t.at * 1000))}
              </Text>
            </View>
          </View>
        </View>
        <View style={{ display: 'flex', gap: '20rpx', marginTop: '40rpx' }}>
          <View className={styles.pill} onClick={() => props.onSave(props.list.map((x, k) => (k === running ? { ...x, at: x.at + 300 } : x)))}>
            <Text>+5 min</Text>
          </View>
          <View className={styles.pill} style={{ color: RED }} onClick={() => props.onSave(props.list.filter((_, k) => k !== running))}>
            <Text>Cancel timer</Text>
          </View>
        </View>
        {props.onClose ? (
          <View className={styles.pill} style={{ marginTop: '20rpx' }} onClick={props.onClose}>
            <Text>Close</Text>
          </View>
        ) : null}
      </View>
    );
  }

  const secs = hms[0] * 3600 + hms[1] * 60 + hms[2];
  const ok = secs >= 10;
  const fullList = props.list.filter(e => e.group === group).length >= MAX_PER_GROUP;
  const start = () => {
    if (!ok || fullList) return;
    if (forOn !== isOn(group)) props.onNow(group, actionOf(forOn));
    setTotal(x => ({ ...x, [group]: secs }));
    props.onSave([
      ...props.list,
      { group, kind: 'timer', hour: 0, minute: 0, level: 0, at: nowS() + secs, days: EVERY_DAY, action: actionOf(afterOn), enabled: true, guard: 0, lastAt: 0, last: '' },
    ]);
  };
  const endAt = hm(new Date((nowS() + secs) * 1000));

  return (
    <View className={styles.card}>
      <OnOffRow first label="For" hint={forOn === isOn(group) ? `${name} stays ${forOn ? 'on' : 'off'}` : `${name} switches ${forOn ? 'on' : 'off'} now`} on={forOn} onChange={setForOn} />
      <TimeEntry values={hms} maxes={[23, 59, 59]} labels={['Hours', 'Minutes', 'Seconds']} onChange={setHms} />
      <OnOffRow label="After timer" hint={`At ${endAt}`} on={afterOn} onChange={setAfterOn} />
      {forOn === afterOn ? <Warn text={`${name} is ${forOn ? 'on' : 'off'} before and after – nothing would change.`} /> : null}
      {fullList ? <Warn text={`${name} already has ${MAX_PER_GROUP} schedules – delete one first.`} /> : null}
      <View
        className={styles.pill}
        style={{ marginTop: '24rpx', backgroundColor: ok && !fullList ? BLUE : 'rgba(128,128,128,0.3)', color: '#ffffff', textAlign: 'center' }}
        onClick={start}
      >
        <Text>Start</Text>
      </View>
    </View>
  );
}

// ------------------------------------------------------------------ tab
function sortKey(e: Entry) {
  const order: Record<Kind, number> = { timer: 0, time: 1, below: 2, above: 3, gridLost: 4, gridBack: 5, solarLost: 6, solarBack: 7 };
  return order[e.kind] * 100000 + (e.kind === 'time' ? e.hour * 60 + e.minute : e.kind === 'timer' ? 0 : e.level);
}

export default function Schedules(props: {
  value: string;
  live: Live; // what the outputs are doing now (timer defaults)
  onSave: (text: string) => void;
  onNow: (group: Group, action: string) => void; // switch an output right away (timer "For")
}) {
  const list = parse(props.value);
  const [timerOf, setTimerOf] = useState<Group | null>(null); // a running timer opened from the list
  const [edit, setEdit] = useState<{ index: number; start: Entry } | null>(null);
  const [, tick] = useState(0);
  useEffect(() => {
    const t = setInterval(() => tick(x => x + 1), 30000); // keep "next" / "today" fresh
    return () => clearInterval(t);
  }, []);
  const save = (next: Entry[]) => {
    props.onSave(format(next));
    setEdit(null);
  };
  useSecondTick(list.some(e => e.kind === 'timer' && e.enabled));
  const newEntry = (group: Group): Entry => ({
    group,
    kind: 'time',
    hour: 7,
    minute: 0,
    level: 20,
    at: 0,
    days: EVERY_DAY,
    action: GROUPS.find(x => x.key === group)!.actions[0][0], // On (AC, DC) or Low (light)
    enabled: true,
    guard: GUARD_DEFAULT,
    lastAt: 0,
    last: '',
  });
  const toggle = (i: number) => {
    const x = list[i];
    // a paused timer whose time has passed would fire at once: drop it instead
    if (x.kind === 'timer' && !x.enabled && x.at <= nowS()) return save(list.filter((_, k) => k !== i));
    save(list.map((y, k) => (k === i ? { ...y, enabled: !y.enabled } : y)));
  };

  if (edit) return <Editor list={list} index={edit.index} start={edit.start} onSave={save} onClose={() => setEdit(null)} live={props.live} onNow={props.onNow} />;
  if (timerOf && timerFor(props.value, timerOf))
    return <TimerView group={timerOf} list={list} live={props.live} onSave={l => props.onSave(format(l))} onNow={props.onNow} onClose={() => setTimerOf(null)} />;

  return (
    <View>
      {GROUPS.map(g => {
        const items = list
          .map((e, i) => ({ e, i }))
          .filter(x => x.e.group === g.key)
          .sort((a, b) => sortKey(a.e) - sortKey(b.e));
        if (!items.length) return null; // only outputs that have schedules get a card
        return (
          <View key={g.key} className={styles.card}>
            <CardHead icon={g.icon} title={g.name} />
            {items.map(({ e, i }) => {
              const isTimer = e.kind === 'timer';
              const lt = isTimer ? null : lastText(e);
              const nr = isTimer ? null : nextRun(e);
              return (
                <View key={i} className={styles.line} style={{ alignItems: 'center' }}>
                  <View
                    onClick={() => toggle(i)}
                    style={{
                      width: '60rpx',
                      height: '60rpx',
                      borderRadius: '30rpx',
                      flexShrink: 0,
                      marginRight: '20rpx',
                      display: 'flex',
                      alignItems: 'center',
                      justifyContent: 'center',
                      boxSizing: 'border-box',
                      border: e.enabled ? 'none' : '4rpx solid rgba(128,128,128,0.45)',
                      backgroundColor: e.enabled ? BLUE : 'transparent',
                    }}
                  >
                    {e.enabled ? <Icon name={ic.check} size="40rpx" color="#ffffff" /> : null}
                  </View>
                  <View
                    style={{ flex: 1 }}
                    onClick={() => {
                      if (isTimer) setTimerOf(g.key);
                      else setEdit({ index: i, start: { ...e } });
                    }}
                  >
                    <Text style={{ fontSize: '40rpx', lineHeight: 1.2, opacity: e.enabled ? 1 : 0.4, display: 'block', fontVariantNumeric: 'tabular-nums' } as any}>
                      {isTimer ? (e.enabled ? countdown(e.at) : 'Paused') : whenText(e)}
                    </Text>
                    <Text className={styles.hint} style={{ display: 'block', opacity: e.enabled ? 1 : 0.6 }}>
                      {isTimer
                        ? `Timer · ${actionText(e.group, e.action).toLowerCase()} at ${hm(new Date(e.at * 1000))}`
                        : `${actionText(e.group, e.action)} · ${daysText(e.days)}${e.guard && guardApplies(e) ? ` · min ${e.guard}%` : ''}${nr && e.enabled ? ` · next ${dayWord(nr)} ${hm(nr)}` : ''}`}
                    </Text>
                    {lt ? (
                      <Text className={styles.hint} style={{ display: 'block', color: lt.color }}>
                        {lt.text}
                      </Text>
                    ) : null}
                  </View>
                  <View
                    onClick={() =>
                      showModal({
                        title: isTimer ? 'Cancel this timer?' : 'Delete this schedule?',
                        content: `${g.name}: ${actionText(e.group, e.action).toLowerCase()} · ${isTimer ? `at ${hm(new Date(e.at * 1000))}` : whenText(e)}`,
                        confirmText: isTimer ? 'Cancel timer' : 'Delete',
                        cancelText: 'Keep',
                        success: (r: any) => r?.confirm && save(list.filter((_, k) => k !== i)),
                      } as any)
                    }
                    style={{ width: '72rpx', height: '72rpx', flexShrink: 0, marginLeft: '12rpx', display: 'flex', alignItems: 'center', justifyContent: 'center' }}
                  >
                    <Icon name={ic.trash} size="48rpx" color={RED} />
                  </View>
                </View>
              );
            })}
          </View>
        );
      })}
      {/* one + for everything: the output is chosen in the first step */}
      <View
        className={styles.pill}
        onClick={() => setEdit({ index: -1, start: newEntry('ac') })}
        style={{ margin: '8rpx 0 24rpx', backgroundColor: BLUE, borderColor: 'transparent', color: '#ffffff', fontWeight: 600, gap: '10rpx' }}
      >
        <Icon name={ic.plus} size="36rpx" color="#ffffff" />
        <Text>Add schedule</Text>
      </View>
    </View>
  );
}
