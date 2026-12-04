# Skydeskivetriangulering

DIY akustisk elektronisk skydeskive baseret på **TDoA (Time Difference of Arrival)** – samme princip som ShotMarker / SkytterLink.

- Skive: 150 × 150 cm, 4 mikrofoner i hjørnerne
- Skiveenhed (TX): Heltec WiFi LoRa 32 V3 (ESP32-S3 + SX1262), analog front-end, MCPWM hardware-capture (12,5 ns opløsning), TDoA-solver
- Basestation (RX): Heltec WiFi LoRa 32 V3, på UniFi-Wi-Fi som klient (fallback: eget AP på `192.168.100.1`) med dark-mode web-UI (WebSockets) på mobil/tablet ved skytten
- Radio: LoRa 869,525 MHz (EU g3-subbånd, 10 % duty cycle) mellem skive og basestation. Basestationen kobler sig på UniFi-Wi-Fi (fallback: eget AP 192.168.100.1). Se [transportvalg](docs/06-transport-wifi-vs-lora.md).
- Ammunition: **.22LR** standard velocity uden lyddæmper på korte afstande (træfstøj, underlydstilstand) og **5.56 / .308** på op til 300 m (chokbølge, overlydstilstand med automatisk hastighedsestimat)

```
  [Mic A]────────────────[Mic B]
     │                      │           LoRa 869,525 MHz           ┌──────────────┐
     │      skive 150×150   │      ◄──────────────────────────►    │  RX-enhed    │  Wi-Fi AP
     │                      │                                      │  (Heltec V3) │ ─────────► 📱 Browser
  [Mic D]────────────────[Mic C]                                   └──────────────┘
     └─── 4× skærmet TRS ──► [TX-enhed: AFE + Heltec V3 + DS18B20]
```

## Projektstatus

| Fase | Indhold | Status |
|---|---|---|
| **1** | Pinout & systemarkitektur | ✅ Afsluttet |
| **2** | Analog front-end & PCB (KiCad) | ✅ Godkendt – [docs/09](docs/09-fase2-afe-og-pcb.md), [netliste](hardware/afe-netliste.csv), [BOM](hardware/afe-bom.csv) |
| **3** | Firmware TX (PlatformIO, MCPWM capture, TDoA-solver, seriel testtilstand) | ✅ Godkendt – [docs/10](docs/10-fase3-firmware-tx.md), [firmware/tx](firmware/tx) |
| **4** | Firmware & web-UI RX (RadioLib, AsyncWebServer, WebSockets, LittleFS) | 🟡 Udkast klar – [docs/11](docs/11-fase4-rx-og-webui.md), [firmware/rx](firmware/rx) |

> Ingen af firmwarene er endnu bygget med PlatformIO eller kørt på hardware. Beregningerne er testet på PC (C++ og JavaScript), web-UI'et i en headless browser.

![Web-UI](docs/img/webui-desktop.png)

## Dokumentation

| Dokument | Indhold |
|---|---|
| [docs/01-systemarkitektur.md](docs/01-systemarkitektur.md) | Systemoversigt, dataflow, MCPWM-capture-arkitektur, fysik (chokbølge/c_eff), timing, lockout, validering, fejlbudget |
| [docs/02-pinout.md](docs/02-pinout.md) | Verificeret pinout for Heltec V3 – interne/optagede pins, TX- og RX-pinout, header-placering |
| [docs/03-lora-protokol.md](docs/03-lora-protokol.md) | Radioparametre, duty-cycle-budget, binære pakkestrukturer, ACK/retry-flow, kommandoer |
| [docs/04-forslag-og-udvidelser.md](docs/04-forslag-og-udvidelser.md) | Forslag til forbedringer og udvidelser ud over grundspecifikationen |
| [docs/05-beslutninger.md](docs/05-beslutninger.md) | Beslutningslog (ADR) og åbne spørgsmål |
| [docs/06-transport-wifi-vs-lora.md](docs/06-transport-wifi-vs-lora.md) | Wi-Fi (UniFi) vs. LoRa: linkbudget, sammenligning, anbefaling (hybrid) |
| [docs/07-mekanik-og-mikrofonplacering.md](docs/07-mekanik-og-mikrofonplacering.md) | Mikrofongeometri, opmåling, beskyttelse, kabler, .22LR-bagplade |
| [docs/08-licens.md](docs/08-licens.md) | Licensvalg og tredjepartsbiblioteker |
| [docs/09-fase2-afe-og-pcb.md](docs/09-fase2-afe-og-pcb.md) | **Fase 2:** AFE-kredsløb med beregninger, frekvensgang, tærskler, PCB-layoutregler, bring-up |
| [docs/10-fase3-firmware-tx.md](docs/10-fase3-firmware-tx.md) | **Fase 3:** TX-firmware – moduler, capture, skudlogik, solver, testresultater, CLI/testtilstand, bring-up |
| [docs/11-fase4-rx-og-webui.md](docs/11-fase4-rx-og-webui.md) | **Fase 4:** basestation og web-UI – opstart, Wi-Fi, funktioner, WebSocket-protokol, genberegning i browser, test |
| [THIRD_PARTY.md](THIRD_PARTY.md) | Liste over tredjepartsbiblioteker og deres licenser |
| [docs/00-bom.md](docs/00-bom.md) | Låst stykliste (BOM) |

## Kode (forberedt til Fase 3/4)

| Fil | Indhold |
|---|---|
| [firmware/common/include/protocol.h](firmware/common/include/protocol.h) | Fælles binær LoRa-protokol (bruges af både TX og RX) |
| [firmware/common/include/board_heltec_v3.h](firmware/common/include/board_heltec_v3.h) | Interne Heltec V3-pins (LoRa, OLED, Vext, batteri) |
| [firmware/common/include/pins_tx.h](firmware/common/include/pins_tx.h) | Pinout for skiveenheden |
| [firmware/common/include/pins_rx.h](firmware/common/include/pins_rx.h) | Pinout for basestationen |

## Planlagt mappestruktur

```
skydeskivetriangulering/
├── docs/                    Specifikation pr. fase
├── hardware/
│   ├── afe-netliste.csv     Fase 2: forbindelsestabel (genereret)
│   ├── afe-bom.csv          Fase 2: stykliste (genereret)
│   └── kicad/               KiCad-projekt (tegnes ud fra netlisten)
├── firmware/
│   ├── common/include/      Delte headers (protokol, pins)
│   ├── tx/                  Fase 3: PlatformIO-projekt, skiveenhed (test/host = PC-tests)
│   └── rx/                  Fase 4: PlatformIO-projekt, basestation + web-UI (web/ = HTML/JS)
└── tools/                   Simulator/testvektorer (Python) til TDoA-matematik
```

## Licens

- Software (`firmware/`, `tools/`): **GPL-3.0-or-later** – se [LICENSE](LICENSE)
- Hardware (`hardware/`): **CERN-OHL-S-2.0** – se [hardware/LICENSE.md](hardware/LICENSE.md)
- Dokumentation (`docs/`): **CC BY-SA 4.0** – se [docs/LICENSE.md](docs/LICENSE.md)

Baggrund: [docs/08-licens.md](docs/08-licens.md). Tredjepartsbiblioteker: [THIRD_PARTY.md](THIRD_PARTY.md).
