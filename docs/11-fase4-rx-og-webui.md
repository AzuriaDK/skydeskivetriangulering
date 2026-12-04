# Fase 4 – Basestation (RX) og web-UI

> Status: **udkast til godkendelse**. Web-UI'et er testet i en headless browser med simulerede data, og browser-solveren er testet med Node. RX-firmwaren er syntakstjekket, men **endnu ikke bygget med PlatformIO eller kørt på et board**.

![Web-UI på desktop (simulerede data)](img/webui-desktop.png)

## 1. Byg, flash og første opstart

```bash
cd firmware/rx
pio run -t upload && pio device monitor
```

- Web-UI'et (`firmware/rx/web/`) pakkes automatisk som gzip ind i firmwaren før hvert build (`tools/embed_web.py`, `extra_scripts`). Der er ingen separat LittleFS-upload, og LittleFS bruges kun til skudloggen.
- **Første opstart:** Uden gemt Wi-Fi starter basestationen sit eget netværk.
  - **SSID `Skydeskive`, adgangskode `skydeskive`** → `http://192.168.100.1`
  - Åbn ⚙️ → *Wi-Fi*, indtast UniFi-netværket → basestationen genstarter og forbinder.
  - Derefter: `http://skydeskive.local` (mDNS) eller den IP, der vises på OLED'en. Lav gerne en DHCP-reservation i UniFi.
  - Kan den ikke forbinde inden for 15 s, starter den igen sit eget netværk (fallback).
- Wi-Fi kan også sættes via seriel: `wifi <ssid> <kode>`. `ap` glemmer Wi-Fi.

Afhængigheder (se [THIRD_PARTY.md](../THIRD_PARTY.md)): RadioLib (MIT), ESPAsyncWebServer + AsyncTCP (LGPL-3.0), ThingPulse SSD1306 (MIT).

## 2. Moduler

| Fil | Ansvar |
|---|---|
| `main.cpp` | Opstart, PRG-knap, seriel konsol, OLED-opdatering |
| `lora_rx.cpp` | LoRa-modtagelse, **ACK straks** (skiven venter maks. 300 ms), dedup på (node, seq), downlink-kø med retry, duty cycle |
| `web.cpp` | Wi-Fi (STA → AP-fallback), mDNS, HTTP, WebSocket `/ws`, CSV-download |
| `store.cpp` | Aktuel serie i RAM (200 skud), CSV-log i LittleFS (roteres ved 1 MB), NVS: serienummer, skivekonfiguration, UI-indstillinger, Wi-Fi |
| `oled.cpp` | Status: Wi-Fi/IP, seneste skud, skivens batteri/RSSI og alder, antal klienter |
| `web/index.html` | Web-UI (HTML/CSS/JS/SVG, ingen eksterne afhængigheder) |
| `web/solver.js` | TDoA-solver i browseren (samme metode som TX) |

**PRG-knap:** kort tryk = ny serie · 1–5 s = OLED til/fra · > 5 s = glem Wi-Fi (eget AP efter genstart).

## 3. Web-UI

| Funktion | Beskrivelse |
|---|---|
| **Skive i realtid** | SVG med papir, ringe, mikrofoner (A–D), skud nummereret i kalibers størrelse, seneste skud fremhævet |
| **Zoom** | *Skive* eller *Gruppe* (tilpasser visningen til skuddene) |
| **Gruppestatistik** | Antal, point, ekstrem spredning (ES), middelradius (MR), MPI x/y, SD x/y, cirkel og kryds for MPI |
| **Sigtekorrektion** | Klik op/ned/højre/venstre for at flytte MPI til centrum (MOA eller MRAD, værdi pr. klik, afstand) |
| **Point** | Skivetyper: ingen, ISSF 300 m gevær, ISSF 50 m gevær, brugerdefineret. Højeste ring, kuglens kant berører. *Kontrollér mål mod reglementet.* |
| **Status** | Forbindelse, tid siden sidste kontakt med skiven, batteri, RSSI/SNR (op og ned), temperatur, armeret, kanal A–D OK (selvtest), tærskel |
| **Handlinger** | Ny serie, Armér/Afvæbn, Selvtest, Autokalibrér tærskel, Hent status, Eksportér CSV |
| **Indstillinger** | Tilstand (auto/overlyd/underlyd), hastighed ved skiven, kaliber, afstand, klik, skivetype, papirforskydning, geometri, tærskel, lockout, vindue, sendeeffekt, Wi-Fi |
| **Flere klienter** | Alle telefoner/tablets ser det samme. UI-indstillinger gemmes på basestationen og deles. |

<img src="img/webui-mobil.png" alt="Web-UI på mobil" width="300"> <img src="img/webui-indstillinger.png" alt="Indstillinger" width="520">

### 3.1 Genberegning i browseren (ADR-023)

Browseren **genberegner alle skud** ud fra de rå tidsforskelle (`dt_q`) i stedet for kun at vise skivens egen beregning. Det giver tre ting, uden at protokollen skal ændres:

