// SPDX-License-Identifier: GPL-3.0-or-later
// Test af browser-solveren (node firmware/rx/test/test_solver.js)
const S = require('../web/solver.js');
let fail = 0;
const check = (c, msg) => { if (!c) { fail++; console.log('  FEJL:', msg); } };

const c = S.speedOfSound(15);
const sq = S.squareGeometry(1.6, 1.6);

console.log('[1] Støjfri sweep, 4 og 3 sensorer');
let max4 = 0, max3 = 0;
for (let x = -0.75; x <= 0.75 + 1e-9; x += 0.05) for (let y = -0.75; y <= 0.75 + 1e-9; y += 0.05) {
  const t = S.forward(sq, x, y, c);
  const r = S.solve(t, sq, c); max4 = Math.max(max4, Math.hypot(r.x - x, r.y - y));
  const t3 = [...t]; t3[2] = null;
  const r3 = S.solve(t3, sq, c); max3 = Math.max(max3, Math.hypot(r3.x - x, r3.y - y));
}
console.log(`  maks. fejl 4 sensorer ${(max4 * 1000).toFixed(4)} mm, 3 sensorer ${(max3 * 1000).toFixed(4)} mm`);
check(max4 < 1e-4 && max3 < 1e-3, 'sweep');

console.log('[2] dt_q-rundtur (kvantisering 0,25 µs)');
{
  const t = S.forward(sq, 0.123, -0.456, c);
  const dt = [1, 2, 3].map(i => Math.round((t[i] - t[0]) / 0.25e-6));
  const tt = S.timesFromDtq(dt, 0x0F);
  const r = S.solve(tt, sq, c);
  const e = Math.hypot(r.x - 0.123, r.y + 0.456) * 1000;
  console.log(`  fejl efter kvantisering: ${e.toFixed(3)} mm`);
  check(e < 0.2, 'dt_q-rundtur');
  const ttB = S.timesFromDtq([-32768, Math.round((t[2] - t[1]) / 0.25e-6), Math.round((t[3] - t[1]) / 0.25e-6)], 0x0E);
  const rB = S.solve(ttB, sq, c);
  check(Math.hypot(rB.x - 0.123, rB.y + 0.456) < 1e-3, 'uden A');
}

console.log('[3] Geometri fra 6 afstande (skæv ramme)');
{
  const real = [[-0.80, 0.80], [0.805, 0.79], [0.79, -0.81], [-0.795, -0.80]];
  const d = (a, b) => Math.hypot(real[a][0] - real[b][0], real[a][1] - real[b][1]);
  const g = S.geometryFromDistances({ AB: d(0, 1), BC: d(1, 2), CD: d(2, 3), DA: d(3, 0), AC: d(0, 2), BD: d(1, 3) });
  console.log(`  CD-kontrol: ${(g.check * 1000).toFixed(3)} mm`);
  // Skud i reel geometri, løst med kalibreret geometri – sammenlign med nominel geometri
  const xt = 0.3, yt = 0.2;
  const t = S.forward(real, xt, yt, c);
  // Kalibreret geometri har origo i centroid og AB vandret: transformér sandheden tilsvarende
  const r = S.solve(t, g.mics, c), rn = S.solve(t, sq, c);
  const cx = real.reduce((s, p) => s + p[0], 0) / 4, cy = real.reduce((s, p) => s + p[1], 0) / 4;
  const ang = Math.atan2(real[1][1] - real[0][1], real[1][0] - real[0][0]);
  const rx = (xt - cx) * Math.cos(-ang) - (yt - cy) * Math.sin(-ang), ry = (xt - cx) * Math.sin(-ang) + (yt - cy) * Math.cos(-ang);
  const ek = Math.hypot(r.x - rx, r.y - ry) * 1000, en = Math.hypot(rn.x - xt, rn.y - yt) * 1000;
  console.log(`  fejl med kalibreret geometri ${ek.toFixed(3)} mm, med nominel ${en.toFixed(2)} mm`);
  check(ek < 0.01 && Math.abs(g.check) < 1e-9, 'kalibrering');
}

console.log('[4] Seriefit af c_eff');
{
  const ce = S.effectiveSpeed(c, 650);
  const pts = [[0.3, 0.2], [-0.4, 0.1], [0.1, -0.5], [-0.2, -0.3], [0.5, 0.5], [-0.6, 0.4]];
  const series = pts.map(p => S.forward(sq, p[0], p[1], ce).map(v => v + (Math.random() - 0.5) * 1e-6));
  const f = S.fitSpeedSeries(series, sq, c, 2.5 * c);
  console.log(`  sand ${ce.toFixed(2)}, fittet ${f.c.toFixed(2)} m/s`);
  check(Math.abs(f.c - ce) / ce < 0.01, 'seriefit');
}

console.log(fail ? `\nTEST FEJLEDE (${fail})` : '\nALLE TESTS OK');
process.exit(fail ? 1 : 0);
