// Function definitions of the Tuya product "Bluetti EB3A" (TuyaLink; create your own product with these DPs, see docs/TUYA.md).
// Must match the product's custom functions 101..126 on the Tuya Developer Platform.
// Values arrive as raw integers; `scale` = number of decimals (e.g. 46 with scale 2 = 0.46 A).

const ro = 'ro' as const;
const rw = 'rw' as const;

const value = (id: number, code: string, name: string, max: number, unit: string, scale = 0) =>
  ({
    id,
    code,
    name,
    mode: ro,
    type: 'obj',
    property: { type: 'value', min: 0, max, scale, step: 1, unit },
  } as const);

export const defaultSchema = [
  value(101, 'battery_percent', 'Battery', 100, '%'),
  value(102, 'ac_input_power', 'Grid input', 1200, 'W'),
  value(103, 'dc_input_power', 'Solar input', 300, 'W'),
  value(104, 'ac_output_power', 'AC output', 1200, 'W'),
  value(105, 'dc_output_power', 'DC + USB output', 300, 'W'),
  { id: 106, code: 'switch', name: 'Switch', mode: rw, type: 'obj', property: { type: 'bool' } }, // standard DP: Smart Life device-list button = AC output
  { id: 107, code: 'ac_output_on', name: 'AC output switch', mode: rw, type: 'obj', property: { type: 'bool' } },
  { id: 108, code: 'dc_output_on', name: 'DC + USB switch', mode: rw, type: 'obj', property: { type: 'bool' } },
  { id: 109, code: 'ble_connected', name: 'Bluetooth connected', mode: ro, type: 'obj', property: { type: 'bool' } },
  { id: 110, code: 'ble_status', name: 'Bluetooth status', mode: ro, type: 'obj', property: { type: 'string', maxlen: 64 } },
  value(111, 'ac_input_voltage', 'Grid voltage', 300, 'V'),
  value(112, 'dc_input_voltage', 'Solar voltage', 400, 'V', 1),
  value(113, 'ac_input_current', 'Grid current', 500, 'A', 2),
  value(114, 'dc_input_current', 'Solar current', 1000, 'A', 2),
  { id: 115, code: 'light_mode', name: 'LED mode', mode: rw, type: 'obj', property: { type: 'enum', range: ['off', 'low', 'high', 'sos'] } },
  { id: 116, code: 'charging_mode', name: 'Charging mode', mode: rw, type: 'obj', property: { type: 'enum', range: ['standard', 'silent', 'turbo'] } },
  { id: 117, code: 'eco_on', name: 'ECO mode', mode: rw, type: 'obj', property: { type: 'bool' } },
  { id: 118, code: 'power_lifting_on', name: 'Power lifting mode', mode: rw, type: 'obj', property: { type: 'bool' } },
  { id: 119, code: 'arm_version', name: 'ARM firmware', mode: ro, type: 'obj', property: { type: 'string', maxlen: 16 } },
  { id: 120, code: 'dsp_version', name: 'DSP firmware', mode: ro, type: 'obj', property: { type: 'string', maxlen: 16 } },
  { id: 121, code: 'power_source', name: 'Power source', mode: ro, type: 'obj', property: { type: 'enum', range: ['grid', 'battery'] } },
  { id: 122, code: 'grid_connected', name: 'Grid connected', mode: ro, type: 'obj', property: { type: 'bool' } },
  { id: 123, code: 'eco_shutdown', name: 'ECO timer', mode: rw, type: 'obj', property: { type: 'enum', range: ['1h', '2h', '3h', '4h'] } },
  value(124, 'time_remaining', 'Time remaining', 99999, 'min'),
  value(125, 'usable_capacity', 'Usable capacity', 400, 'Wh'),
  value(126, 'battery_health', 'Battery health', 150, '%'),
  { id: 127, code: 'history_chunk', name: 'History chunk', mode: ro, type: 'obj', property: { type: 'string', maxlen: 512 } },
  { id: 129, code: 'wifi_rssi', name: 'Wi-Fi signal', mode: ro, type: 'obj', property: { type: 'value', min: -100, max: 0, scale: 0, step: 1, unit: 'dBm' } },
  { id: 130, code: 'ble_rssi', name: 'Bluetooth signal', mode: ro, type: 'obj', property: { type: 'value', min: -100, max: 0, scale: 0, step: 1, unit: 'dBm' } },
  { id: 131, code: 'charge_status', name: 'Charge status', mode: ro, type: 'obj', property: { type: 'enum', range: ['charging', 'full', 'grid', 'battery'] } },
  { id: 132, code: 'alert', name: 'Alert', mode: ro, type: 'obj', property: { type: 'enum', range: ['none', 'asleep', 'high_load', 'ac_tripped'] } },
  { id: 137, code: 'serial_number', name: 'Serial number', mode: ro, type: 'obj', property: { type: 'string', maxlen: 32 } },
  { id: 136, code: 'ble_retry', name: 'Retry Bluetooth', mode: 'wr' as const, type: 'obj', property: { type: 'bool' } },
  { id: 135, code: 'keep_awake', name: 'Keep awake', mode: rw, type: 'obj', property: { type: 'bool' } },
  { id: 134, code: 'bridge_info', name: 'Bridge', mode: ro, type: 'obj', property: { type: 'string', maxlen: 64 } },
  { id: 133, code: 'schedules', name: 'Schedules', mode: rw, type: 'obj', property: { type: 'string', maxlen: 1024 } },
  { id: 128, code: 'power_off', name: 'Power off', mode: 'wr' as const, type: 'obj', property: { type: 'bool' } },
] as const;
