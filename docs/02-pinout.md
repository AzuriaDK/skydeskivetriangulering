# Fase 1 – Pinout (Heltec WiFi LoRa 32 V3)

> Board: Heltec WiFi LoRa 32 V3 / V3.1 / V3.2, ESP32-S3FN8 (8 MB flash, **ingen PSRAM**), SX1262.
> **Bemærk:** Heltec **V4** er *ikke* pin-kompatibel. Denne pinout gælder kun V3-serien.
> Kilder: Heltec V3-pinoutdiagram og -skematik, ESPHome- og Zephyr-boarddefinitioner, ESP32-S3-datablad.

## 1. Internt optagede og reserverede pins

| GPIO | Intern funktion | Status | Kommentar |
|---|---|---|---|
| 0 | PRG-knap | ⚠️ **Strapping** | Må ikke trækkes lav ved boot. Kan bruges som knap efter boot. |
| 1 | VBAT-ADC (ADC1_CH0), deler 390k/100k (×4,9) | 🔴 Optaget | |
| 3 | – | ⚠️ **Strapping** (JTAG-kilde) | Undgås |
| 8 | SX1262 NSS | 🔴 Optaget | |
| 9 | SX1262 SCK | 🔴 Optaget | |
| 10 | SX1262 MOSI | 🔴 Optaget | |
| 11 | SX1262 MISO | 🔴 Optaget | |
| 12 | SX1262 RST | 🔴 Optaget | |
| 13 | SX1262 BUSY | 🔴 Optaget | |
| 14 | SX1262 DIO1 (IRQ) | 🔴 Optaget | |
| 17 | OLED SDA (I2C bus 0) | 🔴 Optaget | |
| 18 | OLED SCL (I2C bus 0) | 🔴 Optaget | |
| 19 / 20 | USB D− / D+ (native USB-JTAG) | 🟠 Undgås | |
| 21 | OLED RST | 🔴 Optaget | |
| 26–32 | SPI-flash / PSRAM-CS | 🔴 Ikke tilgængelig | |
| 35 | Hvid LED | 🔴 Optaget | Bruges som status-LED |
| 36 | Vext-styring (P-FET, **LOW = tændt**) | 🔴 Optaget | Forsyner OLED og Vext-header-pins |
| 37 | ADC_Ctrl, aktiverer batterideler | 🔴 Optaget | **Polaritet afhænger af revision**, se nedenfor |
| 43 / 44 | UART0 TX / RX til CP2102 | 🔴 Optaget | Seriel konsol og flashing |
| 45 | – | ⚠️ **Strapping** (VDD_SPI-spænding) | Undgås |
| 46 | – | ⚠️ **Strapping** (boot-log/ROM) | Undgås |

### Revisionsfælde: ADC_Ctrl (GPIO37)

| Revision | Aktivering af batterideler |
|---|---|
| V3.0 | GPIO37 = **LOW** |
| V3.1 / V3.2 | GPIO37 = **HIGH** (ændret i V3.1 iflg. Heltecs hardware-log) |

Firmwaren styrer dette med `HELTEC_V3_REV` i `board_heltec_v3.h`. **Projektets boards er V3.2** (ADR-017), så standardværdien er 32 og ADC_Ctrl = HIGH.

### Frie og sikre GPIO'er

`2, 4, 5, 6, 7, 33, 34, 38, 39, 40, 41, 42, 47, 48`

- GPIO39–42 er JTAG (MTCK/MTDO/MTDI/MTMS), men frie, fordi ESP32-S3 bruger USB-JTAG som standard.
- GPIO33/34/47/48 ligger i VDD_SPI-domænet. På FN8 (uden octal PSRAM) kører de 3,3 V og kan bruges, men holdes i reserve.

## 2. TX – skiveenhed

