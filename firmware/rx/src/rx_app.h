// SPDX-License-Identifier: GPL-3.0-or-later
// rx_app.h – fælles tilstand for basestationen (RX)
#pragma once
#include <Arduino.h>
#include "protocol.h"

struct ShotRec {             // ét modtaget skud (rå data fra PktShot + modtageinfo)
  uint16_t shot_no;
  int16_t  x01, y01;         // 0,1 mm (TX's egen beregning)
  int16_t  dt[3];            // 0,25 µs
  uint8_t  mask, flags;
  uint16_t resid01;          // 0,1 µs
  int16_t  temp_cC;
  uint16_t vbat_mV;
  int16_t  rssi;             // dBm (uplink)
  int8_t   snr_q4;
  uint32_t epoch;            // Unix-tid (fra browserens ur), 0 = ukendt
};

struct TargetStatus {        // seneste heartbeat
  bool     valid = false;
  uint32_t rx_ms = 0;
  uint16_t vbat_mV = 0;
  int16_t  temp_cC = 0;
  uint16_t thresh_mV = 0;
  uint8_t  status = 0;
  uint32_t uptime_s = 0;
  int8_t   ack_rssi = 0, ack_snr_q4 = 0;
  int16_t  rssi = 0;
  int8_t   snr_q4 = 0;
};

struct TargetCfg {           // seneste konfiguration sendt til skiven (spejles i web-UI)
  uint16_t thresh_mV = 300, v_bullet = 0, lockout_ms = 1000, dx_mm = 1600, dy_mm = 1600;
  uint8_t  window_ms = 8, mode = MODE_AUTO;
  int8_t   power = LORA_TX_DBM_DEF;
};

// store.cpp
void     store_begin();
void     store_add_shot(const ShotRec& s);
uint16_t store_series();
void     store_new_series();
void     store_set_status(const TargetStatus& st);
TargetStatus store_status();
TargetCfg store_cfg();
void     store_set_cfg(const TargetCfg& c);
String   store_ui();                          // rå JSON fra browseren
void     store_set_ui(const String& json);
void     store_set_time(uint32_t epoch);
uint32_t store_epoch_now();
String   store_hello_json(const String& wifi_json);
String   store_shot_json(const ShotRec& s);   // {"t":"shot","s":[...]}
String   store_cfg_json();
bool     store_last_shot(ShotRec* out);
uint16_t store_count();
void     store_wifi_get(String& ssid, String& pass);
void     store_wifi_set(const String& ssid, const String& pass);

// lora_rx.cpp
bool lora_begin();
void lora_send_config(const TargetCfg& c);
void lora_send_cmd(uint8_t cmd, uint8_t arg = 0);
int  lora_last_rssi();

// web.cpp
void   web_begin();
void   web_broadcast(const String& json);
size_t web_clients();
String web_wifi_json();
bool   web_is_sta();
String web_ip();
void   web_cleanup();

// oled.cpp
void oled_begin();
void oled_update();   // markér til gentegning (kan kaldes fra alle tasks)
void oled_draw();     // tegn (kun fra loop())
void oled_toggle();
