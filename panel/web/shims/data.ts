// Browser data layer for the ESP32-hosted page: polls /api/state and turns it into the same
// Tuya property codes the panel reads (schema.ts), so the page code is shared unchanged.

export type State = Record<string, any>;

let state: State | null = null;
let ok = false;
const listeners = new Set<() => void>();

async function poll() {
  try {
    const r = await fetch('/api/state', { cache: 'no-store' });
    state = await r.json();
    ok = true;
  } catch (e) {
    ok = false;
  }
  listeners.forEach(l => l());
}
poll();
setInterval(poll, 2000);

export function subscribe(l: () => void) {
  listeners.add(l);
  return () => listeners.delete(l);
}
export const getState = () => state;
export const reachable = () => ok;
export const refresh = poll;

/** /api/state -> Tuya property codes (same units/scales the Tuya cloud delivers, voltages unrounded). */
export function toProps(s: State | null): Record<string, any> {
  if (!s || !s.valid)
    return { ble_connected: !!s?.ble, ble_status: s?.bleStatus, wifi_rssi: s?.net?.wifiRssi, alert: s?.alert, schedules: s?.schedules };
  const c = s.controls || {};
  const b = s.battery || {};
  return {
    battery_percent: s.soc,
    ac_input_power: s.acIn.w,
    ac_input_voltage: s.acIn.v,
    ac_input_current: Math.round(s.acIn.a * 100),
    dc_input_power: s.solarIn.w,
    dc_input_voltage: s.solarIn.v * 10,
    dc_input_current: Math.round(s.solarIn.a * 100),
    ac_output_power: s.acOut.w,
    dc_output_power: s.dcOut.w,
    ac_output_on: s.acOut.on,
    dc_output_on: s.dcOut.on,
    ble_connected: s.ble,
    ble_status: s.bleStatus,
    wifi_rssi: s.net?.wifiRssi ?? s.rssi,
    ble_rssi: s.net?.bleRssi,
    light_mode: c.light,
    charging_mode: c.charge,
    eco_on: c.eco,
    power_lifting_on: c.lifting,
    keep_awake: s.bridge ? s.bridge.keepAwake !== false : true,
    serial_number: s.serial || '',
    eco_shutdown: c.ecoTimer,
    arm_version: s.fw?.arm,
    dsp_version: s.fw?.dsp,
    grid_connected: s.grid,
    power_source: s.source,
    charge_status: s.chargeStatus,
    time_remaining: b.minutesRemaining > 0 ? b.minutesRemaining : 0,
    usable_capacity: b.capacityWh || 0,
    battery_health: b.healthPct || 0,
    alert: s.alert,
    schedules: s.schedules,
    bridge_info: s.bridge ? [s.bridge.chip, s.bridge.fw].filter(Boolean).join(' · ') : '',
  };
}

/** Tuya property code + value -> the dashboard's /api/set key/value. */
export async function setProp(code: string, value: any): Promise<boolean> {
  const onOff = (v: any) => (v ? 'on' : 'off');
  const map: Record<string, [string, string]> = {
    ac_output_on: ['ac', onOff(value)],
    dc_output_on: ['dc', onOff(value)],
    eco_on: ['eco', onOff(value)],
    power_lifting_on: ['lifting', onOff(value)],
    keep_awake: ['keepawake', onOff(value)],
    ble_retry: ['bleretry', '1'],
    light_mode: ['light', String(value)],
    charging_mode: ['charge', String(value)],
    eco_shutdown: ['ecoTimer', String(value)],
  };
  if (code === 'schedules') {  // the whole list at once (bridge src/schedule.h)
    try {
      const r = await fetch('/api/schedules', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: `list=${encodeURIComponent(String(value))}`,
      });
      setTimeout(poll, 500);
      return r.ok;
    } catch (e) {
      return false;
    }
  }
  const kv = map[code];
  if (!kv) return false;
  try {
    const r = await fetch('/api/set', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: `key=${encodeURIComponent(kv[0])}&value=${encodeURIComponent(kv[1])}`,
    });
    setTimeout(poll, 1200);
    return r.ok;
  } catch (e) {
    return false;
  }
}
