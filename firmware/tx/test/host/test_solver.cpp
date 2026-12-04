// SPDX-License-Identifier: GPL-3.0-or-later
// Værtstest (PC) af TDoA-solver og skudlogik – kræver ingen hardware.
// Kør:  firmware/tx/test/host/run.sh
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <chrono>
#include <random>
#include "processor.h"
#include "solver.h"

using namespace tdoa;
static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("  FEJL: " __VA_ARGS__); printf("\n"); } } while (0)

static std::mt19937 rng(12345);
static double gauss(double s) { std::normal_distribution<double> d(0, s); return d(rng); }

struct Stats { double max = 0, sum2 = 0; int n = 0, fail = 0; };

static Stats sweep(double c_true, double c_solve, double jitter_s, uint8_t mask, double span = 0.75) {
  Geometry g = geometry_from_dxdy(1.6, 1.6);
  Stats s;
  for (double x = -span; x <= span + 1e-9; x += 0.05)
    for (double y = -span; y <= span + 1e-9; y += 0.05) {
      double t[4];
      forward(g, x, y, c_true, t);
      for (int i = 0; i < 4; i++) t[i] += 0.0123 + gauss(jitter_s);  // vilkårligt nulpunkt + støj
      SolveResult r = solve(t, mask, g, c_solve);
      if (!r.ok) { s.fail++; continue; }
      double e = hypot(r.x - x, r.y - y);
      s.max = fmax(s.max, e); s.sum2 += e * e; s.n++;
    }
  return s;
}

static void report(const char* name, const Stats& s) {
  printf("  %-52s n=%4d  rms=%7.3f mm  max=%7.3f mm  fejlede=%d\n", name, s.n,
         1000 * sqrt(s.sum2 / fmax(1, s.n)), 1000 * s.max, s.fail);
}

