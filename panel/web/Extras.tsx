// ESP32-only parts of the page (not in the Tuya app):
//  - Device tab: extra rows inside the Wi-Fi and Bluetooth cards
//  - Settings tab: Wi-Fi (switch network), Tuya app pairing QR, Export (Google Sheet)
//  - Home tab: Wi-Fi setup card while the ESP32 runs its setup hotspot
// Same look as the rest of the page (index.module.less); data straight from the ESP32.
import React, { useEffect, useState } from 'react';
import { Icon } from './shims/smart-ui';
import { getState, subscribe } from './shims/data';
import { Bars, Fold, signal } from '../src/pages/home/ui';
import * as ic from '../src/res/icons';
import styles from '../src/pages/home/index.module.less';
import { GUIDE_QR, TUYA_PLATFORM_URL } from './guideQr';

// Link to your own Google Sheet (see gsheet/README.md); '' hides the "Open sheet" button.
const SHEET = '';
const BLUE = '#378add';
const GREEN = '#1d9e75';
const RED = '#e24b4a';

function sig(dbm?: number | null) {
  if (dbm == null) return '–';
  const q = dbm >= -55 ? 'excellent' : dbm >= -67 ? 'good' : dbm >= -75 ? 'fair' : 'weak';
  return `${dbm} dBm (${q})`;
}

function Row({ label, value, first }: { label: string; value: React.ReactNode; first?: boolean }) {
  return (
    <div className={first ? styles.infoRow : `${styles.infoRow} ${styles.infoLine}`}>
      <span className={styles.muted}>{label}</span>
      <span>{value}</span>
    </div>
  );
}

function useNet() {
  const [, tick] = useState(0);
  useEffect(() => {
    const off = subscribe(() => tick(x => x + 1));
    return () => {
      off();
    };
  }, []);
  return getState()?.net || {};
}

const post = (url: string, body: string) =>
  fetch(url, { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body });

// ---------------------------------------------------------------- Device tab rows
/** Extra rows inside the Wi-Fi card on the Device tab. */
export function WifiDetails() {
  const n = useNet();
  return (
    <>
      <Row label="Network" value={n.ssid || '–'} />
      <Row label="IP address" value={n.ip || '–'} />
      <Row label="Wi-Fi MAC" value={n.wifiMac || '–'} />
    </>
  );
}

/** Extra rows inside the Bluetooth card on the Device tab. */
export function BtDetails() {
  const n = useNet();
  return (
    <>
      <Row label="Bluetooth strength (EB3A)" value={n.bleRssi != null ? sig(n.bleRssi) : 'not connected'} />
      <Row label="EB3A Bluetooth MAC" value={(n.eb3aBtMac || '–').toUpperCase()} />
      <Row label="ESP32 Bluetooth MAC" value={(n.espBtMac || '–').toUpperCase()} />
    </>
  );
}

// ---------------------------------------------------------------- Wi-Fi switching
type Net = { ssid: string; rssi: number; secure: boolean };

