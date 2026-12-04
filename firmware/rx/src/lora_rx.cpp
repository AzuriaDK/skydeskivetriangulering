// SPDX-License-Identifier: GPL-3.0-or-later
// lora_rx.cpp – LoRa-modtagelse (RadioLib, MIT), ACK, dedup og downlink (CONFIG/CMD) med retry. Core 1.
#include <RadioLib.h>
#include <SPI.h>
#include <math.h>
#include "board_heltec_v3.h"
#include "pins_rx.h"
#include "rx_app.h"

static SX1262 radio = new Module(PIN_LORA_NSS, PIN_LORA_DIO1, PIN_LORA_RST, PIN_LORA_BUSY, SPI);
static volatile bool s_dio1 = false;
static void IRAM_ATTR on_dio1() { s_dio1 = true; }

static uint16_t s_seq = 0;
static uint8_t  s_node = 1;                  // seneste skive-ID set
static int      s_last_rssi = 0;
static uint16_t s_seen[16];                  // dedup af (node, seq)
static int      s_seen_i = 0;

// Downlink: én ventende pakke ad gangen (CONFIG eller CMD), op til 4 i kø
struct Down { uint8_t buf[32]; uint8_t len; uint16_t seq; uint8_t tries; uint32_t created; bool is_cfg; };
static QueueHandle_t s_dq;
static Down s_cur;
static bool s_have = false;
static uint32_t s_last_try = 0;

// Duty cycle (10 %) som på TX
static double s_tokens_ms = 36000;
static uint32_t s_tokens_t = 0;

static bool tx_raw(const uint8_t* b, size_t len) {
  uint32_t now = millis();
  s_tokens_ms = fmin(360000.0, s_tokens_ms + (now - s_tokens_t) * 0.10);
  s_tokens_t = now;
  uint32_t air = radio.getTimeOnAir(len) / 1000 + 1;
  if (s_tokens_ms < air) return false;
  int st = radio.transmit(b, len);
  s_tokens_ms -= air;
  s_dio1 = false;
  radio.startReceive();
  return st == RADIOLIB_ERR_NONE;
}

static void header(PktHeader& h, PktType t, uint8_t node) {
  h.magic = PROTO_MAGIC;
  h.ver_type = pkt_make_vt(t);
  h.node_id = node;
  h.seq = ++s_seq;
}

static void send_ack(uint8_t node, uint16_t seq) {
  PktAck a{};
  header(a.h, PKT_ACK, node);
  a.acked_seq = seq;
  tx_raw((uint8_t*)&a, sizeof(a));
}

static bool seen_before(uint8_t node, uint16_t seq) {
  uint16_t key = seq ^ ((uint16_t)node << 12);
  for (uint16_t k : s_seen) if (k == key) return true;
  s_seen[s_seen_i] = key;
  s_seen_i = (s_seen_i + 1) % 16;
  return false;
}

static void dl_status(const char* state, bool is_cfg) {
  String j = "{\"t\":\"dl\",\"state\":\"";
  j += state;
  j += is_cfg ? "\",\"what\":\"config\"}" : "\",\"what\":\"cmd\"}";
  web_broadcast(j);
}

static void try_downlink(bool after_uplink) {
  if (!s_have && xQueueReceive(s_dq, &s_cur, 0) == pdTRUE) { s_have = true; s_cur.tries = 0; }
  if (!s_have) return;
  if (millis() - s_cur.created > 5 * 60 * 1000UL) { dl_status("failed", s_cur.is_cfg); s_have = false; return; }
  // Lige efter en uplink er skiven i lockout eller idle → den kan svare med ACK
  if (!after_uplink && millis() - s_last_try < 700) return;
  if (s_cur.tries >= 3 && !after_uplink) return;   // vent på næste kontakt fra skiven
  if (s_cur.tries >= 3) s_cur.tries = 0;
  delay(after_uplink ? 60 : 0);                   // giv skivens radio tid til at gå i RX efter dens TX
  if (tx_raw(s_cur.buf, s_cur.len)) {
    s_cur.tries++;
    s_last_try = millis();
    dl_status("sent", s_cur.is_cfg);
    if (s_cur.tries == 3) dl_status("failed", s_cur.is_cfg);
  }
}

