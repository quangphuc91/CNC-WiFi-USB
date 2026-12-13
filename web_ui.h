#pragma once
#include <Arduino.h>

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>AESI — TOSHIBA CNC</title>
<style>
  :root {
    --bg: #0b1120; --surface: #111827; --card: #172033; --card2: #1e293b;
    --border: #2a374f; --text: #f1f5f9; --muted: #94a3b8; --dim: #64748b;
    --blue: #3b82f6; --blue-h: #2563eb;
    --cyan: #06b6d4;
    --green: #10b981; --green-h: #059669;
    --orange: #f97316; --orange-h: #ea580c;
    --red: #ef4444; --red-h: #dc2626;
    --radius: 14px;
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Inter, sans-serif;
    background: radial-gradient(circle at top right, #16223a 0%, var(--bg) 55%);
    color: var(--text); min-height: 100vh; padding: 18px;
  }
  .container { max-width: 980px; margin: 0 auto; }

  /* --- LOGIN SCREEN --- */
  #loginScreen {
    min-height: calc(100vh - 36px); display: flex; align-items: center; justify-content: center;
  }
  .login-card {
    width: 100%; max-width: 400px; background: var(--card);
    border: 1px solid var(--border); border-radius: 18px; padding: 32px 28px;
    box-shadow: 0 24px 60px rgba(0,0,0,0.55);
  }
  .login-logo {
    display: inline-flex; align-items: center; justify-content: center;
    padding: 0 18px; height: 50px; border-radius: 14px; margin: 0 auto 16px;
    background: linear-gradient(135deg, #2563eb, #06b6d4);
    font-size: 1.35rem; font-weight: 800; letter-spacing: 2px; color: #fff;
    box-shadow: 0 6px 20px rgba(37,99,235,0.4);
  }
  .login-logo-wrap { text-align: center; }
  .login-card h1 { text-align: center; font-size: 1.35rem; margin-bottom: 6px; }
  .login-card .sub { text-align: center; color: var(--muted); font-size: 0.88rem; margin-bottom: 24px; }
  .field { margin-bottom: 16px; }
  .field label { display: block; font-size: 0.82rem; font-weight: 600; color: var(--muted); margin-bottom: 6px; }
  .input-wrap { position: relative; }
  .input {
    width: 100%; padding: 11px 14px; border-radius: 10px;
    background: var(--bg); border: 1px solid var(--border); color: var(--text);
    font-size: 0.95rem; outline: none; transition: border-color 0.15s;
  }
  .input:focus { border-color: var(--blue); }
  .eye-btn {
    position: absolute; right: 10px; top: 50%; transform: translateY(-50%);
    background: none; border: none; color: var(--muted); cursor: pointer; font-size: 0.82rem;
  }
  .login-err {
    display: none; background: rgba(239,68,68,0.12); border: 1px solid rgba(239,68,68,0.4);
    color: #fca5a5; padding: 9px 12px; border-radius: 8px; font-size: 0.85rem; margin-bottom: 14px;
  }

  /* --- HEADER --- */
  #appScreen { display: none; }
  .topbar {
    display: flex; justify-content: space-between; align-items: center; flex-wrap: wrap;
    gap: 12px; margin-bottom: 18px; padding: 14px 18px;
    background: var(--card); border: 1px solid var(--border); border-radius: var(--radius);
  }
  .brand { display: flex; align-items: center; gap: 12px; }
  .brand-icon {
    padding: 0 12px; height: 38px; border-radius: 10px;
    background: linear-gradient(135deg, #2563eb, #06b6d4);
    display: inline-flex; align-items: center; justify-content: center;
    font-weight: 800; font-size: 0.95rem; letter-spacing: 1.4px; color: #fff;
  }
  .brand h1 { font-size: 1.15rem; font-weight: 700; }
  .brand small { display: block; color: var(--muted); font-size: 0.78rem; }
  .top-right { display: flex; align-items: center; gap: 10px; flex-wrap: wrap; }
  .pill {
    display: inline-flex; align-items: center; gap: 7px;
    padding: 6px 13px; border-radius: 999px; font-size: 0.78rem; font-weight: 700;
    letter-spacing: 0.4px; text-transform: uppercase;
  }
  .dot { width: 8px; height: 8px; border-radius: 50%; }
  .pill-wifi { background: rgba(16,185,129,0.14); color: #6ee7b7; border: 1px solid rgba(16,185,129,0.4); }
  .pill-wifi .dot { background: #10b981; box-shadow: 0 0 8px #10b981; }
  .pill-usb  { background: rgba(249,115,22,0.15); color: #fdba74; border: 1px solid rgba(249,115,22,0.45); }
  .pill-usb  .dot { background: #f97316; box-shadow: 0 0 8px #f97316; }

  /* --- GRID & CARDS --- */
  .grid-2 { display: grid; grid-template-columns: 1.25fr 1fr; gap: 16px; margin-bottom: 16px; }
  .card {
    background: var(--card); border: 1px solid var(--border);
    border-radius: var(--radius); padding: 18px; margin-bottom: 16px;
  }
  .grid-2 .card { margin-bottom: 0; }
  .card-title {
    display: flex; justify-content: space-between; align-items: center;
    margin-bottom: 14px; font-size: 0.95rem; font-weight: 700; color: #e2e8f0;
  }
  .card-title span.sub { font-size: 0.78rem; font-weight: 500; color: var(--muted); }

  /* --- CONTROL & TELEMETRY --- */
  .mode-desc { font-size: 0.88rem; color: var(--muted); line-height: 1.55; margin-bottom: 14px; }
  .btn {
    display: inline-flex; align-items: center; justify-content: center; gap: 8px;
    border: none; border-radius: 10px; font-weight: 700; color: #fff; cursor: pointer;
    transition: background 0.15s, transform 0.08s, opacity 0.15s;
  }
  .btn:active { transform: scale(0.99); }
  .btn:disabled { opacity: 0.45; cursor: not-allowed; }
  .btn-full { width: 100%; padding: 14px 18px; font-size: 0.98rem; }
  .btn-sm { padding: 7px 12px; font-size: 0.8rem; border-radius: 8px; }
  .btn-green  { background: var(--green); }  .btn-green:hover  { background: var(--green-h); }
  .btn-orange { background: var(--orange); } .btn-orange:hover { background: var(--orange-h); }
  .btn-blue   { background: var(--blue); }   .btn-blue:hover   { background: var(--blue-h); }
  .btn-red    { background: var(--red); }    .btn-red:hover    { background: var(--red-h); }
  .btn-ghost  { background: var(--card2); border: 1px solid var(--border); color: var(--text); }
  .btn-ghost:hover { background: #263449; }

  .metrics {
    display: grid; grid-template-columns: repeat(2, 1fr); gap: 10px;
  }
  .metric {
    background: var(--bg); border: 1px solid var(--border);
    border-radius: 10px; padding: 10px 12px;
  }
  .metric .k { font-size: 0.73rem; color: var(--muted); text-transform: uppercase; letter-spacing: 0.4px; }
  .metric .v { font-size: 0.96rem; font-weight: 700; color: #e2e8f0; margin-top: 3px; word-break: break-word; }
  .metric .v.accent { color: #38bdf8; }

  .storage-box { margin-top: 14px; padding-top: 12px; border-top: 1px solid var(--border); }
  .storage-row { display: flex; justify-content: space-between; font-size: 0.8rem; color: var(--muted); margin-bottom: 6px; }
  .bar-bg { width: 100%; height: 10px; background: var(--bg); border-radius: 999px; overflow: hidden; border: 1px solid var(--border); }
  .bar-fill { height: 100%; width: 0%; background: linear-gradient(90deg, #3b82f6, #06b6d4); transition: width 0.25s; }

  /* --- UPLOAD DROPZONE --- */
  .dropzone {
    border: 2px dashed #3b4c6b; border-radius: 12px; padding: 24px 16px;
    text-align: center; cursor: pointer; background: rgba(15,23,42,0.45);
    transition: border-color 0.2s, background 0.2s;
  }
  .dropzone:hover, .dropzone.dragover { border-color: #38bdf8; background: rgba(56,189,248,0.08); }
  .dropzone.disabled { opacity: 0.45; pointer-events: none; }
  .dropzone strong { color: #38bdf8; }
  .dropzone p { color: var(--muted); font-size: 0.85rem; margin-top: 6px; }
  .auto-eject-note {
    display: none; margin-top: 10px; padding: 9px 12px; border-radius: 8px;
    background: rgba(249,115,22,0.14); border: 1px solid rgba(249,115,22,0.45);
    color: #fdba74; font-size: 0.83rem;
  }
  .progress-wrap { display: none; margin-top: 14px; }
  .progress-text { display: flex; justify-content: space-between; font-size: 0.82rem; color: var(--muted); margin-top: 6px; }

  /* --- FILE TABLE --- */
  .file-toolbar {
    display: flex; justify-content: space-between; align-items: center; flex-wrap: wrap;
    gap: 10px; margin-bottom: 12px;
  }
  .search-input {
    padding: 7px 12px; border-radius: 8px; background: var(--bg);
    border: 1px solid var(--border); color: var(--text); font-size: 0.84rem;
    min-width: 210px; outline: none;
  }
  .search-input:focus { border-color: var(--blue); }
  .table-wrap {
    width: 100%; max-height: 278px; overflow-y: auto; overflow-x: auto;
    border: 1px solid var(--border); border-radius: 10px; background: rgba(11,17,32,0.45);
  }
  .table-wrap::-webkit-scrollbar { width: 8px; height: 8px; }
  .table-wrap::-webkit-scrollbar-track { background: var(--bg); border-radius: 8px; }
  .table-wrap::-webkit-scrollbar-thumb { background: #334155; border-radius: 8px; }
  .table-wrap::-webkit-scrollbar-thumb:hover { background: #475569; }
  table { width: 100%; min-width: 520px; border-collapse: collapse; font-size: 0.86rem; table-layout: fixed; }
  thead th {
    position: sticky; top: 0; z-index: 2; background: #1a253b;
    color: var(--muted); font-size: 0.75rem; font-weight: 700;
    text-transform: uppercase; letter-spacing: 0.4px;
    border-bottom: 1px solid var(--border);
  }
  th, td { padding: 10px 10px; border-bottom: 1px solid rgba(42,55,79,0.65); vertical-align: middle; text-align: left; }
  tbody tr:last-child td { border-bottom: none; }
  tbody tr:hover { background: rgba(59,130,246,0.06); }
  th.col-name, td.col-name { word-break: break-word; overflow-wrap: anywhere; }
  th.col-size, td.col-size { width: 96px; white-space: nowrap; color: var(--muted); }
  th.col-act,  td.actions  { width: 185px; text-align: right; white-space: nowrap; }
  .act-group { display: inline-flex; align-items: center; justify-content: flex-end; gap: 6px; }
  .btn-xs { padding: 6px 10px; font-size: 0.78rem; border-radius: 7px; text-decoration: none; }
  .empty { text-align: center; color: var(--muted); padding: 26px 10px; }

  /* --- ACTIVITY LOG --- */
  .log-list {
    max-height: 130px; overflow-y: auto; font-family: ui-monospace, SFMono-Regular, Consolas, monospace;
    font-size: 0.78rem; background: var(--bg); border: 1px solid var(--border);
    border-radius: 10px; padding: 10px 12px; color: var(--muted);
  }
  .log-item { padding: 3px 0; border-bottom: 1px dashed rgba(42,55,79,0.5); }
  .log-item:last-child { border-bottom: none; }
  .log-time { color: #38bdf8; margin-right: 8px; }

  /* --- CUSTOM MODAL --- */
  .modal-backdrop {
    position: fixed; inset: 0; background: rgba(2,6,23,0.78); backdrop-filter: blur(4px);
    display: none; align-items: center; justify-content: center; padding: 16px; z-index: 100;
  }
  .modal-backdrop.open { display: flex; }
  .modal {
    width: 100%; max-width: 440px; background: var(--card); border: 1px solid var(--border);
    border-radius: 16px; padding: 22px; box-shadow: 0 24px 64px rgba(0,0,0,0.65);
  }
  .modal h3 { font-size: 1.08rem; margin-bottom: 10px; }
  .modal p { font-size: 0.88rem; color: var(--muted); line-height: 1.55; margin-bottom: 14px; }
  .modal-list {
    max-height: 130px; overflow-y: auto; background: var(--bg); border: 1px solid var(--border);
    border-radius: 8px; padding: 8px 10px; margin-bottom: 14px; font-size: 0.83rem;
  }
  .modal-list div { padding: 3px 0; word-break: break-all; }
  .modal-warn {
    background: rgba(239,68,68,0.12); border: 1px solid rgba(239,68,68,0.4);
    color: #fca5a5; padding: 9px 12px; border-radius: 8px; font-size: 0.83rem; margin-bottom: 14px;
  }
  .modal-actions { display: flex; justify-content: flex-end; gap: 10px; margin-top: 8px; }

  .footer-credit {
    text-align: center; color: var(--dim); font-size: 0.78rem;
    margin-top: 18px; padding-top: 12px; border-top: 1px solid rgba(42,55,79,0.6);
  }
  .footer-credit strong { color: var(--muted); font-weight: 600; }

  .toast {
    position: fixed; bottom: 20px; left: 50%; transform: translateX(-50%);
    background: #0f172a; color: #fff; border: 1px solid #38bdf8;
    padding: 10px 18px; border-radius: 10px; font-size: 0.88rem;
    box-shadow: 0 10px 28px rgba(0,0,0,0.55); display: none; z-index: 150;
  }

  @media (max-width: 780px) {
    .grid-2 { grid-template-columns: 1fr; }
  }
</style>
</head>
<body>

<!-- ==================== LOGIN SCREEN ==================== -->
<div id="loginScreen">
  <div class="login-card">
    <div class="login-logo-wrap"><div class="login-logo">AESI</div></div>
    <h1>TOSHIBA CNC</h1>
    <div class="sub">Sign in to manage G-code files and USB transfer</div>
    <div id="loginErr" class="login-err">Invalid username or password.</div>
    <form onsubmit="submitLogin(event)">
      <div class="field">
        <label for="loginUser">Username</label>
        <input id="loginUser" class="input" type="text" autocomplete="username" required placeholder="Enter username">
      </div>
      <div class="field">
        <label for="loginPass">Password</label>
        <div class="input-wrap">
          <input id="loginPass" class="input" type="password" autocomplete="current-password" required placeholder="Enter password">
          <button type="button" class="eye-btn" onclick="togglePassVis('loginPass', this)">Show</button>
        </div>
      </div>
      <button id="loginBtn" type="submit" class="btn btn-blue btn-full">Sign In</button>
    </form>
    <div class="footer-credit">Developed by <strong>Phuc Tran (Felix)</strong></div>
  </div>
</div>

<!-- ==================== MAIN DASHBOARD ==================== -->
<div id="appScreen" class="container">
  <div class="topbar">
    <div class="brand">
      <div class="brand-icon">AESI</div>
      <div>
        <h1>TOSHIBA CNC</h1>
        <small id="topHost">WiFi-USB Transfer &bull; Connecting...</small>
      </div>
    </div>
    <div class="top-right">
      <span id="modeBadge" class="pill pill-wifi"><span class="dot"></span><span id="modeBadgeText">WIFI MODE</span></span>
      <button id="logoutBtn" class="btn btn-ghost btn-sm" onclick="logout()">Sign Out</button>
    </div>
  </div>

  <div class="grid-2">
    <!-- Left Card: USB Control & Storage -->
    <div class="card">
      <div class="card-title">
        <span>USB CNC Control</span>
        <span class="sub" id="lastFileBadge">Last file: --</span>
      </div>
      <div id="modeDesc" class="mode-desc">
        USB is disconnected from the TOSHIBA CNC. Upload G-code files below, then mount USB to transfer them.
      </div>
      <button id="toggleBtn" class="btn btn-green btn-full" onclick="confirmToggleUsb()">
        MOUNT TO CNC (CONNECT USB)
      </button>
      <div class="storage-box">
        <div class="storage-row">
          <span id="sdLabel">MicroSD Storage</span>
          <span id="sdNumbers">-- / -- MB</span>
        </div>
        <div class="bar-bg"><div id="sdBar" class="bar-fill"></div></div>
      </div>
    </div>

    <!-- Right Card: Live Device Telemetry -->
    <div class="card">
      <div class="card-title">
        <span>Device &amp; Network Info</span>
        <span class="sub" id="uptimeVal">Uptime: --</span>
      </div>
      <div class="metrics">
        <div class="metric"><div class="k">IP Address</div><div class="v accent" id="mIp">--</div></div>
        <div class="metric"><div class="k">WiFi Network</div><div class="v" id="mWifi">--</div></div>
        <div class="metric"><div class="k">MicroSD Status</div><div class="v" id="mSd">--</div></div>
        <div class="metric"><div class="k">Files on SD</div><div class="v accent" id="mFiles">0</div></div>
        <div class="metric"><div class="k">Free RAM</div><div class="v" id="mHeap">--</div></div>
        <div class="metric"><div class="k">USB Activity</div><div class="v" id="mUsbIo">Idle</div></div>
      </div>
    </div>
  </div>

  <!-- Upload Card -->
  <div class="card">
    <div class="card-title">
      <span>Upload G-Code to MicroSD</span>
      <span class="sub">Confirmation required before writing</span>
    </div>
    <div id="dropzone" class="dropzone" onclick="document.getElementById('fileInput').click()">
      <strong>Click to browse</strong> or drag &amp; drop G-code files here
      <p>Supports .nc, .gcode, .tap, .txt, or extensionless Fanuc programs (e.g. O0001)</p>
      <input type="file" id="fileInput" multiple style="display:none" onchange="onFilesSelected(this.files)">
    </div>
    <div id="autoEjectNote" class="auto-eject-note">
      USB is currently mounted to the TOSHIBA CNC. Confirming a new upload will automatically eject USB from the CNC first before writing.
    </div>
    <div id="progressWrap" class="progress-wrap">
      <div class="bar-bg"><div id="progressBar" class="bar-fill"></div></div>
      <div class="progress-text">
        <span id="progressFile">Uploading...</span>
        <span id="progressPct">0%</span>
      </div>
    </div>
  </div>

  <!-- Files Card -->
  <div class="card">
    <div class="file-toolbar">
      <div style="font-weight:700;font-size:0.95rem">Files on MicroSD Card <span id="fileCountTag" style="color:var(--muted);font-weight:500;font-size:0.82rem"></span></div>
      <div style="display:flex;gap:8px;flex-wrap:wrap;align-items:center">
        <input id="searchBox" class="search-input" type="text" placeholder="Filter filenames..." oninput="renderFileTable()">
        <button class="btn btn-blue btn-sm" onclick="refreshAll()">Refresh</button>
        <button id="clearAllBtn" class="btn btn-red btn-sm" onclick="confirmClearAll()">Clear All</button>
      </div>
    </div>
    <div class="table-wrap">
      <table>
        <thead>
          <tr>
            <th class="col-name">Filename</th>
            <th class="col-size">Size</th>
            <th class="col-act">Actions</th>
          </tr>
        </thead>
        <tbody id="fileList">
          <tr><td colspan="3" class="empty">Loading file list...</td></tr>
        </tbody>
      </table>
    </div>
  </div>

  <!-- Activity Log -->
  <div class="card">
    <div class="card-title">
      <span>Session Activity Log</span>
      <span class="sub">Latest events</span>
    </div>
    <div id="logList" class="log-list">
      <div class="log-item"><span class="log-time">--:--:--</span>Waiting for connection...</div>
    </div>
  </div>

  <div class="footer-credit">Developed by <strong>Phuc Tran (Felix)</strong></div>
</div>

<!-- ==================== CONFIRMATION MODAL ==================== -->
<div id="modalBackdrop" class="modal-backdrop">
  <div class="modal">
    <h3 id="modalTitle">Confirm Action</h3>
    <p id="modalMsg"></p>
    <div id="modalList" class="modal-list" style="display:none"></div>
    <div id="modalWarn" class="modal-warn" style="display:none"></div>
    <div id="modalPassBox" class="field" style="display:none">
      <label for="modalPassInput">Re-enter Password to Confirm</label>
      <div class="input-wrap">
        <input id="modalPassInput" class="input" type="password" placeholder="Enter your password">
        <button type="button" class="eye-btn" onclick="togglePassVis('modalPassInput', this)">Show</button>
      </div>
    </div>
    <div class="modal-actions">
      <button class="btn btn-ghost btn-sm" onclick="closeModal()">Cancel</button>
      <button id="modalConfirmBtn" class="btn btn-blue btn-sm">Confirm</button>
    </div>
  </div>
</div>

<div id="toast" class="toast"></div>

<script>
let authToken = sessionStorage.getItem('cnc_token') || '';
let authEnabled = true;
let isUsbMounted = false;
let isSdOk = false;
let isUploading = false;
let cachedFiles = [];
let statusTimer = null;

function addLog(msg) {
  const box = document.getElementById('logList');
  const now = new Date().toLocaleTimeString();
  const row = document.createElement('div');
  row.className = 'log-item';
  row.innerHTML = `<span class="log-time">${now}</span>${escapeHtml(msg)}`;
  if (box.firstChild && box.firstChild.textContent.includes('Waiting for connection')) {
    box.innerHTML = '';
  }
  box.prepend(row);
  while (box.children.length > 25) box.removeChild(box.lastChild);
}

function showToast(msg) {
  const t = document.getElementById('toast');
  t.textContent = msg;
  t.style.display = 'block';
  clearTimeout(window._toastTimer);
  window._toastTimer = setTimeout(() => t.style.display = 'none', 3400);
}

function togglePassVis(id, btn) {
  const el = document.getElementById(id);
  const show = el.type === 'password';
  el.type = show ? 'text' : 'password';
  btn.textContent = show ? 'Hide' : 'Show';
}

function fmtBytes(b) {
  if (b < 1024) return b + ' B';
  if (b < 1048576) return (b / 1024).toFixed(1) + ' KB';
  if (b < 1073741824) return (b / 1048576).toFixed(2) + ' MB';
  return (b / 1073741824).toFixed(2) + ' GB';
}

function fmtUptime(sec) {
  const h = Math.floor(sec / 3600);
  const m = Math.floor((sec % 3600) / 60);
  const s = sec % 60;
  return `${h}h ${m}m ${s}s`;
}

function escapeHtml(s) {
  return String(s).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
}

async function apiFetch(url, opts = {}) {
  opts.headers = opts.headers || {};
  if (authToken) opts.headers['X-Auth-Token'] = authToken;
  const res = await fetch(url, opts);
  if (res.status === 401) {
    handleUnauthorized();
    throw new Error('Session expired. Please sign in again.');
  }
  return res;
}

function handleUnauthorized() {
  authToken = '';
  sessionStorage.removeItem('cnc_token');
  if (statusTimer) { clearInterval(statusTimer); statusTimer = null; }
  document.getElementById('appScreen').style.display = 'none';
  document.getElementById('loginScreen').style.display = 'flex';
}

function showApp() {
  document.getElementById('loginScreen').style.display = 'none';
  document.getElementById('appScreen').style.display = 'block';
  document.getElementById('logoutBtn').style.display = authEnabled ? 'inline-flex' : 'none';
  addLog('Signed in to AESI — TOSHIBA CNC');
  refreshAll();
  if (!statusTimer) statusTimer = setInterval(fetchStatus, 2500);
}

async function checkAuthOnLoad() {
  try {
    const headers = authToken ? { 'X-Auth-Token': authToken } : {};
    const r = await fetch('/api/auth/check', { headers });
    const d = await r.json();
    authEnabled = !!d.auth_enabled;
    if (d.authenticated) showApp();
    else {
      document.getElementById('loginScreen').style.display = 'flex';
      document.getElementById('loginUser').focus();
    }
  } catch (e) {
    document.getElementById('loginScreen').style.display = 'flex';
  }
}

async function submitLogin(e) {
  e.preventDefault();
  const btn = document.getElementById('loginBtn');
  const err = document.getElementById('loginErr');
  err.style.display = 'none';
  btn.disabled = true;
  btn.textContent = 'Signing in...';

  const username = document.getElementById('loginUser').value.trim();
  const password = document.getElementById('loginPass').value;

  try {
    const r = await fetch('/api/login', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ username, password })
    });
    const d = await r.json();
    if (r.ok && d.ok) {
      authToken = d.token || '';
      sessionStorage.setItem('cnc_token', authToken);
      document.getElementById('loginPass').value = '';
      showApp();
    } else {
      err.textContent = d.message || 'Invalid username or password.';
      err.style.display = 'block';
    }
  } catch (ex) {
    err.textContent = 'Cannot reach ESP32 device.';
    err.style.display = 'block';
  } finally {
    btn.disabled = false;
    btn.textContent = 'Sign In';
  }
}

async function logout() {
  try { await apiFetch('/api/logout', { method: 'POST' }); } catch (e) {}
  handleUnauthorized();
  showToast('Signed out.');
}

/* ==================== CUSTOM MODAL ENGINE ==================== */
let _modalConfirmFn = null;

function openModal({ title, message, items, warning, requirePassword, confirmText, confirmClass, onConfirm }) {
  document.getElementById('modalTitle').textContent = title;
  document.getElementById('modalMsg').textContent = message;

  const listEl = document.getElementById('modalList');
  if (items && items.length) {
    listEl.innerHTML = items.map(i => `<div>&bull; ${escapeHtml(i)}</div>`).join('');
    listEl.style.display = 'block';
  } else {
    listEl.style.display = 'none';
  }

  const warnEl = document.getElementById('modalWarn');
  if (warning) {
    warnEl.textContent = warning;
    warnEl.style.display = 'block';
  } else {
    warnEl.style.display = 'none';
  }

  const passBox = document.getElementById('modalPassBox');
  const passInp = document.getElementById('modalPassInput');
  passInp.value = '';
  passBox.style.display = requirePassword ? 'block' : 'none';

  const btn = document.getElementById('modalConfirmBtn');
  btn.textContent = confirmText || 'Confirm';
  btn.className = 'btn btn-sm ' + (confirmClass || 'btn-blue');
  _modalConfirmFn = onConfirm;

  document.getElementById('modalBackdrop').classList.add('open');
  if (requirePassword) setTimeout(() => passInp.focus(), 60);
}

function closeModal() {
  document.getElementById('modalBackdrop').classList.remove('open');
  _modalConfirmFn = null;
}

document.getElementById('modalConfirmBtn').addEventListener('click', async () => {
  if (!_modalConfirmFn) return;
  const fn = _modalConfirmFn;
  const passVal = document.getElementById('modalPassInput').value;
  await fn(passVal);
});

/* ==================== STATUS & TELEMETRY ==================== */
function updateUIState(d) {
  const prevMode = isUsbMounted;
  isUsbMounted = !!d.usb_mounted;
  isSdOk = !!d.sd_ok;

  document.getElementById('topHost').textContent =
    `${d.hostname}.local • ${d.wifi_mode} (${d.ssid})`;
  document.getElementById('uptimeVal').textContent = 'Uptime: ' + fmtUptime(d.uptime_sec || 0);
  document.getElementById('lastFileBadge').textContent = 'Last file: ' + (d.last_file || 'None');

  document.getElementById('mIp').textContent = d.ip || '--';
  document.getElementById('mWifi').textContent = d.wifi_mode === 'AP'
    ? `${d.ssid} (AP)` : `${d.ssid} (${d.rssi} dBm)`;
  document.getElementById('mSd').textContent = isSdOk ? 'Mounted & OK' : 'Not Detected';
  document.getElementById('mFiles').textContent = d.file_count;
  document.getElementById('mHeap').textContent = Math.round((d.free_heap || 0) / 1024) + ' KB';
  document.getElementById('mUsbIo').textContent = !isUsbMounted
    ? 'Disconnected'
    : (d.usb_io_ago_sec >= 0 && d.usb_io_ago_sec < 10 ? 'Active (Reading/Writing)' : 'Mounted (Idle)');

  const totalMB = d.sd_total_mb || 0;
  const usedMB = d.sd_used_mb || 0;
  const freeMB = Math.max(0, totalMB - usedMB);
  const pct = totalMB > 0 ? Math.min(100, Math.round((usedMB / totalMB) * 100)) : 0;
  document.getElementById('sdLabel').textContent = isSdOk ? `MicroSD Storage (${pct}% used)` : 'MicroSD Storage';
  document.getElementById('sdNumbers').textContent = isSdOk
    ? `${usedMB} MB used / ${freeMB} MB free (${totalMB} MB total)` : 'No card';
  document.getElementById('sdBar').style.width = pct + '%';

  const badge = document.getElementById('modeBadge');
  const badgeText = document.getElementById('modeBadgeText');
  const desc = document.getElementById('modeDesc');
  const btn = document.getElementById('toggleBtn');
  const dz = document.getElementById('dropzone');
  const note = document.getElementById('autoEjectNote');
  const clearBtn = document.getElementById('clearAllBtn');

  if (isUsbMounted) {
    badge.className = 'pill pill-usb';
    badgeText.textContent = 'USB MOUNTED TO CNC';
    desc.innerHTML = '<b>USB is active!</b> The TOSHIBA CNC can read the MicroSD card now. Copy your program on the CNC, then click <b>Eject USB</b> (or upload a new file to auto-eject).';
    btn.textContent = 'EJECT USB (DISCONNECT FROM CNC)';
    btn.className = 'btn btn-orange btn-full';
    note.style.display = 'block';
  } else {
    badge.className = 'pill pill-wifi';
    badgeText.textContent = 'WIFI MODE (USB OFF)';
    desc.innerHTML = 'Currently in <b>WiFi Mode</b>. USB is disconnected from the CNC machine. Upload G-code files below, then click <b>Mount to CNC</b>.';
    btn.textContent = 'MOUNT TO CNC (CONNECT USB)';
    btn.className = 'btn btn-green btn-full';
    note.style.display = 'none';
  }

  dz.classList.toggle('disabled', !isSdOk || isUploading);
  clearBtn.disabled = !isSdOk || isUploading;
  btn.disabled = !isSdOk || isUploading;

  if (prevMode !== isUsbMounted) loadFiles();
}

async function fetchStatus() {
  if (isUploading) return;
  try {
    const r = await apiFetch('/api/status');
    const data = await r.json();
    updateUIState(data);
  } catch (e) {}
}

/* ==================== FILE LIST ==================== */
async function loadFiles() {
  if (isUsbMounted) {
    cachedFiles = [];
    document.getElementById('fileList').innerHTML =
      '<tr><td colspan="3" class="empty">MicroSD is mounted to the TOSHIBA CNC. Eject USB to browse files, or drop a file above to auto-eject and upload.</td></tr>';
    return;
  }
  try {
    const r = await apiFetch('/api/files');
    cachedFiles = await r.json();
    renderFileTable();
  } catch (e) {
    document.getElementById('fileList').innerHTML =
      '<tr><td colspan="3" class="empty">Failed to load file list.</td></tr>';
  }
}

function renderFileTable() {
  if (isUsbMounted) {
    document.getElementById('fileCountTag').textContent = '';
    return;
  }
  const q = (document.getElementById('searchBox').value || '').trim().toLowerCase();
  const list = q ? cachedFiles.filter(f => f.name.toLowerCase().includes(q)) : cachedFiles;
  const tbody = document.getElementById('fileList');

  document.getElementById('fileCountTag').textContent = cachedFiles.length
    ? (q ? `(${list.length} / ${cachedFiles.length})` : `(${cachedFiles.length} total)`)
    : '(0)';

  if (!list.length) {
    tbody.innerHTML = `<tr><td colspan="3" class="empty">${q ? 'No matching files found.' : 'No G-code files on MicroSD card.'}</td></tr>`;
    return;
  }
  const tokQ = authToken ? `&token=${encodeURIComponent(authToken)}` : '';
  tbody.innerHTML = list.map(f => `
    <tr>
      <td class="col-name" title="${escapeHtml(f.name)}"><b>${escapeHtml(f.name)}</b></td>
      <td class="col-size">${fmtBytes(f.size)}</td>
      <td class="actions">
        <div class="act-group">
          <a class="btn btn-blue btn-xs" href="/api/download?name=${encodeURIComponent(f.name)}${tokQ}">Download</a>
          <button class="btn btn-red btn-xs" onclick="confirmDeleteFile('${encodeURIComponent(f.name)}')">Delete</button>
        </div>
      </td>
    </tr>
  `).join('');
}

/* ==================== CONFIRMED ACTIONS ==================== */
function confirmToggleUsb() {
  if (isUsbMounted) {
    openModal({
      title: 'Eject USB from TOSHIBA CNC?',
      message: 'This will disconnect the virtual USB drive from the CNC machine and return SD card control to WiFi Mode.',
      warning: 'Make sure the TOSHIBA CNC has finished reading or writing programs before ejecting!',
      confirmText: 'Yes, Eject USB',
      confirmClass: 'btn-orange',
      onConfirm: async () => {
        closeModal();
        await executeUsbToggle('/api/usb/unmount', 'Ejected USB from TOSHIBA CNC');
      }
    });
  } else {
    openModal({
      title: 'Mount MicroSD to TOSHIBA CNC?',
      message: 'The ESP32 will flush all SD card buffers and present the MicroSD card as a USB flash drive to the TOSHIBA CNC.',
      confirmText: 'Yes, Mount to CNC',
      confirmClass: 'btn-green',
      onConfirm: async () => {
        closeModal();
        await executeUsbToggle('/api/usb/mount', 'Mounted MicroSD as USB to TOSHIBA CNC');
      }
    });
  }
}

async function executeUsbToggle(endpoint, logMsg) {
  const btn = document.getElementById('toggleBtn');
  btn.disabled = true;
  try {
    const r = await apiFetch(endpoint, { method: 'POST' });
    const res = await r.json();
    showToast(res.message || logMsg);
    addLog(logMsg);
    await fetchStatus();
    await loadFiles();
  } catch (e) {
    showToast(e.message || 'Operation failed!');
    btn.disabled = false;
  }
}

function confirmDeleteFile(encodedName) {
  const name = decodeURIComponent(encodedName);
  openModal({
    title: 'Delete G-Code File?',
    message: 'Are you sure you want to permanently delete this file from the MicroSD card?',
    items: [name],
    confirmText: 'Delete File',
    confirmClass: 'btn-red',
    onConfirm: async () => {
      closeModal();
      try {
        const r = await apiFetch('/api/delete?name=' + encodedName, { method: 'DELETE' });
        const res = await r.json();
        showToast(res.message || 'File deleted');
        addLog('Deleted file: ' + name);
        await refreshAll();
      } catch (e) {
        showToast(e.message || 'Delete failed!');
      }
    }
  });
}

function confirmClearAll() {
  openModal({
    title: 'Clear ALL Files on MicroSD?',
    message: 'This will permanently delete EVERY file in the MicroSD root directory. This action cannot be undone.',
    warning: 'Security check: You must re-enter your login password to clear all files.',
    requirePassword: authEnabled,
    confirmText: 'Confirm Clear All',
    confirmClass: 'btn-red',
    onConfirm: async (password) => {
      if (authEnabled && !password) {
        showToast('Please enter your password to confirm.');
        return;
      }
      try {
        const r = await apiFetch('/api/clear', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ password })
        });
        const res = await r.json();
        if (!r.ok || !res.ok) {
          showToast(res.message || 'Incorrect password!');
          return;
        }
        closeModal();
        showToast(res.message || 'All files cleared');
        addLog('Cleared all files on MicroSD');
        await refreshAll();
      } catch (e) {
        showToast(e.message || 'Clear failed!');
      }
    }
  });
}

function onFilesSelected(fileList) {
  if (!isSdOk || !fileList || !fileList.length) return;
  const files = Array.from(fileList);
  const totalBytes = files.reduce((s, f) => s + f.size, 0);
  const items = files.map(f => `${f.name} (${fmtBytes(f.size)})`);

  openModal({
    title: `Upload ${files.length} File${files.length > 1 ? 's' : ''} to MicroSD?`,
    message: `Total size: ${fmtBytes(totalBytes)}. Existing files with the same name will be overwritten.`,
    items,
    warning: isUsbMounted ? 'USB is currently mounted to the CNC. Proceeding will automatically eject USB from the CNC first.' : '',
    confirmText: 'Start Upload',
    confirmClass: 'btn-blue',
    onConfirm: async () => {
      closeModal();
      await runUpload(files);
    }
  });
  document.getElementById('fileInput').value = '';
}

async function runUpload(files) {
  isUploading = true;
  document.getElementById('toggleBtn').disabled = true;

  if (isUsbMounted) {
    showToast('Auto-ejecting USB from CNC before upload...');
    addLog('Auto-ejecting USB from CNC before upload');
    try {
      await apiFetch('/api/usb/unmount', { method: 'POST' });
      await fetchStatus();
    } catch (e) {
      showToast('Auto-eject failed!');
      isUploading = false;
      await fetchStatus();
      return;
    }
  }

  const wrap = document.getElementById('progressWrap');
  const bar = document.getElementById('progressBar');
  const pFile = document.getElementById('progressFile');
  const pPct = document.getElementById('progressPct');
  wrap.style.display = 'block';

  for (let i = 0; i < files.length; i++) {
    const file = files[i];
    pFile.textContent = `Uploading (${i + 1}/${files.length}): ${file.name}`;
    bar.style.width = '0%';
    pPct.textContent = '0%';

    await new Promise((resolve, reject) => {
      const xhr = new XMLHttpRequest();
      const t0 = performance.now();
      xhr.upload.onprogress = e => {
        if (e.lengthComputable) {
          const pct = Math.round((e.loaded / e.total) * 100);
          const sec = Math.max(0.05, (performance.now() - t0) / 1000);
          const kbps = (e.loaded / 1024) / sec;
          bar.style.width = pct + '%';
          pPct.textContent = `${pct}% (${fmtBytes(e.loaded)} / ${fmtBytes(e.total)} • ${kbps.toFixed(0)} KB/s)`;
        }
      };
      xhr.onload = () => {
        if (xhr.status === 200) {
          const sec = Math.max(0.05, (performance.now() - t0) / 1000);
          const kbps = (file.size / 1024) / sec;
          addLog(`Uploaded: ${file.name} (${fmtBytes(file.size)} in ${sec.toFixed(1)}s — ${kbps.toFixed(0)} KB/s)`);
          resolve();
        } else if (xhr.status === 401) {
          handleUnauthorized();
          reject(new Error('Session expired'));
        } else {
          reject(new Error(xhr.responseText || 'Upload failed'));
        }
      };
      xhr.onerror = () => reject(new Error('Network error during upload'));
      const fastUrl = `http://${window.location.hostname}:81/upload?name=${encodeURIComponent(file.name)}&size=${file.size}&token=${encodeURIComponent(authToken)}`;
      xhr.open('POST', fastUrl, true);
      xhr.setRequestHeader('Content-Type', 'text/plain');
      xhr.send(file);
    }).catch(err => showToast('Error: ' + err.message));
  }

  isUploading = false;
  showToast('Upload complete! Click MOUNT TO CNC to transfer.');
  setTimeout(() => { wrap.style.display = 'none'; }, 1800);
  await refreshAll();
}

const dz = document.getElementById('dropzone');
dz.addEventListener('dragover', e => { e.preventDefault(); dz.classList.add('dragover'); });
dz.addEventListener('dragleave', () => dz.classList.remove('dragover'));
dz.addEventListener('drop', e => {
  e.preventDefault(); dz.classList.remove('dragover');
  onFilesSelected(e.dataTransfer.files);
});

async function refreshAll() {
  await fetchStatus();
  await loadFiles();
}

checkAuthOnLoad();
</script>
</body>
</html>
)rawliteral";