/** Pick a nearby network (or type a hidden one), enter the password, connect. */
function WifiForm() {
  const n = useNet();
  const [nets, setNets] = useState<Net[] | null>(null);
  const [scanning, setScanning] = useState(false);
  const [ssid, setSsid] = useState('');
  const [pass, setPass] = useState('');
  const [err, setErr] = useState('');

  const scan = async () => {
    setScanning(true);
    setErr('');
    try {
      let j = await (await fetch('/api/wifi/scan?start=1', { cache: 'no-store' })).json();
      for (let i = 0; i < 15 && j.scanning; i++) {
        await new Promise(r => setTimeout(r, 1000));
        j = await (await fetch('/api/wifi/scan', { cache: 'no-store' })).json();
      }
      setNets(j.networks || []);
    } catch (e) {
      setErr('Could not scan');
    }
    setScanning(false);
  };

  const connect = async () => {
    setErr('');
    try {
      const r = await post('/api/wifi', `ssid=${encodeURIComponent(ssid.trim())}&pass=${encodeURIComponent(pass)}`);
      const j = await r.json();
      if (!j.ok) setErr(j.error || 'Not accepted');
      else setPass('');
    } catch (e) {
      setErr('The ESP32 is switching network; this page reconnects when it is back.');
    }
  };

  // search as soon as the Wi-Fi card is opened
  useEffect(() => {
    scan();
  }, []); // eslint-disable-line react-hooks/exhaustive-deps

  const [hidden, setHidden] = useState(false); // "Other (hidden network)…" chosen
  const [open, setOpen] = useState(false); // dropdown list shown
  const sel = nets?.find(x => x.ssid === ssid);
  // Wi-Fi fan icon with 0..3 arcs, like a phone's Wi-Fi list
  const fan = (rssi: number) => [ic.wifi0, ic.wifi1, ic.wifi2, ic.wifi][signal(rssi).bars];
  const pick = (v: string) => {
    setHidden(v === '__hidden');
    setSsid(v === '__hidden' ? '' : v);
    setOpen(false);
  };
  const NetRow = ({ x }: { x: Net }) => (
    <span style={{ display: 'flex', alignItems: 'center', gap: 10, flex: 1, minWidth: 0 }}>
      <Icon name={fan(x.rssi)} size="40rpx" color="currentColor" />
      <span style={{ flex: 1, overflow: 'hidden', textOverflow: 'ellipsis', whiteSpace: 'nowrap' }}>{x.ssid}</span>
      {x.secure ? <Icon name={ic.lock} size="28rpx" color="var(--app-B1-N3, #9a9aa1)" /> : null}
    </span>
  );
  return (
    <div>
      {/* the current network is in the card's header; the card itself is only for changing it */}
      {n.switching && !n.wifiMsg ? <span className={styles.hint}>Switching to another network…</span> : null}
      {n.wifiMsg ? (
        <span className={styles.hint} style={{ margin: '8px 2px', color: /Could not/.test(n.wifiMsg) ? RED : undefined }}>
          {n.wifiMsg}
        </span>
      ) : null}
      {/* dropdown of the networks found, strongest first, plus a hidden-network option */}
      {/* own dropdown (a browser <select> can't show icons): Wi-Fi fan per network, strongest first */}
      <div style={{ display: 'flex', gap: 8, margin: '12px 0 8px', position: 'relative' }}>
        <div className="field" style={{ flex: 1, display: 'flex', alignItems: 'center', cursor: 'pointer', minWidth: 0 }} onClick={() => setOpen(o => !o)}>
          {sel ? (
            <NetRow x={sel} />
          ) : (
            <span style={{ flex: 1, color: hidden ? undefined : 'var(--app-B1-N3, #9a9aa1)' }}>
              {hidden ? 'Other (hidden network)' : scanning ? 'Searching for networks…' : nets && nets.length ? 'Choose a network' : 'No networks found'}
            </span>
          )}
          <span style={{ marginLeft: 8, color: 'var(--app-B1-N3, #9a9aa1)' }}>{open ? '▴' : '▾'}</span>
        </div>
        <div className={styles.pill} style={{ flex: 'none', padding: '0 14px', display: 'flex', alignItems: 'center' }} onClick={scan}>
          {scanning ? '…' : '↻'}
        </div>
        {open ? (
          <div className="dropList">
            {(nets || []).map(x => (
              <div key={x.ssid} className={x.ssid === ssid ? 'dropItem sel' : 'dropItem'} onClick={() => pick(x.ssid)}>
                <NetRow x={x} />
              </div>
            ))}
            <div className={hidden ? 'dropItem sel' : 'dropItem'} onClick={() => pick('__hidden')}>
              Other (hidden network)…
            </div>
          </div>
        ) : null}
      </div>
      {hidden ? (
        <input className="field" placeholder="Network name (hidden network)" value={ssid} onChange={e => setSsid(e.target.value)} style={{ marginBottom: 8 }} />
      ) : null}
      {sel && !sel.secure ? null : (
        <input className="field" type="password" placeholder="Password" value={pass} onChange={e => setPass(e.target.value)} />
      )}
      <div className={styles.pills} style={{ marginTop: 10 }}>
        <div className={`${styles.pill} ${styles.pillSel}`} onClick={connect}>
          Connect
        </div>
      </div>
      <span className={styles.hint}>
        If the new network does not connect within 25 seconds, the ESP32 goes back to the old one. After a switch, the
        page may get a new address: use http://eb3a.local/ or your router's device list.
      </span>
      {err ? <span className={styles.hint} style={{ color: RED }}>{err}</span> : null}
    </div>
  );
}

