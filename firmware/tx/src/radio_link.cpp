// SPDX-License-Identifier: GPL-3.0-or-later
// radio_link.cpp – LoRa (SX1262 via RadioLib, MIT): kø, ACK/retry, heartbeat, CONFIG/CMD (core 0)
// Protokol: docs/03-lora-protokol.md · firmware/common/include/protocol.h
#include <RadioLib.h>
#include <SPI.h>
#include <math.h>
#include "app.h"
#include "board_heltec_v3.h"
#include "pins_tx.h"

static SX1262 radio = new Module(PIN_LORA_NSS, PIN_LORA_DIO1, PIN_LORA_RST, PIN_LORA_BUSY, SPI);

static volatile bool s_dio1 = false;
static void IRAM_ATTR on_dio1() { s_dio1 = true; }

struct TxItem { uint8_t buf[32]; uint8_t len; bool need_ack; uint16_t seq; uint8_t tries; };
static QueueHandle_t s_q = nullptr;
static TxItem  s_retry[8];
static int     s_retry_n = 0;
static uint16_t s_seq = 0;
static int8_t  s_ack_rssi = 0, s_ack_snr_q4 = 0;
static volatile bool s_hb_now = false;
static volatile uint16_t s_acked_seq = 0;
static volatile bool s_ack_seen = false;

// Duty cycle: token bucket, 10 % = 360 s/time (869,40–869,65 MHz). Startbeholdning 36 s.
static double s_tokens_ms = 36000;
static uint32_t s_tokens_t = 0;
static void tokens_update() {
  uint32_t now = millis();
  s_tokens_ms = fmin(360000.0, s_tokens_ms + (now - s_tokens_t) * 0.10);
  s_tokens_t = now;
}

static void fill_header(PktHeader& h, PktType t) {
  h.magic = PROTO_MAGIC;
  h.ver_type = pkt_make_vt(t);
  h.node_id = g_cfg.node_id;
  h.seq = ++s_seq;
}

static void enqueue(const void* pkt, uint8_t len, bool need_ack) {
  TxItem it{};
  memcpy(it.buf, pkt, len);
  it.len = len;
  it.need_ack = need_ack;
  it.seq = ((const PktHeader*)pkt)->seq;
  if (xQueueSend(s_q, &it, 0) != pdTRUE) Serial.println("radio: TX-kø fuld – pakke tabt");
}

// ------------------------------------------------------------------ offentlige afsendere
void radio_send_shot(uint16_t shot_no, float x, float y, const double t[4], uint8_t mask, uint8_t flags, float rms) {
  PktShot p{};
  fill_header(p.h, PKT_SHOT);
  p.shot_no = shot_no;
  p.x_01mm = (int16_t)lroundf(constrain(x * 10000.0f, -32767.0f, 32767.0f));
  p.y_01mm = (int16_t)lroundf(constrain(y * 10000.0f, -32767.0f, 32767.0f));
  // dt_q: B−A, C−A, D−A i 0,25 µs. Mangler A: alle INT16_MIN undtagen det der kan udregnes relativt
  // til B (dt_q[0] = INT16_MIN, dt_q[1] = C−B, dt_q[2] = D−B) – se docs/03 §2.3.
  int ref = (mask & 1) ? 0 : 1;
  for (int k = 0; k < 3; k++) {
    int i = k + 1;
    bool ok = (mask & (1 << ref)) && (mask & (1 << i)) && i != ref;
    double d = ok ? (t[i] - t[ref]) / (DT_Q_US * 1e-6) : 0;
    p.dt_q[k] = (ok && fabs(d) < 32767) ? (int16_t)lround(d) : DT_NOT_TRIGGERED;
  }
  p.sensor_mask = mask;
  p.flags = flags;
  p.resid_01us = (uint16_t)fminf(65535.0f, rms * 1e7f);
  p.temp_cC = (int16_t)lroundf(g_temp_c * 100);
  p.vbat_mV = g_vbat_mV;
  enqueue(&p, sizeof(p), true);
}

void radio_send_miss(uint16_t shot_no, uint8_t mask, uint8_t reason) {
  PktMiss p{};
  fill_header(p.h, PKT_MISS);
  p.sensor_mask = mask;
  p.reason = reason;
  p.shot_no = shot_no;
  enqueue(&p, sizeof(p), true);
}