static void handle_packet() {
  uint8_t buf[64];
  size_t len = radio.getPacketLength();
  if (len == 0 || len > sizeof(buf)) { radio.startReceive(); return; }
  int st = radio.readData(buf, len);
  float rssi = radio.getRSSI(), snr = radio.getSNR();
  radio.startReceive();
  if (st != RADIOLIB_ERR_NONE || len < sizeof(PktHeader)) return;
  const PktHeader* h = (const PktHeader*)buf;
  if (h->magic != PROTO_MAGIC || pkt_ver(*h) != PROTO_VERSION) return;
  s_node = h->node_id;
  s_last_rssi = (int)lroundf(rssi);

  switch (pkt_type(*h)) {
    case PKT_SHOT: {
      if (len < sizeof(PktShot)) return;
      send_ack(h->node_id, h->seq);  // straks: skiven venter maks. 300 ms
      if (seen_before(h->node_id, h->seq)) break;
      const PktShot* p = (const PktShot*)buf;
      ShotRec s{};
      s.shot_no = p->shot_no; s.x01 = p->x_01mm; s.y01 = p->y_01mm;
      memcpy(s.dt, p->dt_q, sizeof(s.dt));
      s.mask = p->sensor_mask; s.flags = p->flags; s.resid01 = p->resid_01us;
      s.temp_cC = p->temp_cC; s.vbat_mV = p->vbat_mV;
      s.rssi = (int16_t)lroundf(rssi); s.snr_q4 = (int8_t)lroundf(snr * 4);
      s.epoch = store_epoch_now();
      store_add_shot(s);
      web_broadcast(store_shot_json(s));
      Serial.printf("SKUD #%u  x=%.1f y=%.1f mm  RSSI %d dBm  SNR %.1f dB\n", s.shot_no, s.x01 / 10.0, s.y01 / 10.0,
                    s.rssi, snr);
      digitalWrite(PIN_LED, HIGH);
      digitalWrite(PIN_BUZZER, HIGH);
      delay(80);
      digitalWrite(PIN_BUZZER, LOW);
      digitalWrite(PIN_LED, LOW);
      oled_update();
      break;
    }
    case PKT_MISS: {
      if (len < sizeof(PktMiss)) return;
      send_ack(h->node_id, h->seq);
      if (seen_before(h->node_id, h->seq)) break;
      const PktMiss* p = (const PktMiss*)buf;
      char j[96];
      snprintf(j, sizeof j, "{\"t\":\"miss\",\"n\":%u,\"mask\":%u,\"reason\":%u}", p->shot_no, p->sensor_mask, p->reason);
      web_broadcast(j);
      break;
    }
    case PKT_HEARTBEAT: {
      if (len < sizeof(PktHeartbeat)) return;
      const PktHeartbeat* p = (const PktHeartbeat*)buf;
      TargetStatus t;
      t.valid = true; t.rx_ms = millis(); t.vbat_mV = p->vbat_mV; t.temp_cC = p->temp_cC; t.thresh_mV = p->thresh_mV;
      t.status = p->status; t.uptime_s = p->uptime_s; t.ack_rssi = p->ack_rssi_dBm; t.ack_snr_q4 = p->ack_snr_q4;
      t.rssi = (int16_t)lroundf(rssi); t.snr_q4 = (int8_t)lroundf(snr * 4);
      store_set_status(t);
      char j[220];
      snprintf(j, sizeof j, "{\"t\":\"hb\",\"vbat\":%u,\"temp\":%d,\"thresh\":%u,\"status\":%u,\"up\":%lu,\"arssi\":%d,"
               "\"asnr\":%d,\"rssi\":%d,\"snr\":%d}", t.vbat_mV, t.temp_cC, t.thresh_mV, t.status,
               (unsigned long)t.uptime_s, t.ack_rssi, t.ack_snr_q4, t.rssi, t.snr_q4);
      web_broadcast(j);
      oled_update();
      break;
    }
    case PKT_ACK: {
      if (len < sizeof(PktAck)) return;
      const PktAck* a = (const PktAck*)buf;
      if (s_have && a->acked_seq == s_cur.seq) { s_have = false; dl_status("acked", s_cur.is_cfg); }
      return;  // ingen downlink-forsøg lige efter en ACK
    }
    default: return;
  }
  try_downlink(true);
}

static void lora_task(void*) {
  for (;;) {
    if (s_dio1) { s_dio1 = false; handle_packet(); }
    try_downlink(false);
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

void lora_send_config(const TargetCfg& c) {
  Down d{};
  PktConfig p{};
  header(p.h, PKT_CONFIG, s_node);
  p.thresh_mV = c.thresh_mV; p.v_bullet_mps = c.v_bullet; p.lockout_ms = c.lockout_ms; p.window_ms = c.window_ms;
  p.mic_dx_mm = c.dx_mm; p.mic_dy_mm = c.dy_mm; p.tx_power_dBm = c.power; p.mode = c.mode;
  memcpy(d.buf, &p, sizeof(p)); d.len = sizeof(p); d.seq = p.h.seq; d.created = millis(); d.is_cfg = true;
  xQueueSend(s_dq, &d, 0);
}

void lora_send_cmd(uint8_t cmd, uint8_t arg) {
  Down d{};
  PktCmd p{};
  header(p.h, PKT_CMD, s_node);
  p.cmd = cmd; p.arg = arg;
  memcpy(d.buf, &p, sizeof(p)); d.len = sizeof(p); d.seq = p.h.seq; d.created = millis(); d.is_cfg = false;
  xQueueSend(s_dq, &d, 0);
}

int lora_last_rssi() { return s_last_rssi; }

bool lora_begin() {
  s_dq = xQueueCreate(4, sizeof(Down));
  s_tokens_t = millis();
  SPI.begin(PIN_LORA_SCK, PIN_LORA_MISO, PIN_LORA_MOSI, PIN_LORA_NSS);
  int st = radio.begin(LORA_FREQ_MHZ, LORA_BW_KHZ, LORA_SF, LORA_CR, LORA_SYNC_WORD, LORA_TX_DBM_DEF, LORA_PREAMBLE,
                       LORA_TCXO_V, false);
  if (st != RADIOLIB_ERR_NONE) { Serial.printf("LoRa: begin fejlede (%d)\n", st); return false; }
  radio.setDio2AsRfSwitch(true);
  radio.setCRC(2);
  radio.setPacketReceivedAction(on_dio1);
  radio.startReceive();
  xTaskCreatePinnedToCore(lora_task, "lora", 6144, nullptr, 5, nullptr, 1);
  Serial.printf("LoRa: %.3f MHz SF%d BW%.0f kHz – lytter\n", LORA_FREQ_MHZ, LORA_SF, LORA_BW_KHZ);
  return true;
}
