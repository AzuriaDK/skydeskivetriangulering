# Transport: Wi-Fi (UniFi) vs. LoRa

> Status: **besluttet 2026-12-05 (ADR-013): hybrid** – LoRa mellem skive og basestation, basestationen på UniFi-Wi-Fi som klient med eget AP som fallback.

## 1. Forudsætninger

- Maks. afstand skytte → skive: **300 m**
- Heltec WiFi LoRa 32 V3 har både 2,4 GHz Wi-Fi (indbygget antenne, **intet stik til ekstern Wi-Fi-antenne**) og SX1262 LoRa (SMA/u.FL-antenne).
- UniFi UK-Ultra:
  - 2,4 GHz og 5 GHz, begge maks. 20 dBm
  - Antenneforstærkning 4,7 dBi (2,4 GHz) / 6,1 dBi (5 GHz)
  - 2× RP-SMA til eksterne antenner
  - PoE 44–57 V, maks. 8 W, IPX6
- ESP32-S3 kan kun bruge **2,4 GHz**.

## 2. Linkbudget 2,4 GHz på 300 m (teoretisk, frit udsyn)

| Post | Værdi |
|---|---|
| Fritrumstab 300 m @ 2,44 GHz | ca. 89,7 dB |
| ESP32-S3 TX + indbygget antenne | ca. 18 dBm + ca. 1–2 dBi |
| UK-Ultra intern antenne | 4,7 dBi |
| **Modtaget ved AP** | **ca. −65 dBm** (uden margin for terræn, krop, vegetation) |
| 1. Fresnel-zone, radius midt på strækningen | **ca. 3,0 m** |

**Fortolkning:** På papiret er det nok, men kun hvis begge ender har **frit udsyn og står højt** (helst > 2 m over terræn, så Fresnel-zonen er nogenlunde fri). Skiveelektronikken skal normalt stå **lavt og beskyttet** bag en vold eller et stålskjold, og det dæmper 2,4 GHz kraftigt. Heltecs indbyggede antenne kan ikke udskiftes. LoRa (869 MHz, ca. 20 dB bedre følsomhed, går bedre rundt om forhindringer) har langt mere margin til netop den placering.

## 3. Sammenligning

| Kriterium | LoRa (Heltec ↔ Heltec) | Wi-Fi direkte (skive → UniFi) |
|---|---|---|
| Rækkevidde ved lav, skærmet placering | ✅ Rigelig (> 1 km LOS, tåler forhindringer) | ⚠️ Marginal. Kræver høj placering eller retningsantenne på UK-Ultra. |
| Strømforbrug på skiven | ✅ ca. 35–50 mA | ❌ ca. 2–3× mere (Wi-Fi-modtager tændt, DTIM-vækninger) |
| **Støj ind i AFE'en** | ✅ Vi bestemmer, hvornår der sendes (kun i lockout) | ❌ Wi-Fi sender, når netværket kræver det (beacons, ACK, keep-alive), også under capture. Risiko for falske triggere (RF-demodulation i op-amp-indgange). |
| Infrastruktur | ✅ Ingen. Virker på enhver bane. | ❌ Kræver UniFi, PoE og strøm ved AP'en |
| Antal enheder | ❌ 2 Heltec (skive + basestation) | ✅ 1 Heltec |
| Båndbredde | ❌ Lav. Kun skudresultater og status. | ✅ Høj. Rå-data, kurveformer og OTA. |
| Mobil/tablet-adgang | Via basestationens Wi-Fi | Direkte via UniFi-netværket |
| Latens | ca. 60–100 ms | < 10 ms (irrelevant for brugeren) |

## 4. Anbefaling: hybrid (begge dele)

```
 [Skive: Heltec TX] ──LoRa 869 MHz, 300 m──► [Heltec RX ved skytten] ──Wi-Fi (STA)──► UniFi ──► 📱 telefoner/tablets
                                                    │
                                                    └─ falder tilbage til eget AP (192.168.100.1), hvis UniFi ikke er tilgængeligt
```

- **Strækningen skive → skytte (300 m) kører LoRa.** Robust, lavt strømforbrug, ingen RF-støj under capture, og ingen strøm/PoE ude ved skiven.
- **Basestationen tilslutter sig dit UniFi-netværk som Wi-Fi-klient (STA).** Telefoner og tablets på UniFi-netværket når web-UI'et via `http://skydeskive.local` (mDNS) eller en fast IP/DHCP-reservation i UniFi.
- **Fallback:** Finder basestationen ikke UniFi-netværket inden for 15 s, starter den sit eget AP på `192.168.100.1` som oprindeligt specificeret. Systemet virker dermed også på baner uden UniFi.
- UK-Ultra'en bruges altså **ved skydepladsen**, hvor der er strøm, ikke ude ved skiven.

### Hvis du alligevel vil køre ren Wi-Fi

Så bliver arkitekturen enklere (én enhed), og det er muligt med disse forbehold:

1. UK-Ultra'en placeres ved skydepladsen med en **ekstern retningsantenne** (RP-SMA) rettet mod skiven.
2. Heltec-enheden ved skiven monteres **højt** (f.eks. på toppen af skiverammen bag et skjold) med frit udsyn.
3. Wi-Fi power-save og TX-tidspunkter kan ikke styres helt. AFE'en skal have ekstra RF-filtrering (Fase 2), og firmwaren skal kunne afvise RF-inducerede triggere (de rammer typisk alle 4 kanaler på samme tick, så tidsforskel ≈ 0 → afvises af plan-bølge-tjekket).
4. Batterikapaciteten på skiven skal ca. 2–3-dobles.

Firmwaren skrives med et **transportlag** (`ITransport` med `send()`/`onReceive()`), så LoRa, UDP over Wi-Fi og ESP-NOW kan skiftes uden at røre capture eller solver. Pakkeformatet i [03-lora-protokol.md](03-lora-protokol.md) kan sendes uændret som UDP-payload.

## 5. Alternativ: ESP-NOW Long Range

ESP32 har en proprietær 802.11 Long Range-tilstand (ESP-NOW LR), som rækker væsentligt længere end almindelig Wi-Fi mellem to ESP32'er. Den kræver stadig to Heltec-enheder og er ikke kompatibel med UniFi. Derfor giver den ingen fordel frem for LoRa i dette projekt, men den kan bruges som backup-transport.
