"use strict";

const $ = (id) => document.getElementById(id);

const COLORS = {
  accent: "#38bdf8",
  amber: "#f59e0b",
  green: "#34d399",
  purple: "#a78bfa",
  red: "#f87171",
  muted: "#94a3b8",
  grid: "rgba(148, 163, 184, 0.14)",
  axis: "rgba(148, 163, 184, 0.35)",
};

const state = {
  samples: [],
  lastIndex: 0,
  events: [],
  lastEventIndex: 0,
  commands: [],
  status: null,
  radioCfg: null,
  radioLimits: null,
  radioDefaults: null,
  busy: false,
  serverOnline: true,
  renderQueued: false,
};

const tileCache = new Map();
const tileFailed = new Set();

function fmt(value, digits = 1) {
  return typeof value === "number" && Number.isFinite(value)
    ? value.toFixed(digits)
    : "—";
}

function fmtInt(value) {
  return typeof value === "number" && Number.isFinite(value)
    ? Math.round(value).toLocaleString()
    : "—";
}

function timeOfDay(iso) {
  if (!iso) return "—";
  const date = new Date(iso);
  if (Number.isNaN(date.getTime())) return String(iso);
  return date.toLocaleTimeString([], { hour12: false });
}

function niceStep(span, target = 5) {
  if (!(span > 0) || !Number.isFinite(span)) return 1;
  const raw = span / Math.max(1, target);
  const magnitude = Math.pow(10, Math.floor(Math.log10(raw)));
  const normalized = raw / magnitude;
  let step;
  if (normalized <= 1) step = 1;
  else if (normalized <= 2) step = 2;
  else if (normalized <= 2.5) step = 2.5;
  else if (normalized <= 5) step = 5;
  else step = 10;
  return step * magnitude;
}

function tickDecimals(step) {
  if (!(step > 0)) return 0;
  if (step >= 1) return 0;
  return Math.min(5, Math.ceil(-Math.log10(step)));
}

function setupCanvas(canvas) {
  const dpr = window.devicePixelRatio || 1;
  const rect = canvas.getBoundingClientRect();
  const width = Math.max(1, Math.floor(rect.width));
  const height = Math.max(1, Math.floor(rect.height));
  const pixelWidth = Math.floor(width * dpr);
  const pixelHeight = Math.floor(height * dpr);
  if (canvas.width !== pixelWidth || canvas.height !== pixelHeight) {
    canvas.width = pixelWidth;
    canvas.height = pixelHeight;
  }
  const ctx = canvas.getContext("2d");
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  return { ctx, width, height };
}

function drawNoData(ctx, width, height, text) {
  ctx.fillStyle = COLORS.muted;
  ctx.font = "12px ui-monospace, monospace";
  ctx.textAlign = "center";
  ctx.textBaseline = "middle";
  ctx.fillText(text, width / 2, height / 2);
  ctx.textAlign = "left";
  ctx.textBaseline = "alphabetic";
}

function drawLineChart(canvas, series, options = {}) {
  const { ctx, width, height } = setupCanvas(canvas);
  ctx.clearRect(0, 0, width, height);

  const finite = [];
  for (const item of series) {
    for (const point of item.points) {
      if (point && Number.isFinite(point[0]) && Number.isFinite(point[1])) {
        finite.push(point);
      }
    }
  }
  if (!finite.length) {
    drawNoData(ctx, width, height, "Waiting for telemetry…");
    return;
  }

  let xmin = Infinity;
  let xmax = -Infinity;
  let ymin = Infinity;
  let ymax = -Infinity;
  for (const [x, y] of finite) {
    if (x < xmin) xmin = x;
    if (x > xmax) xmax = x;
    if (y < ymin) ymin = y;
    if (y > ymax) ymax = y;
  }
  if (xmin === xmax) {
    xmin -= 1;
    xmax += 1;
  }
  if (ymin === ymax) {
    ymin -= 0.5;
    ymax += 0.5;
  } else {
    const pad = (ymax - ymin) * 0.07;
    ymin -= pad;
    ymax += pad;
  }

  const left = 58;
  const right = 12;
  const top = 12;
  const bottom = 28;
  const plotW = Math.max(10, width - left - right);
  const plotH = Math.max(10, height - top - bottom);
  const mapX = (x) => left + ((x - xmin) / (xmax - xmin)) * plotW;
  const mapY = (y) => top + (1 - (y - ymin) / (ymax - ymin)) * plotH;

  const xStep = niceStep(xmax - xmin, Math.max(2, Math.floor(plotW / 80)));
  const yStep = niceStep(ymax - ymin, Math.max(2, Math.floor(plotH / 45)));
  const xDec = tickDecimals(xStep);
  const yDec = tickDecimals(yStep);

  ctx.font = "10px ui-monospace, monospace";
  ctx.lineWidth = 1;

  ctx.strokeStyle = COLORS.grid;
  ctx.fillStyle = COLORS.muted;
  const startX = Math.ceil((xmin - 1e-9) / xStep) * xStep;
  for (let x = startX; x <= xmax + xStep * 1e-6; x += xStep) {
    const px = mapX(x);
    if (px < left - 1 || px > left + plotW + 1) continue;
    ctx.beginPath();
    ctx.moveTo(px, top);
    ctx.lineTo(px, top + plotH);
    ctx.stroke();
    ctx.textAlign = "center";
    ctx.fillText(x.toFixed(xDec), px, height - 9);
  }
  const startY = Math.ceil((ymin - 1e-9) / yStep) * yStep;
  for (let y = startY; y <= ymax + yStep * 1e-6; y += yStep) {
    const py = mapY(y);
    if (py < top - 1 || py > top + plotH + 1) continue;
    ctx.beginPath();
    ctx.moveTo(left, py);
    ctx.lineTo(left + plotW, py);
    ctx.stroke();
    ctx.textAlign = "right";
    ctx.fillText(y.toFixed(yDec), left - 6, py + 3);
  }
  ctx.textAlign = "left";

  ctx.strokeStyle = COLORS.axis;
  ctx.beginPath();
  ctx.moveTo(left, top);
  ctx.lineTo(left, top + plotH);
  ctx.lineTo(left + plotW, top + plotH);
  ctx.stroke();

  for (const item of series) {
    ctx.strokeStyle = item.color || COLORS.accent;
    ctx.fillStyle = item.color || COLORS.accent;
    ctx.lineWidth = item.lineWidth || 2;
    ctx.lineJoin = "round";
    ctx.lineCap = "round";
    let penDown = false;
    ctx.beginPath();
    for (const point of item.points) {
      if (!point || !Number.isFinite(point[0]) || !Number.isFinite(point[1])) {
        penDown = false;
        continue;
      }
      const px = mapX(point[0]);
      const py = mapY(point[1]);
      if (!penDown) {
        ctx.moveTo(px, py);
        penDown = true;
      } else {
        ctx.lineTo(px, py);
      }
    }
    ctx.stroke();
    if (options.dot && item.points.length <= 1500) {
      for (const point of item.points) {
        if (!point || !Number.isFinite(point[0]) || !Number.isFinite(point[1])) continue;
        ctx.beginPath();
        ctx.arc(mapX(point[0]), mapY(point[1]), 1.8, 0, Math.PI * 2);
        ctx.fill();
      }
    }
  }

  if (series.length > 1) {
    ctx.font = "10px ui-monospace, monospace";
    let lx = left + 8;
    for (const item of series) {
      ctx.fillStyle = item.color || COLORS.accent;
      ctx.fillRect(lx, top + 4, 10, 3);
      ctx.fillStyle = COLORS.muted;
      ctx.fillText(item.name || "", lx + 14, top + 9);
      lx += 24 + ctx.measureText(item.name || "").width + 8;
    }
  }
}

