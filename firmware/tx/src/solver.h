// SPDX-License-Identifier: GPL-3.0-or-later
// solver.h – TDoA-solver (ren C++, ingen Arduino-afhængighed → kan testes på PC)
// Dokumentation: docs/01-systemarkitektur.md §4, §6, §11 og docs/10-fase3-firmware-tx.md
#pragma once
#include <stdint.h>

namespace tdoa {

struct Vec2 { double x, y; };

// Mikrofon-indeks: 0=A (øverst venstre), 1=B (øverst højre), 2=C (nederst højre), 3=D (nederst venstre)
struct Geometry { Vec2 mic[4]; };

// Nominel kvadratisk geometri, origo i centrum, +y op, set fra skytten. Enheder: meter.
Geometry geometry_from_dxdy(double dx_m, double dy_m);

// c(T) = 331,3 + 0,606·T   [m/s]
double speed_of_sound(double temp_c);

// Effektiv udbredelseshastighed for Mach-kegle (v > c). Returnerer c, hvis v <= c (punktkilde).
double effective_speed(double c, double v_bullet);

struct SolveResult {
  bool    ok;        // konvergeret til en løsning
  double  x, y;      // [m]
  double  t0;        // [s] tidspunkt hvor kilden "fyrede" (relativt til indgangstiderne)
  double  rms_s;     // RMS-residual [s] (0 når præcis bestemt, dvs. 3 sensorer)
  int     iters;
  uint8_t mask;      // anvendte sensorer
};

// Løs (x, y, t0) ud fra ankomsttider t[i] [s] (vilkårlig fælles nulpunkt) for sensorer i mask.
// Kræver mindst 3 sensorer. c = (effektiv) udbredelseshastighed [m/s].
// frame_half_x/y bruges til at vælge mellem tvetydige løsninger ved 3 sensorer.
SolveResult solve(const double t[4], uint8_t mask, const Geometry& g, double c);

// Ideelle ankomsttider for en kilde i (x, y) med t0 = 0.
void forward(const Geometry& g, double x, double y, double c, double t_out[4]);

// Seriebaseret estimat af c_eff (ADR-011): minimerer samlet residual over n skud (kun 4-sensor-skud
// bruges). times[k][i] = ankomsttid for skud k, sensor i. Returnerer c_eff, eller 0 hvis for lidt data.
double fit_speed_series(const double (*times)[4], const uint8_t* masks, int n, const Geometry& g,
                        double c_lo, double c_hi, double* out_total_rms = nullptr);

static inline int popcount4(uint8_t m) { return (m & 1) + ((m >> 1) & 1) + ((m >> 2) & 1) + ((m >> 3) & 1); }

}  // namespace tdoa
