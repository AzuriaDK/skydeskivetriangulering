# Fase 1 – LoRa-radio og pakkeprotokol

Den autoritative definition står i [`firmware/common/include/protocol.h`](../firmware/common/include/protocol.h). Dette dokument forklarer den.

## 1. Radioparametre

| Parameter | Værdi | Begrundelse |
|---|---|---|
| Frekvens | **869,525 MHz** | EU-subbånd 869,40–869,65 MHz (ERC REC 70-03, bånd "g3"): **10 % duty cycle**, op til 500 mW ERP. Til sammenligning har 868,0–868,6 MHz kun 1 %. |
| Spreading factor | SF7 | Kort airtime. Rækker > 1 km med frit udsyn. Kan hæves til SF9 ved dårlig dækning. |
| Båndbredde | 125 kHz | Standard, robust |
| Coding rate | 4/5 | |
| Preamble | 8 symboler | |
| Sync word | 0x12 (privat) | Ikke LoRaWAN (0x34) |
| Header / CRC | Eksplicit header, hardware-CRC til | |
| TX-effekt | 14 dBm (standard) | Kan konfigureres op til 22 dBm (SX1262-maks.) |
| TCXO | **1,8 V** | Krævet på Heltec V3: `radio.begin(..., tcxoVoltage = 1.8)` |
| RF-switch | DIO2 | `radio.setDio2AsRfSwitch(true)` |

### Airtime (SF7 / 125 kHz / CR 4/5)

| Pakke | Bytes | Airtime |
|---|---|---|
| SHOT | 25 | ca. 62 ms |
| HEARTBEAT | 18 | ca. 51 ms |
| ACK | 7 | ca. 36 ms |
| CONFIG | 18 | ca. 51 ms |

### Duty-cycle-budget (10 % = 360 s/time)

| Trafik | Pr. time | Airtime/time |
|---|---|---|
| 200 skud × (SHOT + 1 retry i snit) | 400 × 62 ms | 25 s |
| Heartbeat hvert 30. s | 120 × 51 ms | 6 s |
| **TX i alt** | | **ca. 31 s (0,9 %)** |

Budgettet har rigelig margin. Firmwaren fører alligevel en glidende duty-cycle-tæller og nægter at sende, hvis grænsen nås.

## 2. Pakkeformat

Alle pakker er **binære, little-endian og `#pragma pack(1)`**. Begge ender er ESP32-S3, så rå `memcpy` er sikker.

### 2.1 Fælles header (5 byte)

| Felt | Type | Indhold |
|---|---|---|
| `magic` | `uint8_t` | `0xA7` – hurtig afvisning af fremmede pakker |
| `ver_type` | `uint8_t` | Høj nibble = protokolversion (1), lav nibble = pakketype |
| `node_id` | `uint8_t` | Skive-ID (1–254). Gør flere skiver på samme frekvens mulige. |
| `seq` | `uint16_t` | Løbenummer pr. afsender, bruges til ACK og dedup |

### 2.2 Pakketyper

| Type | Værdi | Retning | Kvitteres? |
|---|---|---|---|
| `PKT_SHOT` | 1 | TX → RX | Ja |
| `PKT_HEARTBEAT` | 2 | TX → RX | Nej |
| `PKT_MISS` | 3 | TX → RX | Ja |
| `PKT_ACK` | 4 | Begge | – |
| `PKT_CONFIG` | 5 | RX → TX | Ja |
| `PKT_CMD` | 6 | RX → TX | Ja |

### 2.3 `PKT_SHOT` (25 byte)

| Felt | Type | Enhed | Interval |
|---|---|---|---|
| header | `PktHeader` | – | – |
| `shot_no` | `uint16_t` | Skud nr. i serie | 0–65535 |
| `x_01mm` | `int16_t` | 0,1 mm, +x mod højre | ±3276,7 mm |
| `y_01mm` | `int16_t` | 0,1 mm, +y opad | ±3276,7 mm |
| `dt_q[3]` | `int16_t[3]` | Rå TDoA B−A, C−A, D−A i 0,25 µs | ±8,19 ms |
| `sensor_mask` | `uint8_t` | Bit 0–3 = A–D triggede | – |
| `flags` | `uint8_t` | `ShotFlags` | – |
| `resid_01us` | `uint16_t` | RMS-residual i 0,1 µs | 0–6553 µs |
| `temp_cC` | `int16_t` | Temperatur i 0,01 °C | ±327 °C |
| `vbat_mV` | `uint16_t` | Batterispænding | – |

Mangler mikrofon A, angives tiderne relativt til B: `dt_q[0] = INT16_MIN`, `dt_q[1] = C−B`, `dt_q[2] = D−B`.

`dt_q` gør, at **RX/browseren kan genberegne** positionen. Det er nyttigt, hvis projektilhastighed, temperatur eller mikrofongeometri rettes efter skuddet, eller hvis man vil sammenligne solvere. Ikke-triggede kanaler sættes til `INT16_MIN`.

`ShotFlags`:

| Bit | Navn | Betydning |
|---|---|---|
| 0 | `FLAG_3SENSOR` | Løst med kun 3 sensorer |
| 1 | `FLAG_OUTSIDE` | Løsning uden for mikrofonrammen |
| 2 | `FLAG_LOWQUAL` | Residual over grænsen |
| 3 | `FLAG_SUBSONIC` | Løst som punktkilde (v_bullet = 0) |
| 4 | `FLAG_CEFF_FIT` | c_eff blev fittet (4-ukendte-tilstand) |