// ---------------------------------------------------------------- BLUETTI unit (Bluetooth)
type Unit = { name: string; mac: string; rssi: number };

/** Choose which BLUETTI unit the ESP32 links to, or Automatic (first EB3A found). */
function BleForm() {
  const n = useNet();
  const [units, setUnits] = useState<Unit[] | null>(null);
  const [scanning, setScanning] = useState(false);
  const [open, setOpen] = useState(false);
  const [choice, setChoice] = useState<string>(''); // mac or 'auto'
  const [msg, setMsg] = useState('');

  const scan = async () => {
    setScanning(true);
    try {
      let j = await (await fetch('/api/ble/scan?start=1', { cache: 'no-store' })).json();
      for (let i = 0; i < 12 && j.scanning; i++) {
        await new Promise(r => setTimeout(r, 1000));
        j = await (await fetch('/api/ble/scan', { cache: 'no-store' })).json();
      }
      setUnits(j.devices || []);
    } catch (e) {
      setUnits([]);
    }
    setScanning(false);
  };
  useEffect(() => {
    scan();
  }, []); // eslint-disable-line react-hooks/exhaustive-deps

  const current = n.bleTarget === 'auto' ? 'auto' : n.bleTarget;
  const chosen = choice || current || 'auto';
  const sel = units?.find(u => u.mac === chosen);
  const label = (u: Unit) => (
    <span style={{ display: 'flex', alignItems: 'center', gap: 10, flex: 1, minWidth: 0 }}>
      <Bars level={signal(u.rssi).bars} color={GREEN} />
      <span style={{ flex: 1, overflow: 'hidden', textOverflow: 'ellipsis', whiteSpace: 'nowrap' }}>{u.name || u.mac}</span>
      {u.mac === n.eb3aBtMac ? <span className={styles.muted}>linked</span> : null}
    </span>
  );
  const save = async () => {
    setMsg('');
    const r = await post('/api/ble', `mac=${encodeURIComponent(chosen)}`).then(x => x.json()).catch(() => null);
    setMsg(r?.ok ? (chosen === 'auto' ? 'Saved: the first EB3A found is used.' : 'Saved: connecting to that unit…') : r?.error || 'Not saved');
  };

  return (
    <div>
      <div style={{ display: 'flex', gap: 8, margin: '4px 0 8px', position: 'relative' }}>
        <div className="field" style={{ flex: 1, display: 'flex', alignItems: 'center', cursor: 'pointer', minWidth: 0 }} onClick={() => setOpen(o => !o)}>
          {sel ? label(sel) : <span style={{ flex: 1 }}>{chosen === 'auto' ? 'Automatic (first EB3A found)' : scanning ? 'Searching…' : chosen}</span>}
          <span style={{ marginLeft: 8, color: 'var(--app-B1-N3, #9a9aa1)' }}>{open ? '▴' : '▾'}</span>
        </div>
        <div className={styles.pill} style={{ flex: 'none', padding: '0 14px', display: 'flex', alignItems: 'center' }} onClick={scan}>
          {scanning ? '…' : '↻'}
        </div>
        {open ? (
          <div className="dropList">
            <div className={chosen === 'auto' ? 'dropItem sel' : 'dropItem'} onClick={() => (setChoice('auto'), setOpen(false))}>
              Automatic (first EB3A found)
            </div>
            {(units || []).map(u => (
              <div key={u.mac} className={u.mac === chosen ? 'dropItem sel' : 'dropItem'} onClick={() => (setChoice(u.mac), setOpen(false))}>
                {label(u)}
              </div>
            ))}
            {units && !units.length ? <div className="dropItem">No BLUETTI units found nearby</div> : null}
          </div>
        ) : null}
      </div>
      <div className={styles.pills}>
        <div className={`${styles.pill} ${styles.pillSel}`} onClick={save}>
          Use this unit
        </div>
      </div>
      <span className={styles.hint}>
        Only one Bluetooth connection is allowed: close the BLUETTI app on your phone while the ESP32 connects.
      </span>
      {msg ? <span className={styles.hint}>{msg}</span> : null}
    </div>
  );
}

