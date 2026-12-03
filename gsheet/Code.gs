// Bluetti EB3A uploader for the "Bluetti EB3A history" Google Sheet.
// Receives batches of 1-minute samples from the ESP32 bridge and appends them to the Log tab, and
// every 10 minutes a dump of all raw EB3A registers for the API tab, decoded on the Known values tab
// (both created automatically).
//
// Setup (once): open the sheet > Extensions > Apps Script > replace everything with this file >
// Save > Deploy > New deployment > type "Web app" > Execute as: Me, Who has access: Anyone >
// Deploy > Authorize > copy the Web app URL > paste it into the bridge dashboard (Google Sheet card).
//
// @OnlyCurrentDoc: the script may only touch the sheet it is attached to. Google then asks for the
// narrow "this spreadsheet only" permission instead of "all your spreadsheets", which avoids the
// "This app is blocked" / unverified-app screens.

/** @OnlyCurrentDoc */

const TOKEN = ''; // must equal GSHEET_TOKEN in firmware/src/config.h ('' for the ready-made firmware: the secret web-app URL is the key)
const MAX_ROWS = 550000;   // about one year of 1-minute rows
const KEEP_ROWS = 500000;

function doPost(e) {
  try {
    const body = JSON.parse(e.postData.contents);
    if (body.token !== TOKEN) return out_({ok: false, error: 'bad token'});
    const rows = (body.rows || []).map(function (r) {
      r[0] = new Date(r[0] * 1000);  // epoch seconds -> date/time in the sheet's time zone
      return r;
    });
    if (rows.length) {
      const sh = SpreadsheetApp.getActiveSpreadsheet().getSheetByName('Log');
      ensureSize_(sh, sh.getLastRow() + rows.length, rows[0].length);
      sh.getRange(sh.getLastRow() + 1, 1, rows.length, rows[0].length).setValues(rows);
      const last = sh.getLastRow();
      if (last > MAX_ROWS) sh.deleteRows(2, last - KEEP_ROWS);
    }
    const apiAdded = body.api ? addApi_(body.api) : 0;
    return out_({ok: true, added: rows.length, apiAdded: apiAdded});
  } catch (err) {
    return out_({ok: false, error: String(err)});
  }
}

// ---------------------------------------------------------------- API tab (raw) + Known values tab
// API: one row per 10 minutes, exactly what the EB3A sent: every register 0..209 and 3000..3066
// (empty = not read yet), then a few values the bridge itself works out. Row 1 = register number
// ("No"), row 2 = name if known. Nothing is converted here, so the raw history stays untouched.
// Known values: decodes the API tab with whole-column formulas. When we learn what a register means,
// add a line to KNOWN_ below (and redeploy): the new column covers every row back to the start.
// Register names follow warhammerkid/bluetti_mqtt (EB3A); "found by testing" = our own tests.
// About 283 columns x 6,000 rows stays inside Google's 10 million cell limit next to the Log tab.
const API_MAX_ROWS = 7000;  // about 48 days
const API_KEEP_ROWS = 6000;
const API_HEAD = 2;         // header rows on the API tab
const KNOWN_HEAD = 3;       // header rows on the Known values tab

const REGS_ = (function () {
  const r = [];
  for (let i = 0; i < 210; i++) r.push(i);
  for (let i = 3000; i < 3067; i++) r.push(i);
  return r;
})();

// register: name (API tab row 2)
const NAMES_ = {
  10: 'Model text (1/6)', 11: 'Model text (2/6)', 12: 'Model text (3/6)', 13: 'Model text (4/6)',
  14: 'Model text (5/6)', 15: 'Model text (6/6)',
  16: 'Unknown (charge cycles? under study)',
  17: 'Serial number (1/4)', 18: 'Serial number (2/4)', 19: 'Serial number (3/4)', 20: 'Serial number (4/4)',
  23: 'ARM firmware (1/2)', 24: 'ARM firmware (2/2)', 25: 'DSP firmware (1/2)', 26: 'DSP firmware (2/2)',
  36: 'DC / solar input power', 37: 'AC input power', 38: 'AC output power',
  39: 'DC output power (incl. USB, light)', 41: 'Unknown (always 1)', 43: 'Battery %',
  45: 'Grid plugged in (found by testing)', 47: 'Grid plugged in, copy (found by testing)',
  48: 'AC output on', 49: 'DC output on', 51: 'Unknown (always 1)',
  53: 'Charge state (found by testing)', 77: 'AC input voltage x10', 86: 'DC input voltage x100',
  91: 'Battery packs (max)', 98: 'Pack voltage x100 (other models)', 189: 'Unknown (always 1)',
  3007: 'AC output switch', 3008: 'DC output switch', 3034: 'Light mode', 3060: 'Power off command',
  3061: 'Unknown (set when AC is switched at the unit?)', 3063: 'ECO mode', 3064: 'ECO shutdown hours',
  3065: 'Charging mode', 3066: 'Power lifting'
};

