import React, { useEffect, useMemo, useState } from 'react';
import { Image, PageInstanceContext, Text, View, createAnimation, createSelectorQuery, pageScrollTo, publishThingModelMessage, showToast } from '@ray-js/ray';
import { Circle, Icon, Switch } from '@ray-js/smart-ui';
import { useActions, useDevice, useProps } from '@ray-js/panel-sdk';
import eb3aImg from '../../res/eb3a.png';
import * as ic from '../../res/icons';
import styles from './index.module.less';
import History from './History';
import { PANEL_DATE, PANEL_VERSION } from '../../version';
import { BatteryRing, Bars, Fold, InfoTile, ringColor, signal } from './ui';
import { BtDetails, ExtrasHome, ExtrasSettings, WifiDetails } from './Extras';
import Schedules, { countdown, timerFor, useSecondTick } from './Schedules';

// Mirrors the ESP32 dashboard (bluetti-tuya-bridge/src/dashboard_html.h): same blocks, icons and colours.
// EB3A spec sheet: 22.4 V nominal pack; AC outlets 230 V model; DC outlet 12 V nominal
const PACK_V = 22.4;
const AC_OUT_V = 230;
const DC_OUT_V = 12;

const GREEN = '#1d9e75';
const ORANGE = '#ef9f27';
const BLUE = '#378add';
const RED = '#e24b4a';
const MUTED = 'var(--app-B1-N3, #9a9aa1)';

// ble_status codes sent by the bridge (bleStatus() in bluetti-tuya-bridge/src/main.cpp)
const BLE_TEXT: Record<string, string> = {
  ok: 'Connected',
  ok_encrypted: 'Connected (encrypted)',
  connecting: 'Connecting',
  handshake: 'Securing connection',
  searching: 'Searching',
  encrypted_or_no_reply: 'No reply',
  encryption_handshake_failed: 'Handshake failed',
  asleep: 'Not connected', // can't tell asleep from switched off or out of range
};

const f2 =(v: number) => (Math.round((Number(v) || 0) * 100) / 100).toFixed(2);
const cx = (...c: (string | false | undefined)[]) => c.filter(Boolean).join(' ');

function hm(min: number) {
  if (!min || min < 0) return '';
  const h = Math.floor(min / 60);
  const m = Math.round(min % 60);
  return h ? `${h} h ${m} min` : `${m} min`;
}

/** A card's own title row (icon + name, same size as the Wi-Fi card), instead of small grey text above it. */
function CardTitle({ icon, title }: { icon: string; title: string }) {
  return (
    <View className={styles.foldLeft} style={{ width: '100%', marginBottom: '16rpx' }}>
      <Icon name={icon} size="44rpx" color={BLUE} />
      <Text className={styles.foldName}>{title}</Text>
    </View>
  );
}

/** One line "≈ 12.00 V": ≈ column, right-aligned number, unit; all lines align on the decimal point. */
function Val({ v, unit, est, small }: { v: number | string; unit: string; est?: boolean; small?: boolean }) {
  return (
    <View className={cx(styles.val, small && styles.valSmall)}>
      <Text className={styles.ap}>{est ? '≈' : ''}</Text>
      <Text className={cx(styles.num, est && styles.est)}>{v}</Text>
      <Text className={styles.unit}>{unit}</Text>
    </View>
  );
}

function Block(props: {
  title: string;
  icon: string;
  state?: 'act' | 'on' | '';
  onPick?: () => void; // tap: show this block's History (like the old dashboard)
  extra?: React.ReactNode; // the on/off switch, outside the tappable area
  children: React.ReactNode;
}) {
  const lit = props.state === 'act' ? GREEN : props.state === 'on' ? ORANGE : '';
  return (
    <View className={cx(styles.block, props.state === 'act' && styles.act, props.state === 'on' && styles.on)}>
      <View className={styles.pick} onClick={props.onPick}>
        <View className={styles.head}>
          <View className={styles.badge} style={lit ? { backgroundColor: lit } : undefined}>
            <Icon name={props.icon} size="42rpx" color={lit ? '#ffffff' : 'var(--app-B1-N1, #1d1d1f)'} />
          </View>
          <Text className={styles.title}>{props.title}</Text>
        </View>
        {props.children}
      </View>
      {props.extra}
    </View>
  );
}