function renderCharts() {
  const recent = state.samples.slice(-3600);
  const timeOf = (sample) => sample.t_ms / 1000;

  const altitudePoints = recent.map((s) =>
    s.valid && s.valid.gnss ? [timeOf(s), s.gps_alt_m] : [timeOf(s), null],
  );
  drawLineChart($("chartAltitude"), [
    { name: "GNSS altitude", color: COLORS.accent, points: altitudePoints },
  ]);

  const tempAltitudePoints = recent.map((s) => {
    if (!(s.valid && s.valid.bmp581 && s.valid.gnss)) return null;
    return [s.temp_c, s.gps_alt_m];
  });
  drawLineChart(
    $("chartTempAltitude"),
    [{ name: "T vs altitude", color: COLORS.amber, points: tempAltitudePoints }],
    { dot: true },
  );

  const pressurePoints = recent.map((s) =>
    s.valid && s.valid.bmp581 ? [timeOf(s), s.pressure_hpa] : [timeOf(s), null],
  );
  drawLineChart($("chartPressure"), [
    { name: "Pressure", color: COLORS.green, points: pressurePoints },
  ]);

  const accelSeries = [
    ["x", "acc_x", COLORS.accent],
    ["y", "acc_y", COLORS.amber],
    ["z", "acc_z", COLORS.green],
  ].map(([name, key, color]) => ({
    name,
    color,
    points: recent.map((s) =>
      s.valid && s.valid.lsm6dsv ? [timeOf(s), s[key]] : [timeOf(s), null],
    ),
  }));
  drawLineChart($("chartAccel"), accelSeries);
}

// ---------------------------------------------------------------- GNSS map

const R_EARTH = 6378137;

function lonToWorldX(lon, zoom) {
  return ((lon + 180) / 360) * 256 * Math.pow(2, zoom);
}

function latToWorldY(lat, zoom) {
  const clamped = Math.max(-85.0511, Math.min(85.0511, lat));
  const sin = Math.sin((clamped * Math.PI) / 180);
  return (
    (0.5 - Math.log((1 + sin) / (1 - sin)) / (4 * Math.PI)) *
    256 *
    Math.pow(2, zoom)
  );
}

function worldXToLon(x, zoom) {
  return (x / (256 * Math.pow(2, zoom))) * 360 - 180;
}

function worldYToLat(y, zoom) {
  const n = Math.PI * (1 - (2 * y) / (256 * Math.pow(2, zoom)));
  return (Math.atan(Math.sinh(n)) * 180) / Math.PI;
}

function niceDistance(meters) {
  if (!(meters > 0)) return 1;
  const magnitude = Math.pow(10, Math.floor(Math.log10(meters)));
  for (const factor of [5, 2, 1]) {
    if (factor * magnitude <= meters) return factor * magnitude;
  }
  return magnitude;
}

function drawMarker(ctx, x, y, color, label) {
  ctx.beginPath();
  ctx.arc(x, y, 5.5, 0, Math.PI * 2);
  ctx.fillStyle = color;
  ctx.fill();
  ctx.lineWidth = 1.5;
  ctx.strokeStyle = "#04101f";
  ctx.stroke();
  if (label) {
    ctx.font = "10px ui-monospace, monospace";
    ctx.fillStyle = "#e2e8f0";
    ctx.textAlign = "left";
    ctx.fillText(label, x + 8, y + 3);
  }
}

