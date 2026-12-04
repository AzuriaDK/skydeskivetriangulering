// SPDX-License-Identifier: GPL-3.0-or-later
// cli.cpp – seriel kommandolinje inkl. testtilstand (simulering uden hardware). 115200 baud.
#include <math.h>
#include "app.h"
#include "processor.h"
#include "solver.h"

using namespace tdoa;

static char s_line[128];
static size_t s_len = 0;

static void help() {
  Serial.println(F(
      "\n--- Skydeskive TX ---\n"
      "status                     status (temperatur, batteri, tilstand, c)\n"
      "cfg                        vis konfiguration\n"
      "set <nøgle> <værdi>        f.eks. set v 650 | set mode sub | set thresh 300 | set pol neg\n"
      "save | defaults            gem i NVS | gendan standard (husk save)\n"
      "arm | disarm               armér / afvæbn\n"
      "selftest                   testpuls på alle 4 kanaler\n"
      "autocal                    automatisk tærskel (kræver ro på banen)\n"
      "dac <mV>                   sæt DAC-udgang direkte (rå test; arm/cfg gendanner)\n"
      "temp <°C> | temp auto      manuel temperatur / brug DS18B20\n"
      "raw on|off                 udskriv rå capture-ticks\n"
      "--- testtilstand (ingen hardware nødvendig) ---\n"
      "sim <x_mm> <y_mm> [jitter_us]        simulér skud gennem solveren\n"
      "times <tA> <tB> <tC> <tD>            løs fra ankomsttider i µs ('-' = mangler)\n"
      "sweep [jitter_us] [step_mm]          fejlstatistik over hele skiven + hastighed\n"
      "chain <x_mm> <y_mm> [delay_ms]       simulér .22LR: mundingsknald + træf\n"
      "simtx <x_mm> <y_mm>                  send simuleret skud via LoRa (test af RX)\n"));
}

static ProcConfig cli_proc_cfg() {
  ProcConfig p;
  p.dx_m = g_cfg.mic_dx_mm / 1000.0;
  p.dy_m = g_cfg.mic_dy_mm / 1000.0;
  p.temp_c = g_temp_c;
  p.v_bullet = g_cfg.v_bullet;
  p.mode = g_cfg.mode;
  p.resid_limit_s = g_cfg.resid_limit_us * 1e-6;
  p.chain_ms = g_cfg.chain_ms;
  p.series_fit = false;
  return p;
}

static double gauss(double s) {  // Box-Muller
  if (s <= 0) return 0;
  double u1 = (esp_random() + 1.0) / 4294967297.0, u2 = (esp_random() + 1.0) / 4294967297.0;
  return s * sqrt(-2 * log(u1)) * cos(2 * M_PI * u2);
}

static void print_result(const Output& o, double x_true, double y_true, bool have_truth) {
  static const char* act[] = {"ingen (afvist)", "parkeret (Hold)", "SKUD", "MISS"};
  Serial.printf("  handling: %s\n", act[(int)o.action]);
  if (o.action == Action::EmitShot || o.action == Action::Hold || o.action == Action::None) {
    Serial.printf("  x=%.2f mm  y=%.2f mm  resid=%.3f µs  c=%.2f m/s  flags=0x%02X\n", o.x * 1000, o.y * 1000,
                  o.rms_s * 1e6, o.c_used, o.flags);
    if (have_truth)
      Serial.printf("  fejl: %.3f mm\n", 1000 * hypot(o.x - x_true, o.y - y_true));
  }
  if (o.action == Action::EmitMiss) Serial.printf("  årsag=%u\n", o.miss_reason);
}

static void cmd_sim(double xmm, double ymm, double jit_us) {
  Processor p;
  p.configure(cli_proc_cfg());
  Geometry g = geometry_from_dxdy(p.config().dx_m, p.config().dy_m);
  double spd = p.current_speed();
  Event e{};
  forward(g, xmm / 1000, ymm / 1000, spd, e.t);
  for (int i = 0; i < 4; i++) e.t[i] += gauss(jit_us * 1e-6);
  e.mask = 0x0F;
  e.now_ms = millis();
  Serial.printf("sim (%.1f, %.1f) mm, c=%.2f m/s, ankomst µs: A=%.2f B=%.2f C=%.2f D=%.2f\n", xmm, ymm, spd,
                e.t[0] * 1e6, e.t[1] * 1e6, e.t[2] * 1e6, e.t[3] * 1e6);
  uint32_t t0 = micros();
  Output o = p.on_event(e);
  uint32_t dt = micros() - t0;
  if (o.action == Action::Hold) o = p.poll(e.now_ms + p.config().chain_ms + 1);
  print_result(o, xmm / 1000, ymm / 1000, true);
  Serial.printf("  beregningstid: %lu µs\n", (unsigned long)dt);
}

