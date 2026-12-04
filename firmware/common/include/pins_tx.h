// SPDX-License-Identifier: GPL-3.0-or-later
// pins_tx.h – skiveenhed (TX). Dokumentation: docs/02-pinout.md §2
#pragma once
#include "board_heltec_v3.h"

// --- Komparatorudgange → MCPWM capture ---
// Gruppe 0: CAP0=A, CAP1=B, CAP2=C
// Gruppe 1: CAP0=D, CAP1=A (krydsreference til offset mellem grupperne)
#define PIN_CMP_A   4   // Mic A, øverst venstre
#define PIN_CMP_B   5   // Mic B, øverst højre
#define PIN_CMP_C   6   // Mic C, nederst højre
#define PIN_CMP_D   7   // Mic D, nederst venstre

// --- Temperatur ---
#define PIN_DS18B20 38  // 1-Wire, 4,7 kΩ pull-up

// --- Tærskel-DAC MCP4725 på I2C bus 1 (Wire1) ---
#define PIN_DAC_SDA 41
#define PIN_DAC_SCL 42
#define MCP4725_ADDR 0x60   // 0x60/0x61 (A0) – 0x62/0x63 på visse varianter

// --- Valgfrie ---
#define PIN_TEST_INJ 39     // selvtest-puls til AFE
#define PIN_AFE_EN   40     // AFE-forsyning til/fra (P-FET)

// Reserve: 2 (ADC1 – kabel/bias-detektion), 33, 34, 47, 48

// --- Standardgeometri (docs/07-mekanik-og-mikrofonplacering.md) ---
#define MIC_DX_DEFAULT_MM 1600   // mikrofonkvadrat, centrum til centrum
#define MIC_DY_DEFAULT_MM 1600
