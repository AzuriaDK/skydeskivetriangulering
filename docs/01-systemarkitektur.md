# Fase 1 – Systemarkitektur

> Status: **udkast til godkendelse**. Åbne punkter står i [05-beslutninger.md](05-beslutninger.md).

## 1. Overblik

Systemet består af to identiske Heltec WiFi LoRa 32 V3-boards med hver sin rolle:

| Enhed | Rolle | Radioer i brug |
|---|---|---|
| **TX – skiveenhed** | Detekterer chokbølgen med 4 mikrofoner, tidsstempler i hardware, beregner (x, y), sender via LoRa | Kun LoRa (Wi-Fi + BT **slukket**) |
| **RX – basestation** | Modtager skud, kvitterer (ACK), serverer web-UI, sender konfiguration til skiven | LoRa + Wi-Fi AP |

Positionen beregnes **på skiven (TX)**. Rå tidsforskelle sendes dog også med, så RX/browseren kan genberegne skuddet, hvis f.eks. projektilhastigheden ændres bagefter (se [protokol](03-lora-protokol.md)).

## 2. Dataflow

```
TX (skive)
 Mic ×4 ─► AFE: bias → AC-kobling → forstærkning/båndpas → komparator m. hysterese
           (fælles tærskel fra MCP4725 DAC, individuel seriemodstand pr. kanal)
        ─► GPIO4..7 ─► MCPWM capture (hardware-latch af 32-bit tæller, 80 MHz)
        ─► ISR (IRAM): gem tick + sæt kanalbit; 1. flanke starter vinduestimer
        ─► [vindue udløber] ─► FreeRTOS task-notify ─► solver-task:
              1. offset-korrektion mellem MCPWM-gruppe 0 og 1
              2. TDoA relativt til første ankomst
              3. c(T) fra DS18B20, derefter c_eff(v_bullet)
              4. Gauss-Newton (x, y, t₀) – evt. (x, y, t₀, c_eff)
              5. validering (residual, rammetjek, plan-bølge-afvisning)
        ─► binær pakke ─► RadioLib SX1262 TX (kun i lockout-perioden)
        ◄─ ACK / CONFIG / CMD fra RX

RX (skytte)
 SX1262 RX ─► magic/version-tjek, dedup på (node_id, seq) ─► ACK tilbage
        ─► JSON ─► WebSocket-broadcast ─► browser (SVG-skive, statistik, status)
 Browser-indstillinger ─► WebSocket ─► CONFIG/CMD-pakke ─► TX
```

### Kernefordeling (ESP32-S3 dual-core)

| Enhed | Core 0 | Core 1 |
|---|---|---|
| TX | RadioLib / LoRa-task, DS18B20, batteri, heartbeat | MCPWM capture-ISR (IRAM), solver-task |
| RX | Wi-Fi, AsyncWebServer, WebSockets | LoRa-task (RadioLib), OLED |

## 3. Hardware-tidsstempling med MCPWM capture

### 3.1 Begrænsningen

ESP32-S3 har **2 MCPWM-grupper**. Hver gruppe har **én** capture-timer og **3** capture-kanaler. 4 mikrofoner kræver derfor begge grupper, og de to grupper har **hver sin tæller med vilkårlig fase**. Rå tidsstempler fra gruppe 0 og gruppe 1 kan ikke sammenlignes direkte.

### 3.2 Løsning: krydsreference pr. skud

Mic A føres via GPIO-matrixen ind i en kanal i **begge** grupper. En fysisk GPIO kan godt føde flere periferi-indgange.

| MCPWM | Kanal 0 | Kanal 1 | Kanal 2 |
|---|---|---|---|
| Gruppe 0 | Mic A (GPIO4) | Mic B (GPIO5) | Mic C (GPIO6) |
| Gruppe 1 | Mic D (GPIO7) | **Mic A (GPIO4) – reference** | (fri) |

Ved hvert skud:

