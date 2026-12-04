// SPDX-License-Identifier: GPL-3.0-or-later
// Skydeskivetriangulering – skiveenhed (TX)
// Heltec WiFi LoRa 32 V3.2 · MCPWM capture · TDoA-solver · LoRa (RadioLib)
// Dokumentation: docs/10-fase3-firmware-tx.md
#include <WiFi.h>
#include "app.h"
#include "board_heltec_v3.h"
#include "pins_tx.h"

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\n=== Skydeskive TX (Fase 3) ===");

  // Støjkilder fra: Wi-Fi, BT og OLED (ADR-007)
  WiFi.mode(WIFI_OFF);
  btStop();
  pinMode(PIN_VEXT_CTRL, OUTPUT);
  digitalWrite(PIN_VEXT_CTRL, HIGH);  // Vext (OLED) slukket

  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);
  pinMode(PIN_TEST_INJ, OUTPUT);
  digitalWrite(PIN_TEST_INJ, LOW);
  pinMode(PIN_AFE_EN, OUTPUT);
  digitalWrite(PIN_AFE_EN, LOW);      // AFE tændt (kun relevant hvis Q1 er monteret)

  config_load();
  if (!dac_begin()) Serial.println("ADVARSEL: MCP4725 svarer ikke (I2C 0x60 på GPIO41/42)");
  sensors_begin();
  if (!radio_begin()) Serial.println("ADVARSEL: LoRa ikke startet");

  // Capture skal initialiseres fra core 1 (setup() kører på core 1) – se capture.cpp
  if (!capture_begin()) Serial.println("FEJL: MCPWM capture kunne ikke startes");

  delay(1200);  // første temperaturmåling
  uint8_t m; float sp;
  bool st = capture_selftest(&m, &sp);
  Serial.printf("Selvtest ved opstart: %s (kanaler 0x%X, spredning %.2f µs)\n", st ? "OK" : "FEJL", m, sp);

  g_armed = g_cfg.arm_at_boot;
  Serial.printf("%s. Skriv 'help' for kommandoer.\n> ", g_armed ? "Armeret" : "Afvæbnet");
  radio_request_heartbeat();
}

void loop() {
  cli_poll();
  delay(10);
}
