// Shared by help.html and dashboard.html: polling voice_bridge.py, state names, small helpers.

const STATES = {
  INERT:   { label: "Waiting for the button", short: "Inert",     color: "gray" },
  LISTEN:  { label: "Listening for “Go Car”", short: "Listening", color: "yellow" },
  IDLE:    { label: "Stopped — your command", short: "Stopped",  color: "green" },
  FORWARD: { label: "Driving forward",        short: "Forward",   color: "green" },
  TURNING: { label: "Turning 90°",       short: "Turning",   color: "green" },
  WON:     { label: "Finished — you won!", short: "Won",     color: "blue" },
};

function stateInfo(snap) {
  if (snap.mode === "offline") return { label: "Offline (no car)", short: "Offline", color: "gray" };
  if (!snap.link.up) return { label: "Car not connected", short: "No car", color: "red" };
  return STATES[snap.state] || { label: snap.state, short: snap.state, color: "gray" };
}

// What a recognised word turned into (status colour + icon + label, never colour alone)
const RESULTS = {
  sent:     { label: "Sent to car",      icon: "✓", color: "var(--green)" },
  page:     { label: "Opened a page",    icon: "↗", color: "var(--blue)" },
  low:      { label: "Low confidence",   icon: "▼", color: "var(--yellow)" },
  rejected: { label: "Failed the check", icon: "✕", color: "var(--red)" },
  ignored:  { label: "Inside a sentence", icon: "–", color: "var(--gray)" },
  egg:      { label: "Easter egg",       icon: "★", color: "#9887ef" },
  auto:     { label: "Autopilot on",     icon: "◎", color: "#36e0ff" },
};

const CMD_NAMES = {
  go_car: "Go Car", forward: "Forward", left: "Left", right: "Right", stop: "Stop",
  unknown: "Wrong phrase", tutorial: "Tutorial", dashboard: "Dashboard", domain_expansion: "Domain Expansion",
  camera: "Camera", autopilot: "Autopilot",
};

function esc(s) {
  return String(s).replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
}

function fmtTime(s) {
  if (s == null) return "0:00.0";
  const m = Math.floor(s / 60);
  const r = s - m * 60;
  return `${m}:${r < 10 ? "0" : ""}${r.toFixed(1)}`;
}

function setPill(el, color, text) {
  el.innerHTML = `<span class="dot bg-${color} on c-${color}"></span>${esc(text)}`;
}

function renderPills(snap) {
  const st = stateInfo(snap);
  setPill(document.getElementById("statePill"), st.color, "Car: " + st.short);
  const lp = document.getElementById("linkPill");
  if (snap.mode === "offline") setPill(lp, "gray", "Wi-Fi: offline mode");
  else if (snap.link.up) setPill(lp, "green", `Wi-Fi: ${snap.link.addr}` + (snap.link.rtt != null ? ` · ${Math.round(snap.link.rtt)} ms` : ""));
  else setPill(lp, "red", "Wi-Fi: searching for the car…");
}

// Poll /api/state. `page` is "help" or "dashboard"; a newer pop-up of the same page closes this one.
function startPolling(page, everyMs, render) {
  const myWindow = Number(new URLSearchParams(location.search).get("w") || 0);
  const banner = document.getElementById("banner");
  async function tick() {
    try {
      const res = await fetch("/api/state", { cache: "no-store" });
      const snap = await res.json();
      if (myWindow && snap.windows[page] > myWindow) {
        window.close();   // allowed: this window was opened as a one-page app window
        banner.textContent = "A newer window of this page was opened — you can close this one.";
        banner.classList.add("show");
        return;
      }
      banner.classList.remove("show");
      render(snap);
    } catch (e) {
      banner.textContent = "Lost contact with voice_bridge.py — is it still running?";
      banner.classList.add("show");
    }
    setTimeout(tick, everyMs);
  }
  tick();
}
