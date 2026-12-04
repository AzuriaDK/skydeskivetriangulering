// SPDX-License-Identifier: GPL-3.0-or-later
// solver.cpp – TDoA-solver: lineær startløsning + Levenberg-Marquardt (Gauss-Newton med dæmpning)
#include "solver.h"
#include <math.h>

namespace tdoa {

Geometry geometry_from_dxdy(double dx, double dy) {
  Geometry g;
  g.mic[0] = {-dx / 2, +dy / 2};  // A
  g.mic[1] = {+dx / 2, +dy / 2};  // B
  g.mic[2] = {+dx / 2, -dy / 2};  // C
  g.mic[3] = {-dx / 2, -dy / 2};  // D
  return g;
}

double speed_of_sound(double T) { return 331.3 + 0.606 * T; }

double effective_speed(double c, double v) {
  if (v <= c * 1.001) return c;
  double k = c / v;
  return c / sqrt(1.0 - k * k);
}

void forward(const Geometry& g, double x, double y, double c, double t[4]) {
  for (int i = 0; i < 4; i++) t[i] = hypot(x - g.mic[i].x, y - g.mic[i].y) / c;
}

// ---- små lineære hjælpere -------------------------------------------------------------
static bool solve3(double A[3][3], const double b[3], double out[3]) {
  double det = A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1]) -
               A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0]) +
               A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
  if (fabs(det) < 1e-18) return false;
  for (int k = 0; k < 3; k++) {
    double M[3][3];
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++) M[i][j] = (j == k) ? b[i] : A[i][j];
    double dk = M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) -
                M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) +
                M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
    out[k] = dk / det;
  }
  return true;
}

// Lineær (Chan-agtig) startløsning for 4 sensorer. Ukendte: x, y, r0 = afstand til referencesensor.
static bool linear_init(const double t[4], const Geometry& g, double c, double& x, double& y) {
  const Vec2& M0 = g.mic[0];
  double A[3][3], b[3];
  for (int i = 1; i < 4; i++) {
    const Vec2& Mi = g.mic[i];
    double di = c * (t[i] - t[0]);
    A[i - 1][0] = 2 * (Mi.x - M0.x);
    A[i - 1][1] = 2 * (Mi.y - M0.y);
    A[i - 1][2] = 2 * di;
    b[i - 1] = (Mi.x * Mi.x + Mi.y * Mi.y) - (M0.x * M0.x + M0.y * M0.y) - di * di;
  }
  double s[3];
  if (!solve3(A, b, s)) return false;
  if (!isfinite(s[0]) || !isfinite(s[1])) return false;
  x = s[0];
  y = s[1];
  return true;
}

// Levenberg-Marquardt på parametre (x, y, s = c·t0) [m]. Residualer i meter.
static SolveResult refine(const double t[4], uint8_t mask, const Geometry& g, double c, double x, double y) {
  SolveResult r{};
  r.mask = mask;
  // startgæt for s: gennemsnit af c·t_i − d_i
  double s = 0;
  int n = 0;
  for (int i = 0; i < 4; i++)
    if (mask & (1 << i)) { s += c * t[i] - hypot(x - g.mic[i].x, y - g.mic[i].y); n++; }
  s /= n;

  double lambda = 1e-3;
  auto cost = [&](double xx, double yy, double ss) {
    double e = 0;
    for (int i = 0; i < 4; i++)
      if (mask & (1 << i)) {
        double ri = c * t[i] - (ss + hypot(xx - g.mic[i].x, yy - g.mic[i].y));
        e += ri * ri;
      }
    return e;
  };
  double E = cost(x, y, s);
  int it;
  for (it = 0; it < 50; it++) {
    double JtJ[3][3] = {{0}}, Jtr[3] = {0};
    for (int i = 0; i < 4; i++) {
      if (!(mask & (1 << i))) continue;
      double dx = x - g.mic[i].x, dy = y - g.mic[i].y;
      double d = hypot(dx, dy);
      if (d < 1e-6) d = 1e-6;
      double ri = c * t[i] - (s + d);
      double J[3] = {-dx / d, -dy / d, -1.0};  // ∂r/∂(x,y,s)
      for (int a = 0; a < 3; a++) {
        Jtr[a] += J[a] * ri;
        for (int bb = 0; bb < 3; bb++) JtJ[a][bb] += J[a] * J[bb];
      }
    }
    double step[3];
    bool accepted = false;
    for (int tries = 0; tries < 10; tries++) {
      double A[3][3];
      double rhs[3] = {-Jtr[0], -Jtr[1], -Jtr[2]};
      for (int a = 0; a < 3; a++)
        for (int bb = 0; bb < 3; bb++) A[a][bb] = JtJ[a][bb] + (a == bb ? lambda * (JtJ[a][a] + 1e-9) : 0);
      if (!solve3(A, rhs, step)) { lambda *= 10; continue; }
      double En = cost(x + step[0], y + step[1], s + step[2]);
      if (En <= E) {
        x += step[0]; y += step[1]; s += step[2];
        E = En;
        lambda = fmax(lambda * 0.3, 1e-9);
        accepted = true;
        break;
      }
      lambda *= 10;
    }
    if (!accepted) break;
    if (fabs(step[0]) + fabs(step[1]) < 1e-7) { it++; break; }
  }
  r.ok = isfinite(x) && isfinite(y) && fabs(x) < 50 && fabs(y) < 50;
  r.x = x;
  r.y = y;
  r.t0 = s / c;
  int m = popcount4(mask);
  r.rms_s = sqrt(E / m) / c;
  r.iters = it;
  return r;
}