static void cmd_times(char** tok, int n) {
  Event e{};
  e.mask = 0;
  for (int i = 0; i < 4 && i < n; i++) {
    if (tok[i][0] == '-' && tok[i][1] == 0) continue;
    e.t[i] = atof(tok[i]) * 1e-6;
    e.mask |= 1 << i;
  }
  e.now_ms = millis();
  Processor p;
  p.configure(cli_proc_cfg());
  Output o = p.on_event(e);
  if (o.action == Action::Hold) o = p.poll(e.now_ms + p.config().chain_ms + 1);
  print_result(o, 0, 0, false);
}

static void cmd_sweep(double jit_us, double step_mm) {
  Processor p;
  p.configure(cli_proc_cfg());
  Geometry g = geometry_from_dxdy(p.config().dx_m, p.config().dy_m);
  double spd = p.current_speed();
  double half = 0.75, sum2 = 0, mx = 0;
  int n = 0, fail = 0;
  uint32_t t0 = micros();
  for (double x = -half; x <= half + 1e-9; x += step_mm / 1000)
    for (double y = -half; y <= half + 1e-9; y += step_mm / 1000) {
      double t[4];
      forward(g, x, y, spd, t);
      for (int i = 0; i < 4; i++) t[i] += gauss(jit_us * 1e-6);
      SolveResult r = solve(t, 0x0F, g, spd);
      if (!r.ok) { fail++; continue; }
      double e = hypot(r.x - x, r.y - y);
      sum2 += e * e; mx = fmax(mx, e); n++;
    }
  uint32_t dt = micros() - t0;
  Serial.printf("sweep 1500x1500 mm, trin %.0f mm, jitter %.2f µs: n=%d rms=%.3f mm max=%.3f mm fejlede=%d\n",
                step_mm, jit_us, n, 1000 * sqrt(sum2 / fmax(1, n)), 1000 * mx, fail);
  Serial.printf("  gennemsnitlig beregningstid: %.0f µs pr. skud\n", (double)dt / fmax(1, n + fail));
}

static void cmd_chain(double xmm, double ymm, double delay_ms) {
  ProcConfig pc = cli_proc_cfg();
  pc.mode = MODE_SUBSONIC;
  Processor p;
  p.configure(pc);
  Geometry g = geometry_from_dxdy(pc.dx_m, pc.dy_m);
  double c = p.current_speed();
  Event knald{};
  for (int i = 0; i < 4; i++) knald.t[i] = gauss(5e-6);
  knald.mask = 0x0F;
  knald.now_ms = 1000;
  Serial.println("1) mundingsknald (plan bølge forfra):");
  print_result(p.on_event(knald), 0, 0, false);
  Event hit{};
  forward(g, xmm / 1000, ymm / 1000, c, hit.t);
  hit.mask = 0x0F;
  hit.now_ms = 1000 + (uint32_t)delay_ms;
  Serial.printf("2) træf %.0f ms senere:\n", delay_ms);
  Output o = p.on_event(hit);
  if (o.action == Action::Hold) {
    Serial.println("   (parkeret – venter på kædetimeout)");
    o = p.poll(hit.now_ms + pc.chain_ms + 1);
  }
  print_result(o, xmm / 1000, ymm / 1000, true);
}

