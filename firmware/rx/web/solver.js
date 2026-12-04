// SPDX-License-Identifier: GPL-3.0-or-later
// solver.js – TDoA-solver i browseren (samme metode som firmware/tx/src/solver.cpp).
// Bruges til at genberegne skud ud fra rå tidsforskelle (dt_q) med kalibreret geometri,
// ændret projektilhastighed eller seriefittet c_eff (ADR-005, ADR-011, forslag A1).
(function (root) {
  'use strict';

  const speedOfSound = T => 331.3 + 0.606 * T;
  const effectiveSpeed = (c, v) => (v <= c * 1.001 ? c : c / Math.sqrt(1 - (c / v) ** 2));

  // Nominel kvadratisk geometri [m]: A øverst venstre, B øverst højre, C nederst højre, D nederst venstre
  function squareGeometry(dx, dy) {
    return [[-dx / 2, dy / 2], [dx / 2, dy / 2], [dx / 2, -dy / 2], [-dx / 2, -dy / 2]];
  }

  // Geometri fra 6 målte afstande [m] (forslag A1 / docs/07 §2). A=(0,0), B=(AB,0) på overkanten.
  // Returnerer {mics, check} hvor check = afvigelse mellem målt og beregnet CD [m].
  function geometryFromDistances(d) {
    const { AB, BC, CD, DA, AC, BD } = d;
    const cx = (AC * AC - BC * BC + AB * AB) / (2 * AB);
    const cy = -Math.sqrt(Math.max(0, AC * AC - cx * cx));
    const dxx = (DA * DA - BD * BD + AB * AB) / (2 * AB);
    const dyy = -Math.sqrt(Math.max(0, DA * DA - dxx * dxx));
    let m = [[0, 0], [AB, 0], [cx, cy], [dxx, dyy]];
    const mx = m.reduce((s, p) => s + p[0], 0) / 4, my = m.reduce((s, p) => s + p[1], 0) / 4;
    m = m.map(p => [p[0] - mx, p[1] - my]);   // origo = mikrofonernes centroid
    const check = Math.hypot(cx - dxx, cy - dyy) - CD;
    return { mics: m, check };
  }

  function forward(mics, x, y, c) { return mics.map(p => Math.hypot(x - p[0], y - p[1]) / c); }

  function solve3(A, b) {
    const det = M => M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) + M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
    const D = det(A);
    if (Math.abs(D) < 1e-18) return null;
    return [0, 1, 2].map(k => det(A.map((row, i) => row.map((v, j) => (j === k ? b[i] : v)))) / D);
  }

  function linearInit(t, mics, c) {
    const M0 = mics[0], A = [], b = [];
    for (let i = 1; i < 4; i++) {
      const Mi = mics[i], di = c * (t[i] - t[0]);
      A.push([2 * (Mi[0] - M0[0]), 2 * (Mi[1] - M0[1]), 2 * di]);
      b.push(Mi[0] ** 2 + Mi[1] ** 2 - M0[0] ** 2 - M0[1] ** 2 - di * di);
    }
    const s = solve3(A, b);
    return s && isFinite(s[0]) && isFinite(s[1]) ? [s[0], s[1]] : null;
  }

  function refine(t, used, mics, c, x, y) {
    let s = 0;
    used.forEach(i => { s += c * t[i] - Math.hypot(x - mics[i][0], y - mics[i][1]); });
    s /= used.length;
    const cost = (xx, yy, ss) => used.reduce((e, i) => e + (c * t[i] - (ss + Math.hypot(xx - mics[i][0], yy - mics[i][1]))) ** 2, 0);
    let E = cost(x, y, s), lambda = 1e-3, it = 0;
    for (; it < 50; it++) {
      const JtJ = [[0, 0, 0], [0, 0, 0], [0, 0, 0]], Jtr = [0, 0, 0];
      used.forEach(i => {
        const dx = x - mics[i][0], dy = y - mics[i][1], d = Math.max(Math.hypot(dx, dy), 1e-6);
        const r = c * t[i] - (s + d), J = [-dx / d, -dy / d, -1];
        for (let a = 0; a < 3; a++) { Jtr[a] += J[a] * r; for (let b2 = 0; b2 < 3; b2++) JtJ[a][b2] += J[a] * J[b2]; }
      });
      let accepted = false, step = null;
      for (let tries = 0; tries < 10; tries++) {
        const A = JtJ.map((row, a) => row.map((v, b2) => v + (a === b2 ? lambda * (JtJ[a][a] + 1e-9) : 0)));
        step = solve3(A, Jtr.map(v => -v));
        if (!step) { lambda *= 10; continue; }
        const En = cost(x + step[0], y + step[1], s + step[2]);
        if (En <= E) { x += step[0]; y += step[1]; s += step[2]; E = En; lambda = Math.max(lambda * 0.3, 1e-9); accepted = true; break; }
        lambda *= 10;
      }
      if (!accepted) break;
      if (Math.abs(step[0]) + Math.abs(step[1]) < 1e-7) break;
    }
    return { ok: isFinite(x) && isFinite(y) && Math.abs(x) < 50 && Math.abs(y) < 50, x, y, rms: Math.sqrt(E / used.length) / c };
  }

  // t: 4 ankomsttider [s] (null = mangler). Returnerer {ok, x, y, rms} [m, s].
  function solve(t, mics, c) {
    const used = [0, 1, 2, 3].filter(i => t[i] !== null && t[i] !== undefined);
    if (used.length < 3) return { ok: false };
    const xs = mics.map(p => p[0]), ys = mics.map(p => p[1]);
    const hx = (Math.max(...xs) - Math.min(...xs)) / 2, hy = (Math.max(...ys) - Math.min(...ys)) / 2;
    const starts = [];
    if (used.length === 4) { const li = linearInit(t, mics, c); if (li && Math.abs(li[0]) < 5 * hx && Math.abs(li[1]) < 5 * hy) starts.push(li); }
    starts.push([0, 0], [-hx / 2, hy / 2], [hx / 2, hy / 2], [hx / 2, -hy / 2], [-hx / 2, -hy / 2]);
    const first = used.reduce((a, i) => (t[i] < t[a] ? i : a), used[0]);
    starts.push([0.7 * mics[first][0], 0.7 * mics[first][1]]);
    let best = { ok: false }, bestScore = Infinity;
    for (let k = 0; k < starts.length; k++) {
      const r = refine(t, used, mics, c, starts[k][0], starts[k][1]);
      if (!r.ok) continue;
      const inside = Math.abs(r.x) <= hx * 1.1 && Math.abs(r.y) <= hy * 1.1;
      const score = r.rms + (inside ? 0 : 1e-6);
      if (score < bestScore) { bestScore = score; best = r; }
      if (k === 0 && used.length === 4 && inside && r.rms < 2e-6) break;
    }
    return best;
  }

  // Seriebaseret c_eff (ADR-011). series = liste af t-arrays (kun 4-sensor-skud).
  function fitSpeedSeries(series, mics, cLo, cHi) {
    const S = series.filter(t => t.every(v => v !== null && v !== undefined));
    if (S.length < 3) return null;
    const total = c => S.reduce((e, t) => { const r = solve(t, mics, c); const rr = r.ok ? r.rms : 1e-3; return e + rr * rr; }, 0);
    const N = 24;
    let bestc = cLo, beste = Infinity;
    for (let i = 0; i <= N; i++) { const c = cLo + (cHi - cLo) * i / N, e = total(c); if (e < beste) { beste = e; bestc = c; } }
    const st = (cHi - cLo) / N, gr = 0.6180339887498949;
    let a = Math.max(cLo, bestc - st), b = Math.min(cHi, bestc + st);
    let c1 = b - gr * (b - a), c2 = a + gr * (b - a), f1 = total(c1), f2 = total(c2);
    for (let i = 0; i < 40; i++) {
      if (f1 < f2) { b = c2; c2 = c1; f2 = f1; c1 = b - gr * (b - a); f1 = total(c1); }
      else { a = c1; c1 = c2; f1 = f2; c2 = a + gr * (b - a); f2 = total(c2); }
    }
    const c = (a + b) / 2;
    return { c, rms: Math.sqrt(total(c) / S.length) };
  }

  // dt_q (0,25 µs, INT16_MIN = mangler) + maske → 4 ankomsttider [s] (se docs/03 §2.3)
  const DT_MISSING = -32768;
  function timesFromDtq(dt, mask) {
    const q = 0.25e-6, has = i => (mask >> i) & 1;
    if (has(0)) return [0, ...[1, 2, 3].map((i, k) => (has(i) && dt[k] !== DT_MISSING ? dt[k] * q : null))];
    if (has(1)) return [null, 0, has(2) && dt[1] !== DT_MISSING ? dt[1] * q : null, has(3) && dt[2] !== DT_MISSING ? dt[2] * q : null];
    return [null, null, null, null];
  }

  const api = { speedOfSound, effectiveSpeed, squareGeometry, geometryFromDistances, forward, solve, fitSpeedSeries, timesFromDtq };
  if (typeof module !== 'undefined' && module.exports) module.exports = api; else root.TDOA = api;
})(this);