```
offset = (uint32_t)(G1.A − G0.A)        // usigneret → wrap-sikker
t_D    = (uint32_t)(G1.D − offset)      // D omregnet til gruppe 0's tidsbase
```

Det giver:
- **Ingen drift.** Begge capture-timere kører på samme APB-clock (80 MHz).
- **Intet sync-problem.** Offset måles på ny ved hvert skud.
- **Wrap-sikkerhed.** 32-bit ved 80 MHz giver wrap ca. hvert 53,7 s, og det håndteres med usigneret subtraktion. TDoA er højst ca. 7 ms, altså langt under wrap-perioden.
- **Backup.** Begge capture-timere kan nulstilles samtidig ved boot via en GPIO-sync-kilde. Det verificeres ved bring-up i Fase 3.

> **Skal verificeres i Fase 3:** at ESP-IDF's `mcpwm_new_capture_channel()` accepterer samme `gpio_num` i to grupper uden at omkonfigurere pinnen destruktivt. Hvis ikke, kan GPIO-matrixen kobles manuelt med `esp_rom_gpio_connect_in_signal()`.

### 3.3 Opløsning og jitter

- Tick = 12,5 ns, svarende til ca. 4,3 µm ved 343 m/s.
- Indgangen synkroniseres til APB, så jitter er ±1 tick.
- Den faste forsinkelse gennem GPIO-matrixen er ens for alle kanaler og forsvinder, når der tages tidsforskelle.
- Tælleren låses **i hardware** på flanken. ISR-latens påvirker derfor ikke nøjagtigheden, kun risikoen for at overse en ekstra flanke. Det modvirkes af:
  - capture kun på **stigende flanke**
  - hysterese i komparatoren (Fase 2)
  - ISR i IRAM, Wi-Fi og BT slukket på TX
  - en softwareregel om, at **kun første flanke pr. kanal tæller** pr. skud.

## 4. Fysik: chokbølge og effektiv lydhastighed

### 4.1 Lydens hastighed

```
c(T) = 331,3 + 0,606 · T      [m/s, T i °C]
```

Følsomhed: 0,177 % pr. °C.

### 4.2 Overlydsprojektiler – Mach-keglen

Ved overlyd hører mikrofonerne **ikke** en punktkilde i træfpunktet, men den Mach-kegle, kuglen trækker efter sig. Antag at kuglen går vinkelret gennem skiveplanet i punktet P til tiden t₀, og at mikrofon *i* ligger i afstanden rᵢ fra kuglebanen. Så rammer keglen mikrofonen, når kuglen er nået rᵢ·√(M²−1) forbi planet:

```
tᵢ = t₀ + rᵢ · √(M² − 1) / v  =  t₀ + rᵢ · √(1 − (c/v)²) / c
```

Matematisk er det samme problem som en punktkilde, men med en **effektiv udbredelseshastighed**:

```
c_eff = c / √(1 − (c/v)²)        (v > c)
c_eff = c                        (v ≤ c, underlyd → punktkilde)
```

| v ved skiven | c = 343 m/s → c_eff | Skalafejl hvis c_eff ignoreres |
|---|---|---|
| 450 m/s | 530 m/s | 35 % |
| 650 m/s | 404 m/s | 15 % |
| 850 m/s | 375 m/s | 8,6 % |
| 1000 m/s | 365 m/s | 6,1 % |

**Konsekvens:** Solveren **skal** kende projektilhastigheden ved skiven (`v_bullet`, sættes i web-UI). Alternativt kan c_eff fittes som 4. ukendt, se §6.

Følsomhed over for fejl i v (ved 850 m/s): `dc_eff/c_eff = −0,194 · dv/v`. Altså giver 10 % fejl i v en skalafejl på 1,9 %, hvilket er ca. 14 mm ved 75 cm fra centrum. v bør derfor kendes inden for ca. 2–3 %, eller fittes automatisk.

### 4.3 Mikrofonplacering i forhold til skiveplanet

