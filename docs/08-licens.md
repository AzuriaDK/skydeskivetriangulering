# Licens – overvejelser og anbefaling

> Status: **besluttet 2026-12-05 (ADR-014): GPL-3.0-or-later + CERN-OHL-S-2.0 + CC BY-SA 4.0.** Dette er ikke juridisk rådgivning.

## 1. Anbefaling

| Del | Licens | Hvorfor |
|---|---|---|
| Firmware og software (`firmware/`, `tools/`) | **GPL-3.0-or-later** | Copyleft: alle, der videreudvikler og distribuerer, skal også frigive deres kildekode. Forhindrer, at nogen tager projektet og sælger en lukket klon. Kompatibel med alle de afhængigheder, vi forventer at bruge (se §3). |
| Hardware (`hardware/`, KiCad) | **CERN-OHL-S-2.0** | Hardware-pendant til GPL ("S" = strongly reciprocal). Ændrede printdesign skal også deles. |
| Dokumentation (`docs/`) | **CC BY-SA 4.0** | Del og bearbejd med navngivelse, under samme vilkår. |

**Alternativ, hvis du hellere vil have maksimal frihed for andre** (også til lukket kommerciel brug): MIT (software) + CERN-OHL-P-2.0 (hardware) + CC BY 4.0 (dokumentation).

Kort sagt er forskellen:
- **GPL:** "Du må bruge og ændre det, men hvis du distribuerer det, skal du dele dine ændringer."
- **MIT:** "Gør hvad du vil, bare kreditér."

## 2. Skal vi skrive alt fra bunden?

**Nej.** At bruge andres biblioteker er helt normalt og lovligt, så længe deres licensvilkår overholdes:

1. **Vi kopierer ikke deres kode ind i repoet.** Bibliotekerne hentes som afhængigheder via `lib_deps` i `platformio.ini`. Deres licens følger med deres egen kode.
2. **`THIRD_PARTY.md`** i roden lister hvert bibliotek, version, licens og link.
3. **Ved udgivelse af færdige firmware-binærfiler** (f.eks. på GitHub Releases) medfølger `THIRD_PARTY.md` og licensteksterne, og kildekoden er offentlig. Det opfylder også LGPL's krav om, at brugeren skal kunne genlinke med en ændret version af biblioteket.
4. Hvis vi en dag **kopierer** et kodestykke fra et andet projekt, bevares dets copyright-header, og licensen skal være kompatibel med vores.

Vi bruger **ingen kode fra ShotMarker eller andre kommercielle systemer**. Løsningen er udviklet ud fra fysikken (TDoA og Mach-kegle) og offentlig dokumentation for ESP32/SX1262.

## 3. Forventede afhængigheder og licenser

| Komponent | Licens | Kompatibel med GPL-3.0? | Kompatibel med MIT-projekt? |
|---|---|---|---|
| ESP-IDF (inkl. MCPWM-driver) | Apache-2.0 | ✅ (kun GPL**v3**, ikke v2) | ✅ |
| Arduino-ESP32 core | LGPL-2.1 | ✅ | ✅ (som linket bibliotek) |
| RadioLib | MIT | ✅ | ✅ |
| ESPAsyncWebServer (ESP32Async) | LGPL-3.0 | ✅ | ✅ (som linket bibliotek) |
| AsyncTCP (ESP32Async) | LGPL-3.0 | ✅ | ✅ (som linket bibliotek) |
| FreeRTOS (via ESP-IDF) | MIT | ✅ | ✅ |
| OLED-, OneWire- og DS18B20-biblioteker | Verificeres i Fase 3 | – | – |

Apache-2.0 (ESP-IDF) er kompatibel med GPL**v3**, men ikke med GPLv2. Det er en af grundene til at vælge v3.

## 4. Færre afhængigheder = færre licensspørgsmål

Forslag: **MCP4725** (2 bytes over I2C) og **DS18B20** (ESP-IDF's indbyggede `onewire_bus`-komponent via RMT, eller et par hundrede linjer egen kode) skrives selv i projektet. Så er de eneste tredjepartsbiblioteker RadioLib (MIT) og ESPAsyncWebServer/AsyncTCP (LGPL-3.0), som begge er veldokumenterede og velvedligeholdte.