### 2.4 `PKT_HEARTBEAT` (18 byte)

| Felt | Type | Indhold |
|---|---|---|
| `uptime_s` | `uint32_t` | Oppetid |
| `vbat_mV` | `uint16_t` | Batteri |
| `temp_cC` | `int16_t` | Temperatur |
| `thresh_mV` | `uint16_t` | Aktuel komparator-tærskel |
| `ack_rssi_dBm` | `int8_t` | RSSI på seneste modtagne ACK (downlink-kvalitet) |
| `ack_snr_q4` | `int8_t` | SNR × 4 |
| `status` | `uint8_t` | Bit 0–3: selvtest OK for kanal A–D · bit 4: armeret · bit 5: DS18B20 OK · bit 6: DAC OK |

Uplink-RSSI og SNR måles af **RX** ved modtagelse og sendes ikke med. Web-UI'et kan derfor vise linkkvaliteten i **begge** retninger.

### 2.5 `PKT_MISS` (9 byte)

| Felt | Type | Indhold |
|---|---|---|
| `sensor_mask` | `uint8_t` | Hvilke sensorer der triggede |
| `reason` | `uint8_t` | 1 = < 3 sensorer · 2 = plan-bølge · 3 = residual · 4 = solver divergerede |
| `shot_no` | `uint16_t` | Tilsvarende skudnummer |

### 2.6 `PKT_ACK` (7 byte)

| Felt | Type | Indhold |
|---|---|---|
| `acked_seq` | `uint16_t` | seq på den kvitterede pakke |

### 2.7 `PKT_CONFIG` (18 byte)

| Felt | Type | Indhold |
|---|---|---|
| `thresh_mV` | `uint16_t` | Komparator-tærskel over bias. **0 = auto-kalibrér.** |
| `v_bullet_mps` | `uint16_t` | Projektilhastighed ved skiven. **0 = underlyd/punktkilde.** |
| `lockout_ms` | `uint16_t` | 200–3000 |
| `window_ms` | `uint8_t` | 4–15 |
| `mic_dx_mm` | `uint16_t` | Vandret mikrofonafstand |
| `mic_dy_mm` | `uint16_t` | Lodret mikrofonafstand |
| `tx_power_dBm` | `int8_t` | −9 … 22 |
| `mode` | `uint8_t` | `AmmoMode`: 0 = auto · 1 = overlyd (5.56/.308) · 2 = underlyd (.22LR). Se [arkitektur §11](01-systemarkitektur.md#11-ammunitionsprofiler). |

TX gemmer konfigurationen i NVS (`Preferences`) og bruger den efter genstart.

### 2.8 `PKT_CMD` (7 byte)

| Felt | Type | Indhold |
|---|---|---|
| `cmd` | `uint8_t` | `CmdCode` |
| `arg` | `uint8_t` | Kommandoafhængigt argument |

| `CmdCode` | Værdi | Funktion |
|---|---|---|
| `CMD_ARM` | 1 | Armér |
| `CMD_DISARM` | 2 | Afvæbn (ignorér triggere) |
| `CMD_SELFTEST` | 3 | Kør TEST_INJ-selvtest, resultat i næste heartbeat |
| `CMD_AUTOCAL` | 4 | Automatisk støjgulvs-kalibrering af tærskel |
| `CMD_RESET_SHOTNO` | 5 | Nulstil skudtæller (ny serie) |
| `CMD_SLEEP` | 6 | Dvale (SX1262 i RX-duty-cycle, ESP32 i deep sleep) |
| `CMD_REQ_STATUS` | 7 | Send heartbeat nu |

## 3. ACK og retry

```
TX                                   RX
 │── SHOT (seq=n) ──────────────────►│  (dedup på node_id+seq)
 │◄────────────────── ACK(acked=n) ──│
 │
 │   ingen ACK inden for 300 ms?
 │   → vent tilfældigt 50–150 ms, gensend (maks. 3 forsøg)
 │   → stadig ingen ACK: læg i kø (8 pladser), prøv igen ved næste heartbeat
```

- RX sender ACK, **også** på dubletter. Så stopper TX med at gensende, selvom en ACK gik tabt.
- RX videresender kun ét skud pr. (node_id, seq) til web-UI'et.
- Downlink (CONFIG/CMD) sendes af RX lige **efter** en modtaget pakke fra TX. Så er TX garanteret vågen og i lockout, hvor RF-støj ikke kan udløse falske triggere. TX lytter 500 ms efter hver ACK.
- Når TX er idle, lytter SX1262 kontinuerligt, så kommandoer kan også komme mellem skud.

## 4. RX → browser (JSON over WebSocket, Fase 4)

Eksempel på besked fra RX til browseren:

```json
{
  "t": "shot",
  "node": 1,
  "n": 17,
  "x": 12.4, "y": -33.1,
  "dt": [1.2345, -0.5, 2.75],
  "mask": 15,
  "flags": 0,
  "resid": 3.2,
  "temp": 8.45,
  "vbat": 3912,
  "rssi": -87, "snr": 9.5,
  "ts": 1733350000
}
```

Det endelige skema fastlægges i Fase 4.
