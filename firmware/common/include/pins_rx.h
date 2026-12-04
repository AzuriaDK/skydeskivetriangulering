// SPDX-License-Identifier: GPL-3.0-or-later
// pins_rx.h – basestation (RX). Dokumentation: docs/02-pinout.md §3
#pragma once
#include "board_heltec_v3.h"

// PRG-knap (GPIO0): kort tryk = ny serie, langt tryk = OLED til/fra
#define PIN_BUZZER  47      // valgfri aktiv buzzer via NPN

#define WIFI_AP_IP       192,168,100,1
#define WIFI_AP_GATEWAY  192,168,100,1
#define WIFI_AP_SUBNET   255,255,255,0