function drawMap() {
  const canvas = $("mapCanvas");
  const { ctx, width, height } = setupCanvas(canvas);
  ctx.clearRect(0, 0, width, height);
  ctx.fillStyle = "#091321";
  ctx.fillRect(0, 0, width, height);

  const points = state.samples.filter(
    (s) =>
      s.valid &&
      s.valid.gnss &&
      Number.isFinite(s.lat_deg) &&
      Number.isFinite(s.lon_deg) &&
      (s.lat_deg !== 0 || s.lon_deg !== 0),
  );
  if (!points.length) {
    $("mapFix").textContent = "no fix";
    drawNoData(ctx, width, height, "Waiting for GNSS fix…");
    return;
  }

  const recent = points.slice(-5000);
  const last = recent[recent.length - 1];
  $("mapFix").textContent =
    `${last.lat_deg.toFixed(6)}, ${last.lon_deg.toFixed(6)} · ` +
    `${fmt(last.gps_alt_m, 1)} m · ${last.sats} sats`;

  let minLat = Infinity;
  let maxLat = -Infinity;
  let minLon = Infinity;
  let maxLon = -Infinity;
  for (const p of recent) {
    if (p.lat_deg < minLat) minLat = p.lat_deg;
    if (p.lat_deg > maxLat) maxLat = p.lat_deg;
    if (p.lon_deg < minLon) minLon = p.lon_deg;
    if (p.lon_deg > maxLon) maxLon = p.lon_deg;
  }
  let latSpan = maxLat - minLat;
  let lonSpan = maxLon - minLon;
  if (latSpan < 0.0005) {
    const c = (minLat + maxLat) / 2;
    latSpan = 0.0005;
    minLat = c - latSpan / 2;
    maxLat = c + latSpan / 2;
  } else {
    const pad = latSpan * 0.2;
    minLat -= pad;
    maxLat += pad;
  }
  if (lonSpan < 0.0005) {
    const c = (minLon + maxLon) / 2;
    lonSpan = 0.0005;
    minLon = c - lonSpan / 2;
    maxLon = c + lonSpan / 2;
  } else {
    const pad = lonSpan * 0.2;
    minLon -= pad;
    maxLon += pad;
  }

  const spanX0 = Math.abs(lonToWorldX(maxLon, 0) - lonToWorldX(minLon, 0));
  const spanY0 = Math.abs(latToWorldY(minLat, 0) - latToWorldY(maxLat, 0));
  let zoom = Math.floor(
    Math.log2(Math.min((width * 0.8) / spanX0, (height * 0.8) / spanY0)),
  );
  zoom = Math.max(0, Math.min(19, zoom));
  const worldSize = 256 * Math.pow(2, zoom);
  const centerX = (lonToWorldX(minLon, zoom) + lonToWorldX(maxLon, zoom)) / 2;
  const centerY = (latToWorldY(minLat, zoom) + latToWorldY(maxLat, zoom)) / 2;
  let left = centerX - width / 2;
  let top = centerY - height / 2;
  if (worldSize > width) {
    left = Math.max(0, Math.min(worldSize - width, left));
  } else {
    left = (worldSize - width) / 2;
  }
  if (worldSize > height) {
    top = Math.max(0, Math.min(worldSize - height, top));
  } else {
    top = (worldSize - height) / 2;
  }
  const toScreen = (lat, lon) => [
    lonToWorldX(lon, zoom) - left,
    latToWorldY(lat, zoom) - top,
  ];

  const useTiles = $("osmToggle").checked;
  if (useTiles) {
    const minTileX = Math.floor(left / 256);
    const maxTileX = Math.floor((left + width) / 256);
    const minTileY = Math.floor(top / 256);
    const maxTileY = Math.floor((top + height) / 256);
    const maxIndex = Math.pow(2, zoom) - 1;
    for (let ty = minTileY; ty <= maxTileY; ty++) {
      if (ty < 0 || ty > maxIndex) continue;
      for (let tx = minTileX; tx <= maxTileX; tx++) {
        if (tx < 0 || tx > maxIndex) continue;
        const key = `${zoom}/${tx}/${ty}`;
        if (tileFailed.has(key)) continue;
        let tile = tileCache.get(key);
        if (!tile) {
          const img = new Image();
          tile = { img, loaded: false };
          img.onload = () => {
            tile.loaded = true;
            scheduleRender();
          };
          img.onerror = () => {
            tileFailed.add(key);
            tileCache.delete(key);
            scheduleRender();
          };
          img.src = `https://tile.openstreetmap.org/${zoom}/${tx}/${ty}.png`;
          tileCache.set(key, tile);
        }
        if (tile.loaded) {
          ctx.drawImage(tile.img, tx * 256 - left, ty * 256 - top, 256, 256);
        }
      }
    }
    ctx.fillStyle = "rgba(7, 13, 24, 0.18)";
    ctx.fillRect(0, 0, width, height);
  } else {
    const step = niceStep(Math.max(latSpan, lonSpan), 5);
    const decimals = tickDecimals(step);
    ctx.strokeStyle = COLORS.grid;
    ctx.fillStyle = COLORS.muted;
    ctx.lineWidth = 1;
    ctx.font = "10px ui-monospace, monospace";
    const latStart = Math.ceil(minLat / step) * step;
    for (let lat = latStart; lat <= maxLat; lat += step) {
      const y = latToWorldY(lat, zoom) - top;
      if (y < 0 || y > height) continue;
      ctx.beginPath();
      ctx.moveTo(0, y);
      ctx.lineTo(width, y);
      ctx.stroke();
      ctx.textAlign = "left";
      ctx.fillText(`${lat.toFixed(decimals)}°`, 6, y - 4);
    }
    const lonStart = Math.ceil(minLon / step) * step;
    for (let lon = lonStart; lon <= maxLon; lon += step) {
      const x = lonToWorldX(lon, zoom) - left;
      if (x < 0 || x > width) continue;
      ctx.beginPath();
      ctx.moveTo(x, 0);
      ctx.lineTo(x, height);
      ctx.stroke();
      ctx.textAlign = "center";
      ctx.fillText(`${lon.toFixed(decimals)}°`, x, height - 6);
    }
    ctx.textAlign = "left";
  }

  const stride = Math.max(1, Math.ceil(recent.length / 2500));
  ctx.strokeStyle = "rgba(56, 189, 248, 0.9)";
  ctx.lineWidth = 2.5;
  ctx.lineJoin = "round";
  ctx.lineCap = "round";
  ctx.beginPath();
  let started = false;
  for (let i = 0; i < recent.length; i += stride) {
    const p = recent[i];
    const [sx, sy] = toScreen(p.lat_deg, p.lon_deg);
    if (!started) {
      ctx.moveTo(sx, sy);
      started = true;
    } else {
      ctx.lineTo(sx, sy);
    }
  }
  const [lx, ly] = toScreen(last.lat_deg, last.lon_deg);
  if (started) {
    ctx.lineTo(lx, ly);
    ctx.stroke();
  }

  const [sx0, sy0] = toScreen(recent[0].lat_deg, recent[0].lon_deg);
  drawMarker(ctx, sx0, sy0, COLORS.green, "Start");
  drawMarker(ctx, lx, ly, COLORS.amber, "Now");

  const centerLat = worldYToLat(top + height / 2, zoom);
  const metersPerPixel =
    (2 * Math.PI * R_EARTH * Math.cos((centerLat * Math.PI) / 180)) /
    (256 * Math.pow(2, zoom));
  const barMeters = niceDistance(metersPerPixel * 110);
  const barPx = barMeters / metersPerPixel;
  const barX = 14;
  const barY = height - 16;
  ctx.strokeStyle = "#e2e8f0";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(barX, barY);
  ctx.lineTo(barX + barPx, barY);
  ctx.moveTo(barX, barY - 4);
  ctx.lineTo(barX, barY + 4);
  ctx.moveTo(barX + barPx, barY - 4);
  ctx.lineTo(barX + barPx, barY + 4);
  ctx.stroke();
  ctx.fillStyle = "#e2e8f0";
  ctx.font = "10px ui-monospace, monospace";
  ctx.textAlign = "left";
  ctx.fillText(
    barMeters >= 1000 ? `${barMeters / 1000} km` : `${barMeters} m`,
    barX + barPx + 6,
    barY + 3,
  );

  ctx.fillStyle = "#e2e8f0";
  ctx.fillText("N", width - 20, 18);
  ctx.strokeStyle = "#e2e8f0";
  ctx.beginPath();
  ctx.moveTo(width - 16, 24);
  ctx.lineTo(width - 16, 36);
  ctx.moveTo(width - 20, 28);
  ctx.lineTo(width - 16, 24);
  ctx.lineTo(width - 12, 28);
  ctx.stroke();
}