static void send_heartbeat() {
  PktHeartbeat p{};
  fill_header(p.h, PKT_HEARTBEAT);
  p.uptime_s = millis() / 1000;
  p.vbat_mV = g_vbat_mV;
  p.temp_cC = (int16_t)lroundf(g_temp_c * 100);
  p.thresh_mV = g_cfg.thresh_mV;
  p.ack_rssi_dBm = s_ack_rssi;
  p.ack_snr_q4 = s_ack_snr_q4;
  p.status = (g_status & ~ST_ARMED) | (g_armed ? ST_ARMED : 0);
  enqueue(&p, sizeof(p), false);
}

void radio_request_heartbeat() { s_hb_now = true; }

static void send_ack(uint16_t seq) {
  PktAck a{};
  fill_header(a.h, PKT_ACK);
  a.acked_seq = seq;
  enqueue(&a, sizeof(a), false);
}

// ------------------------------------------------------------------ modtagelse
static void apply_config(const PktConfig& c) {
  if (c.thresh_mV == 0) capture_autocal_start();
  else if (c.thresh_mV <= 1600) g_cfg.thresh_mV = c.thresh_mV;
  if (c.v_bullet_mps <= 1500) g_cfg.v_bullet = c.v_bullet_mps;
  if (c.lockout_ms >= 200 && c.lockout_ms <= 3000) g_cfg.lockout_ms = c.lockout_ms;
  if (c.window_ms >= 4 && c.window_ms <= 15) g_cfg.window_ms = c.window_ms;
  if (c.mic_dx_mm >= 300 && c.mic_dx_mm <= 5000) g_cfg.mic_dx_mm = c.mic_dx_mm;
  if (c.mic_dy_mm >= 300 && c.mic_dy_mm <= 5000) g_cfg.mic_dy_mm = c.mic_dy_mm;
  if (c.tx_power_dBm >= -9 && c.tx_power_dBm <= 22) {
    g_cfg.tx_power_dBm = c.tx_power_dBm;
    radio.setOutputPower(g_cfg.tx_power_dBm);
  }
  if (c.mode <= MODE_SUBSONIC) g_cfg.mode = c.mode;
  config_changed();
  config_save();
  Serial.println("radio: ny konfiguration modtaget og gemt");
}

static void handle_cmd(const PktCmd& c) {
  switch (c.cmd) {
    case CMD_ARM:          g_armed = true; break;
    case CMD_DISARM:       g_armed = false; break;
    case CMD_SELFTEST: {
      uint8_t m; float sp;
      bool ok = capture_selftest(&m, &sp);
      Serial.printf("selvtest (LoRa): %s maske=0x%X spredning=%.2f µs\n", ok ? "OK" : "FEJL", m, sp);
      s_hb_now = true;
      break;
    }
    case CMD_AUTOCAL:      capture_autocal_start(); break;
    case CMD_RESET_SHOTNO: g_shot_no = 0; g_series_reset = true; break;
    case CMD_SLEEP:
      // Version 1: afvæbn og sluk AFE (hvis Q1 er monteret). Ægte dvale med SX1262 RX-duty-cycle
      // og ESP32 deep sleep er planlagt (forslag C1).
      g_armed = false;
      digitalWrite(PIN_AFE_EN, HIGH);
      break;
    case CMD_REQ_STATUS:   s_hb_now = true; break;
    default: break;
  }
  if (c.cmd == CMD_ARM) digitalWrite(PIN_AFE_EN, LOW);
}

static void handle_rx() {
  uint8_t buf[64];
  size_t len = radio.getPacketLength();
  if (len == 0 || len > sizeof(buf)) { radio.startReceive(); return; }
  int st = radio.readData(buf, len);
  float rssi = radio.getRSSI(), snr = radio.getSNR();
  radio.startReceive();
  if (st != RADIOLIB_ERR_NONE || len < sizeof(PktHeader)) return;
  const PktHeader* h = (const PktHeader*)buf;
  if (h->magic != PROTO_MAGIC || pkt_ver(*h) != PROTO_VERSION || h->node_id != g_cfg.node_id) return;

  switch (pkt_type(*h)) {
    case PKT_ACK:
      if (len >= sizeof(PktAck)) {
        s_acked_seq = ((const PktAck*)buf)->acked_seq;
        s_ack_seen = true;
        s_ack_rssi = (int8_t)lroundf(rssi);
        s_ack_snr_q4 = (int8_t)lroundf(snr * 4);
      }
      break;
    case PKT_CONFIG:
      if (len >= sizeof(PktConfig)) { send_ack(h->seq); apply_config(*(const PktConfig*)buf); }
      break;
    case PKT_CMD:
      if (len >= sizeof(PktCmd)) { send_ack(h->seq); handle_cmd(*(const PktCmd*)buf); }
      break;
    default: break;
  }
}

