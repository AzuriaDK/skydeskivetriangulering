// SPDX-License-Identifier: GPL-3.0-or-later
// oled.cpp – statusvisning på Heltecs SSD1306 (ThingPulse-biblioteket, MIT)
#include <SSD1306Wire.h>
#include "board_heltec_v3.h"
#include "rx_app.h"

static SSD1306Wire display(0x3c, PIN_OLED_SDA, PIN_OLED_SCL);
static bool s_on = true;
static volatile bool s_dirty = true;

void oled_begin() {
  pinMode(PIN_VEXT_CTRL, OUTPUT);
  digitalWrite(PIN_VEXT_CTRL, LOW);   // Vext tændt
  delay(50);
  pinMode(PIN_OLED_RST, OUTPUT);
  digitalWrite(PIN_OLED_RST, LOW);
  delay(20);
  digitalWrite(PIN_OLED_RST, HIGH);
  delay(20);
  display.init();
  display.flipScreenVertically();
  display.setFont(ArialMT_Plain_10);
  oled_draw();
}

void oled_toggle() {
  s_on = !s_on;
  if (s_on) { display.displayOn(); s_dirty = true; } else display.displayOff();
}

void oled_update() { s_dirty = true; }   // trådsikker: tegnes i loop()

void oled_draw() {
  if (!s_on || !s_dirty) return;
  s_dirty = false;
  char l[40];
  display.clear();
  display.setTextAlignment(TEXT_ALIGN_LEFT);
  display.drawString(0, 0, "Skydeskive RX");
  snprintf(l, sizeof l, "%s %s", web_is_sta() ? "WiFi" : "AP", web_ip().c_str());
  display.drawString(0, 12, l);
  ShotRec s;
  if (store_last_shot(&s)) snprintf(l, sizeof l, "S%u #%u  %.0f / %.0f mm", store_series(), s.shot_no, s.x01 / 10.0, s.y01 / 10.0);
  else snprintf(l, sizeof l, "Serie %u – ingen skud", store_series());
  display.drawString(0, 26, l);
  TargetStatus t = store_status();
  if (t.valid) {
    snprintf(l, sizeof l, "Skive %.2fV %ddBm %lus", t.vbat_mV / 1000.0, t.rssi, (unsigned long)((millis() - t.rx_ms) / 1000));
  } else snprintf(l, sizeof l, "Skive: ikke set endnu");
  display.drawString(0, 40, l);
  snprintf(l, sizeof l, "Klienter: %u", (unsigned)web_clients());
  display.drawString(0, 52, l);
  display.display();
}