// ---------------------------------------------------------------- Tuya app pairing
type Pair = {
  configured: boolean;
  mine: boolean; // the stored pairing QR belongs to this bridge's Tuya device
  saved?: boolean; // device entered on this page (not built in)
  suggestId?: string; // owner's board without a secret yet: its Device ID
  productId: string;
  deviceId: string;
  host: string;
  online: boolean;
  error?: string; // why Tuya refused the last connection
  bindCode?: string;
  qrData?: string;
  qr?: string;
};

function usePairing() {
  const [p, setP] = useState<Pair | null | undefined>(undefined);
  useEffect(() => {
    let tries = 0;
    const load = () =>
      fetch('/api/pairing', { cache: 'no-store' })
        .then(r => (r.ok ? r.json() : null))
        .then(setP)
        .catch(() => (++tries < 5 ? setTimeout(load, 2000) : setP(null)));
    load();
  }, []);
  return p;
}

/** The owner's bridge: its Smart Life pairing QR. Anyone else: how to register their own Tuya device. */
function Pairing() {
  const p = usePairing();
  const [guide, setGuide] = useState(false);
  if (p === undefined) return <span className={styles.hint}>Loading…</span>;
  if (p === null) return <span className={styles.hint}>Could not reach the ESP32.</span>;
  if (!p.mine || guide || (p.error && !p.online)) return <OwnDevice p={p} />;
  return (
    <div style={{ textAlign: 'center' }}>
      <img src={p.qrData || p.qr} alt="Tuya pairing QR" width={180} height={180} style={{ background: '#fff', padding: 8, borderRadius: 12 }} />
      <span className={styles.label} style={{ marginTop: 8 }}>
        Bind code: <b>{p.bindCode || '…'}</b>
      </span>
      <span className={styles.hint}>In the Smart Life app: + (top right) → Scan, then scan this code.</span>
      <span className={styles.hint} style={{ color: BLUE, cursor: 'pointer', marginTop: 10 }} onClick={() => setGuide(true)}>
        Not your EB3A? Register your own device →
      </span>
    </div>
  );
}

const STEPS = [
  'Scan the code (or tap the link) and sign in to the Tuya Developer Platform. The account is free; choose the data centre for your region.',
  'Create a product (TuyaLink) with the functions listed in docs/TUYA.md of the eb3a-tuya-matter-bridge project, and set your panel on it.',
  'In Device Management, add a device and copy its Product ID, Device ID and Device Secret.',
  'Enter them below and save. The bridge restarts and connects to Tuya.',
  'Pair it: Device Management → QR Code Binding, then in Smart Life tap + (top right) → Scan.',
];

