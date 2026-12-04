# Fase 2 – Analog front-end og PCB (KiCad)

> Status: **udkast til godkendelse**.
> Komplet forbindelsestabel: [`hardware/afe-netliste.csv`](../hardware/afe-netliste.csv) · stykliste: [`hardware/afe-bom.csv`](../hardware/afe-bom.csv). Begge genereres af [`tools/afe_netlist.py`](../tools/afe_netlist.py), så de altid stemmer overens. Ret i scriptet, ikke i CSV-filerne.

## 1. Overblik

AFE-printet er et **bærebord**: Heltec V3.2 sættes i to 18-polede hunheadere, og printet indeholder 4 identiske mikrofonkanaler, fælles referencer, tærskel-DAC, 1-Wire-stik og forsyningsfiltrering.

```
            ┌──────────────────────── kanal n (×4) ─────────────────────────────────────────────┐
 MICBIAS    │                                                                                    │
 (3V3A/RC)  │  R01 2k2                                       C04 15p                             │
    ●───────┼──/\/\──┐                                   ┌────||────┐                            │
            │        │ MICn_T   R02 100R   MICn_F        │ R04 220k │                            │
 Jn Tip ●───┼────────┴──────────/\/\──┬───────||────┬────┼───/\/\───┤                            │
            │        │                │   C02 1n    │    │          │                            │
            │   D01 ESD          C01 100p      INn_P│    │  ┌──────┐│ AMPn_OUT  R06 100R  SIGn   │
            │        │                │             ├────┼─►│+     ││──────┬────/\/\────●──► SJ │
            │       GND              GND   R03 82k  │    │  │ U1   ├┘     TP                     │
            │                              to VREF ─┘    └─►│−     │                             │
 Jn Ring ●──┼─ GND (mic-retur)            C06 22p→GND  INn_N└──────┘                             │
 Jn Sleeve●─┼─ GND (skærm, ved stikket)   C03 2p2←TINJ    │                                      │
            │                                          R05 2k2                                   │
            │                                             │ INn_G                                │
            │                                          C05 39n C0G                               │
            │                                             │                                      │
            │                                            GND                                     │
            │                                                                                    │
            │   Komparator (standard: negativ trigger, SJ01/SJ02 bro 1–2)                        │
            │                                                                                    │
            │   VTH ──SJ01── R07 10k ──┬── IN+ ┌────────┐                                        │
            │                          │       │ U2/U3  │ CMPn_OUT   R09 33R                     │
            │                 R08 1M ──┼───────┤        ├────┬───────/\/\───► GPIO (CMP_A..D)    │
            │                          │       │        │    │                                   │
            │   SIGn ──SJ02────────────┼── IN− └────────┘    │                                   │
            │                          └─────────────────────┘ (R08: hysterese fra OUT til IN+)  │
            └────────────────────────────────────────────────────────────────────────────────────┘
```

Komponentreferencer pr. kanal: **Rn01–Rn09, Cn01–Cn06, Dn01, SJn01–SJn02, Jn, TPn**, hvor n = 1–4 svarer til mikrofon A–D.

## 2. Signalerne vi skal håndtere

| Signal | Typisk ved mikrofonen | Spektrum | Ønsket |
|---|---|---|---|
| Chokbølge 5.56/.308 (N-bølge) | 130–150 dB SPL, stigetid få µs, varighed ca. 150–400 µs | Bredbåndet, hovedenergi 2–10 kHz, stejle flanker > 20 kHz | ✅ Trigger på forkanten |
| .22LR træf i bagplade | Anslået 95–115 dB SPL (skal måles, E5) | Bredbåndet transient 1–20 kHz | ✅ Trigger |
| Mundingsknald ved skiven | 90–115 dB (afstandsafhængigt) | Overvejende < 1 kHz efter udbredelse | ❌ Dæmpes, rest afvises i firmware |
| Vindstøj | Høj, men lavfrekvent | < 200 Hz | ❌ Dæmpes kraftigt |
| 868 MHz / 2,4 GHz RF | – | MHz–GHz | ❌ Filtreres før op-amp-indgangen |

**Polaritet:** De fleste 2-polede elektretkapsler er **inverterende**: overtryk giver et negativt spændingsudsving, fordi JFET-trinnet i kapslen er en common-source-forstærker. Forstærkertrinnet er ikke-inverterende, så **chokbølgens overtryksfront giver et negativt udsving på AMPn_OUT**. Komparatoren trigger derfor som standard, når signalet falder **under** VTH (VTH < VREF). Hvis prototypen viser modsat polaritet, vendes det med lodde-jumperne SJn01/SJn02 (pad 2–3), uden at printet skal laves om. Se §9.

