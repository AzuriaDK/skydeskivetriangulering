# Beslutningslog (ADR) og åbne spørgsmål

## Truffede / foreslåede beslutninger

| ID | Beslutning | Status | Begrundelse |
|---|---|---|---|
| ADR-001 | Tidsstempling via **MCPWM hardware-capture**, 80 MHz | ✅ Låst (krav) | 12,5 ns opløsning. Ingen ADC-sampling og ingen GPIO-interrupt-jitter. |
| ADR-002 | Tærskel via **1× MCP4725 DAC** (fælles) frem for 4 trimpots | 🟡 Foreslået | Fjernjustering fra skydepladsen, automatisk støjkalibrering, ingen temperaturdrift. Pris: én fælles tærskel, så kanalerne matches med 1 %-modstande. Hver komparator får sin egen seriemodstand fra DAC'en, så hysteresen ikke kobler mellem kanalerne. |
| ADR-003 | **Krydsreference**: Mic A capturés i både MCPWM-gruppe 0 og 1 | 🟡 Foreslået | Løser fase-offset mellem de to capture-timere ved hvert skud. Kræver verifikation ved bring-up (se [forslag E3](04-forslag-og-udvidelser.md)). |
| ADR-004 | Solver bruger **c_eff = c / √(1 − (c/v)²)** med konfigurerbar `v_bullet` | 🟡 Foreslået | Chokbølge fra overlydsprojektil. Uden korrektion: 6–35 % skalafejl. |
| ADR-005 | Position beregnes på **TX**, rå TDoA sendes med | 🟡 Foreslået | Mindre afhængighed af radiolinket, men genberegning er stadig mulig. |
| ADR-006 | LoRa **869,525 MHz, SF7/125 kHz**, ACK + retry | 🟡 Foreslået | 10 % duty-subbånd, ca. 62 ms pr. skud. |
| ADR-007 | Wi-Fi, BT og OLED **slukket** på TX under drift | 🟡 Foreslået | Støj, ISR-latens og strøm. |
| ADR-008 | MCP4725 på **separat I2C-bus** (GPIO41/42) | 🟡 Foreslået | Undgår blokering af bussen, når Vext/OLED er slukket. |
| ADR-009 | Lockout 1000 ms, vindue 8 ms, plan-bølge-afvisning | 🟡 Foreslået | Se [arkitektur §5](01-systemarkitektur.md#5-timing-capture-vindue-lockout-og-blanking). Justeres efter feltforsøg. |

## Åbne spørgsmål (skal besvares før Fase 2)

1. **ADR-002:** Er MCP4725 med fælles tærskel godkendt?
2. **ADR-003:** Er krydsreference-løsningen godkendt?
3. **ADR-004:** Hvilke kalibre og afstande skydes typisk? Underlyd (.22LR), overlyd (riffel) eller begge? Det påvirker båndpasfilteret i Fase 2, fordi chokbølgens N-bølge (få µs stigetid, ca. 200–400 µs varighed) har en anden spektral profil end et underlyds-træf.
4. **Hardware-revision:** Er dine Heltec-boards V3.0, V3.1 eller V3.2? Det afgør ADC_Ctrl-polariteten.
5. **Mikrofonplacering:** Præcis i papirets hjørner (1500 × 1500 mm) eller på en større ramme uden for papiret?
6. **Licens:** MIT (kode) + CERN-OHL-S (hardware)? Eller noget andet?
7. **Forslag:** Hvilke punkter fra [04-forslag-og-udvidelser.md](04-forslag-og-udvidelser.md) skal med i Fase 2–4? Anbefalet minimum: A1, A2, A3, B1, B3 (selvtest), D1, D2, E1.

## Rettelser i forhold til den første chatversion af Fase 1

- `PKT_SHOT` er **25 byte** (ikke 27, som chatversionen angav).
- `PKT_HEARTBEAT` er udvidet med en `status`-byte (selvtest pr. kanal, armeret, DS18B20 OK, DAC OK) og er nu 18 byte.
- `PKT_CMD` er tilføjet med kommandoliste (armér, selvtest, autokalibrering, dvale m.m.).