/** Register this bridge as the user's own Tuya device: guide with a QR to the Tuya platform, then the credentials. */
function OwnDevice({ p }: { p: Pair }) {
  const [pid, setPid] = useState(p.productId || '');
  const [id, setId] = useState(p.mine ? '' : p.deviceId || p.suggestId || '');
  const [secret, setSecret] = useState('');
  const [host, setHost] = useState(p.host || '');
  const [msg, setMsg] = useState('');
  const [bad, setBad] = useState(false);
  const keepSecret = !!p.saved; // a saved device: an empty secret keeps the saved one

  const save = async (forget?: boolean) => {
    setMsg('');
    const body = forget
      ? 'id=forget'
      : `pid=${encodeURIComponent(pid.trim())}&id=${encodeURIComponent(id.trim())}&secret=${encodeURIComponent(secret.trim())}&host=${encodeURIComponent(host.trim())}`;
    const r = await post('/api/tuya', body).then(x => x.json()).catch(() => ({ ok: true })); // no answer: already restarting
    setBad(!r.ok);
    setMsg(r.ok ? 'Saved. The bridge is restarting; this page reconnects in about 20 seconds.' : r.error || 'Not saved');
    if (r.ok) setSecret('');
  };

  return (
    <div>
      <span className={styles.hint} style={{ margin: '0 2px 10px' }}>
        {p.mine
          ? 'Setting up a different EB3A? Each bridge needs its own Tuya device; the QR code above only works for this one.'
          : p.configured
          ? `This bridge is Tuya device ${p.deviceId}${p.online ? ' (connected)' : ' (not connected)'}.`
          : p.suggestId
          ? 'Enter the Device Secret of this bridge (Tuya platform → Device Management → Details → Show), then save.'
          : 'This bridge has no Tuya device yet. Register your own; it takes a few minutes.'}
      </span>
      <div style={{ display: 'flex', gap: 12, alignItems: 'center', marginBottom: 10 }}>
        <img src={GUIDE_QR} alt="QR code for the Tuya Developer Platform" width={120} height={120} style={{ background: '#fff', padding: 6, borderRadius: 10, flex: 'none' }} />
        <div style={{ minWidth: 0 }}>
          <span className={styles.label}>Tuya Developer Platform</span>
          <a className={styles.hint} style={{ color: BLUE, wordBreak: 'break-all' }} href={TUYA_PLATFORM_URL} target="_blank" rel="noreferrer">
            platform.tuya.com
          </a>
        </div>
      </div>
      {p.error ? (
        <span className={styles.hint} style={{ margin: '0 2px 10px', color: RED }}>
          {p.error}. Copy the Device Secret again (Details → Show) and save; an empty or partly copied secret is refused.
        </span>
      ) : null}
      {STEPS.map((t, i) => (
        <div key={i} style={{ display: 'flex', gap: 8, margin: '6px 2px' }}>
          <span style={{ flex: 'none', width: 22, height: 22, borderRadius: 11, background: BLUE, color: '#fff', fontSize: 12, fontWeight: 600, display: 'flex', alignItems: 'center', justifyContent: 'center' }}>
            {i + 1}
          </span>
          <span className={styles.hint} style={{ margin: 0 }}>
            {t}
          </span>
        </div>
      ))}
      <div style={{ display: 'flex', flexDirection: 'column', gap: 8, marginTop: 12 }}>
        <input className="field" placeholder="Product ID" value={pid} onChange={e => setPid(e.target.value)} autoCapitalize="off" autoCorrect="off" spellCheck={false} />
        <input className="field" placeholder="Device ID" value={id} onChange={e => setId(e.target.value)} autoCapitalize="off" autoCorrect="off" spellCheck={false} />
        <input className="field" type="password" placeholder={keepSecret ? 'Device Secret (empty keeps the saved one)' : 'Device Secret'} value={secret} onChange={e => setSecret(e.target.value)} autoComplete="off" />
        <input className="field" placeholder="MQTT server, e.g. m1.tuyaeu.com" value={host} onChange={e => setHost(e.target.value)} autoCapitalize="off" autoCorrect="off" spellCheck={false} />
      </div>
      <span className={styles.hint}>The server is on your device's page in the Tuya platform; it depends on your data centre.</span>
      <div className={styles.pills} style={{ marginTop: 10 }}>
        <div className={`${styles.pill} ${styles.pillSel}`} onClick={() => save()}>
          Save and restart
        </div>
        {keepSecret ? (
          <div className={styles.pill} onClick={() => save(true)}>
            Remove saved device
          </div>
        ) : null}
      </div>
      {msg ? <span className={styles.hint} style={{ color: bad ? RED : GREEN }}>{msg}</span> : null}
    </div>
  );
}

/** Home tab card while this bridge has no Tuya device. */
function SetupNow() {
  const p = usePairing();
  return p ? <OwnDevice p={p} /> : <span className={styles.hint}>Loading…</span>;
}

// ---------------------------------------------------------------- Settings tab
type Sheet = { linked: boolean; url: string; queued: number; sent: number; dropped: number; last: string; lastTime: string; error?: string; apiSent?: number; apiQueued?: number; apiLast?: string };

