// SPDX-License-Identifier: GPL-3.0-or-later
// dac.cpp – MCP4725 tærskel-DAC på I2C bus 1 (Wire1). Ingen eksterne biblioteker.
// Ratiometrisk: VDD (3V3A) er reference, og VREF = 3V3A/2 → kode 2048 = VREF uanset forsyningen.
#include <Wire.h>
#include "app.h"
#include "pins_tx.h"

static bool s_ok = false;
static const float kVddNom_mV = 3300.0f;
// Hysterese-deleren (R07 10k / R08 1M) flytter komparatorens tærskel ca. 1 % (docs/09 §3.7)
static const float kHystDiv = 1.0e6f / (1.0e6f + 1.0e4f);

static bool write_code(uint16_t code) {
  if (code > 4095) code = 4095;
  Wire1.beginTransmission(MCP4725_ADDR);
  Wire1.write((uint8_t)((code >> 8) & 0x0F));  // fast mode, normal drift (PD=00)
  Wire1.write((uint8_t)(code & 0xFF));
  s_ok = Wire1.endTransmission() == 0;
  if (s_ok) g_status |= ST_DAC_OK; else g_status &= ~ST_DAC_OK;
  return s_ok;
}

bool dac_begin() {
  Wire1.begin(PIN_DAC_SDA, PIN_DAC_SCL, 400000);
  return dac_apply_threshold();
}

bool dac_set_mV(uint16_t mv) {
  float code = mv * 4096.0f / kVddNom_mV;
  return write_code((uint16_t)lroundf(code < 0 ? 0 : code));
}

bool dac_apply_threshold() {
  const float vref = kVddNom_mV / 2;
  float vth;
  if (g_cfg.polarity == 0) {
    // Negativ trigger: IN+ = VTH·k (udgang lav). Ønsket IN+ = VREF − ΔV.
    vth = (vref - g_cfg.thresh_mV) / kHystDiv;
  } else {
    // Positiv trigger: signal ses som sig·k på IN+, IN− = VTH. Trigger når sig > VREF + ΔV.
    vth = (vref + g_cfg.thresh_mV) * kHystDiv;
  }
  if (vth < 0) vth = 0;
  if (vth > kVddNom_mV) vth = kVddNom_mV;
  return dac_set_mV((uint16_t)lroundf(vth));
}
