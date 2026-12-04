# Fase 3 – Firmware til skiveenheden (TX)

> Status: **udkast til godkendelse**. Solver og skudlogik er testet på PC ([`firmware/tx/test/host`](../firmware/tx/test/host)). Hardware-delen er syntakstjekket, men **endnu ikke bygget med PlatformIO eller kørt på et board**. Det sker ved første bring-up.

## 1. Byg og flash

```bash
cd firmware/tx
pio run                    # byg
pio run -t upload          # flash (USB-C, CP2102)
pio device monitor         # seriel konsol 115200 baud
```

- **Platform:** [pioarduino](https://github.com/pioarduino/platform-espressif32) (Arduino-ESP32 3.x / ESP-IDF 5.x). Den officielle `espressif32`-platform kan have en ældre Arduino-kerne uden `driver/mcpwm_cap.h`.
- **Afhængigheder:** kun RadioLib (MIT). DS18B20, MCP4725 og 1-Wire er skrevet i projektet (ADR-014 / docs/08 §4).
- Fælles headers hentes fra `firmware/common/include` (`protocol.h`, `pins_tx.h`, `board_heltec_v3.h`).

### Test uden hardware (PC)

```bash
firmware/tx/test/host/run.sh
```

Kræver kun `g++`. Testene dækker:
- præcision over hele skiven med 4 og 3 sensorer og forskellig jitter
- overlyd med korrekt og forkert hastighed
- seriefit af c_eff
- .22LR-kædelogik (mundingsknald, træf og centrumstræf)
- afvisning af nabobane.

## 2. Moduler

| Fil | Ansvar | Core |
|---|---|---|
| `main.cpp` | Opstart: Wi-Fi/BT/OLED fra, init af moduler, selvtest, CLI-loop | 1 |
| `capture.cpp` | MCPWM capture (2 grupper, 6 kanaler), ISR, capture-vindue, lockout/re-arm, selvtest, autokalibrering | 1 |
| `processor.cpp/.h` | **Ren C++.** Skudlogik: løsning, validering, over-/underlydstilstand, .22LR-kæde, c_eff-seriefit | 1 |
| `solver.cpp/.h` | **Ren C++.** TDoA-solver: lineær startløsning + Levenberg-Marquardt, seriefit | 1 |
| `radio_link.cpp` | LoRa via RadioLib: TX-kø, ACK/retry, duty-cycle-budget, heartbeat, CONFIG/CMD | 0 |
| `sensors.cpp` | DS18B20 (egen 1-Wire), batterimåling (V3.2: ADC_Ctrl HIGH) | 0 |
| `dac.cpp` | MCP4725 på Wire1, ratiometrisk tærskel inkl. hysterese-korrektion | – |
| `config.cpp` | Konfiguration i NVS (Preferences), nøgle/værdi-redigering | – |
| `cli.cpp` | Seriel kommandolinje og testtilstand | 1 |

## 3. Hardware-capture

| MCPWM | Kanal 0 | Kanal 1 | Kanal 2 |
|---|---|---|---|
| Gruppe 0 | A (GPIO4) | B (GPIO5) | C (GPIO6) |
| Gruppe 1 | D (GPIO7) | A-reference (GPIO4) | **B-reference (GPIO5)** – nyt i Fase 3 |

- **To referencer:** D kan omregnes til gruppe 0's tidsbase via A, eller via B hvis mikrofon A er død. Uden B-referencen ville en defekt A-mikrofon også gøre D ubrugelig. Prisen er, at en eventuel 5. mikrofon (forslag A8) skal have en anden løsning.
- **ISR** (`on_capture`): accepterer kun **første** flanke pr. kanal pr. vindue, gemmer den hardware-låste tællerværdi og vækker capture-tasken. Den kører på core 1, fordi interrupts allokeres på den core, der registrerer callbacks.
- **Capture-vindue:** starter ved første flanke og lukkes **tidligt**, når A, B, C, D og mindst én reference er fanget. Ellers lukkes det efter `window_ms` (8 ms).
- **Tider:** usigneret subtraktion (wrap-sikker), konverteret med timerens faktiske opløsning (`mcpwm_capture_timer_get_resolution`, forventet 80 MHz). Kanaler med usandsynlige værdier kasseres.
- **Blanking:** ISR'en ignorerer flanker, mens LoRa sender (+2 ms).

## 4. Skudlogik (processor)

### 4.1 Valg af model

| `mode` | Model | Hastighed |
|---|---|---|
| `super` (5.56/.308) | Mach-kegle | c_eff fra `v`, erstattes af **seriefit**, så snart der er ≥ 4 brugbare skud |
| `sub` (.22LR) | Punktkilde | c(T) |
| `auto` | `super` hvis v > c, ellers `sub` | – |

### 4.2 Validering

| Tjek | Resultat |
|---|---|
| < 3 sensorer | 2 sensorer → `PKT_MISS` (sandsynligvis skud med defekt sensor). 1 sensor → ignoreres (støj). |
| Solver konvergerer ikke | `PKT_MISS` (årsag 4) |
| Løsning > 2× rammen | Ignoreres (nabobane, ekko, refleksion) |
| Løsning uden for rammen + 10 % | Skud med `FLAG_OUTSIDE` |
| RMS-residual > grænse (20 µs) | `FLAG_LOWQUAL`; > 3× grænse → `PKT_MISS` (årsag 3) |
| Overlyd uden kendt/fittet hastighed eller v < 1,2·c | `FLAG_LOWQUAL` |

### 4.3 Rettelse af plan-bølge-afvisningen fra Fase 1 (ADR-020)

Under implementeringen viste det sig, at **et træf tæt på centrum giver præcis samme ankomstmønster som mundingsknaldet forfra**: alle 4 mikrofoner hører lyden næsten samtidig. Den simple plan-bølge-afvisning fra Fase 1 ville altså **kassere centrumstræf**. Logikken er derfor ændret og afhænger nu af tilstanden:

- **Overlyd:** Chokbølgen ankommer altid **før** mundingsknaldet, og knaldet falder i lockout (≤ 300 m). Første gyldige hændelse er derfor skuddet. Der er ingen plan-bølge-afvisning.
- **Underlyd (.22LR), kædelogik:**
  1. En gyldig, plan-agtig hændelse (alle ankomster inden for 150 µs) **parkeres** (Hold). Kort re-arm.
  2. Kommer der en ny gyldig hændelse inden for `chain_ms` (80 ms), var den første mundingsknaldet. Den nye sendes som skud.
  3. Kommer der ingen, var den parkerede et **centrumstræf**, og den sendes efter `chain_ms`.
  4. Ekkoer og refleksioner fra siden løses til positioner langt uden for rammen og afvises.

`chain_ms = 80` dækker .22LR op til ca. 200 m (knald-til-træf ca. 33 ms på 100 m). Værdien kan konfigureres.

### 4.4 Solver

- **Startløsning:** lineariseret TDoA (Chan-agtig) for 4 sensorer, 3×3 ligningssystem.
- **Forfining:** Levenberg-Marquardt på (x, y, c·t₀) med residualer i meter.
- **Hurtig vej:** konvergerer startløsningen inden for rammen med residual < 2 µs, stoppes der. Det er vigtigt på ESP32-S3, hvor `double` er software-emuleret.
- **3 sensorer eller fejlet startløsning:** flere startpunkter (centrum, kvadranter, nærmeste sensor). Løsningen med lavest residual vælges, og løsninger inden for rammen foretrækkes (der kan være 2 hyperbelløsninger).
- **Seriefit af c_eff:** grov skanning over [c; 2,5c] og derefter gyldent snit. Kun 4-sensor-skud mindst 15 cm fra centrum bruges, fordi centrumskud ikke indeholder information om c. De seneste 12 skud gemmes. Serien nulstilles ved ny serie (`CMD_RESET_SHOTNO`) eller ændret geometri/ballistik.

### 4.5 Testresultater (PC, `run.sh`)

| Test | Resultat |
|---|---|
| Støjfri, 4 sensorer, 1500 × 1500 mm i 50 mm-net | maks. fejl < 0,001 mm |
| Støjfri, 3 sensorer (hver sensor fjernet) | maks. fejl < 0,001 mm |
| Jitter 0,5 µs / 1 µs / 2 µs RMS | RMS 0,19 / 0,37 / 0,75 mm |
| Overlyd 650 m/s, korrekt c_eff, 0,5 µs jitter | RMS 0,22 mm |
| Overlyd, c_eff ignoreret | **RMS 98 mm** (bekræfter at Mach-korrektionen er nødvendig) |
| Overlyd, v 5 % for høj | RMS 11,6 mm |
| Seriefit (8 skud, 1 µs støj) | c_eff-fejl 0,09 % |
| Processor: v = 700 indtastet, sand 650 | Skud 1–4: 9–14 mm fejl → skud 5–8 (efter fit): 0,2–1 mm |
| .22LR: knald + træf 5 ms senere | Træffet rapporteres korrekt |
| .22LR: centrumstræf uden knald | Parkeres og rapporteres efter 80 ms |
| Kilde 3 m til siden | Afvist |

## 5. LoRa

- RadioLib `SX1262` med Heltec-pins, TCXO 1,8 V, DIO2 som RF-switch, CRC 2 byte.
- **Sendevindue:** kun når capture er i lockout med tid nok tilbage, eller når der har været ro i > 2 s, eller når enheden er afvæbnet. Aldrig mens en .22-hændelse er parkeret.
- **Duty cycle:** token bucket på 10 % (360 s/time).
- **ACK:** 300 ms timeout, 3 forsøg med tilfældig backoff. Uden ACK gemmes pakken (op til 8) og sendes igen efter næste heartbeat.
- **Heartbeat:** hvert 30. s eller på `CMD_REQ_STATUS`.
- **CONFIG** gemmes i NVS. `thresh_mV = 0` starter autokalibrering.
- **CMD_SLEEP**, version 1: afvæbner og slukker AFE (hvis Q1 er monteret). Ægte dvale (ESP32 deep sleep + SX1262 RX-duty-cycle) kommer i en senere version (forslag C1).

## 6. Seriel kommandolinje (115200 baud)

| Kommando | Funktion |
|---|---|
| `help` | Oversigt |
| `status` | Tilstand, temperatur, batteri, model og aktuel c |
| `cfg` / `set <nøgle> <værdi>` / `save` / `defaults` | Konfiguration. Nøgler: `node thresh pol mode v lockout window rearm chain resid dx dy power autoarm` |
| `arm` / `disarm` | Armér / afvæbn |
| `selftest` | Testpuls på alle kanaler; OK hvis alle 4 fanges med < 5 µs spredning |
| `autocal` | Automatisk tærskel (kræver ro på banen) |
| `dac <mV>` | Rå DAC-spænding (måling med multimeter på TP VTH) |
| `temp <°C>` / `temp auto` | Manuel temperatur / DS18B20 |
| `raw on\|off` | Rå capture-ticks for hver hændelse |

### Testtilstand (ingen mikrofoner nødvendige)

| Kommando | Eksempel | Funktion |
|---|---|---|
| `sim x y [jitter]` | `sim 120 -340 0.5` | Genererer ideelle ankomsttider for (x, y) i mm med aktuel temperatur/model, tilføjer jitter (µs), løser og viser fejl og **beregningstid på ESP32** |
| `times tA tB tC tD` | `times 0 812.4 1630.2 -` | Løser fra ankomsttider i µs. `-` = sensor mangler. |
| `sweep [jitter] [trin]` | `sweep 1 25` | Fejlstatistik over hele skiven + gennemsnitlig beregningstid |
| `chain x y [delay]` | `chain 0 0 5` | .22LR-scenarie: mundingsknald + træf efter `delay` ms |
| `simtx x y` | `simtx 50 -20` | Sender et simuleret skud via LoRa. Bruges til at teste basestationen (Fase 4). |

## 7. Bring-up-tjekliste

1. **Uden AFE:** Flash, åbn konsollen, kør `status`, `sim 100 100`, `sweep`. Notér beregningstiden.
2. **Krydsreference (forslag E3):** Forbind GPIO4–7 til én fælles firkantpuls (f.eks. GPIO39 med en ledning) og kør `raw on`. De korrigerede tider skal være ens inden for ±2 ticks.
3. **Med AFE, uden mikrofoner:** `dac 1650` → mål VTH ≈ 1,65 V. `selftest` → 4 kanaler OK.
4. **Polaritet:** `raw on`, klap foran én mikrofon. Trigger den ikke ved negativ polaritet, så prøv `set pol pos` og flyt loddebroerne (docs/09 §6).
5. **Autokalibrering** på banen med ro: `autocal`.
6. **Skud:** .22LR på 25 m med bagplade. Sammenlign med hullerne i papiret. Gentag med riffel på 100–300 m.

## 8. Kendte begrænsninger og næste skridt

- Ikke bygget med PlatformIO endnu. API-navne følger ESP-IDF 5.x `mcpwm_cap.h` og RadioLib 7.x, men skal bekræftes ved første build.
- Capture-ISR'en er ikke IRAM-sikker i den prækompilerede Arduino-kerne. NVS-skrivning kan forsinke den nogle ms, men tælleren er hardware-låst, så tidsstemplerne påvirkes ikke.
- Ægte dvale (C1) og kalibrering af mikrofonpositioner (A1) mangler. A1 hører naturligt til web-UI'et i Fase 4.
- OLED bruges ikke på TX. Status læses via seriel og LoRa.