function scheduleRender() {
  if (state.renderQueued) return;
  state.renderQueued = true;
  window.requestAnimationFrame(() => {
    state.renderQueued = false;
    renderCharts();
    drawMap();
  });
}

// ---------------------------------------------------------------- readouts

function renderReadouts(sample) {
  const ids = [
    "ro-altitude",
    "ro-pressure",
    "ro-temp",
    "ro-bme-pressure",
    "ro-bme-temp",
    "ro-rh",
    "ro-gas",
    "ro-sht",
    "ro-accel",
    "ro-gyro",
    "ro-mag",
    "ro-position",
    "ro-heater",
  ];
  if (!sample) {
    for (const id of ids) {
      $(id).textContent = "—";
      $(id).removeAttribute("title");
    }
    document.querySelectorAll(".readout").forEach((card) => card.classList.add("invalid"));
    return;
  }
  const set = (id, text, title) => {
    const el = $(id);
    el.textContent = text;
    if (title) el.title = title;
  };
  set("ro-altitude", fmt(sample.gps_alt_m, 1));
  set("ro-pressure", fmt(sample.pressure_hpa, 2));
  set("ro-temp", fmt(sample.temp_c, 2));
  set("ro-bme-pressure", fmt(sample.bme_pressure_hpa, 2));
  set("ro-bme-temp", fmt(sample.bme_temp_c, 2));
  set("ro-rh", fmt(sample.rh_pct, 1));
  set("ro-gas", fmtInt(sample.gas_resistance_ohm));
  set("ro-sht", `${fmt(sample.sht_temp_c, 1)} / ${fmt(sample.sht_rh_pct, 0)}`);
  set(
    "ro-accel",
    `${fmt(sample.acc_x, 2)} ${fmt(sample.acc_y, 2)} ${fmt(sample.acc_z, 2)}`,
    `x=${fmt(sample.acc_x, 3)} y=${fmt(sample.acc_y, 3)} z=${fmt(sample.acc_z, 3)} m/s²`,
  );
  set(
    "ro-gyro",
    `${fmt(sample.gyr_x, 1)} ${fmt(sample.gyr_y, 1)} ${fmt(sample.gyr_z, 1)}`,
    `x=${fmt(sample.gyr_x, 2)} y=${fmt(sample.gyr_y, 2)} z=${fmt(sample.gyr_z, 2)} °/s`,
  );
  set(
    "ro-mag",
    `${fmt(sample.mag_x_uT, 1)} ${fmt(sample.mag_y_uT, 1)} ${fmt(sample.mag_z_uT, 1)}`,
    `x=${fmt(sample.mag_x_uT, 2)} y=${fmt(sample.mag_y_uT, 2)} z=${fmt(sample.mag_z_uT, 2)} µT`,
  );
  set(
    "ro-position",
    `${fmt(sample.lat_deg, 5)}, ${fmt(sample.lon_deg, 5)} · ${sample.sats} sats`,
    `${fmt(sample.lat_deg, 7)}, ${fmt(sample.lon_deg, 7)}`,
  );
  set(
    "ro-heater",
    `${sample.gas_heater_step} · ${fmt(sample.gas_heater_temp_c, 0)}`,
    `step ${sample.gas_heater_step}, heater ${sample.gas_heater_temp_c} °C`,
  );
  document.querySelectorAll(".readout").forEach((card) => {
    const validity = sample.valid ? sample.valid[card.dataset.valid] : undefined;
    card.classList.toggle("invalid", validity === false);
  });
}

