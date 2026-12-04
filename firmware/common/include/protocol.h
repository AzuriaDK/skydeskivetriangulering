// SPDX-License-Identifier: GPL-3.0-or-later
// protocol.h – fælles binær LoRa-protokol for skydeskivetriangulering
// Bruges af både TX (skiveenhed) og RX (basestation).
// Dokumentation: docs/03-lora-protokol.md
//
// Alle pakker er little-endian og packed. Begge ender er ESP32-S3,
// så direkte memcpy til/fra radiobufferen er sikker.

#pragma once
#include <stdint.h>

#define PROTO_MAGIC    0xA7
#define PROTO_VERSION  1

// Radioparametre (fælles for TX og RX)
#define LORA_FREQ_MHZ      869.525f   // EU g3-subbånd, 10 % duty cycle
#define LORA_BW_KHZ        125.0f
#define LORA_SF            7
#define LORA_CR            5          // 4/5
#define LORA_SYNC_WORD     0x12       // privat netværk
#define LORA_PREAMBLE      8
#define LORA_TX_DBM_DEF    14
#define LORA_TCXO_V        1.8f       // krævet på Heltec V3

enum PktType : uint8_t {
  PKT_SHOT      = 1,   // TX → RX
  PKT_HEARTBEAT = 2,   // TX → RX
  PKT_MISS      = 3,   // TX → RX
  PKT_ACK       = 4,   // begge retninger
  PKT_CONFIG    = 5,   // RX → TX
  PKT_CMD       = 6    // RX → TX
};

enum ShotFlags : uint8_t {
  FLAG_3SENSOR  = 1 << 0,  // løst med kun 3 sensorer
  FLAG_OUTSIDE  = 1 << 1,  // uden for mikrofonramme
  FLAG_LOWQUAL  = 1 << 2,  // residual over grænse
  FLAG_SUBSONIC = 1 << 3,  // punktkilde-model (v_bullet = 0)
  FLAG_CEFF_FIT = 1 << 4   // c_eff fittet (4-ukendte-solve)
};

enum MissReason : uint8_t {
  MISS_TOO_FEW_SENSORS = 1,
  MISS_PLANE_WAVE      = 2,
  MISS_RESIDUAL        = 3,
  MISS_DIVERGED        = 4
};

enum StatusBits : uint8_t {
  ST_SELFTEST_A = 1 << 0,
  ST_SELFTEST_B = 1 << 1,
  ST_SELFTEST_C = 1 << 2,
  ST_SELFTEST_D = 1 << 3,
  ST_ARMED      = 1 << 4,
  ST_TEMP_OK    = 1 << 5,
  ST_DAC_OK     = 1 << 6
};

enum AmmoMode : uint8_t {
  MODE_AUTO       = 0,  // vælg ud fra v_bullet og aktuel c
  MODE_SUPERSONIC = 1,  // 5.56 / .308 – Mach-kegle, c_eff
  MODE_SUBSONIC   = 2   // .22LR standard/match – træfstøj, punktkilde
};

enum CmdCode : uint8_t {
  CMD_ARM          = 1,
  CMD_DISARM       = 2,
  CMD_SELFTEST     = 3,
  CMD_AUTOCAL      = 4,
  CMD_RESET_SHOTNO = 5,
  CMD_SLEEP        = 6,
  CMD_REQ_STATUS   = 7
};

#define DT_NOT_TRIGGERED  INT16_MIN   // værdi i dt_q[] for kanal der ikke triggede
#define DT_Q_US           0.25f       // enhed for dt_q: 0,25 µs

#pragma pack(push, 1)

struct PktHeader {           // 5 byte
  uint8_t  magic;            // PROTO_MAGIC
  uint8_t  ver_type;         // høj nibble = version, lav nibble = PktType
  uint8_t  node_id;          // skive-ID 1..254
  uint16_t seq;              // løbenummer pr. afsender
};

struct PktShot {             // 25 byte
  PktHeader h;
  uint16_t shot_no;
  int16_t  x_01mm;           // 0,1 mm, +x højre (set fra skytten)
  int16_t  y_01mm;           // 0,1 mm, +y op
  int16_t  dt_q[3];          // TDoA B-A, C-A, D-A i 0,25 µs
  uint8_t  sensor_mask;      // bit0..3 = A..D
  uint8_t  flags;            // ShotFlags
  uint16_t resid_01us;       // RMS-residual i 0,1 µs
  int16_t  temp_cC;          // 0,01 °C
  uint16_t vbat_mV;
};

struct PktHeartbeat {        // 18 byte
  PktHeader h;
  uint32_t uptime_s;
  uint16_t vbat_mV;
  int16_t  temp_cC;
  uint16_t thresh_mV;
  int8_t   ack_rssi_dBm;
  int8_t   ack_snr_q4;       // SNR × 4
  uint8_t  status;           // StatusBits
};

struct PktMiss {             // 9 byte
  PktHeader h;
  uint8_t  sensor_mask;
  uint8_t  reason;           // MissReason
  uint16_t shot_no;
};

struct PktAck {              // 7 byte
  PktHeader h;
  uint16_t acked_seq;
};

struct PktConfig {           // 18 byte
  PktHeader h;
  uint16_t thresh_mV;        // 0 = auto-kalibrér
  uint16_t v_bullet_mps;     // 0 = underlyd / punktkilde
  uint16_t lockout_ms;       // 200..3000
  uint8_t  window_ms;        // 4..15
  uint16_t mic_dx_mm;
  uint16_t mic_dy_mm;
  int8_t   tx_power_dBm;     // -9..22
  uint8_t  mode;             // AmmoMode
};

struct PktCmd {              // 7 byte
  PktHeader h;
  uint8_t  cmd;              // CmdCode
  uint8_t  arg;
};

#pragma pack(pop)

static_assert(sizeof(PktHeader)    == 5,  "PktHeader size");
static_assert(sizeof(PktShot)      == 25, "PktShot size");
static_assert(sizeof(PktHeartbeat) == 18, "PktHeartbeat size");
static_assert(sizeof(PktMiss)      == 9,  "PktMiss size");
static_assert(sizeof(PktAck)       == 7,  "PktAck size");
static_assert(sizeof(PktConfig)    == 18, "PktConfig size");
static_assert(sizeof(PktCmd)       == 7,  "PktCmd size");

static inline uint8_t  pkt_make_vt(PktType t)       { return (uint8_t)((PROTO_VERSION << 4) | (t & 0x0F)); }
static inline PktType  pkt_type(const PktHeader& h) { return (PktType)(h.ver_type & 0x0F); }
static inline uint8_t  pkt_ver(const PktHeader& h)  { return (uint8_t)(h.ver_type >> 4); }