/** Moving dot on a live wire, like the BLUETTI app: down the wire's vertical leg, then along the bottom
 * to the middle (outputs: the same path backwards, as the output wires are drawn upside down). Driven
 * by the mini-app animation API (createAnimation), which the Tuya app renders natively; the ESP32 page
 * has a stand-in for it (web/shims/ray.tsx). */
let dotIds = 0;
// Scrolling the page upsets the Tuya app's step animations (the dots jumped back or sideways), so the
// dots hide while the page scrolls and start again from the beginning of their wire once it stops.
let lastScroll = 0;
const scrollSubs = new Set<() => void>();
const SCROLL_QUIET_MS = 500;
function useScrollWatch() {
  const ctx = React.useContext(PageInstanceContext as any) as any;
  useEffect(() => {
    const inst = ctx && ctx.$instance;
    if (!inst || !inst.registerLifecycle) return undefined;
    // registered once (usePageEvent would add another listener on every render)
    return inst.registerLifecycle('onPageScroll', null, () => {
      lastScroll = Date.now();
      scrollSubs.forEach(f => f());
    });
  }, []);
}
const DOT_MS = 1700;
function FlowDot({ side, reverse, color }: { side: 'L' | 'R'; reverse: boolean; color: string }) {
  const [id] = useState(() => `flowdot${++dotIds}`);
  const [anim, setAnim] = useState<any>(null);
  useEffect(() => {
    let alive = true;
    let pending: any = null;
    let hidden = false;
    const hide = () => {
      if (pending) clearTimeout(pending);
      pending = null;
      if (hidden) return;
      hidden = true;
      const h = createAnimation({ duration: 0, timingFunction: 'linear', delay: 0 } as any);
      h.opacity(0).step({ duration: 0 } as any);
      setAnim(h.export());
    };
    scrollSubs.add(hide);
    const run = () => {
      if (Date.now() - lastScroll < SCROLL_QUIET_MS) return; // still scrolling: stay hidden
      hidden = false;
      createSelectorQuery()
        .select(`#${id}`)
        .boundingClientRect((r: any) => {
          if (!alive || !r || !r.width) return;
          const h = Math.max(1, r.height + 3); // vertical leg, to the centre of the bottom line
          const w = r.width; // horizontal leg, to the middle
          const sx = side === 'L' ? 1 : -1;
          let pts: [number, number][] = [
            [0, 0],
            [0, h],
            [sx * w, h],
          ];
          if (reverse) pts = pts.reverse();
          const total = h + w;
          const opts = { duration: 0, timingFunction: 'linear', delay: 0, transformOrigin: '50% 50%' } as any;
          // 1. back to the start while invisible: the Tuya app doesn't always jump at once, and a
          //    visible jump looked like the dot running backwards or flying across sideways
          const back = createAnimation(opts);
          back.opacity(0).translate(pts[0][0], pts[0][1]).step({ duration: 0 } as any);
          setAnim(back.export());
          // 2. a moment later: show it, run along the wire, fade out at the end
          pending = setTimeout(() => {
            pending = null;
            if (!alive || Date.now() - lastScroll < SCROLL_QUIET_MS) return;
            const run = DOT_MS - 300;
            const leg1 = Math.abs(pts[1][0] - pts[0][0]) + Math.abs(pts[1][1] - pts[0][1]);
            const a = createAnimation(opts);
            // every step carries the position: a step without one starts from the box corner, which on
            // the output wires (path reversed) made the dot run only up and down
            a.opacity(1).translate(pts[0][0], pts[0][1]).step({ duration: 40 } as any);
            a.translate(pts[1][0], pts[1][1]).step({ duration: Math.round((run * leg1) / total) } as any);
            a.translate(pts[2][0], pts[2][1]).step({ duration: Math.round((run * (total - leg1)) / total) } as any);
            a.opacity(0).translate(pts[2][0], pts[2][1]).step({ duration: 120 } as any);
            setAnim(a.export());
          }, 80);
        })
        .exec();
    };
    run();
    const t = setInterval(run, DOT_MS);
    return () => {
      alive = false;
      clearInterval(t);
      if (pending) clearTimeout(pending);
      scrollSubs.delete(hide);
    };
  }, [side, reverse]);
  // the box covers the wire's inner area; the dot starts on its outer corner (top of the vertical leg)
  return (
    <View id={id} style={{ position: 'absolute', top: 0, bottom: 0, left: 0, right: 0 }}>
      <View
        animation={anim}
        style={{
          position: 'absolute',
          top: '-6rpx',
          [side === 'L' ? 'left' : 'right']: '-9rpx',
          width: '12rpx',
          height: '12rpx',
          borderRadius: '6rpx',
          backgroundColor: color,
          opacity: 0, // shown by the animation once it is at the start of the wire
        }}
      />
    </View>
  );
}