int main() {
  const double c = speed_of_sound(15.0);
  printf("c(15 °C) = %.2f m/s\n\n", c);

  printf("[1] Støjfri, 4 sensorer, hele skiven (1500x1500 mm)\n");
  Stats s = sweep(c, c, 0, 0x0F);
  report("4 sensorer", s);
  CHECK(s.max < 1e-4 && s.fail == 0, "støjfri 4-sensor fejl %.4f mm", s.max * 1000);

  printf("[2] Støjfri, 3 sensorer (hver sensor fjernet på skift)\n");
  for (int drop = 0; drop < 4; drop++) {
    char name[64]; snprintf(name, sizeof name, "uden sensor %c", 'A' + drop);
    Stats s3 = sweep(c, c, 0, 0x0F & ~(1 << drop));
    report(name, s3);
    CHECK(s3.max < 1e-3 && s3.fail == 0, "3-sensor (uden %c) max %.3f mm", 'A' + drop, s3.max * 1000);
  }

  printf("[3] Tidsstøj (jitter) – 4 sensorer\n");
  for (double j : {12.5e-9, 0.5e-6, 1e-6, 2e-6}) {
    char name[64]; snprintf(name, sizeof name, "jitter %.2f µs RMS", j * 1e6);
    report(name, sweep(c, c, j, 0x0F));
  }

  printf("[4] Overlyd: v = 650 m/s (5.56 på ca. 300 m)\n");
  double ce = effective_speed(c, 650);
  printf("  c_eff = %.1f m/s\n", ce);
  report("korrekt c_eff", sweep(ce, ce, 0.5e-6, 0x0F));
  report("c_eff ignoreret (bruger c)", sweep(ce, c, 0.5e-6, 0x0F));
  report("v 5 % for høj (682 m/s)", sweep(ce, effective_speed(c, 682.5), 0.5e-6, 0x0F));

  printf("[5] Seriefit af c_eff (8 skud, 1 µs støj, sand v = 650 m/s)\n");
  {
    Geometry g = geometry_from_dxdy(1.6, 1.6);
    double T[8][4]; uint8_t M[8];
    double pts[8][2] = {{0.3, 0.2}, {-0.4, 0.1}, {0.1, -0.5}, {-0.2, -0.3},
                        {0.5, 0.5}, {-0.6, 0.4}, {0.25, -0.15}, {-0.1, 0.6}};
    for (int k = 0; k < 8; k++) {
      forward(g, pts[k][0], pts[k][1], ce, T[k]);
      for (int i = 0; i < 4; i++) T[k][i] += gauss(1e-6);
      M[k] = 0x0F;
    }
    double rms;
    double cf = fit_speed_series(T, M, 8, g, c, 2.5 * c, &rms);
    printf("  sand c_eff = %.2f, fittet = %.2f (fejl %.2f %%), residual %.2f µs\n", ce, cf,
           100 * (cf - ce) / ce, rms * 1e6);
    CHECK(fabs(cf - ce) / ce < 0.01, "seriefit fejl > 1 %%");
  }

  printf("[6] Underlyd .22LR: mundingsknald + træf (kædelogik)\n");
  {
    Processor p;
    ProcConfig cfg; cfg.mode = MODE_SUBSONIC; cfg.temp_c = 15; p.configure(cfg);
    Geometry g = geometry_from_dxdy(1.6, 1.6);
    Event muzzle{}; muzzle.mask = 0x0F; muzzle.now_ms = 1000;
    for (int i = 0; i < 4; i++) muzzle.t[i] = 1e-3 + gauss(5e-6);  // plan bølge forfra
    Output o1 = p.on_event(muzzle);
    CHECK(o1.action == Action::Hold, "mundingsknald skulle parkeres (fik %d)", (int)o1.action);
    Event hit{}; hit.mask = 0x0F; hit.now_ms = 1005;
    forward(g, 0.21, -0.33, c, hit.t);
    Output o2 = p.on_event(hit);
    CHECK(o2.action == Action::EmitShot && fabs(o2.x - 0.21) < 1e-3 && fabs(o2.y + 0.33) < 1e-3,
          "træf efter knald: action=%d x=%.3f y=%.3f", (int)o2.action, o2.x, o2.y);
    printf("  knald → Hold, træf 5 ms senere → skud (%.1f, %.1f) mm\n", o2.x * 1000, o2.y * 1000);

    // Centrumstræf uden detekteret knald → parkeres og udløses ved timeout
    Event center{}; center.mask = 0x0F; center.now_ms = 5000;
    forward(g, 0.004, -0.003, c, center.t);
    Output o3 = p.on_event(center);
    CHECK(o3.action == Action::Hold, "centrumstræf skulle parkeres");
    Output o4 = p.poll(5000 + cfg.chain_ms + 1);
    CHECK(o4.action == Action::EmitShot && hypot(o4.x - 0.004, o4.y + 0.003) < 1e-3, "centrumstræf ved timeout");
    printf("  centrumstræf → Hold → udløst efter %u ms (%.1f, %.1f) mm\n", cfg.chain_ms, o4.x * 1000, o4.y * 1000);

    // Kilde på nabobane (3 m til siden) → afvises
    Event nb{}; nb.mask = 0x0F; nb.now_ms = 9000;
    forward(g, 3.0, 0.0, c, nb.t);
    Output o5 = p.on_event(nb);
    CHECK(o5.action == Action::None, "nabobane skulle afvises (fik %d)", (int)o5.action);
    printf("  kilde 3 m til siden → afvist\n");
  }

  printf("[7] Overlyd: processor med kendt v og seriefit fra forkert startværdi\n");
  {
    Processor p;
    ProcConfig cfg; cfg.mode = MODE_SUPERSONIC; cfg.temp_c = 15; cfg.v_bullet = 700;  // sand: 650
    p.configure(cfg);
    Geometry g = geometry_from_dxdy(1.6, 1.6);
    double pts[8][2] = {{0.3, 0.2}, {-0.4, 0.1}, {0.1, -0.5}, {-0.2, -0.3},
                        {0.5, 0.5}, {-0.6, 0.4}, {0.25, -0.15}, {-0.1, 0.6}};
    for (int k = 0; k < 8; k++) {
      Event e{}; e.mask = 0x0F; e.now_ms = 1000 * k;
      forward(g, pts[k][0], pts[k][1], ce, e.t);
      for (int i = 0; i < 4; i++) e.t[i] += gauss(0.5e-6);
      Output o = p.on_event(e);
      printf("  skud %d: fejl %6.2f mm  c brugt %.1f  %s\n", k + 1,
             1000 * hypot(o.x - pts[k][0], o.y - pts[k][1]), o.c_used, (o.flags & FLAG_CEFF_FIT) ? "[fit]" : "");
      if (k == 7) CHECK(hypot(o.x - pts[k][0], o.y - pts[k][1]) < 2e-3, "efter seriefit > 2 mm");
    }
  }

  printf("[8] Ydelse (PC)\n");
  {
    Geometry g = geometry_from_dxdy(1.6, 1.6);
    double t[4]; forward(g, 0.3, -0.2, c, t);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 10000; i++) solve(t, 0x0F, g, c);
    auto us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 10000;
    printf("  %.1f µs pr. løsning på PC (ESP32-S3 med double i software: forvent ca. 50–200×)\n", us);
  }

  printf("\n%s (%d fejl)\n", failures ? "TEST FEJLEDE" : "ALLE TESTS OK", failures);
  return failures ? 1 : 0;
}
