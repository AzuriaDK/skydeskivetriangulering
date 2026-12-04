#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Pakker web-UI'et (firmware/rx/web/*) som gzip-komprimerede PROGMEM-arrays i
firmware/rx/src/web_files.h. Køres automatisk af PlatformIO før build (extra_scripts),
eller manuelt:  python3 tools/embed_web.py
"""
import gzip
import os

try:
    Import("env")  # noqa: F821 – kørt af PlatformIO (SCons): __file__ findes ikke
    RX = env["PROJECT_DIR"]  # noqa: F821
except NameError:
    RX = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "firmware", "rx")
WEB = os.path.join(RX, "web")
OUT = os.path.join(RX, "src", "web_files.h")
MIME = {".html": "text/html; charset=utf-8", ".js": "application/javascript", ".css": "text/css",
        ".svg": "image/svg+xml", ".json": "application/json"}


def main():
    files = sorted(f for f in os.listdir(WEB) if os.path.splitext(f)[1] in MIME)
    out = ["// AUTOGENERERET af tools/embed_web.py – rediger filerne i firmware/rx/web/ i stedet",
           "#pragma once", "#include <Arduino.h>", "", "struct WebFile { const char* path; const char* mime; "
           "const uint8_t* data; size_t len; };", ""]
    entries = []
    for i, f in enumerate(files):
        raw = open(os.path.join(WEB, f), "rb").read()
        gz = gzip.compress(raw, 9, mtime=0)
        out.append(f"// {f}: {len(raw)} B → {len(gz)} B gzip")
        out.append(f"static const uint8_t web_{i}[] PROGMEM = {{")
        for k in range(0, len(gz), 24):
            out.append("  " + ",".join(f"0x{b:02x}" for b in gz[k:k + 24]) + ",")
        out.append("};")
        path = "/" if f == "index.html" else "/" + f
        entries.append(f'  {{"{path}", "{MIME[os.path.splitext(f)[1]]}", web_{i}, sizeof(web_{i})}},')
    out += ["", "static const WebFile WEB_FILES[] = {"] + entries + ["};",
            "static const size_t WEB_FILES_N = sizeof(WEB_FILES) / sizeof(WEB_FILES[0]);", ""]
    new = "\n".join(out)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    if not os.path.exists(OUT) or open(OUT).read() != new:
        open(OUT, "w").write(new)
        print(f"embed_web: skrev {OUT} ({len(files)} filer)")


main()