/** Connector lines like the dashboard: two branches joining in the middle (in = into battery, out = to outputs). */
function Wire({ dir, left, right }: { dir: 'in' | 'out'; left: string; right: string }) {
  const color = dir === 'in' ? GREEN : ORANGE;
  return (
    <View className={cx(styles.wire, dir === 'out' && styles.wireOut)}>
      <View className={cx(styles.wL, left, left && styles.faded)}>{left ? <FlowDot side="L" reverse={dir === 'out'} color={color} /> : null}</View>
      <View className={cx(styles.wR, right, right && styles.faded)}>{right ? <FlowDot side="R" reverse={dir === 'out'} color={color} /> : null}</View>
      <View className={cx(styles.wMid, (left || right) && (dir === 'in' ? styles.midOn : styles.midOut))} />
    </View>
  );
}

function Segment<T extends string>(props: { options: [T, string][]; value: T; onChange: (v: T) => void; vertical?: boolean }) {
  return (
    <View className={cx(styles.seg, props.vertical && styles.segV)}>
      {props.options.map(([v, label]) => (
        <View key={v} className={cx(styles.segBtn, v === props.value && styles.segSel)} onClick={() => props.onChange(v)}>
          <Text>{label}</Text>
        </View>
      ))}
    </View>
  );
}

type TabKey = 'home' | 'history' | 'light' | 'schedule' | 'settings' | 'device';
const TABS: [TabKey, string, string][] = [
  ['home', 'Home', ic.home],
  ['history', 'History', ic.chartLine],
  ['light', 'Light', ic.bulb],
  ['schedule', 'Schedule', ic.clock],
  ['settings', 'Settings', ic.adjustments],
  ['device', 'Device', ic.batteryAutomotive],
];
const HIDE = { display: 'none' };
const CHARGE_TEXT: Record<string, string> = { standard: 'Standard', silent: 'Silent', turbo: 'Turbo' };
const LIGHT_TEXT: Record<string, string> = { off: 'Light off', low: 'Low', high: 'High', sos: 'SOS flashing' };

function RowIcon({ icon, color }: { icon: string; color: string }) {
  return (
    <View className={styles.ico} style={{ backgroundColor: `${color}26` }}>
      <Icon name={icon} size="44rpx" color={color} />
    </View>
  );
}