1. **Geometri-kalibrering (forslag A1):** De 6 opmålte afstande (A–B, B–C, C–D, D–A, A–C, B–D) giver mikrofonernes faktiske positioner. C–D bruges som kontrol, og UI'et advarer ved > 5 mm afvigelse. I testen med en 5–10 mm skæv ramme faldt fejlen fra 2,8 mm (nominel geometri) til < 0,01 mm.
2. **c_eff for hele serien med tilbagevirkende kraft:** Når seriefittet har nok data, genberegnes **også de første skud** med den estimerede hastighed. På skiven er det kun de efterfølgende skud, der får gavn af det.
3. **Ændret hastighed eller tilstand** efter skuddet slår straks igennem.

Falder genberegningen igennem (f.eks. < 3 sensorer i `dt_q`), vises skivens egen position.

## 4. WebSocket-protokol (`/ws`, JSON)

**Basestation → browser**

| `t` | Indhold |
|---|---|
| `hello` | `series`, `cfg`, `wifi`, `ui`, `hb` (inkl. `age` ms), `shots` (aktuel serie) |
| `shot` | `s`: `[n, x01, y01, dtB, dtC, dtD, mask, flags, resid01, temp_cC, vbat, rssi, snr_q4, epoch]` |
| `miss` | `n`, `mask`, `reason` |
| `hb` | `vbat`, `temp` (0,01 °C), `thresh`, `status`, `up`, `arssi`, `asnr`, `rssi`, `snr` (×4) |
| `series` | `id` – ny serie startet |
| `cfg` / `ui` | Ændret skivekonfiguration / UI-indstillinger (fra en anden klient) |
| `dl` | Downlink-status: `sent`, `acked`, `failed` |
| `log` | Tekstbesked til brugeren |

**Browser → basestation**

| `t` | Indhold |
|---|---|
| `time` | `epoch` – browserens ur (basestationen har intet RTC) |
| `reset` | Ny serie (sender også `CMD_RESET_SHOTNO` til skiven) |
| `cmd` | `cmd`: `CmdCode` (1 armér, 2 afvæbn, 3 selvtest, 4 autokal, 7 status) |
| `config` | `thresh v lockout window dx dy power mode` → `PKT_CONFIG` |
| `ui` | `data`: vilkårligt JSON (gemmes og deles) |
| `wifi` | `ssid`, `pass` → gem og genstart |

## 5. Downlink (CONFIG/CMD) til skiven

- Kø med 4 pladser. Sendes straks og igen hvert 0,7 s, op til 3 forsøg.
- Svarer skiven ikke (f.eks. midt i et capture), prøves igen **lige efter næste pakke fra skiven**, hvor den er i lockout eller idle og kan svare. Opgives efter 5 min.
- Browseren får besked: *Sendt* → *Bekræftet* / *Svarer ikke*.

## 6. HTTP

| Sti | Indhold |
|---|---|
| `/` | Web-UI (gzip) |
| `/solver.js` | Browser-solver (gzip) |
| `/ws` | WebSocket |
| `/api/shots.csv` | Komplet skudlog (CSV med `;`, kan åbnes i Excel) |
| `/api/state` | Samme JSON som `hello` (fejlfinding) |
| Alt andet | Omdirigeres til `/` |

## 7. Test

| Test | Kommando | Resultat |
|---|---|---|
| Browser-solver | `node firmware/rx/test/test_solver.js` | Sweep 4/3 sensorer < 0,001 mm · `dt_q`-kvantisering 0,02 mm · kalibreret geometri < 0,01 mm (nominel 2,8 mm) · seriefit < 0,1 % |
| Web-UI | Headless Chromium med simuleret WebSocket | Ingen JS-fejl. Genberegnede positioner = facit. Point, statistik og korrektion korrekte. Mobil- og desktop-layout OK. |
| TX-solver (Fase 3) | `firmware/tx/test/host/run.sh` | Alle tests OK |

**Ende-til-ende uden mikrofoner:** Flash begge boards, og skriv `simtx 50 -20` i skivens konsol. Skuddet skal dukke op i browseren.

## 8. Kendte begrænsninger og næste skridt

- Ikke bygget med PlatformIO endnu. API-navne følger ESP32Async ESPAsyncWebServer 3.x, RadioLib 7.x og ThingPulse SSD1306 4.x.
- AP-adgangskoden er fast (`skydeskive`). Den bør ændres i `web.cpp`, før systemet bruges på en bane med andre.
- Ingen login på web-UI'et. Alle på netværket kan styre skiven (fint på eget UniFi-net, men overvej et VLAN eller en adgangskode).
- Kalibrering med kendte træf (A1, del 2: fit af mikrofonpositioner ud fra målte huller), ballistisk forudsigelse (A7), sessionsarkiv i UI (D3), prøveskud (D4) og flere skiver (D6) er endnu ikke implementeret.
