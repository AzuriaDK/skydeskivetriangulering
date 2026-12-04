#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Genererer forbindelsestabel (netliste) og stykliste for AFE-printet
(Fase 2) ud fra én samlet definition, så de altid stemmer overens.

Output:
  hardware/afe-netliste.csv   Ref,Pin,PinNavn,Net
  hardware/afe-bom.csv        Ref,Værdi,Footprint,Bemærkning,Monteres

Kør:  python3 tools/afe_netlist.py
Dokumentation: docs/09-fase2-afe-og-pcb.md
"""
import csv
import os
from collections import defaultdict

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

parts = []   # (ref, value, footprint, note, fitted)
conns = []   # (ref, pin, pinname, net)


def part(ref, value, fp, note="", fitted=True, pins=()):
    parts.append((ref, value, fp, note, "Ja" if fitted else "Nej (DNP)"))
    for pin, pname, net in pins:
        conns.append((ref, str(pin), pname, net))


def r(ref, value, a, b, note="", fp="R_0603_1608Metric", fitted=True):
    part(ref, value, fp, note, fitted, [(1, "1", a), (2, "2", b)])


def c(ref, value, a, b, note="", fp="C_0603_1608Metric", fitted=True):
    part(ref, value, fp, note, fitted, [(1, "1", a), (2, "2", b)])


# ---------------------------------------------------------------- forsyning
part("Q1", "AO3401A", "SOT-23", "Valgfri AFE-afbryder (AFE_EN). Standard: ikke monteret, R11 bro i stedet.", False,
     [(1, "G", "AFE_EN_G"), (2, "S", "+3V3"), (3, "D", "+3V3_SW")])
r("R9", "100R", "AFE_EN", "AFE_EN_G", "Gate-serie", fitted=False)
r("R10", "100k", "AFE_EN_G", "+3V3", "Gate pull-up: AFE slukket indtil GPIO40 trækkes lav", fitted=False)
r("R11", "0R", "+3V3", "+3V3_SW", "Bro når Q1 ikke er monteret", fp="R_0805_2012Metric")
part("FB1", "BLM18PG221SN1 (220R@100MHz)", "L_0603_1608Metric", "Ferrit: adskiller analog forsyning",
     pins=[(1, "1", "+3V3_SW"), (2, "2", "+3V3A")])
c("C4", "10uF X5R 10V", "+3V3A", "GND", "3V3A bulk", fp="C_0805_2012Metric")
c("C5", "100nF X7R", "+3V3A", "GND", "3V3A HF")

# VREF = 3V3A / 2
r("R1", "10k 0.1%", "+3V3A", "VREF", "VREF-deler (ratiometrisk med DAC)")
r("R2", "10k 0.1%", "VREF", "GND", "VREF-deler")
c("C1", "10uF X5R 10V", "VREF", "GND", "VREF-filter (fc ca. 3 Hz)", fp="C_0805_2012Metric")
c("C2", "100nF C0G", "VREF", "GND", "VREF HF", fp="C_0805_2012Metric")

# MICBIAS
r("R3", "100R", "+3V3A", "MICBIAS", "Mikrofon-forsyningsfilter (fc ca. 16 Hz)")
part("C3", "100uF 6.3V elektrolyt/polymer", "CP_Elec_5x5.4", "IKKE keramisk (mikrofoni)",
     pins=[(1, "+", "MICBIAS"), (2, "-", "GND")])

# ---------------------------------------------------------------- op-amp & komparatorer
# MCP6024 SOIC-14: 1 OUTA 2 A- 3 A+ 4 VDD 5 B+ 6 B- 7 OUTB 8 OUTC 9 C- 10 C+ 11 VSS 12 D+ 13 D- 14 OUTD
opamp_pins = {1: ("1", "2", "3"), 2: ("7", "6", "5"), 3: ("8", "9", "10"), 4: ("14", "13", "12")}
u1 = [("4", "VDD", "+3V3A"), ("11", "VSS", "GND")]
for n, (o, m, p) in opamp_pins.items():
    sec = "ABCD"[n - 1]
    u1 += [(o, f"OUT{sec}", f"AMP{n}_OUT"), (m, f"V{sec}-", f"IN{n}_N"), (p, f"V{sec}+", f"IN{n}_P")]
part("U1", "MCP6024-E/SL", "SOIC-14_3.9x8.7mm_P1.27mm", "Quad op-amp, 10 MHz GBW, rail-to-rail", pins=u1)
c("C10", "100nF X7R", "+3V3A", "GND", "U1 afkobling, < 2 mm fra pin 4")
c("C11", "1uF X7R", "+3V3A", "GND", "U1 afkobling")

# MCP6562 SOIC-8: 1 OUTA 2 A- 3 A+ 4 VSS 5 B+ 6 B- 7 OUTB 8 VDD
cmp_map = {1: ("U2", "1", "2", "3"), 2: ("U2", "7", "6", "5"), 3: ("U3", "1", "2", "3"), 4: ("U3", "7", "6", "5")}
for u, cdec in (("U2", "C12"), ("U3", "C13")):
    pins = [("4", "VSS", "GND"), ("8", "VDD", "+3V3A")]
    for n, (uu, o, m, p) in cmp_map.items():
        if uu == u:
            sec = "A" if o == "1" else "B"
            pins += [(o, f"OUT{sec}", f"CMP{n}_OUT"), (m, f"V{sec}-", f"CMP{n}_N"), (p, f"V{sec}+", f"CMP{n}_P")]
    part(u, "MCP6562-E/SN", "SOIC-8_3.9x4.9mm_P1.27mm", "Dual komparator, push-pull", pins=pins)
    c(cdec, "100nF X7R", "+3V3A", "GND", f"{u} afkobling")

# ---------------------------------------------------------------- DAC (tærskel)
# MCP4725 SOT-23-6: 1 VOUT 2 VSS 3 VDD 4 SDA 5 SCL 6 A0
part("U4", "MCP4725A0T-E/CH", "SOT-23-6", "12-bit DAC, adresse 0x60 (A0=GND). VDD = reference -> forsynes fra 3V3A.",
     pins=[(1, "VOUT", "DAC_OUT"), (2, "VSS", "GND"), (3, "VDD", "+3V3A"), (4, "SDA", "SDA1"),
           (5, "SCL", "SCL1"), (6, "A0", "GND")])
c("C14", "100nF X7R", "+3V3A", "GND", "U4 afkobling")
c("C15", "1uF X7R", "+3V3A", "GND", "U4 afkobling")
r("R4", "1k", "DAC_OUT", "VTH", "Tærskel-filter (fc ca. 160 Hz)")
c("C6", "1uF C0G 25V", "VTH", "GND", "Tærskel-filter, C0G (ingen mikrofoni)", fp="C_1206_3216Metric")
r("R5", "4k7", "SDA1", "+3V3", "I2C pull-up")
r("R6", "4k7", "SCL1", "+3V3", "I2C pull-up")

# ---------------------------------------------------------------- DS18B20 & test
part("J6", "JST-XH 3-pol", "JST_XH_B3B-XH-A_1x03_P2.50mm_Vertical",
     "DS18B20-kabel: 1=GND 2=DQ 3=VDD (føler i strålingsskjold)",
     pins=[(1, "GND", "GND"), (2, "DQ", "DQ"), (3, "VDD", "+3V3")])
r("R7", "4k7", "DQ", "+3V3", "1-Wire pull-up")
c("C7", "100nF X7R", "+3V3", "GND", "Afkobling ved J6")
r("R8", "1k", "TEST_INJ", "TINJ", "Selvtest-puls (GPIO39)")

# ---------------------------------------------------------------- Heltec-tilslutning (logiske net)
heltec = [("3V3", "+3V3"), ("GND", "GND"),
          ("GPIO4", "CMP_A"), ("GPIO5", "CMP_B"), ("GPIO6", "CMP_C"), ("GPIO7", "CMP_D"),
          ("GPIO38", "DQ"), ("GPIO39", "TEST_INJ"), ("GPIO40", "AFE_EN"),
          ("GPIO41", "SDA1"), ("GPIO42", "SCL1")]
part("J7", "Heltec WiFi LoRa 32 V3.2 (2x 1x18 hunheader)", "PinSocket_1x18_P2.54mm (x2)",
     "Pinnumre i KiCad-symbolet sættes efter Heltecs officielle V3.2-pinout; her angives GPIO-navn",
     pins=[(g, g, net) for g, net in heltec])

# ---------------------------------------------------------------- 4 mikrofonkanaler
gpio_net = {1: "CMP_A", 2: "CMP_B", 3: "CMP_C", 4: "CMP_D"}
for n in range(1, 5):
    L = "ABCD"[n - 1]
    part(f"J{n}", "3,5 mm TRS hunstik (f.eks. CUI SJ-3523-SMT)", "Jack_3.5mm_CUI_SJ-3523-SMT_Horizontal",
         f"Mic {L}: Tip=signal+bias, Ring=mic-retur, Sleeve=skærm",
         pins=[("T", "Tip", f"MIC{n}_T"), ("R", "Ring", "GND"), ("S", "Sleeve", "GND")])
    part(f"D{n}01", "PESD5V0S1BL", "D_SOD-323", "ESD-beskyttelse, tæt ved jackstik",
         pins=[(1, "K", f"MIC{n}_T"), (2, "A", "GND")])
    r(f"R{n}01", "2k2", "MICBIAS", f"MIC{n}_T", "Elektret-bias/belastning")
    r(f"R{n}02", "100R", f"MIC{n}_T", f"MIC{n}_F", "RF-filter, serie")
    c(f"C{n}01", "100pF C0G", f"MIC{n}_F", "GND", "RF-filter (ca. 0,7 MHz med kilde)")
    c(f"C{n}02", "1nF C0G", f"MIC{n}_F", f"IN{n}_P", "AC-kobling, HP-pol 1 (1,94 kHz med R03)")
    r(f"R{n}03", "82k", f"IN{n}_P", "VREF", "Indgangsbias, HP-pol 1")
    c(f"C{n}06", "22pF C0G", f"IN{n}_P", "GND", "RF-bypass ved op-amp-indgang")
    c(f"C{n}03", "2.2pF C0G", "TINJ", f"IN{n}_P", "Selvtest-injektion (ca. 7 mV trin)")
    r(f"R{n}04", "220k", f"AMP{n}_OUT", f"IN{n}_N", "Feedback (gain 101 = 40 dB)")
    c(f"C{n}04", "15pF C0G", f"AMP{n}_OUT", f"IN{n}_N", "LP-pol 48 kHz")
    r(f"R{n}05", "2k2", f"IN{n}_N", f"IN{n}_G", "Gain-modstand")
    c(f"C{n}05", "39nF C0G", f"IN{n}_G", "GND", "HP-pol 2 (1,85 kHz). C0G!", fp="C_1206_3216Metric")
    r(f"R{n}06", "100R", f"AMP{n}_OUT", f"SIG{n}", "Isolation op-amp -> komparator")
    part(f"TP{n}", "Testpunkt", "TestPoint_Pad_D1.0mm", f"Analogt signal kanal {L}",
         pins=[(1, "1", f"AMP{n}_OUT")])
    # Polaritetsvalg: SJx01 føder IN+ via 10k; SJx02 føder IN- direkte.
    # Standard (pad 1-2 bro): IN+ = VTH (via 10k + hysterese), IN- = signal -> trigger på NEGATIV udsving
    # Alternativ (pad 2-3):  IN+ = signal (via 10k + hysterese), IN- = VTH -> trigger på POSITIV udsving
    part(f"SJ{n}01", "SolderJumper_3_Bridged12", "SolderJumper-3_P1.3mm_Bridged12_RoundedPad1.0x1.5mm",
         "Polaritet: 1-2 = negativ trigger (standard), 2-3 = positiv",
         pins=[(1, "A", "VTH"), (2, "C", f"CMP{n}_PS"), (3, "B", f"SIG{n}")])
    part(f"SJ{n}02", "SolderJumper_3_Bridged12", "SolderJumper-3_P1.3mm_Bridged12_RoundedPad1.0x1.5mm",
         "Polaritet: skal stå som SJx01",
         pins=[(1, "A", f"SIG{n}"), (2, "C", f"CMP{n}_N"), (3, "B", "VTH")])
    r(f"R{n}07", "10k", f"CMP{n}_PS", f"CMP{n}_P", "Serie til IN+ (hysterese-deler)")
    r(f"R{n}08", "1M", f"CMP{n}_OUT", f"CMP{n}_P", "Hysterese ca. 33 mV")
    r(f"R{n}09", "33R", f"CMP{n}_OUT", gpio_net[n], "Serie mod ringning/EMI, ved komparatoren")

# ---------------------------------------------------------------- testpunkter
for i, net in enumerate(["VREF", "+3V3A", "VTH", "MICBIAS", "GND"], start=5):
    part(f"TP{i}", "Testpunkt", "TestPoint_Pad_D1.0mm", net, pins=[(1, "1", net)])

# ---------------------------------------------------------------- output
os.makedirs(os.path.join(ROOT, "hardware"), exist_ok=True)
with open(os.path.join(ROOT, "hardware", "afe-netliste.csv"), "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["Ref", "Pin", "PinNavn", "Net"])
    for row in sorted(conns, key=lambda x: (x[3], x[0], x[1])):
        w.writerow(row)
with open(os.path.join(ROOT, "hardware", "afe-bom.csv"), "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["Ref", "Værdi", "Footprint", "Bemærkning", "Monteres"])
    for row in parts:
        w.writerow(row)

# Sanity: hvert net skal have mindst 2 forbindelser (undtagen testpunkter alene)
nets = defaultdict(list)
for ref, pin, pname, net in conns:
    nets[net].append(f"{ref}.{pin}")
single = {k: v for k, v in nets.items() if len(v) < 2}
print(f"{len(parts)} komponenter, {len(nets)} net, {len(conns)} forbindelser")
if single:
    print("ADVARSEL – net med kun én forbindelse:", single)