function renderStatePanel() {
  const st = state.status ? state.status.state : null;
  const available = !!(st && st.available);
  const phase = available ? st.state : null;
  document.querySelectorAll(".phase").forEach((el) => {
    el.classList.toggle("active", available && Number(el.dataset.state) === phase);
  });
  const latest = state.samples[state.samples.length - 1];
  const flags =
    (available && st.flags_detail) ||
    (latest && latest.flags_detail) ||
    {};
  document.querySelectorAll(".flag").forEach((el) => {
    el.classList.toggle("active", !!flags[el.dataset.flag]);
  });
  $("stateMeta").textContent = latest
    ? `t = ${(latest.t_ms / 1000).toFixed(1)} s · sample #${latest.seq} · ${latest.state_name}`
    : available
      ? "no telemetry yet"
      : "waiting for telemetry…";
  renderReadouts(latest || null);
}

// ---------------------------------------------------------------- radio

function radioSummary(summary) {
  if (!summary || !summary.settings) return "—";
  const s = summary.settings;
  const sync = "0x" + Number(s.sync_word).toString(16).padStart(2, "0");
  const parts = [
    `${(s.frequency_hz / 1e6).toFixed(3)} MHz`,
    `${s.power_dbm} dBm`,
    `${s.bandwidth_khz} kHz`,
    `SF${s.spreading_factor}`,
    `CR ${s.coding_rate_num}/${s.coding_rate_den}`,
    `sync ${sync}`,
    `CRC ${s.crc_on ? "on" : "off"}`,
    `${summary.airtime_ms != null ? summary.airtime_ms.toFixed(1) : "—"} ms`,
    `${summary.duty_cycle_percent != null ? summary.duty_cycle_percent.toFixed(2) : "—"} % duty`,
  ];
  return parts.join(" · ") + (summary.uk_legal ? "" : " · NOT UK LEGAL");
}

function renderRadioCurrent(radio) {
  if (!radio) return;
  $("cansatRadioText").textContent = radioSummary(radio.cansat);
  $("receiverRadioText").textContent = radioSummary(radio.receiver);
}

function populateRadioSelects() {
  const limits = state.radioLimits;
  if (!limits) return;
  const bw = $("radioBw");
  bw.replaceChildren(
    ...limits.supported_bandwidths_khz.map((v) => new Option(String(v), String(v))),
  );
  const sf = $("radioSf");
  sf.replaceChildren(
    ...limits.supported_spreading_factors.map((v) => new Option(`SF${v}`, String(v))),
  );
  const cr = $("radioCr");
  cr.replaceChildren(
    ...limits.supported_coding_rates.map(
      ([n, d]) => new Option(`${n}/${d}`, `${n},${d}`),
    ),
  );
}

function fillRadioForm(settings) {
  $("radioFreq").value = (settings.frequency_hz / 1e6).toFixed(3);
  $("radioPower").value = String(settings.power_dbm);
  $("radioBw").value = String(settings.bandwidth_khz);
  $("radioSf").value = String(settings.spreading_factor);
  $("radioCr").value = `${settings.coding_rate_num},${settings.coding_rate_den}`;
  $("radioSync").value =
    "0x" + Number(settings.sync_word).toString(16).padStart(2, "0");
  $("radioCrc").checked = !!settings.crc_on;
  updateRadioPreview();
}

function readRadioForm() {
  const freqMhz = parseFloat($("radioFreq").value);
  let syncText = $("radioSync").value.trim();
  if (/^0x/i.test(syncText)) syncText = syncText.slice(2);
  const syncValid = /^[0-9a-f]{1,2}$/i.test(syncText);
  const [crn, crd] = ($("radioCr").value || "").split(",").map(Number);
  return {
    frequency_hz: Number.isFinite(freqMhz) ? Math.round(freqMhz * 1e6) : 0,
    power_dbm: Number.parseInt($("radioPower").value, 10),
    bandwidth_khz: Number.parseInt($("radioBw").value, 10),
    spreading_factor: Number.parseInt($("radioSf").value, 10),
    coding_rate_num: crn,
    coding_rate_den: crd,
    sync_word: syncValid ? parseInt(syncText, 16) : -1,
    crc_on: $("radioCrc").checked ? 1 : 0,
  };
}

