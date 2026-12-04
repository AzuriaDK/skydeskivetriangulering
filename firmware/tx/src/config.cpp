// SPDX-License-Identifier: GPL-3.0-or-later
// config.cpp – konfiguration i NVS (Preferences) + nøgle/værdi-redigering fra CLI/LoRa
#include <Preferences.h>
#include "app.h"

TxConfig          g_cfg;
volatile uint32_t g_cfg_version = 1;

static Preferences prefs;
static const char* NS = "skydeskive";

void config_defaults() { g_cfg = TxConfig(); }

void config_load() {
  config_defaults();
  prefs.begin(NS, true);
  if (prefs.getBytesLength("cfg") == sizeof(TxConfig)) prefs.getBytes("cfg", &g_cfg, sizeof(TxConfig));
  prefs.end();
  g_cfg_version++;
}

// NB: NVS-skrivning standser flash-cachen kortvarigt. Capture-ISR'en er ikke IRAM-sikker i den
// prækompilerede Arduino-kerne, så den kan forsinkes – men tælleren er låst i hardware, så det
// påvirker ikke nøjagtigheden. Gem helst i lockout eller afvæbnet.
void config_save() {
  prefs.begin(NS, false);
  prefs.putBytes("cfg", &g_cfg, sizeof(TxConfig));
  prefs.end();
}

void config_changed() {
  g_cfg_version++;
  dac_apply_threshold();
}

void config_print(Print& o) {
  static const char* modes[] = {"auto", "super", "sub"};
  o.printf("node     %u\n", g_cfg.node_id);
  o.printf("thresh   %u mV (ΔV fra VREF)\n", g_cfg.thresh_mV);
  o.printf("pol      %s\n", g_cfg.polarity ? "pos" : "neg");
  o.printf("mode     %s\n", modes[g_cfg.mode < 3 ? g_cfg.mode : 0]);
  o.printf("v        %u m/s\n", g_cfg.v_bullet);
  o.printf("lockout  %u ms\n", g_cfg.lockout_ms);
  o.printf("window   %u ms\n", g_cfg.window_ms);
  o.printf("rearm    %u ms\n", g_cfg.rearm_ms);
  o.printf("chain    %u ms\n", g_cfg.chain_ms);
  o.printf("resid    %u us\n", g_cfg.resid_limit_us);
  o.printf("dx       %u mm\n", g_cfg.mic_dx_mm);
  o.printf("dy       %u mm\n", g_cfg.mic_dy_mm);
  o.printf("power    %d dBm\n", g_cfg.tx_power_dBm);
  o.printf("autoarm  %u\n", g_cfg.arm_at_boot);
}

static bool in_range(long v, long lo, long hi) { return v >= lo && v <= hi; }

bool config_set(const char* k, const char* s) {
  long v = strtol(s, nullptr, 10);
  if (!strcmp(k, "node") && in_range(v, 1, 254)) g_cfg.node_id = v;
  else if (!strcmp(k, "thresh") && in_range(v, 5, 1600)) g_cfg.thresh_mV = v;
  else if (!strcmp(k, "pol")) {
    if (!strcmp(s, "neg")) g_cfg.polarity = 0; else if (!strcmp(s, "pos")) g_cfg.polarity = 1; else return false;
  } else if (!strcmp(k, "mode")) {
    if (!strcmp(s, "auto")) g_cfg.mode = MODE_AUTO;
    else if (!strcmp(s, "super")) g_cfg.mode = MODE_SUPERSONIC;
    else if (!strcmp(s, "sub")) g_cfg.mode = MODE_SUBSONIC;
    else return false;
  } else if (!strcmp(k, "v") && in_range(v, 0, 1500)) g_cfg.v_bullet = v;
  else if (!strcmp(k, "lockout") && in_range(v, 200, 3000)) g_cfg.lockout_ms = v;
  else if (!strcmp(k, "window") && in_range(v, 4, 15)) g_cfg.window_ms = v;
  else if (!strcmp(k, "rearm") && in_range(v, 1, 100)) g_cfg.rearm_ms = v;
  else if (!strcmp(k, "chain") && in_range(v, 10, 500)) g_cfg.chain_ms = v;
  else if (!strcmp(k, "resid") && in_range(v, 2, 500)) g_cfg.resid_limit_us = v;
  else if (!strcmp(k, "dx") && in_range(v, 300, 5000)) g_cfg.mic_dx_mm = v;
  else if (!strcmp(k, "dy") && in_range(v, 300, 5000)) g_cfg.mic_dy_mm = v;
  else if (!strcmp(k, "power") && in_range(v, -9, 22)) g_cfg.tx_power_dBm = v;
  else if (!strcmp(k, "autoarm") && in_range(v, 0, 1)) g_cfg.arm_at_boot = v;
  else return false;
  config_changed();
  return true;
}