// values the bridge works out itself (after the registers on the API tab)
const BRIDGE_ = ['Charge status (bridge)', 'Energy in total, Wh (bridge)', 'Energy out total, Wh (bridge)',
  'Battery health % (bridge estimate)', 'Usable capacity Wh (bridge estimate)'];

// Known values columns: [registers, name, how it is worked out, formula]
// {16} = that register's API column; {b0}..{b4} = the bridge columns. Formulas cover whole columns.
const KNOWN_ = [
  ['43', 'Battery', '%', '{43}'],
  ['53', 'Charge state', '1 charging, 2 full / not charging', 'IF({53}=1,"Charging",IF({53}=2,"Full / not charging",""))'],
  ['45', 'Grid', '1 = plugged in', 'IF({45}=1,"Plugged in","Not plugged in")'],
  ['37', 'AC input', 'W', '{37}'],
  ['77', 'AC input voltage', 'r77 / 10, V', '{77}/10'],
  ['36', 'DC / solar input', 'W', '{36}'],
  ['86', 'DC input voltage', 'r86 / 100, V', '{86}/100'],
  ['48', 'AC output', '1 = on', 'IF({48}=1,"On","Off")'],
  ['38', 'AC output power', 'W', '{38}'],
  ['49', 'DC output', '1 = on', 'IF({49}=1,"On","Off")'],
  ['39', 'DC output power', 'W (USB, 12 V, light)', '{39}'],
  ['3034', 'Light', '1 low, 2 high, 3 SOS, 4 off', 'IF({3034}=1,"Low",IF({3034}=2,"High",IF({3034}=3,"SOS",IF({3034}=4,"Off",""))))'],
  ['3065', 'Charging mode', '0 standard, 1 silent, 2 turbo', 'IF({3065}=0,"Standard",IF({3065}=1,"Silent",IF({3065}=2,"Turbo","")))'],
  ['3063', 'ECO mode', '1 = on', 'IF({3063}=1,"On","Off")'],
  ['3064', 'ECO shutdown', 'hours', '{3064}&" h"'],
  ['3066', 'Power lifting', '1 = on', 'IF({3066}=1,"On","Off")'],
  ['10-15', 'Model', 'two ASCII letters per register', 'MODEL'],
  ['17-20', 'Serial number', 'r17 + r18 x 65536 + r19 x 65536^2 + r20 x 65536^3',
    'TEXT({17}+{18}*65536+{19}*4294967296+{20}*281474976710656,"0")'],
  ['23-24', 'ARM firmware', '(r23 + r24 x 65536) / 100', 'TEXT(({23}+{24}*65536)/100,"0.00")'],
  ['25-26', 'DSP firmware', '(r25 + r26 x 65536) / 100', 'TEXT(({25}+{26}*65536)/100,"0.00")'],
  ['16', 'Register 16 (cycles?)', 'unknown, under study', '{16}'],
  ['3061', 'Register 3061', 'unknown: set when AC is switched at the unit?', '{3061}'],
  ['bridge', 'Charge status', 'worked out by the bridge', '{b0}'],
  ['bridge', 'Energy in, total', 'Wh since the study began', '{b1}'],
  ['bridge', 'Energy out, total', 'Wh since the study began', '{b2}'],
  ['bridge', 'Battery health', '% (estimate)', '{b3}'],
  ['bridge', 'Usable capacity', 'Wh (estimate)', '{b4}']
];

function colLetter_(n) {
  let s = '';
  while (n > 0) {
    const m = (n - 1) % 26;
    s = String.fromCharCode(65 + m) + s;
    n = Math.floor((n - 1) / 26);
  }
  return s;
}

function ensureSize_(sh, rows, cols) {
  if (sh.getMaxRows() < rows) sh.insertRowsAfter(sh.getMaxRows(), rows - sh.getMaxRows());
  if (sh.getMaxColumns() < cols) sh.insertColumnsAfter(sh.getMaxColumns(), cols - sh.getMaxColumns());
}