function radioSupportedErrors(s, limits) {
  const errors = [];
  if (!Number.isInteger(s.frequency_hz) || s.frequency_hz <= 0) {
    errors.push("frequency must be a positive number");
  }
  if (
    !Number.isInteger(s.power_dbm) ||
    s.power_dbm < 0 ||
    s.power_dbm > limits.max_radio_power_dbm
  ) {
    errors.push(`power must be between 0 and ${limits.max_radio_power_dbm} dBm`);
  }
  if (!limits.supported_bandwidths_khz.includes(s.bandwidth_khz)) {
    errors.push("bandwidth must be one of 125, 250, 500 kHz");
  }
  if (!limits.supported_spreading_factors.includes(s.spreading_factor)) {
    errors.push("spreading factor must be between 7 and 12");
  }
  if (
    !limits.supported_coding_rates.some(
      ([n, d]) => n === s.coding_rate_num && d === s.coding_rate_den,
    )
  ) {
    errors.push("coding rate must be one of 4/5, 4/6, 4/7, 4/8");
  }
  if (!Number.isInteger(s.sync_word) || s.sync_word < 0 || s.sync_word > 255) {
    errors.push("sync word must be a byte (0x00-0xFF)");
  }
  if (s.crc_on !== 0 && s.crc_on !== 1) {
    errors.push("CRC must be on or off");
  }
  return errors;
}

function radioAirtimeMs(s, limits) {
  if (radioSupportedErrors(s, limits).length) return null;
  const payload = limits.uk_telemetry_payload_bytes;
  const lowDataRate = s.spreading_factor >= 11 && s.bandwidth_khz === 125 ? 1 : 0;
  const crcBytes = s.crc_on ? 16 : 0;
  const numerator =
    8 * payload - 4 * s.spreading_factor + 28 + crcBytes;
  const denominator = 4 * (s.spreading_factor - 2 * lowDataRate);
  const blocks = numerator <= 0 ? 0 : Math.ceil(numerator / denominator);
  const codingGain = 4 + (s.coding_rate_den - s.coding_rate_num);
  const payloadSymbols = 8 + blocks * codingGain;
  const symbolMs = Math.pow(2, s.spreading_factor) / s.bandwidth_khz;
  return (8 + 4.25 + payloadSymbols) * symbolMs;
}

function radioUkErrors(s, limits) {
  if (radioSupportedErrors(s, limits).length) return [];
  const errors = [];
  if (s.frequency_hz < limits.uk_min_frequency_hz || s.frequency_hz > limits.uk_max_frequency_hz) {
    errors.push(
      `frequency must be within ${(limits.uk_min_frequency_hz / 1e6).toFixed(2)}-` +
        `${(limits.uk_max_frequency_hz / 1e6).toFixed(2)} MHz for the UK 433 MHz ISM band`,
    );
  }
  if (s.power_dbm > limits.uk_max_power_dbm) {
    errors.push(`power must not exceed ${limits.uk_max_power_dbm} dBm ERP`);
  }
  if (s.power_dbm > limits.uk_low_power_dbm) {
    const airtime = radioAirtimeMs(s, limits);
    const duty = airtime === null ? null : (airtime / limits.telemetry_period_ms) * 100;
    if (duty !== null && duty > limits.uk_max_duty_percent) {
      errors.push(
        `duty cycle ${duty.toFixed(2)}% exceeds ${limits.uk_max_duty_percent}% ` +
          `at ${s.power_dbm} dBm; use <= ${limits.uk_low_power_dbm} dBm for continuous operation`,
      );
    }
  }
  return errors;
}

function updateRadioPreview() {
  if (!state.radioLimits) return;
  const limits = state.radioLimits;
  const s = readRadioForm();
  const supported = radioSupportedErrors(s, limits);
  const uk = supported.length ? [] : radioUkErrors(s, limits);
  const airtime = radioAirtimeMs(s, limits);
  const duty = airtime === null ? null : (airtime / limits.telemetry_period_ms) * 100;
  $("radioAirtime").textContent = airtime === null ? "—" : `${airtime.toFixed(1)} ms`;
  $("radioDuty").textContent = duty === null ? "—" : `${duty.toFixed(2)} %`;
  const errors = [...supported, ...uk];
  const box = $("radioErrors");
  box.replaceChildren();
  for (const message of errors) {
    const div = document.createElement("div");
    div.className = "err";
    div.textContent = message;
    box.appendChild(div);
  }
  $("radioApply").disabled = errors.length > 0 || state.busy || !state.serverOnline;
  const badge = $("radioBadge");
  badge.textContent = errors.length ? "Not legal" : "UK legal";
  badge.className = "badge " + (errors.length ? "bad" : "ok");
}

async function loadRadio() {
  const resp = await fetch("/api/radio");
  if (!resp.ok) throw new Error("radio HTTP " + resp.status);
  const cfg = await resp.json();
  state.radioCfg = cfg;
  state.radioLimits = cfg.limits;
  state.radioDefaults = cfg.defaults;
  populateRadioSelects();
  renderRadioCurrent(cfg);
  fillRadioForm(cfg.cansat.settings);
}

// ---------------------------------------------------------------- commands / events logs

function renderEvents() {
  const log = $("eventLog");
  log.replaceChildren();
  if (!state.events.length) {
    const empty = document.createElement("div");
    empty.className = "log-empty";
    empty.textContent = "No telemetry events received.";
    log.appendChild(empty);
    return;
  }
  const recent = state.events.slice(-80).reverse();
  for (const event of recent) {
    const entry = document.createElement("div");
    entry.className = "log-entry";
    const row = document.createElement("div");
    row.className = "row";
    const tag = document.createElement("span");
    tag.className = "tag";
    tag.textContent = `${event.type_name} · ${event.device_name}`;
    const time = document.createElement("span");
    time.className = "muted";
    time.textContent = timeOfDay(event.rx_time);
    row.append(tag, time);
    const detail = document.createElement("div");
    detail.className = "detail";
    detail.textContent = `status=${event.status} detail=${event.detail} t=${event.t_ms} ms`;
    entry.append(row, detail);
    log.appendChild(entry);
  }
}

