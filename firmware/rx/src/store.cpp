// SPDX-License-Identifier: GPL-3.0-or-later
// store.cpp – skud i RAM (aktuel serie), log i LittleFS (CSV), indstillinger i NVS
#include <LittleFS.h>
#include <Preferences.h>
#include "rx_app.h"

static const int kMaxShots = 200;            // pr. serie i RAM (ældre skud ligger i CSV-loggen)
static ShotRec s_shots[kMaxShots];
static int s_n = 0;
static uint16_t s_series = 1;
static TargetStatus s_status;
static TargetCfg s_cfg;
static String s_ui;
static int64_t s_epoch_offset = 0;           // epoch − millis()/1000
static SemaphoreHandle_t s_mx;
static Preferences prefs;
static const char* LOG = "/shots.csv";

struct Lock { Lock() { xSemaphoreTake(s_mx, portMAX_DELAY); } ~Lock() { xSemaphoreGive(s_mx); } };

void store_begin() {
  s_mx = xSemaphoreCreateMutex();
  if (!LittleFS.begin(true)) Serial.println("LittleFS kunne ikke monteres");
  prefs.begin("skydeskive", false);
  s_series = prefs.getUShort("series", 1);
  if (prefs.getBytesLength("cfg") == sizeof(TargetCfg)) prefs.getBytes("cfg", &s_cfg, sizeof(s_cfg));
  s_ui = prefs.getString("ui", "");
}

static void log_append(const ShotRec& s) {
  if (LittleFS.exists(LOG)) {
    File f = LittleFS.open(LOG, "r");
    size_t sz = f.size();
    f.close();
    if (sz > 1024 * 1024) { LittleFS.remove("/shots_old.csv"); LittleFS.rename(LOG, "/shots_old.csv"); }
  }
  bool fresh = !LittleFS.exists(LOG);
  File f = LittleFS.open(LOG, "a");
  if (!f) return;
  if (fresh) f.println("epoch;serie;skud;x_mm;y_mm;sensorer;flags;residual_us;temp_C;vbat_mV;rssi_dBm;snr_dB;dtB_us;dtC_us;dtD_us");
  f.printf("%lu;%u;%u;%.1f;%.1f;%u;%u;%.1f;%.2f;%u;%d;%.2f;%.2f;%.2f;%.2f\n", (unsigned long)s.epoch, s_series,
           s.shot_no, s.x01 / 10.0, s.y01 / 10.0, s.mask, s.flags, s.resid01 / 10.0, s.temp_cC / 100.0, s.vbat_mV,
           s.rssi, s.snr_q4 / 4.0, s.dt[0] * 0.25, s.dt[1] * 0.25, s.dt[2] * 0.25);
  f.close();
}

void store_add_shot(const ShotRec& s) {
  {
    Lock l;
    if (s_n == kMaxShots) { memmove(s_shots, s_shots + 1, sizeof(ShotRec) * (kMaxShots - 1)); s_n--; }
    s_shots[s_n++] = s;
  }
  log_append(s);
}

uint16_t store_series() { return s_series; }
uint16_t store_count() { Lock l; return s_n; }

void store_new_series() {
  Lock l;
  s_n = 0;
  s_series++;
  prefs.putUShort("series", s_series);
}

bool store_last_shot(ShotRec* out) { Lock l; if (!s_n) return false; *out = s_shots[s_n - 1]; return true; }
void store_set_status(const TargetStatus& st) { Lock l; s_status = st; }
TargetStatus store_status() { Lock l; return s_status; }
TargetCfg store_cfg() { Lock l; return s_cfg; }
void store_set_cfg(const TargetCfg& c) { { Lock l; s_cfg = c; } prefs.putBytes("cfg", &c, sizeof(c)); }
String store_ui() { Lock l; return s_ui; }
void store_set_ui(const String& j) { { Lock l; s_ui = j; } prefs.putString("ui", j); }
void store_set_time(uint32_t epoch) { s_epoch_offset = (int64_t)epoch - millis() / 1000; }
uint32_t store_epoch_now() { return s_epoch_offset ? (uint32_t)(s_epoch_offset + millis() / 1000) : 0; }

void store_wifi_get(String& ssid, String& pass) { ssid = prefs.getString("ssid", ""); pass = prefs.getString("pass", ""); }
void store_wifi_set(const String& ssid, const String& pass) { prefs.putString("ssid", ssid); prefs.putString("pass", pass); }

static void shot_arr(String& o, const ShotRec& s) {
  char b[128];
  snprintf(b, sizeof b, "[%u,%d,%d,%d,%d,%d,%u,%u,%u,%d,%u,%d,%d,%lu]", s.shot_no, s.x01, s.y01, s.dt[0], s.dt[1],
           s.dt[2], s.mask, s.flags, s.resid01, s.temp_cC, s.vbat_mV, s.rssi, s.snr_q4, (unsigned long)s.epoch);
  o += b;
}

String store_shot_json(const ShotRec& s) {
  String o = "{\"t\":\"shot\",\"s\":";
  shot_arr(o, s);
  o += "}";
  return o;
}

String store_cfg_json() {
  TargetCfg c = store_cfg();
  char b[200];
  snprintf(b, sizeof b, "{\"thresh\":%u,\"v\":%u,\"lockout\":%u,\"window\":%u,\"dx\":%u,\"dy\":%u,\"power\":%d,\"mode\":%u}",
           c.thresh_mV, c.v_bullet, c.lockout_ms, c.window_ms, c.dx_mm, c.dy_mm, c.power, c.mode);
  return b;
}

String store_hello_json(const String& wifi_json) {
  String o;
  o.reserve(512 + s_n * 64);
  o = "{\"t\":\"hello\",\"series\":";
  o += s_series;
  o += ",\"cfg\":" + store_cfg_json();
  o += ",\"wifi\":" + wifi_json;
  String ui = store_ui();
  if (ui.length()) o += ",\"ui\":" + ui;
  TargetStatus st = store_status();
  if (st.valid) {
    char b[220];
    snprintf(b, sizeof b, ",\"hb\":{\"vbat\":%u,\"temp\":%d,\"thresh\":%u,\"status\":%u,\"up\":%lu,\"arssi\":%d,"
             "\"asnr\":%d,\"rssi\":%d,\"snr\":%d,\"age\":%lu}", st.vbat_mV, st.temp_cC, st.thresh_mV, st.status,
             (unsigned long)st.uptime_s, st.ack_rssi, st.ack_snr_q4, st.rssi, st.snr_q4,
             (unsigned long)(millis() - st.rx_ms));
    o += b;
  }
  o += ",\"shots\":[";
  {
    Lock l;
    for (int i = 0; i < s_n; i++) { if (i) o += ","; shot_arr(o, s_shots[i]); }
  }
  o += "]}";
  return o;
}