## 3. Trin for trin med beregninger

### 3.1 Forsyning

| Net | Kilde | Filter | Formål |
|---|---|---|---|
| `+3V3` | Heltec 3V3 (LDO) | – | Digital: I2C pull-ups, DS18B20 |
| `+3V3_SW` | Via R11 (0 Ω bro) eller Q1 (AO3401, valgfri, styret af GPIO40) | – | Mulighed for at slukke AFE i dvale |
| `+3V3A` | FB1 ferrit 220 Ω @ 100 MHz | C4 10 µF + C5 100 nF + lokal afkobling pr. IC | Analog forsyning |
| `VREF` | R1/R2 10k/10k (0,1 %) fra 3V3A | C1 10 µF + C2 100 nF (fc ≈ 3 Hz) | Midtpunkt 1,65 V for op-amp-indgange |
| `MICBIAS` | R3 100 Ω fra 3V3A | C3 100 µF **elektrolyt/polymer** (fc ≈ 16 Hz) | Elektret-forsyning |

- **VREF og MCP4725 er begge ratiometriske med 3V3A.** MCP4725 bruger VDD som reference. Tærsklen *relativt til VREF* er dermed uafhængig af små ændringer i forsyningsspændingen.
- **C3 må ikke være keramisk.** MICBIAS er direkte koblet til signalet via 2k2, og keramiske X5R/X7R-kondensatorer er piezoelektriske. Stød og vibration i kassen ville blive til signal.
- Mikrofonstrøm ca. 0,5 mA pr. kapsel. Spændingsfald i R3 ca. 0,2 V, så MICBIAS ≈ 3,1 V og kapselspændingen ≈ 2,0 V, hvilket er inden for 9767/6027-kapslernes arbejdsområde.

### 3.2 Mikrofon, kabel og stik

| TRS | Leder | Mikrofon-ende | AFE-ende |
|---|---|---|---|
| **Tip** | Signal + bias | Kapslens udgang (+, isoleret pad) | MICn_T |
| **Ring** | Mikrofon-retur | Kapslens stel (−, forbundet til kapslens hus) | GND, ført til op-amp-området |
| **Sleeve** | Skærm | **Ikke forbundet** (afisoleres og krympes) | GND **direkte ved stikket** |

Brug 2-leder skærmet kabel (f.eks. mikrofonkabel 2×0,14 mm² + skærm). Skærmen forbindes **kun i AFE-enden**, så der ikke dannes jordsløjfe gennem rammen, og så skærmstrømme ikke løber i signalets retur.

### 3.3 Indgangsbeskyttelse og RF-filter

| Komponent | Værdi | Funktion |
|---|---|---|
| Dn01 | PESD5V0S1BL (SOD-323) | ESD ved stikket. Lav kapacitet, klemmer ±5 V-transienter fra kabel og lyn i nærheden. |
| Rn02 | 100 Ω | Begrænser strøm og danner RF-filter |
| Cn01 | 100 pF C0G | RF-lavpas med kildeimpedans ≈ 2,3 kΩ → ca. 0,7 MHz. Dæmper 868 MHz og 2,4 GHz med > 60 dB. |
| Cn06 | 22 pF C0G | RF-bypass direkte på op-amp-indgangen (fc ≈ 88 kHz med 82k) |

### 3.4 AC-kobling = højpas, pol 1

`fc1 = 1 / (2π · R03 · C02) = 1 / (2π · 82 kΩ · 1 nF) = 1,94 kHz`

R03 biaser samtidig op-amp-indgangen til VREF. MCP6024 har bias-strøm i pA-området, så DC-fejlen er nul.

### 3.5 Forstærker (MCP6024, ikke-inverterende)

| Størrelse | Formel | Værdi |
|---|---|---|
| Forstærkning (mellemfrekvens) | 1 + R04/R05 = 1 + 220k/2k2 | **101 × (40 dB)** |
| Højpas, pol 2 | 1 / (2π · R05 · C05) = 1 / (2π · 2k2 · 39 nF) | **1,85 kHz** |
| Lavpas | 1 / (2π · R04 · C04) = 1 / (2π · 220k · 15 pF) | **48 kHz** |
| DC-forstærkning | C05 blokerer, så trinnet er en spændingsfølger | **1 ×** → udgang hviler på VREF |
| Op-amp-båndbredde | GBW / gain = 10 MHz / 101 | ca. 99 kHz (ikke begrænsende) |

