/*
  ============================================================
  PROJECT BEACON — Custom IoT Server
  Replaces Blynk entirely.
  By Omkar Maind & Daksh Kalbande, Class 9B
  Mount Litera Zee School, Besa, Nagpur
  ============================================================

  WHAT THIS DOES (mirrors Blynk's exact behaviour):
  ─────────────────────────────────────────────────
  Blynk had two device tokens (floor 1 + floor 2).
  Each device wrote/read virtual pins (V0, V1, V2, V10–V15, V40).

  This server provides the SAME operations:
    GET  /pin/get?floor=1&pin=V1        → returns pin value  (like Blynk GET)
    POST /pin/update                    → sets a pin value    (like Blynk update)
    POST /esp32/data                    → ESP32 pushes all sensor data at once
    GET  /esp32/commands/:floor         → ESP32 polls for pending light commands
    WS   ws://...                       → live push to web dashboard

  Voice_model.py only needs its two functions changed:
    update_pin()  →  calls POST /pin/update
    get_pin()     →  calls GET  /pin/get

  Install:  npm install express ws better-sqlite3 cors
  Run:      node server.js
  ============================================================
*/

const express   = require('express');
const http      = require('http');
const WebSocket = require('ws');
const cors      = require('cors');
const fs        = require('fs');
const path      = require('path');

const app    = express();
const server = http.createServer(app);
const wss    = new WebSocket.Server({ server });

app.use(cors());
app.use(express.json());
app.use(express.static(__dirname));

app.get('/', (req, res) => {
  res.sendFile(path.join(__dirname, 'index.html'));
});

// ============================================================
// SIMPLE FILE-BASED STORAGE  (no native DB dependency)
// All data saved to beacon_data.json
// ============================================================

const DATA_FILE = path.join(__dirname, 'beacon_data.json');

function loadData() {
  try {
    if (fs.existsSync(DATA_FILE)) return JSON.parse(fs.readFileSync(DATA_FILE, 'utf8'));
  } catch(e) {}
  return { pins: {1:{},2:{}}, events: [], sensor_log: [], commands: [] };
}

function saveData() {
  // Keep events and sensor_log trimmed (max 500 each) to avoid file bloat
  if (store.events.length > 500)     store.events     = store.events.slice(-500);
  if (store.sensor_log.length > 500) store.sensor_log = store.sensor_log.slice(-500);
  // Remove sent commands older than 1 minute
  const cutoff = Date.now() - 60000;
  store.commands = store.commands.filter(c => !c.sent || c.ts > cutoff);
  try { fs.writeFileSync(DATA_FILE, JSON.stringify(store, null, 2)); } catch(e) {}
}

const store = loadData();

// Ensure pin structure exists
[1, 2].forEach(f => { if (!store.pins[f]) store.pins[f] = {}; });
if (!store.events)     store.events = [];
if (!store.sensor_log) store.sensor_log = [];
if (!store.commands)   store.commands = [];

// Reset fire status on restart to avoid stale emergency state after server reboot.
store.pins[1]['V40'] = 'normal';
store.pins[2]['V40'] = 'normal';
saveData();

// ============================================================
// IN-MEMORY STATE
// ============================================================

// pinState[floor][pin] = value string  (loaded from file)
const pinState = {
  1: Object.assign({}, store.pins[1]),
  2: Object.assign({}, store.pins[2])
};

// Latest full sensor snapshot per floor
const sensorSnapshot = { 1: null, 2: null };

// ============================================================
// HELPERS
// ============================================================

function broadcast(data) {
  const msg = JSON.stringify(data);
  wss.clients.forEach(c => {
    if (c.readyState === WebSocket.OPEN) c.send(msg);
  });
}

function setPinValue(floor, pin, value) {
  const strVal = String(value);
  if (!pinState[floor]) pinState[floor] = {};
  pinState[floor][pin] = strVal;
  store.pins[floor][pin] = strVal;
  saveData();
}

function getPinValue(floor, pin) {
  if (pinState[floor] && pinState[floor][pin] !== undefined) {
    return pinState[floor][pin];
  }
  return '0';
}

function logEvent(floor, pin, event, details, source = 'system') {
  store.events.push({
    floor: floor || 0, pin: pin || '', event, details, source,
    timestamp: new Date().toISOString()
  });
  saveData();
}

// ============================================================
// CLASSROOM MAP  (matches Voice_model.py exactly)
// ============================================================

const CLASSROOMS = {
  1: { 1:'V10', 2:'V11', 3:'V12', 4:'V13', 5:'V14', 6:'V15' },
  2: { 7:'V10', 8:'V11', 9:'V12', 10:'V13', 11:'V14', 12:'V15' }
};

const PIN_TEMP   = 'V1';
const PIN_HUM    = 'V2';
const PIN_SMOKE  = 'V0';   // MQ2 on V0
const PIN_FIRE   = 'V40';

// Reset fire status on restart to avoid stale emergency state after server reboot.
if (!store.pins[1]) store.pins[1] = {};
if (!store.pins[2]) store.pins[2] = {};
store.pins[1][PIN_FIRE] = 'normal';
store.pins[2][PIN_FIRE] = 'normal';
saveData();

