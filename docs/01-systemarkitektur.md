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
| Gruppe 1 | Mic D (GPIO7) | **Mic A (GPIO4) – reference** | **Mic B (GPIO5) – reference 2** (tilføjet i Fase 3, så D kan bruges selvom A er defekt) |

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

Med mikrofonkvadrat 1600 × 1600 mm (se [07-mekanik](07-mekanik-og-mikrofonplacering.md)) er diagonalen 2,26 m. Den maksimale TDoA i værste fald (underlyd, c = 343 m/s) er derfor **6,6 ms**.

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
      [ARMED] ── 1. flanke ──► [CAPTURING] ── 4/4 captured ──► [SOLVING]
          ▲                    (maks. 8 ms)   eller timeout         │
          │                                                         │
          ├──── kort re-arm (2 ms) ◄──── afvist (plan-bølge m.m.) ──┤
          │                                                         ▼
          │                                                  [TRANSMIT]
          │                                                  (blanking aktiv)
          │                                                         │
          └──────────── lockout udløbet ◄──── [LOCKOUT] ◄───────────┘

      [DISARMED/SLEEP] ◄── CMD fra RX ──► [ARMED]
      [SELFTEST]       ── TEST_INJ-puls på alle kanaler, tjek capture
```

### 5.4 Vinduet lukkes tidligt og afviste hændelser giver hurtig re-arm

- **Tidlig lukning:** Vinduet lukkes, **så snart alle 4 kanaler har captured**, og ellers når de 8 ms er gået. Det er afgørende for .22LR (se §11), hvor kuglen kan ankomme kun ca. 4 ms efter mundingsknaldet.
- **Differentieret lockout:**
  - **Gyldigt skud** (sendt som SHOT): fuld lockout (standard 1000 ms).
  - **Afvist hændelse** (plan-bølge, højt residual, < 3 sensorer): kun **kort re-arm** (standard 2 ms, konfigurerbar), så et skud, der ankommer lige efter mundingsknaldet, ikke går tabt. Hver kanal genarmeres først, når dens komparator er gået lav igen.

### 5.5 Håndtering når vinduet udløber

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
| ~~Plan-bølge-afvisning~~ → **tilstandsafhængig logik** (ADR-020) | Overlyd: første gyldige hændelse er skuddet. Underlyd: plan-agtig hændelse parkeres og erstattes af et senere træf inden for 80 ms. | Mundingsknald. **Rettet i Fase 3:** et centrumstræf giver samme mønster som et knald forfra, se [docs/10 §4.3](10-fase3-firmware-tx.md#43-rettelse-af-plan-bølge-afvisningen-fra-fase-1-adr-020). |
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

Standard er dx = dy = **1600 mm**: mikrofonerne sidder 50 mm uden for hjørnerne af det 1500 × 1500 mm store papir. Se [07-mekanik-og-mikrofonplacering.md](07-mekanik-og-mikrofonplacering.md). Værdierne kan konfigureres via `PktConfig`.

## 10. Strømforbrug (estimat, TX)

| Forbruger | Strøm |
|---|---|
| ESP32-S3, CPU 80–160 MHz, Wi-Fi/BT slukket | ca. 25–40 mA |
| SX1262 i RX (lytter efter downlink) | ca. 5 mA |
| AFE (4 op-amp-kanaler + 4 komparatorer + DAC + elektretter) | ca. 6,5 mA (se [Fase 2 §3.12](09-fase2-afe-og-pcb.md)) |
| SX1262 TX 14 dBm (ca. 60 ms pr. skud) | ca. 45 mA (kortvarigt) |
| **Gennemsnit** | **ca. 40–55 mA**, svarende til ca. 50 timer på 2500 mAh |

> Light sleep er **ikke** muligt i armeret tilstand, fordi MCPWM kræver APB-clock. Se forslaget om fjernstyret dvale i [04-forslag-og-udvidelser.md](04-forslag-og-udvidelser.md).

## 11. Ammunitionsprofiler

Afklaret: **.22LR (standard velocity, uden lyddæmper) på korte afstande, 5.56 og .308 på op til 300 m.** De to typer stiller vidt forskellige krav, så firmwaren får en **tilstand** (`mode` i `PktConfig`), der vælges i web-UI'et.

| Tilstand | Ammunition | Lydkilde mikrofonerne hører | Solver-model |
|---|---|---|---|
| `MODE_SUPERSONIC` | 5.56, .308 | Mach-kegle (chokbølge) fra kuglen | c_eff = c / √(1 − (c/v)²) |
| `MODE_SUBSONIC` | .22LR standard/match | Træfstøj i skiven (punktkilde i træfpunktet) | c_eff = c |
| `MODE_AUTO` | – | Vælges ud fra `v_bullet` og aktuel c | – |

### 11.1 Riffel: 5.56 og .308 på lang afstand

Hastigheden **ved skiven** falder meget med afstanden. Tabellen giver vejledende værdier, som afhænger af ladning og BC:

| Afstand | 5.56 (55–62 gr, ca. 930–990 m/s ved mundingen) | .308 (168–175 gr, ca. 790–820 m/s) |
|---|---|---|
| 100 m | ca. 830–880 m/s | ca. 730–760 m/s |
| 300 m | ca. 620–690 m/s | ca. 620–650 m/s |
| 600 m | ca. 400–480 m/s ⚠️ | ca. 490–520 m/s |
| 800 m | transonisk ⚠️ | ca. 420–440 m/s ⚠️ |

**Ejerens brug: maks. 300 m.** Hastigheden ved skiven er derfor altid ≥ ca. 600 m/s, og det transoniske område er ikke relevant. Rækkerne for 600 og 800 m er kun med som reference.

**Følsomheden for fejl i v stiger kraftigt, når kuglen nærmer sig lydens hastighed:**

```
dc_eff / c_eff = − (c/v)² / (1 − (c/v)²) · dv/v
```

| v ved skiven | Faktor | 5 % fejl i v giver skalafejl | Positionsfejl 75 cm fra centrum |
|---|---|---|---|
| 850 m/s | 0,19 | 1,0 % | ca. 7 mm |
| 600 m/s | 0,49 | 2,5 % | ca. 18 mm |
| 450 m/s | 1,39 | 7,0 % | ca. 52 mm |

**Konsekvens ved ≤ 300 m:** Faktoren er højst ca. 0,5, så 5 % fejl i v giver højst ca. 18 mm ved kanten. Det er acceptabelt med en god indtastet værdi (forslag A7), men det automatiske seriefit (§11.3) bevares, fordi det gør resultatet uafhængigt af, hvor præcist man kender ammunitionen.

**Transonisk grænse:** Under ca. Mach 1,2 (ca. 410 m/s) bliver chokbølgen svag og løsrevet, og modellen bliver upålidelig. Firmwaren sætter `FLAG_LOWQUAL`, og UI'et advarer, hvis `v_bullet < 1,2·c`. Det er ikke relevant ved ≤ 300 m, men systemet kan teknisk bruges til ca. 500–600 m (5.56) og ca. 800 m (.308).

### 11.2 .22LR på kort afstand – den svære del

**Problem 1: Der er ingen chokbølge.** Standard velocity-.22LR (ejerens ammunition) har ca. 320–340 m/s ved mundingen fra en riffelpibe og er på 25–50 m bremset til ca. 300–320 m/s, altså under lydens hastighed ved skiven. Mikrofonerne hører kun **træfstøjen**, når kuglen slår igennem papir og bagplade. Det er en punktkilde i træfpunktet, hvilket matematisk er det nemme tilfælde, men signalet er **langt svagere** end en riffels chokbølge.

**Problem 2: Mundingsknaldet ankommer først.** Lyden er hurtigere end kuglen:

| Afstand | Mundingsknald ankommer | Kuglen ankommer (ca. 320 m/s) | Forskel |
|---|---|---|---|
| 25 m | 73 ms | ca. 78 ms | **ca. 5 ms** |
| 50 m | 146 ms | ca. 158 ms | ca. 12 ms |
| 100 m | 292 ms | ca. 325 ms | ca. 33 ms |

På 25 m kan mundingsknaldet ved skiven desuden være **kraftigere** end selve træfstøjen.

**Problem 3: Transonisk om vinteren.** c falder med temperaturen. Ved −10 °C er c = 325 m/s, så ammunition på 330 m/s bliver **marginalt overlyd**, og modellen bryder sammen. High velocity-ammunition (ca. 370–390 m/s) er overlyd de første 50–100 m.

**Løsning i designet:**

1. **Tidlig vindueslukning og kort re-arm (§5.4).** Mundingsknaldet ankommer som en næsten plan bølge til alle 4 mikrofoner inden for ca. 100 µs. Vinduet lukkes straks, plan-bølge-tjekket afviser hændelsen, og systemet er klar igen efter ca. 2 ms, i god tid før kuglen ankommer.
2. **Analogt filter (input til Fase 2).** Mundingsknaldet har efter 25–100 m mest energi under ca. 1 kHz, mens træfstøjen er et skarpt bredbåndet transient. Et højpasfilter omkring 2 kHz (2. orden) favoriserer træffet og dæmper samtidig vindstøj.
3. **Profil-afhængig tærskel.** `MODE_SUBSONIC` bruger lavere tærskel og højere forstærkning end riffeltilstanden. DAC'en (ADR-002) gør det muligt at skifte fra web-UI'et.
4. **Mekanisk forstærkning af træflyden.** En stiv bagplade (f.eks. 3–4 mm Coroplast eller hård pap) direkte bag papiret giver et skarpt "knæk" frem for et dæmpet "puf". Se forslag B6.
5. **Advarsel om ammunition.** UI'et anbefaler standard/match-ammunition (≤ 330 m/s) og advarer, hvis `v_bullet` ligger i det transoniske område ved aktuel temperatur.
6. **Ingen lyddæmper (afklaret).** Mundingsknaldet er derfor fuldt kraftigt ved skiven, og punkt 1, 2 og 4 er **obligatoriske**. Feltforsøget (E5) er særligt vigtigt.
7. **MODE_AUTO til .22LR:** Standard velocity kan om vinteren være marginalt overlyd de første meter efter mundingen. Ved skiven er den underlyd ned til ca. −25 °C, så underlydsmodellen gælder. Firmwaren kan desuden afprøve begge modeller og vælge den med lavest residual.

> **Risiko:** .22LR er systemets mest usikre anvendelse og skal **feltafprøves tidligt** med prototype-AFE'en, før printet bestilles (se forslag E5). Riffeldelen er velkendt teknik (samme princip som ShotMarker).

### 11.3 Automatisk estimat af c_eff (riffeltilstand)

Med kun 4 mikrofoner er (x, y, t₀, c_eff) **præcist bestemt** pr. skud, uden redundans. Det er støjfølsomt. For skud nær centrum er c_eff desuden **uobserverbar**, fordi alle afstande er ens, så alle tidsforskelle er ≈ 0.

Derfor estimeres c_eff **fælles for hele serien**:

- N skud giver 4N ligninger og 3N + 1 ukendte, altså overbestemt.
- Fælles Gauss-Newton med én c_eff og individuelle (x, y, t₀) pr. skud.
- Skud tæt på centrum vejes naturligt lavt, fordi de bidrager med lidt information.
- **Fase 3:** Første skud i en serie løses med den indtastede v_bullet. Fra ca. 3–5 skud genberegnes c_eff, og **alle** skud i serien genberegnes ud fra de rå `dt_q`.
- Genberegningen kan ske på RX/i browseren, fordi rå TDoA sendes med (ADR-005).

Valgfri hardware-udvidelse: en **5. mikrofon** (f.eks. midt på overkanten) giver redundans pr. skud. MCPWM gruppe 1 CAP2 er fri til formålet (se forslag A8).