Står alle 4 mikrofoner i **samme plan parallelt med skiven**, f.eks. lidt foran papiret, giver det kun en fælles tidsforskydning, som forsvinder i t₀. Mikrofonerne behøver altså ikke ligge i selve skiveplanet, men de skal ligge i **samme plan**.

### 4.4 Skrå kuglebane

Modellen forudsætter vinkelret gennemgang. Ved en skrå bane, f.eks. skydning ned ad en skråning eller kraftig sidevind, giver det en systematisk forskydning. Det kan modelleres senere, se [forslag](04-forslag-og-udvidelser.md).

## 5. Timing: capture-vindue, lockout og blanking

### 5.1 Geometri

Diagonalen på 150 × 150 cm er 2,12 m. Den maksimale TDoA i værste fald (underlyd, c = 343 m/s) er derfor **6,2 ms**.

### 5.2 Parametre

| Parameter | Standard | Interval | Begrundelse |
|---|---|---|---|
| **Capture-vindue** | 8 ms fra 1. flanke | 4–15 ms | Maks. TDoA plus margin. Afhænger af mikrofonafstanden. |
| **Lockout** | 1000 ms | 200–3000 ms | Mundingsknaldet ankommer **efter** chokbølgen (se tabel). |
| **TX-blanking** | LoRa airtime + 2 ms | – | 868 MHz-burstet kan koble ind i AFE'en. Capture er maskeret, mens vi sender. |
| **Heartbeat-vindue** | Kun hvis idle > 2 s | – | Heartbeat må ikke ramme et skud. |

Hvor længe efter chokbølgen mundingsknaldet ankommer (ca., overlydsriffel):

| Afstand | Kuglens flyvetid | Lydens flyvetid | Knald efter chokbølge |
|---|---|---|---|
| 100 m | ≈ 0,12 s | ≈ 0,29 s | ≈ 170 ms |
| 300 m | ≈ 0,40 s | ≈ 0,87 s | ≈ 475 ms |
| 600 m | ≈ 0,9 s | ≈ 1,75 s | ≈ 850 ms |

Lockout på 1000 ms dækker op til ca. 700 m. Det der ligger ud over, fanges af plan-bølge-afvisningen (§7).

> **Underlyd (f.eks. .22LR på 50 m):** Mundingsknaldet kan ankomme **før** kuglen, fordi kuglen bremses til under lydens hastighed. Lockout hjælper ikke her. Det er plan-bølge-afvisningen, der forhindrer, at knaldet registreres som et skud.

### 5.3 Tilstandsmaskine (TX)

```
          ┌─────────────────────────────────────────────────────────┐
          ▼                                                         │
      [ARMED] ── 1. flanke ──► [CAPTURING] ── vindue udløbet ──► [SOLVING]
          ▲                    (8 ms)                               │
          │                                                         ▼
          │                                                  [TRANSMIT]
          │                                                  (blanking aktiv)
          │                                                         │
          └──────────── lockout udløbet ◄──── [LOCKOUT] ◄───────────┘

      [DISARMED/SLEEP] ◄── CMD fra RX ──► [ARMED]
      [SELFTEST]       ── TEST_INJ-puls på alle kanaler, tjek capture
```

### 5.4 Håndtering når vinduet udløber

| Antal triggede sensorer | Handling |
|---|---|
| 4 | Overbestemt løsning, residual bruges som kvalitetsmål |
| 3 | Præcis bestemt (x, y, t₀) med kendt c_eff. Op til 2 hyperbel-løsninger, og den inden for rammen vælges. `FLAG_3SENSOR`. |
| < 3 | `PKT_MISS` med sensormaske. UI'et viser f.eks. "sensor B svarer ikke". |

## 6. Solver (overblik – implementeres i Fase 3)