// ============================================================
// ROUTE 1 — GET PIN VALUE
// Used by Voice_model.py  get_pin(floor, pin)
// GET /pin/get?floor=1&pin=V1
// Returns raw value string (same as Blynk did)
// ============================================================

app.get('/pin/get', (req, res) => {
  const floor = parseInt(req.query.floor);
  const pin   = req.query.pin;

  if (!floor || !pin) return res.status(400).send('floor and pin required');

  const val = getPinValue(floor, pin);
  res.send(val);           // plain text, same as Blynk response
});

// ============================================================
// ROUTE 2 — UPDATE PIN VALUE
// Used by Voice_model.py  update_pin(floor, pin, value)
// POST /pin/update   body: { floor, pin, value }
// ============================================================

app.post('/pin/update', (req, res) => {
  const { floor, pin, value, source } = req.body;

  if (!floor || !pin) return res.status(400).json({ error: 'floor and pin required' });

  const prev = getPinValue(floor, pin);
  setPinValue(floor, pin, value);

  logEvent(floor, pin, 'pin_update', `${pin}=${value} (was ${prev})`, source || 'phoenix');

  // Push to dashboard immediately
  broadcast({
    type:   'pin_update',
    floor,
    pin,
    value:  String(value),
    source: source || 'phoenix'
  });

  // Queue command for ESP32 to pick up
  const cmdPins = [...Object.values(CLASSROOMS[floor] || {}), 'BUZZER', 'RED_LED'];
  if (cmdPins.includes(pin)) {
    store.commands.push({ id: Date.now(), floor, pin, value: String(value), sent: false, ts: Date.now() });
    saveData();
  }

  res.json({ ok: true });
});

// ============================================================
// ROUTE 3 — ESP32 PUSHES FULL SENSOR DATA
// POST /esp32/data
// Body: { floor, temp, humidity, smoke, flame, motion, fire_status }
// fire_status: "normal" | "fire detected" | "fire ended"
// ============================================================

app.post('/esp32/data', (req, res) => {
  const { floor, temp, humidity, smoke, flame, motion, fire_status } = req.body;

  if (!floor) return res.status(400).json({ error: 'floor required' });

  // Update all sensor pins (same V-pins Blynk used)
  if (temp     !== undefined) setPinValue(floor, PIN_TEMP,  temp);
  if (humidity !== undefined) setPinValue(floor, PIN_HUM,   humidity);
  if (smoke    !== undefined) setPinValue(floor, PIN_SMOKE, smoke);
  if (fire_status)            setPinValue(floor, PIN_FIRE,  fire_status);

  // Save snapshot
  sensorSnapshot[floor] = { floor, temp, humidity, smoke, flame, motion, fire_status, ts: new Date().toISOString() };

  // Log to store occasionally (avoid file bloat)
  if (Math.random() < 0.1) {
    store.sensor_log.push({ floor, temp, humidity, smoke, flame: flame||0, motion: motion||0, fire_status: fire_status||'normal', timestamp: new Date().toISOString() });
    saveData();
  }

  // Broadcast to dashboard
  broadcast({
    type: 'sensor',
    floor,
    temp,
    humidity,
    smoke,
    flame:       flame || 0,
    motion:      motion || 0,
    fire_status: fire_status || 'normal'
  });

  res.json({ ok: true });
});

// ============================================================
// ROUTE 4 — ESP32 POLLS FOR PENDING COMMANDS
// GET /esp32/commands/:floor
// Returns array of { pin, value } — ESP32 acts on each then clears
// ============================================================

app.get('/esp32/commands/:floor', (req, res) => {
  const floor = parseInt(req.params.floor);

  const cmds = store.commands.filter(c => c.floor === floor && !c.sent);
  if (cmds.length > 0) {
    console.log(`[ESP32] Floor ${floor} has ${cmds.length} pending command(s):`, cmds.map(c => `${c.pin}=${c.value}`).join(', '));
  }
  cmds.forEach(c => { c.sent = true; c.ts = Date.now(); });
  if (cmds.length > 0) saveData();

  res.json(cmds.map(c => ({ pin: c.pin, value: c.value })));
});

// ============================================================
// ROUTE 5 — DASHBOARD DIRECT CONTROL
// POST /dashboard/control
// Body: { floor, room, value }   room = 1–12, value = 0 or 1
// ============================================================

app.post('/dashboard/control', (req, res) => {
  console.log('[CONTROL] Dashboard command received:', req.body);
  const { floor, room, value, source } = req.body;

  if (!floor || !room) {
    console.log('[CONTROL] ❌ Missing floor or room:', { floor, room });
    return res.status(400).json({ error: 'floor and room required' });
  }

  const pin = CLASSROOMS[floor]?.[room];
  if (!pin) {
    console.log('[CONTROL] ❌ Invalid room for floor:', { floor, room });
    return res.status(400).json({ error: `Room ${room} not on floor ${floor}` });
  }

  console.log(`[CONTROL] ✅ Queuing command: Floor ${floor}, Room ${room}, ${value ? 'ON' : 'OFF'} (Pin: ${pin})`);
  const eventSource = source || 'dashboard';
  setPinValue(floor, pin, value);
  store.commands.push({ id: Date.now(), floor, pin, value: String(value), sent: false, ts: Date.now() });
  logEvent(floor, pin, 'dashboard_control', `Room ${room} → ${value ? 'ON' : 'OFF'}`, eventSource);

  broadcast({ type: 'pin_update', floor, pin, value: String(value), source: eventSource, room });

  res.json({ ok: true });
});