| Signal | GPIO | Retning | Periferi | Bemærkning |
|---|---|---|---|---|
| **CMP_A** – komparator 1A (Mic A, øverst venstre) | **4** | In | MCPWM0 CAP0 **+** MCPWM1 CAP1 | Krydsreference mellem grupper, se [arkitektur §3](01-systemarkitektur.md#3-hardware-tidsstempling-med-mcpwm-capture) |
| **CMP_B** – komparator 1B (Mic B, øverst højre) | **5** | In | MCPWM0 CAP1 | |
| **CMP_C** – komparator 2A (Mic C, nederst højre) | **6** | In | MCPWM0 CAP2 | |
| **CMP_D** – komparator 2B (Mic D, nederst venstre) | **7** | In | MCPWM1 CAP0 | |
| DS18B20 DQ | **38** | I/O | 1-Wire | 4,7 kΩ pull-up til 3V3 |
| DAC_SDA (MCP4725) | **41** | I/O | I2C bus 1 (`Wire1`) | 4,7 kΩ pull-up. **Separat** fra OLED-bussen. |
| DAC_SCL (MCP4725) | **42** | Out | I2C bus 1 (`Wire1`) | 4,7 kΩ pull-up |
| TEST_INJ (valgfri) | **39** | Out | GPIO | Selvtest: injicerer testpuls i AFE-indgangene (Fase 2) |
| AFE_EN (valgfri) | **40** | Out | GPIO | Slukker AFE-forsyningen via P-FET i dvale |
| LoRa SX1262 | 8–14 | – | SPI | Internt |
| Status-LED | 35 | Out | – | Blink ved skud |
| VBAT / ADC_Ctrl | 1 / 37 | – | ADC1 | Batterimåling |
| Vext (OLED) | 36 | Out | – | **Slukket under drift** |
| Reserve | 2, 33, 34, 47, 48 | – | – | GPIO2 er ADC1-kapabel og egnet til fremtidig analog måling |

### Begrundelser

- **GPIO4–7 til komparatorerne.** De sidder samlet på samme header, så de fire spor kan blive korte, parallelle og lige lange. De er ikke strapping pins og har ingen intern brug.
- **MCP4725 på separat I2C-bus (Wire1).**
  - OLED'en forsynes af Vext. Når Vext slukkes, kan OLED-modulet trække SDA/SCL ned og blokere bussen.
  - Heltecs OLED-bibliotek bruger `Wire` (bus 0). Med `Wire1` kan de to ikke forstyrre hinanden.
- **DS18B20 på GPIO38.** Den er langt fra komparatorindgangene. 1-Wire er langsom, men har skarpe flanker.
- **OLED og Wi-Fi/BT slukket på TX.** SSD1306's ladningspumpe og 2,4 GHz-radioen er unødige støjkilder tæt på AFE'en. OLED vises kun i 30 s efter boot med status, batteri og tærskel.

### Header-placering (fysisk)

Pinnene ligger fordelt på Heltecs to 18-polede headere. **Kontrollér den fysiske rækkefølge mod Heltecs officielle pinoutdiagram for din revision**, før AFE-printets stikrække tegnes i Fase 2. Den nøjagtige rækkefølge varierer i tredjepartsdiagrammer.

## 3. RX – basestation

| Signal | GPIO | Bemærkning |
|---|---|---|
| LoRa SX1262 | 8–14 | Internt |
| OLED | 17 / 18 / 21 + Vext 36 | Viser SSID, IP, seneste skud, RSSI/SNR og skivens batteri |
| PRG-knap | 0 | Efter boot: kort tryk = ny serie, langt tryk (> 2 s) = OLED til/fra |
| LED | 35 | Blink ved modtaget skud |
| VBAT / ADC_Ctrl | 1 / 37 | Hvis RX kører på batteri |
| Buzzer (valgfri) | 47 | Aktiv buzzer via NPN (f.eks. BC547 + 1 kΩ basismodstand). Bip ved træf. |
| Reserve | 2, 4–7, 33, 34, 38–42, 48 | – |

RX kræver ingen ekstra hardware.

## 4. Konfliktmatrix (kontrol)

| Ressource | TX-bruger | RX-bruger | Konflikt? |
|---|---|---|---|
| SPI (FSPI) | SX1262 | SX1262 | Nej, intern |
| I2C bus 0 | OLED (kun ved boot) | OLED | Nej |
| I2C bus 1 | MCP4725 (GPIO41/42) | – | Nej |
| MCPWM gruppe 0 | CAP0/1/2 = A/B/C | – | Nej |
| MCPWM gruppe 1 | CAP0 = D, CAP1 = A-ref | – | Nej |
| RMT / 1-Wire | DS18B20 (GPIO38) | – | Nej |
| ADC1 | VBAT (GPIO1) | VBAT (GPIO1) | Nej (ADC2 bruges ikke, så ingen Wi-Fi-konflikt) |
| Strapping (0/3/45/46) | Ingen ekstern last | Kun PRG-knap | Nej |
| UART0 (43/44) | Seriel testtilstand | Debug | Nej |