- **R05/C05 går til GND, ikke VREF.** Så løber signalstrømmen ikke i VREF-nettet, og der er ingen krydstale mellem kanalerne via VREF.
- **C05 skal være C0G** (1206). En X7R-kondensator er piezoelektrisk og sidder i forstærkerens mest følsomme punkt.
- **Lavpas på 48 kHz frem for 25 kHz** (ændret fra ADR-012): En højere grænse bevarer chokbølgens stejle forkant (stigetid ca. 7 µs i stedet for 14 µs). Det mindsker den amplitudeafhængige trigger-forsinkelse ("walk"). Elektretkapslen begrænser selv båndbredden til ca. 15–20 kHz.

### 3.6 Samlet frekvensgang (2 sammenfaldende HP-poler + 1 LP-pol)

| Frekvens | Dæmpning | Hvad ligger her |
|---|---|---|
| 50 Hz | ca. −63 dB | Vind, brum |
| 200 Hz | ca. −39 dB | Vind |
| 500 Hz | ca. −24 dB | Mundingsknald på afstand |
| 1 kHz | ca. −13 dB | Mundingsknald |
| **ca. 2,9 kHz** | **−3 dB** (nedre grænse) | |
| 3–40 kHz | ±3 dB (40 dB forstærkning) | Chokbølge, træfstøj |
| 48 kHz | −3 dB (øvre grænse) | |

### 3.7 Komparator med hysterese (MCP6562)

**Standardkonfiguration** (SJn01 og SJn02 bro 1–2, negativ trigger):
- IN+ = VTH via Rn07 (10 kΩ), hysterese via Rn08 (1 MΩ) fra udgangen
- IN− = signal (SIGn)
- Udgangen går **høj**, når signalet falder under VTH. MCPWM capturer den stigende flanke.

| Størrelse | Beregning | Værdi |
|---|---|---|
| Ekstern hysterese | 3,3 V · R07 / (R07 + R08) = 3,3 · 10k / 1,01M | **ca. 33 mV** (+ ca. 3,5 mV intern) |
| Hysterese set fra indgangen (÷101) | | ca. 0,33 mV → ca. 1 dB under tærsklen |
| DC-forskydning af tærskel, når udgang er lav | VTH · R07/(R07+R08) | ca. 1 % → korrigeres i firmware |
| Udbredelsesforsinkelse | Datablad | ca. 50 ns typ. – **ens for alle kanaler**, så den forsvinder i tidsforskellene |
| Rn09 | 33 Ω i serie ved komparatoren | Dæmper ringning og EMI på sporet til ESP32 |

Positiv trigger (SJn01/SJn02 bro 2–3): IN+ = signal via 10k (hysterese virker nu på signalsiden), IN− = VTH. Udgangen går høj, når signalet stiger over VTH.

### 3.8 Tærskel (MCP4725 → VTH)

- **U4 MCP4725A0**, adresse **0x60** (A0 til GND), på I2C bus 1 (GPIO41/42), forsynet fra 3V3A.
- Filter: R4 1 kΩ + C6 1 µF **C0G** → fc ≈ 160 Hz. Det fjerner DAC-støj og glitches ved opdatering.
- Opløsning: 3,3 V / 4096 = **0,81 mV pr. trin**.
- Firmwaren arbejder med **ΔV = VREF − VTH** (negativ trigger) eller **VTH − VREF** (positiv trigger).

Tærskel ↔ lydtryk ved mikrofonen (kapsel −44 dBV/Pa ≈ 6,3 mV/Pa, forstærkning 101):

| ΔV ved komparator | Ved kapslen | Svarer til |
|---|---|---|
| 50 mV | 0,5 mV | ca. 72 dB SPL |
| 100 mV | 1,0 mV | ca. 78 dB SPL |
| 500 mV | 5,0 mV | ca. 92 dB SPL |
| 1,5 V | 15 mV | ca. 101 dB SPL |

**Udgangspunkt for standardtærskler** (justeres efter E5 og autokalibrering):
- `MODE_SUBSONIC` (.22LR): ΔV ≈ 200–400 mV
- `MODE_SUPERSONIC`: ΔV ≈ 800–1200 mV. Chokbølgen er 20–40 dB kraftigere og mætter forstærkeren, men kun forkanten bruges, og den er ren.