export function Home() {
  useScrollWatch();
  const raw = useProps(s => s) as Record<string, any>;
  // A tap shows straight away; the EB3A's own report replaces it (or it falls back after 10 s).
  const [pending, setPending] = useState<Record<string, { v: any; t: number }>>({});
  const p = useMemo(() => {
    const o = { ...raw };
    Object.keys(pending).forEach(k => {
      if (Date.now() - pending[k].t < 10000) o[k] = pending[k].v;
    });
    return o;
  }, [raw, pending]);
  useEffect(() => {
    const keep: typeof pending = {};
    Object.keys(pending).forEach(k => {
      if (raw[k] !== pending[k].v && Date.now() - pending[k].t < 10000) keep[k] = pending[k];
    });
    if (Object.keys(keep).length !== Object.keys(pending).length) setPending(keep);
  }, [raw]); // eslint-disable-line react-hooks/exhaustive-deps

  // Bottom tabs (like other Tuya device pages). History metric lives here so tapping a block on
  // Home can open the History tab for it.
  const [tab, setTab] = useState<TabKey>('home');
  const [metric, setMetric] = useState('soc');
  const go = (t: TabKey) => {
    setTab(t);
    pageScrollTo({ scrollTop: 0, duration: 0 } as any);
  };
  const pick = (m: string) => () => {
    setMetric(m);
    go('history');
  };
  const actions = useActions() as Record<string, any>;
  const name = useDevice(d => d.devInfo?.name) || 'BLUETTI EB3A';
  const online = !!useDevice(d => d.devInfo?.isOnline);
  const devId = useDevice(d => d.devInfo?.devId);
  const serial = useDevice(d => (d.devInfo as any)?.serial); // only set on the ESP32-hosted page

  const soc = Number(p.battery_percent) || 0;
  const gridW = Number(p.ac_input_power) || 0;
  const gridV = Number(p.ac_input_voltage) || 0;
  const gridA = (Number(p.ac_input_current) || 0) / 100;
  const solarW = Number(p.dc_input_power) || 0;
  const solarV = (Number(p.dc_input_voltage) || 0) / 10;
  const solarA = (Number(p.dc_input_current) || 0) / 100;
  const acW = Number(p.ac_output_power) || 0;
  const dcW = Number(p.dc_output_power) || 0;
  const netW = gridW + solarW - acW - dcW; // + charging, - discharging
  const grid = !!p.grid_connected || gridW > 0;
  // AC outlets: in UPS bypass (grid in, AC on) the EB3A feeds the grid straight through with the
  // inverter off (EB3A manual), so they carry the measured grid voltage; on battery the inverter's 230 V
  const acOutV = grid && gridV > 100 ? gridV : AC_OUT_V;
  // DP 131 from the bridge (EB3A register 53, found by testing); words shown on Home and Device
  const status: string = p.charge_status || (grid ? 'grid' : 'battery');
  const STATUS: Record<string, string> = { charging: 'Charging', full: 'Full', grid: 'On grid power', battery: 'On battery' };
  const remaining = Number(p.time_remaining) || 0;
  // DP 132 from the bridge: why something needs attention ('none' / '' = all fine)
  const ALERT: Record<string, string> = {
    asleep: 'The EB3A is asleep – press its power button to wake it',
    high_load: 'AC load is above the 600 W rating – the EB3A may switch AC off',
    ac_tripped: 'AC switched itself off under heavy load (overload?)',
  };
  const alert = ALERT[String(p.alert || '')] || '';
  // running countdown timers (Schedule tab), shown live on Home and Light
  const sched = String(p.schedules || '');
  const tAc = timerFor(sched, 'ac');
  const tDc = timerFor(sched, 'dc');
  const tLight = timerFor(sched, 'light');
  useSecondTick(!!(tAc || tDc || tLight));
  const timerLine = (t: any, word: string) =>
    t ? (
      <View style={{ display: 'flex', alignItems: 'center', gap: '8rpx', marginTop: '6rpx' }} onClick={() => go('schedule')}>
        <Icon name={ic.clock} size="28rpx" color={BLUE} />
        <Text className={styles.hint} style={{ color: BLUE }}>
          {word} in {countdown(t.at)}
        </Text>
      </View>
    ) : null;
  const ble = !!p.ble_connected;
  const [retrying, setRetrying] = useState(false); // Try again pressed: show "Trying…" for a while
  const lightOn = !!p.light_mode && p.light_mode !== 'off';
  const rssi = Number(p.wifi_rssi) || 0; // dBm, 0 = not reported yet
  const bridge = String(p.bridge_info || '').split(' · ').filter(Boolean); // DP 134: chip, firmware
  const bleRssi = Number(p.ble_rssi) || 0; // DP 130 (Tuya) or /api/state (ESP32 page)
  const wifiIcon = !online ? ic.wifiOff : !rssi || rssi >= -60 ? ic.wifi : rssi >= -70 ? ic.wifi2 : ic.wifi1;

  const ringCol = ringColor(soc);
  const batIcon =
    netW > 0
      ? ic.batteryCharging
      : soc >= 88
      ? ic.battery4
      : soc >= 63
      ? ic.battery3
      : soc >= 38
      ? ic.battery2
      : soc >= 13
      ? ic.battery1
      : ic.battery;
  // The EB3A is a TuyaLink device: controls go out as thing-model property messages, which the
  // bridge receives on tylink/<id>/thing/property/set. The SDM action is only a fallback.
  const set = (code: string, value: any) => {
    if (code !== 'power_off' && code !== 'ble_retry') setPending(x => ({ ...x, [code]: { v: value, t: Date.now() } }));
    const fallback = (why: string) => {
      try {
        if (actions[code]?.set) return actions[code].set(value);
      } catch (e) {
        /* fall through to the message below */
      }
      showToast({ title: `Could not send: ${why}`, icon: 'none' });
      return undefined;
    };
    if (!devId) return fallback('no device');
    publishThingModelMessage({
      devId,
      type: 0,
      payload: { [code]: value },
      fail: (e: any) => fallback(e?.errorMsg || 'error'),
    } as any);
    return undefined;
  };


  return (
    <View className={styles.page}>
      {/* Bluetooth link to the EB3A, on every tab (like the BLUETTI app): icon + bars, top left */}
      {/* a small status chip, lined up with the cards: icon and bars at the icon's height */}
      <View style={{ display: 'flex', marginBottom: '16rpx' }}>
        <View
          className={styles.card}
          style={{ display: 'flex', alignItems: 'center', gap: '12rpx', padding: '12rpx 24rpx 12rpx 18rpx', marginBottom: 0, borderRadius: '999rpx' }}
          onClick={() => go('device')}
        >
          <Icon name={ble ? ic.bluetooth : ic.bluetoothOff} size="32rpx" color={ble ? BLUE : MUTED} />
          <Bars level={ble ? signal(bleRssi).bars : 0} color={BLUE} />
          {/* the bars say how strong it is; with no link: "Not connected" and Try again (reconnect now, DP 136) */}
          {ble ? null : p.ble_status === 'connecting' || p.ble_status === 'handshake' || retrying ? (
            <Text style={{ fontSize: '24rpx', fontWeight: 600, color: MUTED }}>{retrying ? 'Trying…' : BLE_TEXT[p.ble_status]}</Text>
          ) : (
            <>
              <Text style={{ fontSize: '24rpx', fontWeight: 600, color: MUTED }}>Not connected</Text>
              <Text
                style={{ fontSize: '24rpx', fontWeight: 600, color: BLUE, marginLeft: '8rpx' }}
                onClick={(e: any) => {
                  e?.stopPropagation?.();
                  setRetrying(true);
                  set('ble_retry', true);
                  setTimeout(() => setRetrying(false), 20000);
                }}
              >
                Try again
              </Text>
            </>
          )}
        </View>
      </View>
      {/* ===== Home tab ===== */}
      <View style={tab === 'home' ? undefined : HIDE}>
      <ExtrasHome />

      {/* power flow */}
      <View className={styles.card}>
        <View className={styles.row}>
          <Block title="Solar" icon={ic.solarPanel} state={solarW > 0 ? 'act' : ''} onPick={pick('solarIn')}>
            <Val v={f2(solarW)} unit="W" />
            <Val v={f2(solarV)} unit="V" />
            <Val v={f2(solarA)} unit="A" />
          </Block>
          <Block title="Grid" icon={ic.buildingFactory2} state={grid ? 'act' : ''} onPick={pick('acIn')}>
            <Val v={f2(gridW)} unit="W" />
            <Val v={f2(gridV)} unit="V" />
            <Val v={f2(gridA)} unit="A" />
          </Block>
        </View>
        <Wire dir="in" left={solarW > 0 ? styles.lineOn : ''} right={grid ? styles.lineOn : ''} />

        <View className={styles.gaugeWrap} onClick={pick('battery')}>
          <BatteryRing percent={soc} />
          <View className={styles.gaugeMid}>
            <Icon name={batIcon} size="56rpx" color={ringCol} />
            <Text className={styles.pct}>
              {soc}
              <Text className={styles.pctU}>%</Text>
            </Text>
            {online && status === 'battery' && remaining > 0 ? (
              <Text className={styles.hint} style={{ display: 'block', textAlign: 'center', margin: '-4rpx 0 6rpx' }}>
                {hm(remaining)} left
              </Text>
            ) : null}
            <Val v={(netW > 0 ? '+' : '') + f2(netW)} unit="W" est small />
            <Val v={f2(PACK_V)} unit="V" est small />
            <Val v={f2(netW / PACK_V)} unit="A" est small />
          </View>
        </View>
        <Text className={styles.hint} style={{ textAlign: 'center', margin: '-8rpx 0 4rpx', color: status === 'charging' ? GREEN : undefined }}>
          {online ? (status === 'full' ? '' : STATUS[status] || '') : 'Offline'}

        </Text>
        {online && alert ? (
          <View style={{ display: 'flex', alignItems: 'center', justifyContent: 'center', gap: '10rpx', margin: '4rpx 0 8rpx' }}>
            <Icon name={ic.alertTriangle} size="34rpx" color={ORANGE} />
            <Text className={styles.hint} style={{ color: ORANGE }}>{alert}</Text>
          </View>
        ) : null}

        <Wire dir="out" left={p.dc_output_on ? styles.lineOut : ''} right={p.ac_output_on ? styles.lineOut : ''} />
        <View className={styles.row}>
          <Block
            title="DC + USB"
            icon={ic.usb}
            state={p.dc_output_on ? 'on' : ''}
            onPick={pick('dcOut')}
            extra={
              <View className={styles.sw}>
                <Switch checked={!!p.dc_output_on} activeColor={BLUE} onChange={e => set('dc_output_on', e.detail)} />
              </View>
            }
          >
            <Val v={f2(dcW)} unit="W" />
            {timerLine(tDc, tDc?.action === 'off' ? 'Off' : 'On')}
            <Val v={f2(DC_OUT_V)} unit="V" est />
            <Val v={f2(dcW / DC_OUT_V)} unit="A" est />
          </Block>
          <Block
            title="AC"
            icon={ic.plug}
            state={p.ac_output_on ? 'on' : ''}
            onPick={pick('acOut')}
            extra={
              <View className={styles.sw}>
                <Switch checked={!!p.ac_output_on} activeColor={BLUE} onChange={e => set('ac_output_on', e.detail)} />
              </View>
            }
          >
            <Val v={f2(acW)} unit="W" />
            {timerLine(tAc, tAc?.action === 'off' ? 'Off' : 'On')}
            <Val v={f2(acOutV)} unit="V" est />
            <Val v={f2(acW / acOutV)} unit="A" est />
          </Block>
        </View>
      </View>

      </View>

      {/* ===== Light tab ===== */}
      <View style={tab === 'light' ? undefined : HIDE}>
        <View className={cx(styles.card, styles.lightCard)}>
          <View
            className={cx(styles.lightBulb, lightOn && styles.lightBulbOn)}
            onClick={() => set('light_mode', lightOn ? 'off' : 'low')}
          >
            <Icon name={ic.bulb} size="120rpx" color={lightOn ? '#ffffff' : MUTED} />
          </View>
          <Text className={styles.lightState}>{LIGHT_TEXT[p.light_mode] || '–'}</Text>
          {timerLine(tLight, tLight?.action === 'off' ? 'Off' : LIGHT_TEXT[tLight?.action] || 'Switch')}
          <Segment
            options={[
              ['off', 'Off'],
              ['low', 'Low'],
              ['high', 'High'],
              ['sos', 'SOS'],
            ]}
            value={p.light_mode}
            onChange={v => set('light_mode', v)}
            vertical
          />
        </View>
      </View>

      {/* ===== Schedule tab ===== */}
      <View style={tab === 'schedule' ? undefined : HIDE}>
        <Schedules
          value={String(p.schedules || '')}
          live={{ ac: !!p.ac_output_on, dc: !!p.dc_output_on, light: String(p.light_mode || 'off') }}
          onSave={t => set('schedules', t)}
          onNow={(g, a) => (g === 'light' ? set('light_mode', a) : set(g === 'ac' ? 'ac_output_on' : 'dc_output_on', a === 'on'))}
        />
      </View>

      {/* ===== Settings tab ===== */}
      <View style={tab === 'settings' ? undefined : HIDE}>
      <Fold
        icon={ic.leaf}
        iconColor={GREEN}
        title="ECO"
        summary={p.eco_on ? `On · ${String(p.eco_shutdown || '').replace('h', ' h')}` : 'Off'}
      >
        <View className={cx(styles.line, styles.lineFirst)}>
          <View>
            <Text className={styles.label}>ECO mode</Text>
            <Text className={styles.hint}>Turns the outputs off after</Text>
          </View>
          <Switch checked={!!p.eco_on} activeColor={BLUE} onChange={e => set('eco_on', e.detail)} />
        </View>
        <Segment
          options={[
            ['1h', '1 h'],
            ['2h', '2 h'],
            ['3h', '3 h'],
            ['4h', '4 h'],
          ]}
          value={p.eco_shutdown}
          onChange={v => set('eco_shutdown', v)}
          vertical
        />
      </Fold>
      <Fold icon={ic.bolt} iconColor={BLUE} title="Charging mode" summary={CHARGE_TEXT[p.charging_mode] || '–'}>
        <Segment
          options={[
            ['standard', 'Standard'],
            ['silent', 'Silent'],
            ['turbo', 'Turbo'],
          ]}
          value={p.charging_mode}
          onChange={v => set('charging_mode', v)}
          vertical
        />
      </Fold>
      <View className={styles.card}>
        <View className={cx(styles.line, styles.lineFirst)}>
          <View className={styles.lineHead}>
            <Icon name={ic.arrowBigUpLines} size="44rpx" color={ORANGE} />
            <Text className={cx(styles.foldName, styles.gapL)}>Power lifting</Text>
          </View>
          <Switch
            checked={!!p.power_lifting_on}
            activeColor={BLUE}
            onChange={e => set('power_lifting_on', e.detail)}
          />
        </View>
      </View>
      {/* DP 135: on battery the bridge keeps DC on when AC and DC are both off (the EB3A powers itself off after a minute otherwise) */}
      <View className={styles.card}>
        <View className={cx(styles.line, styles.lineFirst)}>
          <View style={{ flex: 1 }}>
            <View className={styles.lineHead}>
              <Icon name={ic.power} size="44rpx" color={GREEN} />
              <Text className={cx(styles.foldName, styles.gapL)}>Keep awake</Text>
            </View>
            <Text className={styles.hint} style={{ display: 'block', marginTop: '6rpx' }}>
              On battery, turns DC + USB on if AC and DC are both off, so the EB3A doesn't switch itself off.
            </Text>
          </View>
          <Switch checked={p.keep_awake !== false} activeColor={BLUE} onChange={e => set('keep_awake', e.detail)} />
        </View>
      </View>

      <ExtrasSettings />
      </View>

      {/* ===== History tab (kept mounted so loaded data and choices survive tab switches) ===== */}
      <View style={tab === 'history' ? undefined : HIDE}>
        <History devId={devId} metric={metric} onMetric={setMetric} />
      </View>

      {/* ===== Device tab ===== */}
      <View style={tab === 'device' ? undefined : HIDE}>
      {/* device card (no power-off button: the EB3A can't be switched on again remotely) */}
      <View className={styles.card} style={{ padding: '24rpx 24rpx', display: 'flex', alignItems: 'center', gap: '18rpx' }}>
        <Image className={styles.photo} style={{ margin: 0, width: '150rpx', height: '150rpx' }} src={eb3aImg} mode="aspectFit" />
        <View style={{ flex: 1, minWidth: 0 }}>
          <Text className={styles.devName} style={{ display: 'block', marginBottom: '10rpx' }}>
            {name}
          </Text>
          {/* serial and the EB3A's own firmware, side by side under the name */}
          <View style={{ display: 'flex', gap: '12rpx' }}>
            <InfoTile
              label="Serial"
              values={[String(p.serial_number || serial || '').replace(/^[A-Z]+\d?[A-Z]+(?=\d{6,})/, '') || '–']}
              style={{ width: 'auto', flex: 1, marginBottom: 0, minWidth: 0, padding: '14rpx 16rpx', whiteSpace: 'nowrap' }}
            />
            <InfoTile
              label="Firmware"
              values={[`ARM ${p.arm_version || '–'}`, `DSP ${p.dsp_version || '–'}`]}
              style={{ width: 'auto', flex: 1, marginBottom: 0, minWidth: 0, padding: '14rpx 16rpx' }}
            />
          </View>
        </View>
      </View>

      {/* battery: folds like Wi-Fi; the row shows capacity and health */}
      <Fold
        icon={ic.battery}
        iconColor={BLUE}
        title="Battery"
        summary={[p.usable_capacity ? `${p.usable_capacity} Wh` : '', p.battery_health ? `${p.battery_health} %` : ''].filter(Boolean).join(' · ') || '–'}
      >
      <View className={styles.tiles}>
        <InfoTile label="Usable capacity" values={[p.usable_capacity ? `${p.usable_capacity} Wh` : '–']} note="at the outlets (after losses)" />
        <InfoTile label="Health" values={[p.battery_health ? `${p.battery_health} %` : '–']} note="cells vs 268.8 Wh rated" />
        <InfoTile label="Pack voltage" values={[`≈${PACK_V.toFixed(1)} V`]} note="nominal (not reported)" />
        <InfoTile
          label={status === 'battery' ? 'Time left' : 'Status'}
          values={[status === 'battery' ? (remaining > 0 ? hm(remaining) : '–') : STATUS[status]]}
          note={status === 'battery' ? 'at the current load' : status === 'charging' ? `${Math.round(netW)} W into the battery` : 'battery not in use'}
        />
      </View>
      </Fold>

      {/* versions: our bridge and this panel side by side (the panel version tells you the app has the new release) */}
      <Fold icon={ic.info} iconColor={BLUE} title="Versions" summary={`${(bridge[0] || 'ESP32').replace('ESP32-', '')} ${bridge[1] || '1.x'} · ${PANEL_VERSION}`}>
      <View className={styles.tiles}>
        {/* the ESP32 that links the EB3A to Tuya (DP 134 "chip · firmware"; older bridges don't send it) */}
        <InfoTile label="Bridge" values={[bridge[0] || 'ESP32']} note={`firmware ${bridge[1] || '1.x'}`} />
        <InfoTile label="Panel" values={[PANEL_VERSION]} note={PANEL_DATE} />
      </View>
      </Fold>

      {/* connection: two foldable cards, a one-line summary each */}
      <Fold
        icon={wifiIcon}
        iconColor={online ? 'var(--app-B1-N1, #1d1d1f)' : MUTED}
        title="Wi-Fi"
        level={online ? signal(rssi).bars : 0}
        ok={online}
        summary={!online ? 'Offline' : rssi ? `${rssi} dBm · ${signal(rssi).word}` : 'Online'}
      >
        <View className={styles.infoRow}>
          <Text className={styles.muted}>Wi-Fi strength</Text>
          <Text>{rssi ? `${rssi} dBm (${signal(rssi).word.toLowerCase()})` : '–'}</Text>
        </View>
        <View className={cx(styles.infoRow, styles.infoLine)}>
          <Text className={styles.muted}>Tuya cloud</Text>
          <Text className={online ? styles.okTxt : styles.badTxt}>{online ? 'Online' : 'Offline'}</Text>
        </View>
        <WifiDetails />
      </Fold>
      <Fold
        icon={ble ? ic.bluetooth : ic.bluetoothOff}
        iconColor={ble ? BLUE : MUTED}
        title="Bluetooth"
        level={ble ? signal(bleRssi).bars : 0}
        ok={ble}
        summary={bleRssi && ble ? `${bleRssi} dBm · ${signal(bleRssi).word}` : BLE_TEXT[p.ble_status] || (ble ? 'Connected' : 'Not connected')}
      >
        <View className={styles.infoRow}>
          <Text className={styles.muted}>Status</Text>
          <Text className={ble ? styles.okTxt : styles.badTxt}>{BLE_TEXT[p.ble_status] || (ble ? 'Connected' : '–')}</Text>
        </View>
        <BtDetails />
      </Fold>
      </View>

      {/* ===== bottom tab bar ===== */}
      <View className={styles.tabBar}>
        {TABS.map(([key, label, icon]) => (
          <View key={key} className={cx(styles.tabItem, tab === key && styles.tabSel)} onClick={() => go(key)}>
            <View className={styles.tabIcon} style={tab === key ? { backgroundColor: BLUE } : undefined}>
              <Icon name={icon} size="44rpx" color={tab === key ? '#ffffff' : 'var(--app-B1-N3, #6e6e73)'} />
            </View>
            <Text>{label}</Text>
          </View>
        ))}
      </View>
    </View>
  );
}

export default Home;
