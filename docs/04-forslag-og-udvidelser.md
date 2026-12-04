# Forslag og udvidelser

Forslag ud over grundspecifikationen, sorteret efter **effekt på præcision og brugbarhed**. Ifølge [fejlbudgettet](01-systemarkitektur.md#8-fejlbudget-estimat-punkt-75-cm-fra-centrum) er elektronikken ikke flaskehalsen. Det er **temperatur, projektilhastighed og mikrofongeometri**, og derfor står de forslag først.

Prioritet: 🔴 = anbefales stærkt · 🟠 = god værdi · 🟢 = nice-to-have

---

## A. Præcision og kalibrering

### A1. 🔴 Geometri-kalibrering med kendte træf
Mikrofonernes faktiske position afviger altid nogle mm fra det nominelle kvadrat, og det giver en direkte positionsfejl.
- **Procedure:** Skyd 5–10 skud, mål de faktiske huller på papiret med lineal, og indtast dem i web-UI'et.
- **Beregning:** Mindste kvadraters fit af de 8 mikrofonkoordinater, eventuelt også c_eff, ud fra de rå `dt_q` i hver SHOT-pakke (derfor sendes de med).
- Resultatet gemmes i TX's NVS via `PKT_CONFIG` (udvidet med mic-offsets i en v2-pakke).

### A2. ✅ Automatisk estimat af projektilhastighed (c_eff) – nu krav (ADR-011)
> Fastlagt som seriebaseret fælles fit, se [arkitektur §11.3](01-systemarkitektur.md#113-automatisk-estimat-af-c_eff-riffeltilstand).

v_bullet kendes sjældent præcist ved skiven. Hvis den er 5 % forkert, bliver positionen ca. 7 mm forkert 75 cm fra centrum.
- Med 4 sensorer løses (x, y, t₀, c_eff) pr. skud.
- Hen over en serie bruges **medianen**, som er robust over for udsving.
- Web-UI'et viser "estimeret v ved skiven: 812 m/s" og tilbyder at låse den værdi.
- Bonus: skytten får en grov hastighedsmåling ved skiven gratis.

### A3. 🔴 Strålingsskjold til temperaturføleren
DS18B20 i direkte sol kan vise 5–15 °C for meget. Det giver 1–3 % skalafejl.
- Placér føleren i skygge, i et lille hvidt, ventileret skjold (f.eks. stablede plastunderskåle), **ikke** inde i elektronikkassen.
- Firmwaren kan desuden sammenligne med RX's egen temperatur, hvis der kommer en DS18B20 på RX (se D4).

### A4. 🟠 Luftfugtighed
Fugt ændrer lydhastigheden med op til ca. 0,3–0,5 % mellem tør og mættet luft ved sommertemperaturer. BOM'en er låst, men en BME280 (temperatur, fugt og tryk på I2C bus 1) er et billigt fremtidigt drop-in. Indtil da kan fugt indtastes manuelt i web-UI'et.

### A5. 🟠 Korrektion for skrå kuglebane
Ved skydning op eller ned ad bakke giver en skrå bane en systematisk forskydning. Det kan modelleres med indtastet vinkel, eller estimeres med to mikrofonplaner (8 mikrofoner), men det kræver ny hardware.

### A6. 🟢 Korrektion af amplitudeafhængig trigger-forsinkelse ("walk")
En kraftig puls krydser tærsklen før en svag. Firmwaren kan korrigere med en model baseret på afstanden til hver mikrofon, eller man kan i Fase 2 bruge **constant-fraction-diskrimination**. Effekten er under 1 mm, så det har lav prioritet.

### A7. 🔴 Ballistisk forudsigelse af hastighed ved skiven
I web-UI'et indtastes mundingshastighed, BC (G1/G7) og afstand. RX beregner den forventede hastighed ved skiven med en simpel punktmasse-model og sender den som startgæt i `v_bullet`. Seriefittet (A2) finjusterer derefter. Det giver et godt startgæt for de første skud i en serie, hvor seriefittet endnu ikke har data. Profiler gemmes pr. våben/ammunition, f.eks. ".308 175 SMK" og "5.56 M193".

### A8. 🟢 5. mikrofon til lange afstande (lav prioritet ved ≤ 300 m)
En ekstra mikrofon midt på overkanten giver redundans pr. skud (5 ligninger, 4 ukendte), så c_eff og et residual kan bestemmes **for hvert enkelt skud**. MCPWM gruppe 1 CAP2 bruges nu som B-reference (Fase 3). En 5. mikrofon kræver derfor, at B-referencen opgives, eller at den 5. kanal tidsstemples på en anden måde. Kræver en ekstra op-amp- og komparatorkanal (f.eks. MCP6021 + MCP6561), dvs. en BOM-ændring. Kan forberedes som ubestykket footprint på printet i Fase 2.

## B. Robusthed i felten

### B1. 🔴 Mekanisk beskyttelse af mikrofoner og kabler
Mikrofonerne sidder i hjørnerne og **bliver** ramt på et tidspunkt.
- Mikrofonerne monteres bag en skrå stålplade (AR500, eller blot 3–5 mm stål), der afbøjer nedad. De skal kunne "se" skiveplanet uden at stå i skudlinjen.
- Kablerne føres bag eller under skiven. Rammen beskytter dem.
- Hver mikrofon monteres i et blødt gummi- eller skumophæng, så vibrationer fra rammen ikke kobles ind (rammen ringer, når træ eller pap rammes).

### B2. 🔴 Vindskærm på mikrofonerne
Et open-cell skumvindhætte (som på en kameramikrofon) dæmper vindstøj markant ved lave frekvenser uden at påvirke chokbølgens µs-front nævneværdigt. Det supplerer højpasfilteret fra Fase 2.

### B3. 🟠 Detektion af ødelagt mikrofon eller kabel
- **Selvtest (TEST_INJ, GPIO39):** Ved boot og på kommando injiceres en puls i alle 4 AFE-indgange. Kanaler, der ikke capturer, markeres i heartbeat `status`.
- **Kabelbrud:** Brug TRS-hunstik med switch-kontakt eller mål DC-biasspændingen. Et frakoblet elektret ændrer bias. Det kræver en ADC-pin, og GPIO2 er reserveret til formålet. Det kan multiplekses, eller man kan nøjes med kanal A.

### B4. 🟠 Vandtæt kabinet
IP65-kasse, kabelforskruninger eller panelmonterede vandtætte jackstik, og en lille pose silica gel. Antennen monteres udvendigt med SMA-gennemføring.

### B5. 🟠 Beskyttelse mod nabobaner
- `node_id` og validering mod plan-bølge og residual er allerede med.
- Hvis flere skiver står tæt, kan de få forskellige `node_id` og deles om frekvensen. Eventuelt kan de køre på forskellige kanaler (869,45 / 869,525 / 869,60 MHz med BW 62,5 kHz).

### B6. 🔴 Stiv bagplade til .22LR
Placér 3–4 mm Coroplast eller hård pap direkte bag skivepapiret. Et .22-projektil gennem kun papir giver et svagt, dæmpet "puf", mens en stiv plade giver et skarpt, bredbåndet knæk, som er lettere at detektere og tidsstemple. Bagpladen udskiftes efter behov. Pladen bør være af samme type hver gang, så tærsklen passer.

### B7. ⛔ Lyddæmper (fravalgt af ejeren)
> Bevaret til reference. Uden lyddæmper bliver B6, filteret (ADR-012) og feltforsøget (E5) vigtigere.

Med lyddæmper reduceres mundingsknaldet typisk 20–30 dB. For .22LR på 25–50 m er det det mest effektive enkelttiltag mod falske triggere, fordi knaldet ellers ankommer få ms før træffet og kan være kraftigere end træfstøjen.

### B8. 🟠 Ammunitionsadvarsel i UI
Advar, hvis `v_bullet` ligger i det transoniske område (0,9–1,2 × c ved aktuel temperatur). Det rammer især .22LR om vinteren (c = 325 m/s ved −10 °C) og 5.56 ud over ca. 500–600 m.

## C. Strøm og drift

### C1. 🟠 Fjernstyret dvale (`CMD_SLEEP`)
Armeret bruger TX ca. 35–50 mA (MCPWM kræver APB, så light sleep er ikke muligt).
- I pauser og mellem skydedage sendes `CMD_SLEEP`. ESP32 går i deep sleep (< 20 µA), og SX1262 kører i **RX-duty-cycle-tilstand** (ca. 1 mA). SX1262 lytter så periodisk og vækker ESP32 på DIO1, når RX sender et wake-up med lang preamble.
- AFE'en slukkes via AFE_EN (GPIO40).
- Batteriet kan så holde i uger på standby.

### C2. 🟢 Solcellelader på skiven
En lille 6 V/2 W solcelle på Heltecs ladekreds (via 5 V-indgangen) til permanent opstillede skiver.

### C3. 🟢 OTA-opdatering
- RX: OTA via web-UI'et (upload af `.bin`).
- TX: `CMD_OTA` aktiverer midlertidigt et Wi-Fi AP på skiven i 5 minutter, så man kan uploade firmware, når man alligevel er ude ved skiven.

## D. Web-UI og skytteoplevelse (Fase 4)

### D1. 🔴 Skivetyper og pointberegning
Vælg skive (f.eks. DGI/DDS-riffelskiver, ISSF 300 m, F-Class) med korrekte ringdiametre og automatisk point og X-tælling pr. skud.

### D2. 🔴 Gruppestatistik
- **MPI** (gennemsnitligt træfpunkt) med markering
- **Ekstrem spredning** (ES), **middelradius** (MR), standardafvigelse i x og y
- Ramme om gruppen. Valgfrit kan sigtekorrektion vises: "MPI ligger 3,2 cm lavt og 1,1 cm til venstre, svarende til 4 klik op og 1 klik højre" ved indtastet afstand og klikværdi (MOA eller MRAD).

### D3. 🟠 Sessionslog og eksport
RX gemmer hver serie i LittleFS (CSV/JSON) med tidspunkt, temperatur og indstillinger. Download fra web-UI'et, og eventuel genberegning med andre parametre takket være de rå `dt_q`.

### D4. 🟠 Prøveskud og konkurrence
Prøveskud-tilstand (vises, men tæller ikke) og serier med fast antal skud.

### D5. 🟢 Lyd og vibration på telefonen
`navigator.vibrate()` og et kort bip ved træf. Det er praktisk, når man ligger bag kikkerten.

### D6. 🟢 Flere skiver
Web-UI'et viser en fane pr. `node_id`, så flere skytter eller baner kan dele én basestation.

## E. Udvikling og test

### E1. 🔴 Python-simulator og testvektorer (`tools/`)
Et lille Python-script, der:
- genererer ankomsttider for vilkårlige (x, y), temperatur, v_bullet og støj (jitter og walk),
- skriver dem som kommandoer til TX's serielle testtilstand (Fase 3),
- og sammenligner TX's svar med facit.

Så kan solveren regressionstestes uden hardware, og man kan se fejlfordelingen over hele skiven (hvor er geometrien svag?).

### E5. 🔴 Tidligt feltforsøg med .22LR (før PCB-bestilling)
.22LR er systemets største tekniske risiko (se [arkitektur §11.2](01-systemarkitektur.md#112-22lr-på-kort-afstand--den-svære-del)). Byg én AFE-kanal på breadboard eller veroboard, og optag signalet med en billig USB-lydkort/oscilloskop-opstilling på 25 og 50 m:
- amplitude og stigetid for træfstøj (med og uden bagplade)
- amplitude og spektrum af mundingsknaldet ved skiven
- tidsforskel mellem knald og træf

Resultaterne bruges til at fastlægge gain, filtergrænser og standardtærskler i Fase 2.

### E2. 🟠 Rå-data-tilstand
En debug-indstilling, hvor TX streamer rå capture-ticks for alle kanaler via seriel og LoRa. Det er uvurderligt, når AFE-tærsklerne skal indstilles i felten.

### E3. 🟠 Bring-up-test af MCPWM-krydsreferencen
Første test i Fase 3: én signalgenerator (eller GPIO39 som testpuls) kobles til alle 4 indgange samtidig. Alle 4 korrigerede tidsstempler skal være ens inden for ±1–2 ticks. Det verificerer både krydsreferencen og ens forsinkelse i GPIO-matrixen.

### E4. 🟢 Versionsstyret KiCad-projekt
KiCad-filer i `hardware/kicad/`, og eventuelt KiBot i GitHub Actions, der automatisk genererer PDF-skema, Gerbers og BOM ved hvert push.

## F. Regulering

- 869,40–869,65 MHz: maks. 500 mW ERP og 10 % duty cycle (ERC REC 70-03 / EN 300 220). Standardindstillingen på 14 dBm ligger langt under grænsen.
- Wi-Fi AP på RX: 2,4 GHz med standardeffekt, uden særlige krav.
- Tjek den gældende danske frekvensplan (Styrelsen for Dataforsyning og Infrastruktur), før effekten øges væsentligt.
