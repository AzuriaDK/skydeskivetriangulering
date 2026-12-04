// SPDX-License-Identifier: GPL-3.0-or-later
// Skydeskivetriangulering – basestation (RX)
// Heltec WiFi LoRa 32 V3.2 · LoRa-modtager · Wi-Fi (UniFi/AP) · web-UI med WebSockets
// Dokumentation: docs/11-fase4-rx-og-webui.md
#include <WiFi.h>
#include "board_heltec_v3.h"
#include "pins_rx.h"
#include "rx_app.h"

static uint32_t s_btn_down = 0;

static void poll_button() {
  bool pressed = digitalRead(PIN_PRG_BTN) == LOW;
  if (pressed && !s_btn_down) s_btn_down = millis();
  if (!pressed && s_btn_down) {
    uint32_t d = millis() - s_btn_down;
    s_btn_down = 0;
    if (d < 50) return;
    if (d < 1000) {                     // kort tryk: ny serie
      store_new_series();
      lora_send_cmd(CMD_RESET_SHOTNO);
      web_broadcast(String("{\"t\":\"series\",\"id\":") + store_series() + "}");
      oled_update();
    } else if (d < 5000) {              // 1–5 s: OLED til/fra
      oled_toggle();
    } else {                            // > 5 s: glem Wi-Fi → eget AP efter genstart
      store_wifi_set("", "");
      ESP.restart();
    }
  }
}

static void poll_serial() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      line.trim();
      if (line.startsWith("wifi ")) {   // wifi <ssid> <adgangskode>
        int sp = line.indexOf(' ', 5);
        String ssid = sp > 0 ? line.substring(5, sp) : line.substring(5);
        String pass = sp > 0 ? line.substring(sp + 1) : "";
        store_wifi_set(ssid, pass);
        Serial.println("Wi-Fi gemt – genstarter");
        delay(200);
        ESP.restart();
      } else if (line == "ap") { store_wifi_set("", ""); ESP.restart(); }
      else if (line == "status") Serial.println(store_hello_json(web_wifi_json()).substring(0, 600));
      else if (line.length()) Serial.println("Kommandoer: wifi <ssid> <kode> | ap | status");
      line = "";
    } else line += c;
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\n=== Skydeskive RX (Fase 4) ===");
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_PRG_BTN, INPUT_PULLUP);

  store_begin();
  oled_begin();
  web_begin();
  lora_begin();
  oled_update();
  oled_draw();
}

void loop() {
  static uint32_t last = 0;
  poll_button();
  poll_serial();
  if (millis() - last > 5000) { last = millis(); oled_update(); web_cleanup(); }
  oled_draw();
  delay(20);
}