static void execute(char* line) {
  char* tok[8];
  int n = 0;
  for (char* p = strtok(line, " \t"); p && n < 8; p = strtok(nullptr, " \t")) tok[n++] = p;
  if (n == 0) return;
  const char* c = tok[0];

  if (!strcmp(c, "help") || !strcmp(c, "?")) help();
  else if (!strcmp(c, "status")) {
    static const char* st[] = {"afvæbnet", "armeret", "capture", "lockout"};
    ProcConfig pc = cli_proc_cfg();
    Processor p; p.configure(pc);
    Serial.printf("tilstand=%s  skud=%u  temp=%.2f °C%s%s  vbat=%u mV  status=0x%02X\n",
                  st[(int)capture_state()], g_shot_no, g_temp_c, g_temp_valid ? "" : " (ingen føler)",
                  g_temp_override ? " (manuel)" : "", g_vbat_mV, g_status);
    Serial.printf("c(T)=%.2f m/s  model=%s  c brugt=%.2f m/s  timer=%lu Hz\n", speed_of_sound(g_temp_c),
                  p.is_supersonic() ? "overlyd (Mach-kegle)" : "underlyd (punktkilde)", p.current_speed(),
                  (unsigned long)capture_timer_hz());
  } else if (!strcmp(c, "cfg")) config_print(Serial);
  else if (!strcmp(c, "set") && n == 3) Serial.println(config_set(tok[1], tok[2]) ? "ok" : "ugyldig nøgle/værdi");
  else if (!strcmp(c, "save")) { config_save(); Serial.println("gemt"); }
  else if (!strcmp(c, "defaults")) { config_defaults(); config_changed(); Serial.println("standard indlæst (husk save)"); }
  else if (!strcmp(c, "arm")) { g_armed = true; dac_apply_threshold(); Serial.println("armeret"); }
  else if (!strcmp(c, "disarm")) { g_armed = false; Serial.println("afvæbnet"); }
  else if (!strcmp(c, "selftest")) {
    uint8_t m; float sp;
    bool ok = capture_selftest(&m, &sp);
    Serial.printf("selvtest: %s  kanaler=%c%c%c%c  spredning=%.2f µs\n", ok ? "OK" : "FEJL", (m & 1) ? 'A' : '-',
                  (m & 2) ? 'B' : '-', (m & 4) ? 'C' : '-', (m & 8) ? 'D' : '-', sp);
  } else if (!strcmp(c, "autocal")) { capture_autocal_start(); Serial.println("autocal startet (ca. 2 s pr. trin)"); }
  else if (!strcmp(c, "dac") && n == 2) Serial.println(dac_set_mV(atoi(tok[1])) ? "ok" : "DAC svarer ikke");
  else if (!strcmp(c, "temp") && n == 2) {
    if (!strcmp(tok[1], "auto")) { g_temp_override = false; Serial.println("temperatur fra DS18B20"); }
    else { g_temp_c = atof(tok[1]); g_temp_override = true; Serial.printf("temperatur sat til %.2f °C\n", g_temp_c); }
    g_cfg_version++;
  } else if (!strcmp(c, "raw") && n == 2) g_raw_print = !strcmp(tok[1], "on");
  else if (!strcmp(c, "sim") && n >= 3) cmd_sim(atof(tok[1]), atof(tok[2]), n > 3 ? atof(tok[3]) : 0);
  else if (!strcmp(c, "times") && n >= 5) cmd_times(&tok[1], n - 1);
  else if (!strcmp(c, "sweep")) cmd_sweep(n > 1 ? atof(tok[1]) : 0.5, n > 2 ? atof(tok[2]) : 50);
  else if (!strcmp(c, "chain") && n >= 3) cmd_chain(atof(tok[1]), atof(tok[2]), n > 3 ? atof(tok[3]) : 5);
  else if (!strcmp(c, "simtx") && n >= 3) {
    double t[4];
    Geometry g = geometry_from_dxdy(g_cfg.mic_dx_mm / 1000.0, g_cfg.mic_dy_mm / 1000.0);
    forward(g, atof(tok[1]) / 1000, atof(tok[2]) / 1000, speed_of_sound(g_temp_c), t);
    uint16_t sn = ++g_shot_no;
    radio_send_shot(sn, atof(tok[1]) / 1000, atof(tok[2]) / 1000, t, 0x0F, 0, 0);
    Serial.printf("simuleret skud #%u lagt i LoRa-kø\n", sn);
  } else Serial.println("ukendt kommando – skriv 'help'");
}

void cli_poll() {
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\r') continue;
    if (ch == '\n') {
      s_line[s_len] = 0;
      if (s_len) execute(s_line);
      s_len = 0;
      Serial.print("> ");
    } else if (s_len < sizeof(s_line) - 1) s_line[s_len++] = ch;
  }
}
