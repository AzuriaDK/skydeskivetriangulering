# Skydeskivetriangulering

DIY akustisk elektronisk skydeskive baseret på **TDoA (Time Difference of Arrival)** – samme princip som ShotMarker / SkytterLink.

- Skive: 150 × 150 cm, 4 mikrofoner i hjørnerne
- Skiveenhed (TX): Heltec WiFi LoRa 32 V3 (ESP32-S3 + SX1262), analog front-end, MCPWM hardware-capture (12,5 ns opløsning), TDoA-solver
- Basestation (RX): Heltec WiFi LoRa 32 V3, Wi-Fi Access Point på `192.168.100.1` med dark-mode web-UI (WebSockets) på mobil/tablet ved skytten
- Radio: LoRa 869,525 MHz (EU g3-subbånd, 10 % duty cycle) mellem skive og skytte. **Under overvejelse:** Wi-Fi via UniFi, se [transportvalg](docs/06-transport-wifi-vs-lora.md).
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
| **1** | Pinout & systemarkitektur | ✅ Kernebeslutninger truffet (ADR-002–004, 009–011). Få åbne punkter tilbage, se [beslutninger](docs/05-beslutninger.md). |
| 2 | Analog front-end & PCB (KiCad) | ⏳ Ikke startet |
| 3 | Firmware TX (PlatformIO, MCPWM capture, TDoA-solver, seriel testtilstand) | ⏳ Ikke startet |
| 4 | Firmware & web-UI RX (RadioLib, AsyncWebServer, WebSockets, LittleFS) | ⏳ Ikke startet |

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
│   └── kicad/               Fase 2: skema + PCB for AFE-print
├── firmware/
│   ├── common/include/      Delte headers (protokol, pins)
│   ├── tx/                  Fase 3: PlatformIO-projekt, skiveenhed
│   └── rx/                  Fase 4: PlatformIO-projekt, basestation + web-UI
└── tools/                   Simulator/testvektorer (Python) til TDoA-matematik
```

## Licens

Ikke valgt endnu. Anbefaling: GPL-3.0-or-later (software), CERN-OHL-S-2.0 (hardware), CC BY-SA 4.0 (dokumentation). Se [docs/08-licens.md](docs/08-licens.md).