- **Model:** `tᵢ = t₀ + ‖P − Mᵢ‖ / c_eff`, ukendte (x, y, t₀).
- **Startgæt:** lineariseret løsning (Chan/Fang-agtig) eller centroid vægtet efter ankomstorden.
- **Iteration:** Gauss-Newton, typisk 3–6 iterationer, i float (ESP32-S3 har hardware-FPU til single precision).
- **4-ukendte-tilstand (valgfri):** (x, y, t₀, c_eff) med 4 sensorer giver præcis bestemt løsning uden redundans. Den bruges som diagnostik og til at estimere v_bullet over en serie (median), ikke pr. skud.
- **Output:** (x, y), RMS-residual og antal iterationer.

## 7. Validering mod falske skud

| Tjek | Kriterium (startværdi) | Fanger |
|---|---|---|
| **Plan-bølge-afvisning** | Alle ankomster inden for ca. 150 µs **og** højt residual | Mundingsknald, skud på nabobaner, fjern støj |
| **Residual-grænse** | RMS > 20 µs medfører afvisning/`FLAG_LOWQUAL` | Ekkoer, sensor der trigger på forkert hændelse |
| **Rammetjek** | Uden for mikrofonramme + 10 % medfører `FLAG_OUTSIDE` | Fejlløsninger, rikochetter |
| **Første flanke pr. kanal** | Kun første capture pr. kanal pr. vindue | Ringning, ekkoer inden for vinduet |
| **Komparator-hysterese** | Hardware (Fase 2) | Dobbeltflanker i µs-området |

Alle grænseværdier kan konfigureres og justeres efter feltforsøg.

## 8. Fejlbudget (estimat, punkt 75 cm fra centrum)

| Fejlkilde | Størrelse | Positionsfejl |
|---|---|---|
| Timer-opløsning (12,5 ns) | ±1 tick | < 0,01 mm |
| Amplitudeafhængig trigger-forsinkelse ("walk") | ca. 0,5–2 µs | 0,2–0,7 mm |
| Temperatur 1 °C forkert | 0,18 % i c | ca. 1,3 mm |
| Temperatur 5 °C forkert (sol på føler) | 0,9 % | ca. 6,6 mm |
| v_bullet 5 % forkert (850 m/s) | 0,97 % i c_eff | ca. 7 mm |
| Mikrofonposition 2 mm forkert | – | ca. 1–3 mm |
| Skrå kuglebane 2° | – | Afhænger af geometri, Fase 3 |

**Konklusion:** Elektronikken er ikke den begrænsende faktor. Det er **temperatur, projektilhastighed og mikrofongeometri**, og derfor fokuserer [forslagene](04-forslag-og-udvidelser.md) på kalibrering af netop dem.

## 9. Koordinatsystem og mikrofongeometri

Origo ligger i skivens centrum. +x peger mod højre og +y opad, **set fra skytten**. Enheden er mm.

```
  A (−dx/2, +dy/2)          B (+dx/2, +dy/2)
        ┌──────────────────────┐
        │                      │
        │          +y          │
        │          ▲           │
        │          └─► +x      │
        │                      │
        └──────────────────────┘
  D (−dx/2, −dy/2)          C (+dx/2, −dy/2)
```

Standard er dx = dy = 1500 mm. Værdierne kan konfigureres via `PktConfig`, hvis mikrofonerne monteres uden for papiret.

## 10. Strømforbrug (estimat, TX)

| Forbruger | Strøm |
|---|---|
| ESP32-S3, CPU 80–160 MHz, Wi-Fi/BT slukket | ca. 25–40 mA |
| SX1262 i RX (lytter efter downlink) | ca. 5 mA |
| AFE (4 op-amp-kanaler + 4 komparatorer + DAC) | ca. 1–2 mA |
| SX1262 TX 14 dBm (ca. 60 ms pr. skud) | ca. 45 mA (kortvarigt) |
| **Gennemsnit** | **ca. 35–50 mA**, svarende til ca. 60 timer på 2500 mAh |

> Light sleep er **ikke** muligt i armeret tilstand, fordi MCPWM kræver APB-clock. Se forslaget om fjernstyret dvale i [04-forslag-og-udvidelser.md](04-forslag-og-udvidelser.md).
