// SPDX-License-Identifier: GPL-3.0-or-later
// sensors.cpp – DS18B20 (egen 1-Wire-implementering) og batterimåling. Kører på core 0.
#include "app.h"
#include "board_heltec_v3.h"
#include "pins_tx.h"

volatile float    g_temp_c = 15.0f;
volatile bool     g_temp_valid = false;
volatile bool     g_temp_override = false;
volatile uint16_t g_vbat_mV = 0;

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

// ---- 1-Wire (open drain: OUTPUT LOW = træk lav, INPUT = slip; ekstern 4k7 pull-up) ----
static inline void ow_low()     { pinMode(PIN_DS18B20, OUTPUT); digitalWrite(PIN_DS18B20, LOW); }
static inline void ow_release() { pinMode(PIN_DS18B20, INPUT); }

static bool ow_reset() {
  ow_low();
  delayMicroseconds(480);
  portENTER_CRITICAL(&s_mux);
  ow_release();
  delayMicroseconds(70);
  bool presence = digitalRead(PIN_DS18B20) == LOW;
  portEXIT_CRITICAL(&s_mux);
  delayMicroseconds(410);
  return presence;
}

static void ow_write_bit(bool b) {
  portENTER_CRITICAL(&s_mux);
  ow_low();
  delayMicroseconds(b ? 6 : 60);
  ow_release();
  portEXIT_CRITICAL(&s_mux);
  delayMicroseconds(b ? 64 : 10);
}

static bool ow_read_bit() {
  portENTER_CRITICAL(&s_mux);
  ow_low();
  delayMicroseconds(6);
  ow_release();
  delayMicroseconds(9);
  bool b = digitalRead(PIN_DS18B20);
  portEXIT_CRITICAL(&s_mux);
  delayMicroseconds(55);
  return b;
}

static void ow_write(uint8_t v) { for (int i = 0; i < 8; i++) ow_write_bit((v >> i) & 1); }
static uint8_t ow_read() { uint8_t v = 0; for (int i = 0; i < 8; i++) v |= (uint8_t)ow_read_bit() << i; return v; }

static uint8_t crc8(const uint8_t* d, int n) {
  uint8_t crc = 0;
  for (int i = 0; i < n; i++) {
    uint8_t in = d[i];
    for (int b = 0; b < 8; b++) {
      uint8_t mix = (crc ^ in) & 1;
      crc >>= 1;
      if (mix) crc ^= 0x8C;
      in >>= 1;
    }
  }
  return crc;
}

static bool ds_start_conversion() {
  if (!ow_reset()) return false;
  ow_write(0xCC);  // Skip ROM (én føler på bussen)
  ow_write(0x44);  // Convert T (12 bit: maks. 750 ms)
  return true;
}

static bool ds_read(float* out) {
  if (!ow_reset()) return false;
  ow_write(0xCC);
  ow_write(0xBE);  // Read Scratchpad
  uint8_t sp[9];
  for (int i = 0; i < 9; i++) sp[i] = ow_read();
  if (crc8(sp, 8) != sp[8]) return false;
  int16_t raw = (int16_t)((sp[1] << 8) | sp[0]);
  float t = raw / 16.0f;
  if (t < -55 || t > 125 || raw == 0x0550) return false;  // 85,0 °C = power-on-værdi
  *out = t;
  return true;
}

// ---- Batteri (V3.2: ADC_Ctrl HIGH aktiverer deleren) ----
static uint16_t read_vbat() {
  pinMode(PIN_ADC_CTRL, OUTPUT);
  digitalWrite(PIN_ADC_CTRL, ADC_CTRL_ENABLE);
  delay(5);
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(PIN_VBAT_ADC);
  digitalWrite(PIN_ADC_CTRL, ADC_CTRL_DISABLE);
  return (uint16_t)(sum / 8 * VBAT_DIVIDER);
}

static void sensors_task(void*) {
  for (;;) {
    bool ok = ds_start_conversion();
    vTaskDelay(pdMS_TO_TICKS(800));
    float t;
    if (ok && ds_read(&t)) {
      if (!g_temp_override) { g_temp_c = t; }
      g_temp_valid = true;
      g_status |= ST_TEMP_OK;
    } else {
      g_temp_valid = false;
      g_status &= ~ST_TEMP_OK;
    }
    g_vbat_mV = read_vbat();
    vTaskDelay(pdMS_TO_TICKS(4200));
  }
}

void sensors_begin() {
  analogReadResolution(12);
  ow_release();
  xTaskCreatePinnedToCore(sensors_task, "sensors", 3072, nullptr, 2, nullptr, 0);
}