static void poll_rx() {
  if (s_dio1) { s_dio1 = false; handle_rx(); }
}

// ------------------------------------------------------------------ afsendelse
static bool ok_to_transmit(uint32_t airtime_ms) {
  CapState st = capture_state();
  if (st == CapState::Disarmed) return true;
  if (capture_pending()) return false;
  if (st == CapState::Lockout) return capture_lockout_left_ms() > airtime_ms + 20;
  return st == CapState::Armed && capture_idle_ms() > 2000;  // heartbeat/retry kun når der er ro
}

static bool transmit(const TxItem& it) {
  uint32_t air_ms = radio.getTimeOnAir(it.len) / 1000 + 1;
  tokens_update();
  if (s_tokens_ms < air_ms) return false;
  if (!ok_to_transmit(air_ms)) return false;
  capture_set_blank(true);
  int st = radio.transmit(it.buf, it.len);
  delay(2);
  capture_set_blank(false);
  s_dio1 = false;  // DIO1 signalerede TX-done
  radio.startReceive();
  s_tokens_ms -= air_ms;
  return st == RADIOLIB_ERR_NONE;
}

static bool send_with_ack(TxItem& it) {
  while (it.tries < 3) {
    if (!transmit(it)) return false;  // ikke tilladt lige nu → prøv senere
    it.tries++;
    if (!it.need_ack) return true;
    s_ack_seen = false;
    uint32_t t0 = millis();
    while (millis() - t0 < 300) {
      poll_rx();
      if (s_ack_seen && s_acked_seq == it.seq) return true;
      vTaskDelay(pdMS_TO_TICKS(5));
    }
    vTaskDelay(pdMS_TO_TICKS(50 + (esp_random() % 100)));
  }
  return false;
}

static void radio_task(void*) {
  uint32_t last_hb = 0;
  TxItem cur{};
  bool have = false;
  for (;;) {
    poll_rx();
    if (!have && xQueueReceive(s_q, &cur, 0) == pdTRUE) { have = true; cur.tries = 0; }
    if (have) {
      bool done = send_with_ack(cur);
      if (done) have = false;
      else if (cur.tries >= 3) {
        if (s_retry_n < 8) s_retry[s_retry_n++] = cur;  // gemmes til næste heartbeat
        Serial.printf("radio: ingen ACK for seq %u – gemt til senere\n", cur.seq);
        have = false;
      }
    }
    if (s_hb_now || millis() - last_hb > 30000) {
      if (ok_to_transmit(60)) {
        send_heartbeat();
        last_hb = millis();
        s_hb_now = false;
        for (int i = 0; i < s_retry_n; i++) { s_retry[i].tries = 0; xQueueSend(s_q, &s_retry[i], 0); }
        s_retry_n = 0;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

bool radio_begin() {
  s_q = xQueueCreate(16, sizeof(TxItem));
  s_tokens_t = millis();
  SPI.begin(PIN_LORA_SCK, PIN_LORA_MISO, PIN_LORA_MOSI, PIN_LORA_NSS);
  int st = radio.begin(LORA_FREQ_MHZ, LORA_BW_KHZ, LORA_SF, LORA_CR, LORA_SYNC_WORD, g_cfg.tx_power_dBm,
                       LORA_PREAMBLE, LORA_TCXO_V, false);
  if (st != RADIOLIB_ERR_NONE) { Serial.printf("radio: begin fejlede (%d)\n", st); return false; }
  radio.setDio2AsRfSwitch(true);
  radio.setCRC(2);
  radio.setPacketReceivedAction(on_dio1);
  radio.startReceive();
  xTaskCreatePinnedToCore(radio_task, "radio", 4096, nullptr, 4, nullptr, 0);
  Serial.printf("radio: %.3f MHz SF%d BW%.0f kHz %d dBm\n", LORA_FREQ_MHZ, LORA_SF, LORA_BW_KHZ, g_cfg.tx_power_dBm);
  return true;
}