function renderCommands() {
  const log = $("commandLog");
  log.replaceChildren();
  $("commandsMeta").textContent = String(state.commands.length);
  if (!state.commands.length) {
    const empty = document.createElement("div");
    empty.className = "log-empty";
    empty.textContent = "No commands sent yet.";
    log.appendChild(empty);
    return;
  }
  const recent = state.commands.slice(-30).reverse();
  for (const cmd of recent) {
    const entry = document.createElement("div");
    entry.className = "log-entry";
    const row = document.createElement("div");
    row.className = "row";
    const tag = document.createElement("span");
    tag.className = "tag";
    tag.textContent = `${cmd.command}${cmd.seq != null ? " #" + cmd.seq : " (local)"}`;
    const status = document.createElement("span");
    const failed = cmd.completed && !cmd.ok;
    const pending = !cmd.completed;
    status.className = failed ? "res-bad" : pending ? "muted" : "res-ok";
    status.textContent = cmd.ok
      ? "OK"
      : pending
        ? "pending"
        : cmd.result_name || cmd.error || "failed";
    row.append(tag, status);
    const detail = document.createElement("div");
    detail.className = "detail";
    const bits = [timeOfDay(cmd.sent_time)];
    if (cmd.latency_ms != null) bits.push(`${cmd.latency_ms.toFixed(0)} ms`);
    if (cmd.error && cmd.result_name) bits.push(cmd.error);
    else if (cmd.error) bits.push(cmd.error);
    detail.textContent = bits.join(" · ");
    entry.append(row, detail);
    log.appendChild(entry);
  }
}

// ---------------------------------------------------------------- polling

async function postJson(url, payload) {
  const resp = await fetch(url, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(payload),
  });
  let data = null;
  try {
    data = await resp.json();
  } catch {
    data = null;
  }
  return { ok: resp.ok, status: resp.status, data };
}

function markServerOffline() {
  state.serverOnline = false;
  const pill = $("linkPill");
  pill.className = "pill pill-offline";
  $("linkText").textContent = "Server unreachable";
  updateControls();
}

function updateControls() {
  const link = state.status ? state.status.link : null;
  const connected = state.serverOnline && !!(link && link.state === "connected");
  const flags =
    (state.status && state.status.state && state.status.state.flags_detail) || {};
  const armed = !!flags.armed;
  $("pingBtn").disabled = state.busy || !state.serverOnline;
  $("armBtn").disabled = state.busy || !connected || armed;
  $("disarmBtn").disabled = state.busy || !connected || !armed;
  $("parachuteBtn").disabled =
    state.busy || !connected || !armed || !!flags.parachute_deployed;
  $("finsBtn").disabled =
    state.busy || !connected || !armed || !!flags.fins_deployed;
  if (state.radioLimits) updateRadioPreview();
}

async function refreshStatus() {
  const resp = await fetch("/api/status");
  if (!resp.ok) throw new Error("status HTTP " + resp.status);
  const status = await resp.json();
  state.status = status;
  state.serverOnline = true;
  const link = status.link;
  const hs = status.handshake;
  const pill = $("linkPill");
  pill.className =
    "pill " +
    (link.state === "connected"
      ? "pill-ok"
      : link.state === "handshaking"
        ? "pill-warn"
        : "pill-offline");
  $("linkText").textContent =
    link.state.charAt(0).toUpperCase() + link.state.slice(1);
  $("hsText").textContent =
    hs.state === "ok"
      ? `ok${hs.latency_ms != null ? " · " + Math.round(hs.latency_ms) + " ms" : ""}`
      : hs.state + (hs.last_error ? " · " + hs.last_error : "");
  $("hsText").title = hs.last_error || "";
  $("lastRxText").textContent =
    link.last_rx_age_s != null ? `${link.last_rx_age_s.toFixed(1)} s ago` : "—";
  $("lastRxText").title = link.last_rx_time || "";
  $("lossText").textContent =
    `${link.loss_percent.toFixed(1)}% · ${link.telemetry_received} rx / ` +
    `${link.telemetry_lost} lost`;
  $("signalText").textContent =
    link.rssi_dbm != null
      ? `${link.rssi_dbm.toFixed(0)} dBm / ` +
        `${link.snr_db != null ? link.snr_db.toFixed(1) : "—"} dB`
      : "—";
  $("telemetryMeta").textContent =
    `${link.telemetry_received} packets · ${link.events_received} events · ` +
    `${link.invalid_packets} invalid`;
  $("eventsMeta").textContent = String(status.events_count);
  renderRadioCurrent(status.radio);
  renderStatePanel();
  updateControls();
}

async function pollTelemetry() {
  const resp = await fetch(
    `/api/telemetry?since=${state.lastIndex}&limit=5000`,
  );
  if (!resp.ok) throw new Error("telemetry HTTP " + resp.status);
  const data = await resp.json();
  state.serverOnline = true;
  let changed = false;
  if (Array.isArray(data.samples) && data.samples.length) {
    for (const sample of data.samples) {
      state.samples.push(sample);
      changed = true;
    }
    if (state.samples.length > 20000) {
      state.samples = state.samples.slice(-20000);
    }
    renderReadouts(state.samples[state.samples.length - 1]);
  }
  if (data.next_index != null) state.lastIndex = data.next_index;
  if (changed) {
    renderStatePanel();
    scheduleRender();
  }
}