### 3.9 Forstærkningsvarianter (kun modstandsskift)

| Brug | R04 | C04 | Gain | Hvornår |
|---|---|---|---|---|
| **Standard** | 220k | 15 pF | 40 dB | Både .22LR og riffel |
| Høj følsomhed | 470k | 6,8 pF | 47 dB | Hvis E5 viser svag .22-træfstøj |
| Kun riffel | 47k | 68 pF | 27 dB | Mindre mætning, mere støjmargin |

### 3.10 Selvtest (TEST_INJ, GPIO39)

GPIO39 → R8 1 kΩ → net TINJ → Cn03 2,2 pF ind på hver kanals IN+. Et 3,3 V-trin giver ca. 7 mV på indgangen og dermed ca. 0,7 V på AMPn_OUT. Det udløser komparatoren ved enhver realistisk tærskel. Der er ingen DC-påvirkning. Alle 4 kanaler skal capture **inden for ±2 ticks af hinanden**, og det verificerer også MCPWM-krydsreferencen (forslag E3).

### 3.11 Øvrigt

- **DS18B20:** J6 (JST-XH 3-pol: GND, DQ, VDD), R7 4k7 pull-up, C7 100 nF. Føleren sidder i kabel uden for kassen.
- **I2C pull-ups:** R5/R6 4k7 til +3V3.
- **Testpunkter:** AMP1–4_OUT (TP1–4), VREF, 3V3A, VTH, MICBIAS, GND (TP5–9).

### 3.12 Strømforbrug for AFE

| Del | Strøm |
|---|---|
| MCP6024 (4 × ca. 1 mA) | ca. 4 mA |
| MCP6562 ×2 | ca. 0,2 mA |
| 4 elektretkapsler | ca. 2 mA |
| MCP4725 + VREF-deler | ca. 0,4 mA |
| **I alt** | **ca. 6,5 mA** |

Det er mere end de 1–2 mA, der blev anslået i Fase 1. TX-estimatet bliver dermed ca. 40–55 mA i alt.

## 4. PCB-layoutregler (2 lag, 1,6 mm FR-4)

### 4.1 Lagopbygning og stel

1. **Bundlag = ubrudt GND-plan** under hele AFE-området. Ingen spor i bundlaget under AFE'en, og **ingen slidser**. Er et kryds uundgåeligt, laves det med et spor på højst 5 mm.
2. **Ét fælles GND** (ingen opdelt AGND/DGND). Adskillelsen sker med **placering**: digitale returstrømme fra Heltec og ESP32 holdes i deres egen ende af printet, så de aldrig løber under AFE'en.
3. **Toplag:** signaler plus GND-fyld, sammensyet med bundplanet via ca. hver 5. mm rundt om AFE-området og langs printkanten.
4. **"Stjernepunktet"** er C1/C4-området: VREF-, 3V3A- og MICBIAS-afkoblingerne samles tæt og går med flere vias direkte i planet.

### 4.2 Zoneinddeling

```
 ┌───────────────────────────────────────────────────────────────────┐
 │  J1  J2  J3  J4   (TRS-stik langs kanten, sleeve → GND via ved stik)│
 │  D/RF-filter ×4                                                    │
 │  ┌──────────── ANALOG ZONE ─────────────┐                          │
 │  │ U1 (op-amp) · VREF · MICBIAS · C3     │  U4 DAC · C6             │
 │  │ U2 / U3 (komparatorer)                │                          │
 │  └───────────────────────────────────────┘                          │
 │  ─ ─ ─ ─ ─ ─ ─ ─ ≥ 10 mm afstand / GND-pour ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─   │
 │  ┌──────────── DIGITAL ZONE ──────────────────────────────────────┐ │
 │  │ Heltec V3.2 (hunheadere)  · J6 DS18B20 · R5/R6 · FB1            │ │
 │  │ Heltecs 2,4 GHz-chipantenne og LoRa-stik vender VÆK fra AFE     │ │
 │  └────────────────────────────────────────────────────────────────┘ │
 └───────────────────────────────────────────────────────────────────┘
```

