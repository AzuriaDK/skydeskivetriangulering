# Stykliste (låst BOM)

## Skiveenhed (TX / sensor node)

| Antal | Komponent | Funktion | Note |
|---|---|---|---|
| 1 | Heltec WiFi LoRa 32 V3 (868 MHz / HF) | MCU (ESP32-S3FN8) + LoRa (SX1262) | Notér hardware-revision (V3.0 / V3.1 / V3.2) – se [pinout](02-pinout.md#revisionsfælde-adc_ctrl-gpio37) |
| 4 (+2 reserve) | Elektret-mikrofonkapsel, omnidirektionel. **Anbefalet: Same Sky (tidl. CUI) CMA-6542PF** (9,7 mm, −42 dB ±3 dB, 2,2 kΩ, 0,5 mA) | Sensor | Monteres i hjørnerne. Generisk "9767"-format. Kapslen er specificeret til 4,5–10 V, men kører på ca. 2 V i vores kredsløb. Det koster op til ca. 3 dB følsomhed og er indregnet i forstærkningen. |
| 4 | Skærmet 3,5 mm TRS-kabel | Mic → AFE | Skærm termineres kun i AFE-enden (detaljeres i Fase 2) |
| 4 | 3,5 mm TRS-hunstik (printmonteret) | Kabeltilslutning | Gerne med switch-kontakt (se [forslag](04-forslag-og-udvidelser.md)) |
| 1 | MCP6024 (alt. TLV9064) | Quad rail-to-rail op-amp, 1 kanal pr. mic | |
| 2 | MCP6562 (alt. TLV3502) | Dual komparator, push-pull | |
| 1 | MCP4725 | 12-bit I2C DAC – fælles komparator-tærskel | **Valgt frem for trimpots** – se [ADR-002](05-beslutninger.md) |
| 1 | DS18B20 | Temperatur til lydhastighed | 4,7 kΩ pull-up |
| – | Passive komponenter | Bias, AC-kobling, filter, hysterese, ESD | Fastlægges i Fase 2 |
| 1 | LiPo-batteri (1S) | Forsyning | Tilsluttes Heltecs SH1.25-batteristik |

## Basestation (RX)

| Antal | Komponent | Funktion |
|---|---|---|
| 1 | Heltec WiFi LoRa 32 V3 (868 MHz) | LoRa-modtager + Wi-Fi AP + webserver |
| 1 | LiPo eller USB-powerbank | Forsyning |
| (1) | Aktiv buzzer + NPN | Valgfri lydkvittering ved træf |

## Netværk (ejerens eksisterende udstyr)

| Antal | Komponent | Funktion | Note |
|---|---|---|---|
| (1) | Ubiquiti UniFi Swiss Army Knife Ultra (UK-Ultra) | Wi-Fi ved skydepladsen | Se [06-transport-wifi-vs-lora.md](06-transport-wifi-vs-lora.md) – transportvalget er åbent (ADR-013) |

## Antenner

Den medfølgende 868 MHz-antenne er tilstrækkelig til normale baneafstande (≤ 1 km med frit udsyn). Antennen skal **altid** være tilsluttet, før SX1262 sender.