SolveResult solve(const double t[4], uint8_t mask, const Geometry& g, double c) {
  SolveResult best{};
  best.ok = false;
  best.mask = mask;
  if (popcount4(mask) < 3) return best;

  // Kandidat-startpunkter: lineær løsning (kun 4 sensorer) + centrum + 4 kvadranter + nærmeste sensor
  double hx = fabs(g.mic[1].x - g.mic[0].x) / 2, hy = fabs(g.mic[0].y - g.mic[3].y) / 2;
  double starts[8][2];
  int ns = 0;
  double lx, ly;
  if (mask == 0x0F && linear_init(t, g, c, lx, ly) && fabs(lx) < 5 * hx && fabs(ly) < 5 * hy) {
    starts[ns][0] = lx; starts[ns][1] = ly; ns++;
  }
  starts[ns][0] = 0; starts[ns][1] = 0; ns++;
  const double q[4][2] = {{-0.5, 0.5}, {0.5, 0.5}, {0.5, -0.5}, {-0.5, -0.5}};
  for (int k = 0; k < 4; k++) { starts[ns][0] = q[k][0] * hx; starts[ns][1] = q[k][1] * hy; ns++; }
  // nærmeste sensor (første ankomst)
  int first = -1;
  for (int i = 0; i < 4; i++)
    if ((mask & (1 << i)) && (first < 0 || t[i] < t[first])) first = i;
  starts[ns][0] = 0.7 * g.mic[first].x; starts[ns][1] = 0.7 * g.mic[first].y; ns++;

  // Vælg: laveste residual; ved (næsten) lige residual foretrækkes løsning inden for rammen
  double best_score = 1e300;
  for (int k = 0; k < ns; k++) {
    SolveResult r = refine(t, mask, g, c, starts[k][0], starts[k][1]);
    if (!r.ok) continue;
    bool inside = fabs(r.x) <= hx * 1.1 && fabs(r.y) <= hy * 1.1;
    double score = r.rms_s + (inside ? 0 : 1e-6);  // 1 µs straf uden for rammen
    if (score < best_score) { best_score = score; best = r; }
    // Hurtig vej (vigtigt på ESP32, hvor double er software-emuleret): 4 sensorer, lineær start
    // konvergeret inden for rammen med lille residual → ingen grund til flere startpunkter.
    if (k == 0 && mask == 0x0F && inside && r.rms_s < 2e-6) break;
  }
  return best;
}

double fit_speed_series(const double (*times)[4], const uint8_t* masks, int n, const Geometry& g,
                        double c_lo, double c_hi, double* out_total_rms) {
  int usable = 0;
  for (int k = 0; k < n; k++) if (masks[k] == 0x0F) usable++;
  if (usable < 3) return 0;
  auto total = [&](double c) {
    double e = 0;
    for (int k = 0; k < n; k++) {
      if (masks[k] != 0x0F) continue;
      SolveResult r = solve(times[k], 0x0F, g, c);
      double rr = r.ok ? r.rms_s : 1e-3;
      e += rr * rr;
    }
    return e;
  };
  // Grov skanning (finder det globale minimum) + gyldent snit
  const int N = 24;
  double bestc = c_lo, beste = 1e300;
  for (int i = 0; i <= N; i++) {
    double c = c_lo + (c_hi - c_lo) * i / N;
    double e = total(c);
    if (e < beste) { beste = e; bestc = c; }
  }
  double step = (c_hi - c_lo) / N;
  double a = fmax(c_lo, bestc - step), b = fmin(c_hi, bestc + step);
  const double gr = 0.6180339887498949;
  double c1 = b - gr * (b - a), c2 = a + gr * (b - a);
  double f1 = total(c1), f2 = total(c2);
  for (int i = 0; i < 40; i++) {
    if (f1 < f2) { b = c2; c2 = c1; f2 = f1; c1 = b - gr * (b - a); f1 = total(c1); }
    else         { a = c1; c1 = c2; f1 = f2; c2 = a + gr * (b - a); f2 = total(c2); }
  }
  double c = (a + b) / 2;
  if (out_total_rms) *out_total_rms = sqrt(total(c) / usable);
  return c;
}

}  // namespace tdoa