function addApi_(lines) {
  if (!lines.length) return 0;
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  let sh = ss.getSheetByName('API');
  // an API tab from the first (decoded) layout is replaced: B1 must hold register 0
  if (sh && sh.getRange(1, 2).getValue() === 'bridge') { ss.deleteSheet(sh); sh = null; }
  if (!sh) sh = ss.insertSheet('API');
  const cols = 1 + REGS_.length + BRIDGE_.length;

  const h = [['No'], ['Time']];
  REGS_.forEach(function (r) { h[0].push(r); h[1].push(NAMES_[r] || ''); });
  BRIDGE_.forEach(function (b) { h[0].push('bridge'); h[1].push(b); });
  const start = Math.max(sh.getLastRow(), API_HEAD) + 1;
  ensureSize_(sh, start + lines.length - 1, cols);
  sh.getRange(1, 1, API_HEAD, cols).setValues(h).setFontWeight('bold');
  if (sh.getFrozenRows() !== API_HEAD) { sh.setFrozenRows(API_HEAD); sh.setFrozenColumns(1); }

  // line = "epoch,status,whIn,whOut,health,capWh,r0,r1,..."
  const num = function (x) { return x === '' || x === undefined ? '' : Number(x); };
  const rows = lines.map(function (line) {
    const p = String(line).split(',');
    const row = [new Date(Number(p[0]) * 1000)];
    for (let k = 0; k < REGS_.length; k++) row.push(num(p[6 + k]));
    row.push(p[1], num(p[2]), num(p[3]), num(p[4]), num(p[5]));
    return row;
  });
  sh.getRange(start, 1, rows.length, cols).setValues(rows);
  sh.getRange(API_HEAD + 1, 1, sh.getMaxRows() - API_HEAD, 1).setNumberFormat('yyyy-mm-dd hh:mm');

  const last = sh.getLastRow();
  if (last - API_HEAD > API_MAX_ROWS) sh.deleteRows(API_HEAD + 1, last - API_HEAD - API_KEEP_ROWS);
  setupKnown_(ss, sh.getMaxRows() - API_HEAD);
  return lines.length;
}

// Writes the Known values headers and one whole-column formula per column (row 4).
function setupKnown_(ss, apiRows) {
  let k = ss.getSheetByName('Known values');
  if (!k) k = ss.insertSheet('Known values');
  const first = API_HEAD + 1;
  const ref = function (col) { const L = colLetter_(col); return "API!" + L + first + ":" + L; };
  const regCol = {};
  REGS_.forEach(function (r, i) { regCol[r] = 2 + i; });
  const bridgeCol = function (i) { return 2 + REGS_.length + i; };
  const ch = function (r) {
    const x = '{' + r + '}';
    return 'IF(INT(' + x + '/256)>0,CHAR(INT(' + x + '/256)),"")&IF(MOD(' + x + ',256)>0,CHAR(MOD(' + x + ',256)),"")';
  };
  const timeRef = ref(1);
  const cols = 1 + KNOWN_.length;
  const h = [['No'], ['Time'], ['How it is worked out']];
  const f = ['=ARRAYFORMULA(IF(' + timeRef + '="","",' + timeRef + '))'];
  KNOWN_.forEach(function (c) {
    h[0].push(c[0]); h[1].push(c[1]); h[2].push(c[2]);
    let expr = c[3] === 'MODEL' ? [10, 11, 12, 13, 14, 15].map(ch).join('&') : c[3];
    expr = expr.replace(/\{b(\d)\}/g, function (_, i) { return ref(bridgeCol(Number(i))); })
               .replace(/\{(\d+)\}/g, function (_, r) { return ref(regCol[r]); });
    f.push('=ARRAYFORMULA(IF(' + timeRef + '="","",' + expr + '))');
  });
  ensureSize_(k, KNOWN_HEAD + apiRows, cols);  // room for the formulas to spill into
  k.getRange(1, 1, KNOWN_HEAD, cols).setValues(h).setFontWeight('bold');
  k.getRange(KNOWN_HEAD + 1, 1, 1, cols).setFormulas([f]);
  k.getRange(KNOWN_HEAD + 1, 1, k.getMaxRows() - KNOWN_HEAD, 1).setNumberFormat('yyyy-mm-dd hh:mm');
  if (k.getFrozenRows() !== KNOWN_HEAD) { k.setFrozenRows(KNOWN_HEAD); k.setFrozenColumns(1); }
}

function doGet() {
  return out_({ok: true, service: 'Bluetti EB3A uploader'});
}

function out_(o) {
  return ContentService.createTextOutput(JSON.stringify(o)).setMimeType(ContentService.MimeType.JSON);
}
