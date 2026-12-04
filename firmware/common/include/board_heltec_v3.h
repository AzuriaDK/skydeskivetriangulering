// SPDX-License-Identifier: GPL-3.0-or-later
// board_heltec_v3.h – interne pins på Heltec WiFi LoRa 32 V3 / V3.1 / V3.2
// IKKE kompatibel med Heltec V4. Dokumentation: docs/02-pinout.md
#pragma once

// Sæt til 30 (V3.0), 31 (V3.1) eller 32 (V3.2) – står trykt på printet.
#ifndef HELTEC_V3_REV
#define HELTEC_V3_REV 32
#endif

// --- SX1262 (FSPI) ---
#define PIN_LORA_NSS    8
#define PIN_LORA_SCK    9
#define PIN_LORA_MOSI  10
#define PIN_LORA_MISO  11
#define PIN_LORA_RST   12
#define PIN_LORA_BUSY  13
#define PIN_LORA_DIO1  14

// --- OLED SSD1306 128x64, I2C bus 0, adresse 0x3C ---
#define PIN_OLED_SDA   17
#define PIN_OLED_SCL   18
#define PIN_OLED_RST   21

// --- Strøm / diverse ---
#define PIN_VEXT_CTRL  36   // LOW = Vext tændt (OLED-forsyning)
#define PIN_LED        35
#define PIN_PRG_BTN     0   // strapping – kun knap efter boot
#define PIN_VBAT_ADC    1   // ADC1_CH0, deler 390k/100k
#define PIN_ADC_CTRL   37
#define VBAT_DIVIDER   4.9f

#if HELTEC_V3_REV >= 31
  #define ADC_CTRL_ENABLE  HIGH
  #define ADC_CTRL_DISABLE LOW
#else
  #define ADC_CTRL_ENABLE  LOW
  #define ADC_CTRL_DISABLE HIGH
#endif

// --- Må ikke bruges eksternt ---
// Strapping: 0, 3, 45, 46 · USB: 19, 20 · Flash/PSRAM: 26-32 · UART0: 43, 44
