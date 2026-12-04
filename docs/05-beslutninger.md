# Beslutningslog (ADR) og åbne spørgsmål

## Truffede / foreslåede beslutninger

| ID | Beslutning | Status | Begrundelse |
|---|---|---|---|
| ADR-001 | Tidsstempling via **MCPWM hardware-capture**, 80 MHz | ✅ Låst (krav) | 12,5 ns opløsning. Ingen ADC-sampling og ingen GPIO-interrupt-jitter. |
| ADR-002 | Tærskel via **1× MCP4725 DAC** (fælles) frem for 4 trimpots | ✅ Besluttet 2026-12-04 | Fjernjustering fra skydepladsen, automatisk støjkalibrering, ingen temperaturdrift. Pris: én fælles tærskel, så kanalerne matches med 1 %-modstande. Hver komparator får sin egen seriemodstand fra DAC'en, så hysteresen ikke kobler mellem kanalerne. |
| ADR-003 | **Krydsreference**: Mic A capturés i både MCPWM-gruppe 0 og 1 | ✅ Besluttet 2026-12-04 (verificeres ved bring-up) | Løser fase-offset mellem de to capture-timere ved hvert skud. Kræver verifikation ved bring-up (se [forslag E3](04-forslag-og-udvidelser.md)). |
| ADR-004 | Solver bruger **c_eff = c / √(1 − (c/v)²)** i overlydstilstand og c i underlydstilstand | ✅ Besluttet 2026-12-04 | Chokbølge fra 5.56/.308. Uden korrektion: 6–35 % skalafejl. |
| ADR-005 | Position beregnes på **TX**, rå TDoA sendes med | ✅ Accepteret med Fase 1 (2026-12-05) | Mindre afhængighed af radiolinket, men genberegning er stadig mulig. |
| ADR-006 | LoRa **869,525 MHz, SF7/125 kHz**, ACK + retry | ✅ Accepteret med Fase 1 (2026-12-05) | 10 % duty-subbånd, ca. 62 ms pr. skud. |
| ADR-007 | Wi-Fi, BT og OLED **slukket** på TX under drift | ✅ Accepteret med Fase 1 (2026-12-05) | Støj, ISR-latens og strøm. |
| ADR-008 | MCP4725 på **separat I2C-bus** (GPIO41/42) | ✅ Accepteret med Fase 1 (2026-12-05) | Undgår blokering af bussen, når Vext/OLED er slukket. |
| ADR-009 | Vindue maks. 8 ms med **tidlig lukning ved 4/4**, lockout 1000 ms efter gyldigt skud, **kort re-arm (2 ms) efter afvist hændelse** | ✅ Besluttet 2026-12-04 | Kræves for .22LR, hvor kuglen ankommer ca. 5 ms efter mundingsknaldet på 25 m. Se [arkitektur §5.4](01-systemarkitektur.md#54-vinduet-lukkes-tidligt-og-afviste-hændelser-giver-hurtig-re-arm). |
| ADR-010 | **Ammunitionsprofiler**: `MODE_SUPERSONIC` (5.56/.308) og `MODE_SUBSONIC` (.22LR), valgt i web-UI. Feltet `mode` i `PktConfig`. | ✅ Besluttet 2026-12-04 | Brugerens anvendelse: .22LR på korte afstande, 5.56/.308 på lange. Se [arkitektur §11](01-systemarkitektur.md#11-ammunitionsprofiler). |
| ADR-011 | **Seriebaseret automatisk estimat af c_eff** i riffeltilstand er et krav (tidligere forslag A2) | ✅ Besluttet 2026-12-04 | Ved 450–600 m/s ved skiven giver 5 % fejl i v 18–52 mm positionsfejl. |
| ADR-013 | **Transport**: Hybrid – LoRa skive → skytte, basestation på UniFi-Wi-Fi som klient med eget AP som fallback. Transportlag abstraheres i firmware. | ✅ Besluttet 2026-12-05 (hybrid) | Se [06-transport-wifi-vs-lora.md](06-transport-wifi-vs-lora.md). Ren Wi-Fi er muligt, men marginalt på 300 m med lav skærmet placering, giver RF-støj under capture og 2–3× strømforbrug. |
| ADR-014 | **Licens**: GPL-3.0-or-later + CERN-OHL-S-2.0 + CC BY-SA 4.0 | ✅ Besluttet 2026-12-05 | Se [08-licens.md](08-licens.md) |
| ADR-017 | **Hardware-revision V3.2**: ADC_Ctrl (GPIO37) = HIGH for batterimåling. `HELTEC_V3_REV = 32`. | ✅ Afklaret 2026-12-05 | Ejerens boards |
| ADR-018 | **Komparatorpolaritet vælges med lodde-jumpere** (SJn01/SJn02). Standard: negativ trigger. | 🟡 Foreslået (Fase 2) | Elektretkapslers polaritet bekræftes ved bring-up |
| ADR-019 | **Forslag med i projektet** (anbefalet minimum): A1, A2, A3, A7, B1, B3, B6, D1, D2, E1, E5 | ✅ Standard 2026-12-05 | Ejeren har ikke fravalgt nogen. Kan ændres. |
| ADR-020 | **Plan-bølge-afvisning erstattet af tilstandsafhængig logik**: overlyd = første gyldige hændelse, underlyd = kædelogik (parkér plan-agtig hændelse i 80 ms) | ✅ Fase 3 | Et centrumstræf og et mundingsknald forfra giver samme ankomstmønster. Se [docs/10 §4.3](10-fase3-firmware-tx.md). |
| ADR-021 | **B-reference på MCPWM gruppe 1 CAP2** | ✅ Fase 3 | D kan bruges, selvom A er defekt |
| ADR-022 | **Mikrofon: CMA-6542PF** (eller tilsvarende −42…−44 dB 9767-kapsel). Generiske værdier bruges, til kapslerne er modtaget. | ✅ 2026-12-05 | Ejeren har endnu ikke valgt kapsel |
| ADR-023 | **Browseren genberegner skud** ud fra `dt_q` med kalibreret geometri og serie-c_eff | ✅ Fase 4 | Geometri-kalibrering (A1) og tilbagevirkende c_eff uden protokolændring |
| ADR-024 | Web-UI pakkes som gzip i firmwaren (PROGMEM). LittleFS bruges kun til skudlog. | ✅ Fase 4 | Én upload, ingen risiko for UI/firmware i forskellige versioner |
| ADR-015 | **Mikrofonkvadrat 1600 × 1600 mm**, 30–50 mm foran papiret, samme plan ±2 mm. Opmåling af 6 afstande. | ✅ Besluttet 2026-12-04 | Ejeren følger anvisningerne. Se [07-mekanik](07-mekanik-og-mikrofonplacering.md). |
| ADR-016 | Maks. afstand 300 m for 5.56/.308. .22LR standard velocity uden lyddæmper. | ✅ Afklaret 2026-12-04 | Ingen transonisk problematik for riflerne. Mundingsknald er hovedudfordringen for .22LR. |
| ADR-012 | AFE-filter: 2 HP-poler ved ca. 1,9 kHz (−3 dB ved ca. 2,9 kHz), LP **48 kHz** (ændret fra 25 kHz), forstærkning 40 dB. Mætning ved riffel-chokbølge accepteres. | ✅ Fastlagt i Fase 2 (se [09](09-fase2-afe-og-pcb.md)) | Dæmper vind og mundingsknald og bevarer de stejle flanker. Riflens chokbølge er 20–40 dB kraftigere, og kun første flanke bruges. |

## Åbne spørgsmål

1. **Fase 4:** Godkendelse af basestation og web-UI ([11-fase4-rx-og-webui.md](11-fase4-rx-og-webui.md)).
2. **Første build og bring-up** af begge enheder (docs/10 §7 og docs/11 §7).
3. **Næste udvidelser** (forslag): A1 del 2 (fit af mikrofonpositioner fra kendte huller), A7 (ballistik), C1 (dvale), D3 (sessionsarkiv), D4 (prøveskud), D6 (flere skiver), E4 (KiBot/CI).

### Afklaret

- ~~ADR-002/003~~: Overladt til designeren, og MCP4725 og krydsreferencen er valgt.
- ~~Kalibre~~: .22LR på korte afstande, 5.56/.308 på lange (ADR-010).
- ~~Afstand~~: maks. 300 m (ADR-016).
- ~~.22-ammunition~~: standard velocity (ADR-016).
- ~~Lyddæmper~~: nej (ADR-016).
- ~~Mikrofonplacering~~: efter anvisning (ADR-015).
- ~~Transport~~: hybrid (ADR-013).
- ~~Licens~~: GNU/GPL-sættet (ADR-014).
- ~~Hardware-revision~~: V3.2 (ADR-017).
- ~~Fase 2~~: godkendt 2026-12-05.
- ~~Fase 3~~: godkendt 2026-12-05.
- ~~Mikrofonkapsel~~: anbefalet CMA-6542PF, justeres ved modtagelse (ADR-022).

## Rettelser i forhold til den første chatversion af Fase 1

- `PKT_SHOT` er **25 byte** (ikke 27, som chatversionen angav).
- `PKT_HEARTBEAT` er udvidet med en `status`-byte (selvtest pr. kanal, armeret, DS18B20 OK, DAC OK) og er nu 18 byte.
- `PKT_CMD` er tilføjet med kommandoliste (armér, selvtest, autokalibrering, dvale m.m.).