- **Heltec-modulet placeres med sin antenne-ende ud over printkanten** eller over en kobberfri zone (keep-out på begge lag under 2,4 GHz-antennen). LoRa-pigtail føres direkte væk fra AFE'en til en SMA-gennemføring i kassen.
- **Komparatorudgange (CMP_A–D)** er de eneste digitale signaler, der krydser fra analog til digital zone. Før dem samlet, hold dem væk fra op-amp-indgangene, og lad GND-fyld ligge mellem dem og analoge spor. Længdeforskelle er ligegyldige (10 cm ≈ 0,6 ns).
- **I2C (SDA1/SCL1)** og **DQ** holdes i den digitale zone. U4 placeres i grænsen, så kun VTH (DC) går ind i analogzonen.

### 4.3 Følsomme noder (højimpedante)

`INn_P`, `INn_N`, `INn_G`, `CMPn_P`:
- **Så korte som muligt**, < 10 mm. Komponenterne placeres direkte ved U1/U2/U3's ben.
- **Guard:** GND-fyld omkring, ingen digitale spor inden for 5 mm.
- Kanalerne lægges **parallelt og ens** (copy/paste af layout pr. kanal), så forsinkelser og parasitter er ens.

### 4.4 Afkobling

- 100 nF (0603) **højst 2 mm** fra hver VDD-pin, med via direkte til GND-planet ved kondensatorens stelpad.
- Bulk-kondensatorer (C4, C11, C15) inden for 10 mm.
- 3V3A føres **stjerneformet** fra C4 til hver IC, ikke i kæde.

### 4.5 Stik og skærm

- TRS-stik langs **én** printkant. Sleeve-pad → GND med **2–3 vias lige ved stikket**.
- **ESD-dioden Dn01 sidder < 5 mm fra stikket** med sin egen stel-via, så ESD-strømmen går i planet ved kanten og aldrig under op-amp'en.
- Ring (mic-retur) føres som spor sammen med tip-signalet til op-amp-området og går i planet ved C1/C4 ("stjernepunktet").

### 4.6 Fremstilling

- Minimum spor/afstand: 0,2/0,2 mm. Signalspor 0,25 mm, forsyning 0,5 mm.
- Vias: 0,3 mm bor / 0,6 mm pad.
- Overfladebehandling: ENIG eller HASL blyfri.
- Komponenter 0603 (kondensatorer, der skal være C0G, i 1206 hvor værdien kræver det).
- Konformcoating (akryl) anbefales til udendørs brug. Masker stik og testpunkter.

## 5. Sådan tegnes skemaet i KiCad

1. Opret symboler/footprints efter `hardware/afe-bom.csv` (de fleste findes i KiCads standardbiblioteker under de angivne footprint-navne).
2. Brug **net labels med præcis de netnavne**, der står i `hardware/afe-netliste.csv` (`MIC1_T`, `IN1_P`, `VTH` osv.). Så kan skemaet tjekkes direkte mod tabellen.
3. Heltec V3.2: lav et symbol med to 1×18-rækker og tildel pinnumre efter **Heltecs officielle V3.2-pinoutdiagram**. CSV'en angiver forbindelser pr. GPIO-navn.
4. Kør ERC, eksportér netliste, og sammenlign med CSV'en (scriptet kan senere udvides til at gøre det automatisk).

## 6. Prototype og bring-up (før PCB-bestilling – forslag E5)

1. **Breadboard/veroboard, én kanal**, præcis som i §3. Mål på TP (AMP_OUT) med oscilloskop eller USB-lydkort.
2. **Polaritet:** Klap hårdt foran mikrofonen eller brug en startpistol/ballon. Overtryksfronten skal give et **negativt** udsving på AMP_OUT. Hvis det er positivt, vælges pad 2–3 på SJn01/SJn02.
3. **Feltmåling på banen, 25 og 50 m med .22LR, og 100–300 m med riffel:**
   - Amplitude og stigetid for træf og chokbølge
   - Amplitude af mundingsknald ved skiven, efter filteret
   - Tid mellem knald og træf (.22)
4. Justér om nødvendigt gain (§3.9) og standardtærskler, før printet bestilles.

## 7. Afvigelser fra Fase 1

| Emne | Fase 1 | Fase 2 | Begrundelse |
|---|---|---|---|
| Lavpas | ca. 25 kHz | **48 kHz** | Mindre walk-fejl (§3.5) |
| AFE-strøm | 1–2 mA | **ca. 6,5 mA** | Faktisk forbrug for MCP6024 og elektretter |
| Polaritet | Ikke afklaret | **Lodde-jumpere SJn01/SJn02** | Afhænger af kapslen, så den afgøres ved bring-up |