async function pollEvents() {
  const resp = await fetch(
    `/api/events?since=${state.lastEventIndex}&limit=500`,
  );
  if (!resp.ok) throw new Error("events HTTP " + resp.status);
  const data = await resp.json();
  state.serverOnline = true;
  if (Array.isArray(data.events) && data.events.length) {
    for (const event of data.events) state.events.push(event);
    if (state.events.length > 2000) state.events = state.events.slice(-2000);
    renderEvents();
  }
  if (data.next_index != null) state.lastEventIndex = data.next_index;
}

async function refreshCommands() {
  const resp = await fetch("/api/commands?limit=50");
  if (!resp.ok) throw new Error("commands HTTP " + resp.status);
  const data = await resp.json();
  state.serverOnline = true;
  if (Array.isArray(data.commands)) {
    state.commands = data.commands;
    renderCommands();
  }
}

async function sendAction(action, label, confirmText) {
  if (confirmText && !window.confirm(confirmText)) return;
  state.busy = true;
  updateControls();
  const statusEl = $("cmdStatus");
  statusEl.className = "meta";
  statusEl.textContent = `sending ${label}…`;
  try {
    const { data } = await postJson("/api/command", { action });
    state.serverOnline = true;
    if (!data) {
      statusEl.className = "meta bad";
      statusEl.textContent = `${label}: no response`;
    } else if (data.ok) {
      statusEl.className = "meta ok";
      statusEl.textContent =
        `${label} OK` +
        (data.latency_ms != null ? ` · ${data.latency_ms.toFixed(0)} ms` : "");
    } else {
      statusEl.className = "meta bad";
      statusEl.textContent = data.result_name
        ? `${label}: ${data.result_name}`
        : `${label}: ${data.error || "failed"}`;
    }
  } catch (error) {
    statusEl.className = "meta bad";
    statusEl.textContent = `${label}: ${error.message || error}`;
  } finally {
    state.busy = false;
    updateControls();
    refreshStatus().catch(markServerOffline);
    refreshCommands().catch(() => {});
  }
}

async function applyRadio() {
  const s = readRadioForm();
  const limits = state.radioLimits;
  if (!limits) return;
  if (
    radioSupportedErrors(s, limits).length ||
    radioUkErrors(s, limits).length
  ) {
    return;
  }
  state.busy = true;
  updateControls();
  $("radioApply").disabled = true;
  const result = $("radioResult");
  result.className = "hint";
  result.textContent = "Sending SET_RADIO…";
  try {
    const { data } = await postJson("/api/radio", s);
    if (!data) {
      result.className = "hint bad";
      result.textContent = "No response from server";
    } else if (data.ok) {
      result.className = "hint ok";
      result.textContent =
        `Applied` +
        (data.latency_ms != null ? ` (ACK ${data.latency_ms.toFixed(0)} ms)` : "") +
        ": CanSat and receiver retuned.";
      await loadRadio().catch(() => {});
    } else {
      result.className = "hint bad";
      result.textContent = data.result_name
        ? `CanSat replied ${data.result_name}` +
          (data.error ? ` — ${data.error}` : "")
        : data.error || "SET_RADIO failed";
    }
  } catch (error) {
    result.className = "hint bad";
    result.textContent = `SET_RADIO failed: ${error.message || error}`;
  } finally {
    state.busy = false;
    updateControls();
    refreshStatus().catch(markServerOffline);
    refreshCommands().catch(() => {});
  }
}

function runPolling(fn, intervalMs) {
  const run = () => {
    fn().catch(() => markServerOffline());
  };
  run();
  return window.setInterval(run, intervalMs);
}

async function init() {
  const wire = (id, event, handler) => $(id).addEventListener(event, handler);

  wire("pingBtn", "click", () => sendAction("ping", "PING"));
  wire("armBtn", "click", () =>
    sendAction("arm", "Arm", "Arm the CanSat? Deploy commands will be accepted."),
  );
  wire("disarmBtn", "click", () => sendAction("disarm", "Disarm"));
  wire("parachuteBtn", "click", () =>
    sendAction(
      "deploy_parachute",
      "Deploy parachute",
      "Deploy the parachute now?",
    ),
  );
  wire("finsBtn", "click", () =>
    sendAction("deploy_fins", "Deploy fins", "Deploy the fins now?"),
  );

  wire("radioForm", "input", updateRadioPreview);
  wire("radioForm", "change", updateRadioPreview);
  wire("radioApply", "click", applyRadio);
  wire("radioReset", "click", () => {
    if (state.radioDefaults) fillRadioForm(state.radioDefaults);
  });
  wire("osmToggle", "change", scheduleRender);

  let resizeQueued = false;
  window.addEventListener("resize", () => {
    if (resizeQueued) return;
    resizeQueued = true;
    window.requestAnimationFrame(() => {
      resizeQueued = false;
      renderCharts();
      drawMap();
    });
  });

  try {
    await loadRadio();
  } catch {
    markServerOffline();
  }
  refreshStatus().catch(() => markServerOffline());
  runPolling(pollTelemetry, 500);
  runPolling(pollEvents, 1000);
  runPolling(refreshCommands, 1000);
  runPolling(refreshStatus, 1000);
  renderEvents();
  renderCommands();
  renderReadouts(null);
  renderStatePanel();
  renderCharts();
  drawMap();
}

document.addEventListener("DOMContentLoaded", init);