// ============================================================
// ROUTE 6 — DASHBOARD FLOOR / ALL LIGHTS
// POST /dashboard/floor   body: { floor, value }
// POST /dashboard/all     body: { value }
// ============================================================

app.post('/dashboard/floor', (req, res) => {
  const { floor, value } = req.body;
  Object.entries(CLASSROOMS[floor] || {}).forEach(([room, pin]) => {
    setPinValue(floor, pin, value);
    store.commands.push({ id: Date.now()+Math.random(), floor, pin, value: String(value), sent: false, ts: Date.now() });
  });
  logEvent(floor, null, 'dashboard_floor', `Floor ${floor} all → ${value ? 'ON' : 'OFF'}`, 'dashboard');
  broadcast({ type: 'floor_update', floor, value: String(value) });
  res.json({ ok: true });
});

app.post('/dashboard/all', (req, res) => {
  const { value } = req.body;
  [1, 2].forEach(floor => {
    Object.entries(CLASSROOMS[floor]).forEach(([room, pin]) => {
      setPinValue(floor, pin, value);
      store.commands.push({ id: Date.now()+Math.random(), floor, pin, value: String(value), sent: false, ts: Date.now() });
    });
  });
  saveData();
  logEvent(null, null, 'dashboard_all', `All lights → ${value ? 'ON' : 'OFF'}`, 'dashboard');
  broadcast({ type: 'all_update', value: String(value) });
  res.json({ ok: true });
});

app.post('/dashboard/buzzer', (req, res) => {
  const { floor, value, source } = req.body;
  if (!floor || value === undefined) return res.status(400).json({ error: 'floor and value required' });

  const eventSource = source || 'dashboard';
  ['BUZZER', 'RED_LED'].forEach(pin => {
    setPinValue(floor, pin, value);
    store.commands.push({ id: Date.now() + Math.random(), floor, pin, value: String(value), sent: false, ts: Date.now() });
    broadcast({ type: 'pin_update', floor, pin, value: String(value), source: eventSource });
  });

  logEvent(floor, null, 'dashboard_buzzer', `Buzzer ${value ? 'ON' : 'OFF'}`, eventSource);
  res.json({ ok: true });
});

// ============================================================
// ROUTE 7 — DASHBOARD DATA READS
// ============================================================

// Full state snapshot for dashboard on load
app.get('/dashboard/state', (req, res) => {
  const state = {};
  [1, 2].forEach(floor => {
    state[floor] = {
      pins:   pinState[floor] || {},
      sensor: sensorSnapshot[floor] || null
    };
  });
  res.json(state);
});

// Event log
app.get('/dashboard/logs', (req, res) => {
  const limit = parseInt(req.query.limit) || 80;
  const rows  = store.events.slice(-limit).reverse();
  res.json(rows);
});

// Sensor history
app.get('/dashboard/history/:floor', (req, res) => {
  const floor = parseInt(req.params.floor);
  const limit = parseInt(req.query.limit) || 50;
  const rows  = store.sensor_log.filter(r => r.floor === floor).slice(-limit);
  res.json(rows);
});

// ============================================================
// WEBSOCKET
// ============================================================

wss.on('connection', ws => {
  console.log('[WS] Client connected');

  // Send full state snapshot on connect
  const state = {};
  [1, 2].forEach(floor => {
    state[floor] = { pins: pinState[floor] || {}, sensor: sensorSnapshot[floor] };
  });
  ws.send(JSON.stringify({ type: 'snapshot', state }));

  ws.on('close', () => console.log('[WS] Client disconnected'));
  ws.on('error', e => console.log('[WS] Error:', e.message));
});

// ============================================================
// START
// ============================================================

const PORT = process.env.PORT || 3000;
server.listen(PORT, '0.0.0.0', () => {
  console.log('\n  ╔══════════════════════════════════════════╗');
  console.log('  ║      PROJECT BEACON — IoT Server         ║');
  console.log('  ║  By Omkar Maind & Daksh Kalbande 9B      ║');
  console.log('  ╚══════════════════════════════════════════╝\n');
  console.log(`  Server:    http://localhost:${PORT}`);
  console.log(`  Dashboard: http://localhost:${PORT}/index.html`);
  console.log('\n  ESP32 Routes:');
  console.log(`  POST /esp32/data           ← sensor push`);
  console.log(`  GET  /esp32/commands/:floor ← command poll`);
  console.log('\n  Phoenix Routes:');
  console.log(`  GET  /pin/get?floor=&pin=  ← read pin`);
  console.log(`  POST /pin/update           ← write pin`);
  console.log('\n  Listening on all interfaces (0.0.0.0)\n');
});