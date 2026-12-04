// SPDX-License-Identifier: GPL-3.0-or-later
// app.h – fælles tilstand mellem modulerne på skiveenheden (TX)
#pragma once
#include <Arduino.h>
#include "protocol.h"

struct TxConfig {
  uint8_t  node_id        = 1;
  uint16_t thresh_mV      = 300;    // ΔV mellem VREF og tærskel (se docs/09 §3.8)
  uint16_t v_bullet       = 0;      // m/s ved skiven, 0 = ukendt/underlyd
  uint16_t lockout_ms     = 1000;   // efter gyldigt skud
  uint8_t  window_ms      = 8;      // capture-vindue
  uint16_t mic_dx_mm      = 1600;
  uint16_t mic_dy_mm      = 1600;
  int8_t   tx_power_dBm   = LORA_TX_DBM_DEF;
  uint8_t  mode           = MODE_AUTO;
  uint8_t  polarity       = 0;      // 0 = negativ trigger (SJ 1-2, standard), 1 = positiv (SJ 2-3)
  uint16_t rearm_ms       = 2;      // efter afvist hændelse
  uint16_t chain_ms       = 80;     // underlyd: ventetid på træf efter mundingsknald
  uint16_t resid_limit_us = 20;
  bool     arm_at_boot    = true;
};

extern TxConfig          g_cfg;
extern volatile uint32_t g_cfg_version;   // øges ved ændring → capture-task genindlæser
extern volatile bool     g_armed;
extern volatile float    g_temp_c;        // seneste temperatur (DS18B20 eller manuel)
extern volatile bool     g_temp_valid;
extern volatile bool     g_temp_override; // manuel temperatur sat via CLI
extern volatile uint16_t g_vbat_mV;
extern volatile uint16_t g_shot_no;
extern volatile uint8_t  g_status;        // StatusBits (protocol.h)
extern volatile bool     g_raw_print;     // rå capture-data på seriel
extern volatile bool     g_series_reset;  // anmod capture-task om at nulstille c_eff-serie

// config.cpp
void config_load();
void config_save();
void config_defaults();
void config_print(Print& out);
bool config_set(const char* key, const char* value);   // true = ok
void config_changed();                                  // øger g_cfg_version + opdaterer DAC

// dac.cpp
bool dac_begin();
bool dac_apply_threshold();          // ud fra g_cfg.thresh_mV og g_cfg.polarity
bool dac_set_mV(uint16_t mv);        // absolut spænding (rå test)

// sensors.cpp
void sensors_begin();

// capture.cpp
enum class CapState : uint8_t { Disarmed, Armed, Capturing, Lockout };
bool     capture_begin();            // kaldes fra core 1
CapState capture_state();
uint32_t capture_idle_ms();          // ms siden sidste aktivitet
uint32_t capture_lockout_left_ms();
bool     capture_pending();          // underlyd: hændelse parkeret
void     capture_set_blank(bool on); // under LoRa-TX
bool     capture_selftest(uint8_t* ok_mask, float* spread_us);
void     capture_autocal_start();    // asynkron
bool     capture_autocal_running();
uint32_t capture_timer_hz();

// radio_link.cpp
bool radio_begin();
void radio_send_shot(uint16_t shot_no, float x_m, float y_m, const double t[4], uint8_t mask, uint8_t flags,
                     float rms_s);
void radio_send_miss(uint16_t shot_no, uint8_t mask, uint8_t reason);
void radio_request_heartbeat();

// cli.cpp
void cli_poll();