function Export() {
  const [g, setG] = useState<Sheet | null>(null);
  const [url, setUrl] = useState('');
  const [msg, setMsg] = useState('');
  const sheet = async (body?: string) => {
    try {
      const r = await fetch('/api/gsheet', body ? { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body } : { cache: 'no-store' });
      const j = (await r.json()) as Sheet;
      setMsg(j.error || '');
      setG(j);
      if (!body || body.startsWith('url=')) setUrl(j.url || '');
    } catch (e) {
      /* offline: keep the last state */
    }
  };
  useEffect(() => {
    sheet();
    const t = setInterval(() => sheet(), 30000);
    return () => clearInterval(t);
  }, []);
  const ok = !!g?.linked && (String(g.last).startsWith('ok') || g.sent > 0);
  // red only for a real upload error; "not sent yet" (just restarted) / "link saved" are neutral
  const waiting = !!g?.linked && !ok && /^(not sent|link saved|sending|$)/i.test(String(g?.last || ''));

  return (
    <Fold icon={ic.table} iconColor={BLUE} title="Export" summary={g?.linked ? (ok ? 'Google Sheet · OK' : waiting ? 'Google Sheet · waiting' : 'Google Sheet · error') : 'Off'} ok={g?.linked && !waiting ? ok : undefined}>
      <div className={styles.statusRow} style={{ alignItems: 'center', marginBottom: 8 }}>
        <span className={styles.label}>Google Sheet</span>
        {SHEET ? (
<a className={styles.pill} style={{ flex: 'none', padding: '9px 14px', textDecoration: 'none', display: 'flex', alignItems: 'center', gap: 6 }} href={SHEET} target="_blank" rel="noreferrer">
          <Icon name={ic.table} size="36rpx" color="currentColor" /> Open sheet
        </a>
        ) : null}
      </div>
      <span className={styles.hint} style={{ margin: '4px 2px 8px' }}>
        {g?.linked
          ? `Last upload: ${g.lastTime || '–'} · ${g.last} · ${g.sent} rows sent · ${g.queued} waiting${g.dropped ? ` · ${g.dropped} dropped` : ''}`
          : 'Paste the web app link of the uploader script to send one row per minute to your sheet.'}
      </span>
      {g?.linked && g.apiLast !== undefined && (
        <span className={styles.hint} style={{ margin: '0 2px 8px' }}>
          {`API tab (all registers every 10 min): ${g.apiLast} · ${g.apiSent} sent · ${g.apiQueued} waiting`}
        </span>
      )}
      <input className="field" type="url" placeholder="https://script.google.com/macros/s/…/exec" value={url} onChange={e => setUrl(e.target.value)} />
      <div className={styles.pills} style={{ marginTop: 10 }}>
        <div className={styles.pill} onClick={() => sheet(`url=${encodeURIComponent(url.trim())}`)}>
          Save link
        </div>
        <div
          className={styles.pill}
          onClick={() => {
            setMsg('');
            sheet('action=send');
            setTimeout(() => sheet(), 8000);
          }}
        >
          Send now
        </div>
      </div>
      {msg ? <span className={styles.hint} style={{ color: RED }}>{msg}</span> : null}
    </Fold>
  );
}

export function ExtrasSettings() {
  const n = useNet();
  return (
    <>
      <Fold icon={ic.wifi} iconColor="var(--app-B1-N1, #1d1d1f)" title="Wi-Fi" summary={n.ssid || '–'}>
        <WifiForm />
      </Fold>
      <Fold icon={ic.bluetooth} iconColor={BLUE} title="BLUETTI device" summary={n.bleName || 'Not connected'}>
        <BleForm />
      </Fold>
      <Fold
        icon={ic.home}
        iconColor={BLUE}
        title="Tuya app"
        summary={getState()?.tuyaSetup ? 'Set up needed' : getState()?.tuya ? 'Connected' : 'Not connected'}
        ok={getState()?.tuyaSetup ? false : !!getState()?.tuya}
      >
        <Pairing />
      </Fold>
      <Export />
    </>
  );
}

// ---------------------------------------------------------------- Home tab (setup hotspot only)
/** While the ESP32 runs its setup hotspot, Home starts with the Wi-Fi setup and the pairing QR. */
export function ExtrasHome() {
  const n = useNet();
  if (!n.apMode && getState()?.tuyaSetup)
    return (
      <div className={styles.card}>
        <span className={styles.label} style={{ fontWeight: 600, marginBottom: 6 }}>
          Connect to the Tuya app
        </span>
        <SetupNow />
      </div>
    );
  if (!n.apMode) return null;
  return (
    <div className={styles.card}>
      <span className={styles.label} style={{ fontWeight: 600, marginBottom: 6 }}>
        Wi-Fi setup
      </span>
      <span className={styles.hint} style={{ marginBottom: 10 }}>
        The ESP32 can't reach a known Wi-Fi, so it runs its own hotspot ({n.apSsid}). Choose your Wi-Fi below. It stays on
        the EB3A over Bluetooth in the meantime.
      </span>
      <WifiForm />
      <div style={{ marginTop: 16 }}>
        <Pairing />
      </div>
    </div>
  );
}

export default ExtrasSettings;
