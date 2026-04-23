#pragma once

static const char INDEX_HTML[] PROGMEM = R"HTML(
<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
  <title>DVD ESP Remote</title>
  <style>
    :root {
      --bg0: #111111;
      --bg1: #1c1c1c;
      --card: #2d2d2d;
      --card-hi: #3d3d3d;
      --ink: #f5f1e8;
      --muted: #c9bfad;
      --accent: #f6aa1c;
      --accent-2: #5bc0eb;
      --good: #60d394;
      --warn: #ff595e;
      --shadow: rgba(0, 0, 0, 0.35);
    }

    * { box-sizing: border-box; }
    body {
      margin: 0;
      min-height: 100vh;
      color: var(--ink);
      font-family: "Trebuchet MS", "Verdana", sans-serif;
      background:
        radial-gradient(circle at 20% 0%, rgba(246, 170, 28, 0.18), transparent 25%),
        radial-gradient(circle at 80% 10%, rgba(91, 192, 235, 0.16), transparent 22%),
        linear-gradient(180deg, #1f1f1f 0%, #0e0e0e 100%);
      display: flex;
      justify-content: center;
    }

    .shell {
      width: min(100%, 560px);
      padding: 18px 16px 24px;
    }

    .remote {
      position: relative;
      border-radius: 34px;
      padding: 22px 18px 24px;
      background:
        linear-gradient(180deg, #3a3a3a 0%, #1f1f1f 48%, #2c2c2c 100%);
      box-shadow:
        0 20px 50px var(--shadow),
        inset 0 2px 0 rgba(255,255,255,0.12),
        inset 0 -2px 0 rgba(0,0,0,0.3);
      border: 1px solid rgba(255,255,255,0.08);
      overflow: hidden;
    }

    .remote::before {
      content: "";
      position: absolute;
      inset: 0;
      background:
        linear-gradient(135deg, rgba(255,255,255,0.07), transparent 18%, transparent 80%, rgba(255,255,255,0.03)),
        repeating-linear-gradient(180deg, rgba(255,255,255,0.02), rgba(255,255,255,0.02) 2px, transparent 2px, transparent 6px);
      pointer-events: none;
    }

    .brand {
      display: flex;
      align-items: center;
      justify-content: space-between;
      gap: 12px;
      margin-bottom: 18px;
      position: relative;
      z-index: 1;
    }

    .brand h1 {
      font-size: 1.15rem;
      margin: 0;
      letter-spacing: 0.12em;
      text-transform: uppercase;
    }

    .dot {
      width: 14px;
      height: 14px;
      border-radius: 999px;
      background: var(--warn);
      box-shadow: 0 0 14px rgba(255, 89, 94, 0.7);
    }

    .screen {
      position: relative;
      z-index: 1;
      border-radius: 18px;
      padding: 16px 14px;
      margin-bottom: 18px;
      background:
        linear-gradient(180deg, rgba(44, 53, 60, 0.92), rgba(15, 21, 24, 0.96));
      border: 1px solid rgba(255,255,255,0.08);
      min-height: 132px;
      box-shadow: inset 0 0 18px rgba(0,0,0,0.38);
    }

    .mode-name {
      font-size: 1.3rem;
      margin: 0 0 6px;
      color: var(--accent);
      text-transform: uppercase;
      letter-spacing: 0.08em;
    }

    .mode-sub {
      margin: 0;
      color: var(--muted);
      font-size: 0.95rem;
      line-height: 1.4;
    }

    .pad {
      display: grid;
      grid-template-columns: repeat(2, minmax(0, 1fr));
      gap: 14px;
      position: relative;
      z-index: 1;
    }

    button {
      appearance: none;
      border: 0;
      cursor: pointer;
      font: inherit;
      color: inherit;
    }

    .mode-btn,
    .util-btn {
      border-radius: 22px;
      padding: 18px 16px;
      min-height: 98px;
      text-align: left;
      background:
        linear-gradient(180deg, rgba(255,255,255,0.08), rgba(0,0,0,0.10)),
        linear-gradient(180deg, #414141, #242424);
      box-shadow:
        0 8px 18px rgba(0,0,0,0.25),
        inset 0 1px 0 rgba(255,255,255,0.10),
        inset 0 -1px 0 rgba(0,0,0,0.35);
      transition: transform 120ms ease, box-shadow 120ms ease, background 120ms ease;
    }

    .mode-btn:active,
    .util-btn:active {
      transform: translateY(2px);
      box-shadow:
        0 4px 10px rgba(0,0,0,0.25),
        inset 0 1px 0 rgba(255,255,255,0.08),
        inset 0 -1px 0 rgba(0,0,0,0.45);
    }

    .mode-btn.active {
      background:
        linear-gradient(180deg, rgba(246,170,28,0.25), rgba(0,0,0,0.05)),
        linear-gradient(180deg, #54452b, #2a2215);
      outline: 1px solid rgba(246,170,28,0.35);
    }

    .mode-btn strong,
    .util-btn strong {
      display: block;
      font-size: 1rem;
      margin-bottom: 7px;
      text-transform: uppercase;
      letter-spacing: 0.08em;
    }

    .mode-btn span,
    .util-btn span {
      display: block;
      color: var(--muted);
      font-size: 0.88rem;
      line-height: 1.35;
    }

    .tools {
      display: grid;
      grid-template-columns: repeat(2, minmax(0, 1fr));
      gap: 12px;
      margin: 16px 0 0;
      position: relative;
      z-index: 1;
    }

    .util-btn {
      min-height: 76px;
      padding: 16px 14px;
    }

    .settings {
      position: relative;
      z-index: 1;
      margin-top: 18px;
      border-radius: 18px;
      padding: 14px;
      background: rgba(255,255,255,0.04);
      border: 1px solid rgba(255,255,255,0.08);
    }

    .settings h2 {
      margin: 0 0 12px;
      font-size: 0.95rem;
      letter-spacing: 0.08em;
      text-transform: uppercase;
      color: var(--accent-2);
    }

    label {
      display: block;
      font-size: 0.82rem;
      color: var(--muted);
      margin-bottom: 6px;
      letter-spacing: 0.05em;
      text-transform: uppercase;
    }

    input {
      width: 100%;
      border: 1px solid rgba(255,255,255,0.12);
      background: rgba(0,0,0,0.28);
      color: var(--ink);
      border-radius: 12px;
      padding: 12px 14px;
      margin-bottom: 12px;
      font: inherit;
    }

    .save-btn {
      width: 100%;
      padding: 14px;
      border-radius: 14px;
      background: linear-gradient(180deg, #5bc0eb, #2f7f9d);
      color: #091319;
      font-weight: 700;
      letter-spacing: 0.06em;
      text-transform: uppercase;
    }

    .statusbar {
      margin-top: 16px;
      padding: 14px;
      background: rgba(14, 16, 20, 0.94);
      border: 1px solid rgba(255,255,255,0.09);
      border-radius: 18px;
      display: grid;
      grid-template-columns: repeat(2, minmax(0, 1fr));
      gap: 6px 16px;
      font-size: 0.82rem;
    }

    .statusbar b {
      color: var(--accent);
      font-weight: 700;
    }

    .statusbar span {
      overflow-wrap: anywhere;
    }

    .banner {
      margin-top: 14px;
      padding: 11px 12px;
      border-radius: 14px;
      font-size: 0.88rem;
      line-height: 1.35;
      background: rgba(246,170,28,0.08);
      border: 1px solid rgba(246,170,28,0.20);
      color: var(--muted);
    }

    @media (max-width: 420px) {
      .pad,
      .tools,
      .statusbar {
        grid-template-columns: 1fr;
      }

      .mode-btn,
      .util-btn {
        min-height: 88px;
      }
    }
  </style>
</head>
<body>
  <main class="shell">
    <section class="remote">
      <div class="brand">
        <h1>DVD ESP Remote</h1>
        <div class="dot" id="netdot"></div>
      </div>

      <div class="screen">
        <p class="mode-name" id="modeName">Loading</p>
        <p class="mode-sub" id="modeSub">Connecting to the display...</p>
        <div class="banner" id="banner">Use this page like a handheld remote: tap a mode, save Wi-Fi if needed, then refresh the data feed.</div>
      </div>

      <div class="pad">
        <button class="mode-btn" data-mode="weather">
          <strong>Weather</strong>
          <span>Full-screen weather dashboard for the configured location.</span>
        </button>
        <button class="mode-btn" data-mode="markets">
          <strong>Markets</strong>
          <span>BTC / BCH / DGB up top, S&amp;P 500 panel below.</span>
        </button>
        <button class="mode-btn" data-mode="news">
          <strong>News</strong>
          <span>Ten scrolling world-headline lanes.</span>
        </button>
        <button class="mode-btn" data-mode="showcase">
          <strong>Showcase</strong>
          <span>Specs, wiring, and the project story.</span>
        </button>
      </div>

      <div class="tools">
        <button class="util-btn" id="refreshBtn">
          <strong>Refresh Data</strong>
          <span>Force immediate weather, market, and headline updates.</span>
        </button>
        <button class="util-btn" id="restartBtn">
          <strong>Restart ESP32</strong>
          <span>Soft reboot the display controller.</span>
        </button>
      </div>

      <div class="settings">
        <h2>Wi-Fi Setup</h2>
        <label for="ssid">SSID</label>
        <input id="ssid" autocomplete="wifi-ssid" placeholder="Your Wi-Fi name">
        <label for="password">Password</label>
        <input id="password" type="password" autocomplete="current-password" placeholder="Your Wi-Fi password">
        <button class="save-btn" id="saveWifiBtn">Save Wi-Fi</button>
      </div>
    </section>
    <div class="statusbar">
      <div><b>Mode:</b> <span id="statMode">-</span></div>
      <div><b>LAN:</b> <span id="statLan">-</span></div>
      <div><b>Wi-Fi:</b> <span id="statWifi">-</span></div>
      <div><b>RSSI:</b> <span id="statRssi">-</span></div>
      <div><b>Heap:</b> <span id="statHeap">-</span></div>
      <div><b>Uptime:</b> <span id="statUptime">-</span></div>
      <div><b>Weather:</b> <span id="statWeather">-</span></div>
      <div><b>Markets:</b> <span id="statMarkets">-</span></div>
      <div><b>News:</b> <span id="statNews">-</span></div>
      <div><b>Frames:</b> <span id="statFrames">-</span></div>
    </div>
  </main>

  <script>
    const buttons = [...document.querySelectorAll('.mode-btn')];
    const byId = (id) => document.getElementById(id);

    async function post(path, data = {}) {
      const res = await fetch(path, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(data)
      });
      return res.json();
    }

    function setModeButtons(mode) {
      buttons.forEach((btn) => btn.classList.toggle('active', btn.dataset.mode === mode));
    }

    function setBanner(text, good = true) {
      const banner = byId('banner');
      banner.textContent = text;
      banner.style.borderColor = good ? 'rgba(96,211,148,0.25)' : 'rgba(255,89,94,0.28)';
      banner.style.background = good ? 'rgba(96,211,148,0.08)' : 'rgba(255,89,94,0.08)';
    }

    async function refreshState() {
      try {
        const res = await fetch('/api/state');
        const state = await res.json();
        byId('modeName').textContent = (state.mode || 'unknown').toUpperCase();
        byId('modeSub').textContent = state.message || 'Display ready.';
        byId('statMode').textContent = state.mode || '-';
        byId('statLan').textContent = state.mdns && state.mdns !== '-'
          ? `${state.mdns} / ${state.ip || '-'}`
          : (state.lan_url || state.ip || '-');
        byId('statWifi').textContent = state.wifi || '-';
        byId('statRssi').textContent = state.rssi || '-';
        byId('statHeap').textContent = state.heap || '-';
        byId('statUptime').textContent = state.uptime || '-';
        byId('statWeather').textContent = state.weather_age || '-';
        byId('statMarkets').textContent = state.markets_age || '-';
        byId('statNews').textContent = state.news_age || '-';
        byId('statFrames').textContent = state.frames || '-';
        setModeButtons(state.mode);
        byId('netdot').style.background = state.online ? 'var(--good)' : 'var(--warn)';
        byId('netdot').style.boxShadow = state.online
          ? '0 0 14px rgba(96,211,148,0.7)'
          : '0 0 14px rgba(255,89,94,0.7)';

        if (state.last_error && !state.weather_ok && !state.markets_ok && !state.news_ok) {
          setBanner(state.last_error, false);
        } else if (state.notice) {
          setBanner(state.notice, state.online);
        } else if (state.lan_url) {
          setBanner(`Open ${state.lan_url} on your LAN.`, state.online);
        }
      } catch (err) {
        setBanner('Unable to reach the ESP32 right now.', false);
      }
    }

    buttons.forEach((btn) => {
      btn.addEventListener('click', async () => {
        setBanner('Switching mode...', true);
        await post('/api/mode', { mode: btn.dataset.mode });
        await refreshState();
      });
    });

    byId('refreshBtn').addEventListener('click', async () => {
      setBanner('Refreshing live data...', true);
      await post('/api/refresh');
      await refreshState();
    });

    byId('restartBtn').addEventListener('click', async () => {
      setBanner('Restarting the ESP32...', false);
      await post('/api/restart');
      setTimeout(refreshState, 5000);
    });

    byId('saveWifiBtn').addEventListener('click', async () => {
      const ssid = byId('ssid').value.trim();
      const password = byId('password').value;
      setBanner('Saving Wi-Fi and reconnecting...', true);
      await post('/api/wifi', { ssid, password });
      byId('password').value = '';
      setTimeout(refreshState, 4000);
    });

    refreshState();
    setInterval(refreshState, 3500);
  </script>
</body>
</html>
)HTML";
