// SPDX-License-Identifier: GPL-3.0-or-later
// web.cpp – Wi-Fi (UniFi som klient, fallback eget AP), webserver og WebSocket (ESP32Async, LGPL-3.0)
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <WiFi.h>
#include "pins_rx.h"
#include "rx_app.h"
#include "web_files.h"

static AsyncWebServer server(80);
static AsyncWebSocket ws("/ws");
static bool s_sta = false;
static const char* AP_SSID = "Skydeskive";
static const char* AP_PASS = "skydeskive";   // WPA2 kræver ≥ 8 tegn. Skift gerne.

// ---------------------------------------------------------------- minimal JSON-udtræk
static bool jnum(const char* js, const char* key, double& out) {
  char pat[32];
  snprintf(pat, sizeof pat, "\"%s\":", key);
  const char* p = strstr(js, pat);
  if (!p) return false;
  p += strlen(pat);
  while (*p == ' ') p++;
  char* end;
  out = strtod(p, &end);
  return end != p;
}
static bool jstr(const char* js, const char* key, String& out) {
  char pat[32];
  snprintf(pat, sizeof pat, "\"%s\":\"", key);
  const char* p = strstr(js, pat);
  if (!p) return false;
  p += strlen(pat);
  out = "";
  for (; *p && *p != '"'; p++) {
    if (*p == '\\' && p[1]) p++;
    out += *p;
  }
  return true;
}

// ---------------------------------------------------------------- beskeder fra browseren
static void handle_msg(AsyncWebSocketClient* client, const char* m) {
  String t;
  if (!jstr(m, "t", t)) return;
  double v;
  if (t == "time" && jnum(m, "epoch", v)) {
    store_set_time((uint32_t)v);
  } else if (t == "reset") {
    store_new_series();
    lora_send_cmd(CMD_RESET_SHOTNO);
    web_broadcast(String("{\"t\":\"series\",\"id\":") + store_series() + "}");
    oled_update();
  } else if (t == "cmd" && jnum(m, "cmd", v)) {
    lora_send_cmd((uint8_t)v);
  } else if (t == "config") {
    TargetCfg c = store_cfg();
    if (jnum(m, "thresh", v)) c.thresh_mV = (uint16_t)v;
    if (jnum(m, "v", v)) c.v_bullet = (uint16_t)v;
    if (jnum(m, "lockout", v)) c.lockout_ms = (uint16_t)v;
    if (jnum(m, "window", v)) c.window_ms = (uint8_t)v;
    if (jnum(m, "dx", v)) c.dx_mm = (uint16_t)v;
    if (jnum(m, "dy", v)) c.dy_mm = (uint16_t)v;
    if (jnum(m, "power", v)) c.power = (int8_t)v;
    if (jnum(m, "mode", v)) c.mode = (uint8_t)v;
    store_set_cfg(c);
    lora_send_config(c);
    web_broadcast("{\"t\":\"cfg\",\"cfg\":" + store_cfg_json() + "}");
  } else if (t == "ui") {
    // Browser-indstillinger (skivetype, afstand, geometri …) gemmes uændret og deles med alle klienter
    const char* p = strstr(m, "\"data\":");
    const char* e = strrchr(m, '}');
    if (p && e && e > p + 7 && (e - p) < 3000) {
      String data = String(p + 7).substring(0, e - (p + 7));
      store_set_ui(data);
      web_broadcast("{\"t\":\"ui\",\"data\":" + data + "}");
    }
  } else if (t == "wifi") {
    String ssid, pass;
    if (jstr(m, "ssid", ssid) && ssid.length()) {
      jstr(m, "pass", pass);
      store_wifi_set(ssid, pass);
      client->text("{\"t\":\"log\",\"msg\":\"Wi-Fi gemt – genstarter…\"}");
      delay(500);
      ESP.restart();
    }
  }
}

static void on_ws(AsyncWebSocket*, AsyncWebSocketClient* client, AwsEventType type, void* arg, uint8_t* data, size_t len) {
  if (type == WS_EVT_CONNECT) {
    client->text(store_hello_json(web_wifi_json()));
  } else if (type == WS_EVT_DATA) {
    AwsFrameInfo* info = (AwsFrameInfo*)arg;
    if (info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT && len < 4000) {
      char* buf = (char*)malloc(len + 1);
      if (!buf) return;
      memcpy(buf, data, len);
      buf[len] = 0;
      handle_msg(client, buf);
      free(buf);
    }
  }
}

void web_broadcast(const String& json) { ws.textAll(json); }
size_t web_clients() { return ws.count(); }
void web_cleanup() { ws.cleanupClients(); }
bool web_is_sta() { return s_sta; }
String web_ip() { return s_sta ? WiFi.localIP().toString() : WiFi.softAPIP().toString(); }

String web_wifi_json() {
  String j = "{\"mode\":\"";
  j += s_sta ? "sta" : "ap";
  j += "\",\"ssid\":\"";
  j += s_sta ? WiFi.SSID() : String(AP_SSID);
  j += "\",\"ip\":\"" + web_ip() + "\",\"rssi\":";
  j += s_sta ? WiFi.RSSI() : 0;
  j += "}";
  return j;
}

static void start_ap() {
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(IPAddress(WIFI_AP_IP), IPAddress(WIFI_AP_GATEWAY), IPAddress(WIFI_AP_SUBNET));
  WiFi.softAP(AP_SSID, AP_PASS);
  s_sta = false;
  Serial.printf("Wi-Fi: eget AP \"%s\" på %s\n", AP_SSID, WiFi.softAPIP().toString().c_str());
}

void web_begin() {
  String ssid, pass;
  store_wifi_get(ssid, pass);
  if (ssid.length()) {
    WiFi.mode(WIFI_STA);
    WiFi.setHostname("skydeskive");
    WiFi.setAutoReconnect(true);
    WiFi.begin(ssid.c_str(), pass.c_str());
    Serial.printf("Wi-Fi: forbinder til \"%s\"", ssid.c_str());
    for (int i = 0; i < 30 && WiFi.status() != WL_CONNECTED; i++) { delay(500); Serial.print('.'); }
    Serial.println();
    s_sta = WiFi.status() == WL_CONNECTED;
  }
  if (s_sta) Serial.printf("Wi-Fi: forbundet, IP %s\n", WiFi.localIP().toString().c_str());
  else start_ap();

  if (MDNS.begin("skydeskive")) MDNS.addService("http", "tcp", 80);

  ws.onEvent(on_ws);
  server.addHandler(&ws);
  for (size_t i = 0; i < WEB_FILES_N; i++) {
    const WebFile* f = &WEB_FILES[i];
    server.on(f->path, HTTP_GET, [f](AsyncWebServerRequest* req) {
      AsyncWebServerResponse* r = req->beginResponse(200, f->mime, f->data, f->len);
      r->addHeader("Content-Encoding", "gzip");
      r->addHeader("Cache-Control", "no-cache");
      req->send(r);
    });
  }
  server.on("/api/shots.csv", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (LittleFS.exists("/shots.csv")) req->send(LittleFS, "/shots.csv", "text/csv", true);
    else req->send(404, "text/plain", "Ingen skud logget endnu");
  });
  server.on("/api/state", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send(200, "application/json", store_hello_json(web_wifi_json()));
  });
  server.onNotFound([](AsyncWebServerRequest* req) { req->redirect("/"); });  // captive-agtig i AP-tilstand
  server.begin();
}
