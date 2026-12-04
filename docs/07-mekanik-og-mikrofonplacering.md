# Mekanik og mikrofonplacering

Mikrofonernes geometri er en af de største fejlkilder (se [fejlbudget](01-systemarkitektur.md#8-fejlbudget-estimat-punkt-75-cm-fra-centrum)). Følg disse anvisninger nøje.

## 1. Geometri

```
              set fra skytten
   A ●─────────────── 1600 ───────────────● B
     │  50 ┌──────────────────────────┐   │
     │     │                          │   │
     │     │     skivepapir           │   │
    1600   │     1500 × 1500          │   │
     │     │                          │   │
     │     │                          │   │
     │     └──────────────────────────┘   │
   D ●────────────────────────────────────● C
```

| Parameter | Anbefaling | Begrundelse |
|---|---|---|
| Mikrofonkvadrat | **1600 × 1600 mm** (centrum til centrum) | Mikrofonerne sidder 50 mm uden for papirets hjørner, så de ikke rammes ved træf i kanten, og hele papiret ligger inden for arrayet, hvor nøjagtigheden er bedst. |
| Standard i firmware | `mic_dx_mm = mic_dy_mm = 1600` | Kan ændres i web-UI'et |
| Mikrofonplan | **30–50 mm foran papiret** (mod skytten), alle 4 i **samme plan** ±2 mm | Fælles afstand til skiveplanet giver kun en fælles tidsforskydning, som forsvinder i beregningen. Bagplade og papir skygger ikke. |
| Membranretning | Fremad mod skytten | Kapslerne er omnidirektionelle, men membranen beskyttes mod nedfald og regn ved at vende vandret/let nedad. |
| Retvinklethed | Skiven vinkelret på skudlinjen ±2° | Modellen antager vinkelret gennemgang. |

Maks. TDoA ved 1600 mm: diagonal 2,26 m / 343 m/s = **6,6 ms**, så standardvinduet på 8 ms er stadig tilstrækkeligt.

## 2. Opmåling (vigtig!)

1. Mål **alle 6 afstande** mellem mikrofonernes membrancentre (4 sider + 2 diagonaler) med stålmålebånd, ±1 mm.
2. Indtast dem i web-UI'et. Firmwaren beregner de faktiske mikrofonkoordinater (trilateration). Diagonalerne afslører, hvis rammen er skæv.
3. Mål også, hvor papirets centrum ligger i forhold til mikrofonerne, så resultaterne vises korrekt på skiven.
4. Gentag opmålingen, hver gang rammen har været flyttet eller ramt.
5. Finjustér derefter med kalibreringsskud (forslag A1).

## 3. Beskyttelse

- Hver mikrofon sidder i en lille **stålkasse (3–5 mm), der er lukket mod skytten og åben ind mod skivens centrum**. Den beskytter mod direkte træf og rikochetter, men har stadig frit akustisk udsyn til skivefladen.
- Kassens forkant skal være **skrå** (ca. 45°, nedad), så kugler afbøjes ned i jorden og ikke tilbage.
- Mikrofonen monteres i et **blødt gummi- eller skumophæng**, ikke direkte på stål eller træramme, så ramme-vibrationer ikke kobles ind.
- **Vindhætte** af open-cell skum over kapslen.
- Kabler føres **bag** rammen og videre ned bag volden eller skjoldet.

## 4. Kabler

- Kabellængden er **elektrisk ligegyldig** for nøjagtigheden: signalet løber ca. 5 ns/m i kablet, så 10 m giver 50 ns, svarende til ca. 0,02 mm akustisk. Kablerne behøver altså ikke være lige lange. Lige lange kabler gør det dog nemmere at indstille niveauerne ens.
- Skærmen forbindes **kun i AFE-enden** (detaljer i Fase 2).
- Brug trækaflastning ved både mikrofon og kasse.

## 5. Elektronikkasse

- Placeres **bag volden eller bag et stålskjold**, aldrig i skudlinjen.
- Ved LoRa: antennen monteres så højt og frit som muligt (f.eks. på en stang bag skjoldet), forbundet med kort koaksialkabel.
- **DS18B20** sidder **uden for** kassen, i skygge og i et ventileret strålingsskjold, ca. i skivens højde (forslag A3).

## 6. .22LR uden lyddæmper

- **Stiv bagplade direkte bag papiret** (3–4 mm Coroplast eller hård pap). Det er det vigtigste mekaniske tiltag, fordi træffet så giver et skarpt knæk, der kan skelnes fra mundingsknaldet (forslag B6).
- Brug **samme bagpladetype** hver gang, så tærsklen passer.
- Udskift bagpladen, når den er så gennemhullet, at træffene bliver "bløde".
