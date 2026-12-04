// SPDX-License-Identifier: GPL-3.0-or-later
// capture.cpp – MCPWM hardware-capture af de 4 komparatorer + skudlogik (core 1)
//
// Kanalfordeling (docs/01 §3.2, udvidet i Fase 3 med reference B):
//   MCPWM gruppe 0: CAP0 = A, CAP1 = B, CAP2 = C
//   MCPWM gruppe 1: CAP0 = D, CAP1 = A (reference), CAP2 = B (reference)
// D omregnes til gruppe 0's tidsbase via A-referencen, eller via B-referencen hvis A mangler.
#include "app.h"
#include "pins_tx.h"
#include "processor.h"
#include "driver/mcpwm_cap.h"
#include "esp_timer.h"

using namespace tdoa;

enum : uint32_t { CAP_A = 0, CAP_B, CAP_C, CAP_D, CAP_AREF, CAP_BREF, CAP_N };

volatile bool     g_armed = false;
volatile uint16_t g_shot_no = 0;
volatile uint8_t  g_status = 0;
volatile bool     g_raw_print = false;
volatile bool     g_series_reset = false;

static mcpwm_cap_timer_handle_t   s_timer[2];
static mcpwm_cap_channel_handle_t s_chan[CAP_N];
static volatile uint32_t s_val[CAP_N];
static volatile uint32_t s_got = 0;
static volatile bool     s_listen = false;   // ISR accepterer flanker
static volatile bool     s_blank = false;    // LoRa sender
static TaskHandle_t      s_task = nullptr;
static uint32_t          s_res_hz = 80000000;

static volatile CapState s_state = CapState::Disarmed;
static volatile uint32_t s_last_activity_ms = 0;
static volatile uint32_t s_lockout_until_ms = 0;
static volatile bool     s_pending = false;

// selvtest / autokalibrering
enum class Special : uint8_t { None, SelfTest, AutoCal };
static volatile Special  s_special = Special::None;
static volatile uint32_t s_special_events = 0;
static volatile uint8_t  s_st_mask = 0;
static volatile float    s_st_spread_us = 0;
static SemaphoreHandle_t s_st_done = nullptr;
static volatile bool     s_autocal_running = false;

// ------------------------------------------------------------------ ISR
static bool IRAM_ATTR on_capture(mcpwm_cap_channel_handle_t, const mcpwm_capture_event_data_t* ed, void* ctx) {
  const uint32_t idx = (uint32_t)(uintptr_t)ctx;
  const uint32_t bit = 1u << idx;
  if (!s_listen || s_blank || (s_got & bit)) return false;  // kun første flanke pr. kanal tæller
  s_val[idx] = ed->cap_value;                                // tælleren er låst i hardware på flanken
  s_got |= bit;
  BaseType_t hp = pdFALSE;
  xTaskNotifyFromISR(s_task, bit, eSetBits, &hp);
  return hp == pdTRUE;
}

// ------------------------------------------------------------------ init
static bool new_channel(int group, int gpio, uint32_t idx) {
  mcpwm_capture_channel_config_t cc = {};
  cc.gpio_num = gpio;
  cc.prescale = 1;
  cc.flags.pos_edge = 1;   // komparatoren går HØJ ved trigger (begge polariteter, docs/09 §3.7)
  cc.flags.neg_edge = 0;
  cc.flags.pull_down = 1;
  if (mcpwm_new_capture_channel(s_timer[group], &cc, &s_chan[idx]) != ESP_OK) return false;
  mcpwm_capture_event_callbacks_t cbs = {};
  cbs.on_cap = on_capture;
  if (mcpwm_capture_channel_register_event_callbacks(s_chan[idx], &cbs, (void*)(uintptr_t)idx) != ESP_OK) return false;
  return mcpwm_capture_channel_enable(s_chan[idx]) == ESP_OK;
}

static ProcConfig make_proc_cfg() {
  ProcConfig p;
  p.dx_m = g_cfg.mic_dx_mm / 1000.0;
  p.dy_m = g_cfg.mic_dy_mm / 1000.0;
  p.temp_c = g_temp_c;
  p.v_bullet = g_cfg.v_bullet;
  p.mode = g_cfg.mode;
  p.resid_limit_s = g_cfg.resid_limit_us * 1e-6;
  p.chain_ms = g_cfg.chain_ms;
  return p;
}

// ------------------------------------------------------------------ hændelse → tider
// Returnerer maske over gyldige mikrofoner og fylder t[] (sekunder, relativt til første ankomst).
static uint8_t build_times(uint32_t got, const uint32_t v[CAP_N], double t[4], uint32_t ticks[4]) {
  uint8_t mask = got & 0x07;  // A, B, C direkte i gruppe 0
  for (int i = 0; i < 3; i++) ticks[i] = v[i];
  if (got & (1u << CAP_D)) {
    if ((got & (1u << CAP_A)) && (got & (1u << CAP_AREF))) {
      ticks[3] = v[CAP_D] - (v[CAP_AREF] - v[CAP_A]);   // usigneret → wrap-sikker
      mask |= 0x08;
    } else if ((got & (1u << CAP_B)) && (got & (1u << CAP_BREF))) {
      ticks[3] = v[CAP_D] - (v[CAP_BREF] - v[CAP_B]);
      mask |= 0x08;
    }
  }
  int ref = -1;
  for (int i = 0; i < 4; i++)
    if (mask & (1 << i))
      if (ref < 0 || (int32_t)(ticks[i] - ticks[ref]) < 0) ref = i;
  const double max_s = (g_cfg.window_ms + 2) * 1e-3;
  for (int i = 0; i < 4; i++) {
    t[i] = 0;
    if (!(mask & (1 << i))) continue;
    t[i] = (double)(int32_t)(ticks[i] - ticks[ref]) / s_res_hz;
    if (t[i] < 0 || t[i] > max_s) mask &= ~(1 << i);  // usandsynlig værdi → kassér kanal
  }
  return mask;
}

static void print_raw(uint32_t got, const uint32_t v[CAP_N], const double t[4], uint8_t mask) {
  Serial.printf("[raw] got=0x%02lX ticks A=%lu B=%lu C=%lu D=%lu Aref=%lu Bref=%lu\n", (unsigned long)got,
                (unsigned long)v[0], (unsigned long)v[1], (unsigned long)v[2], (unsigned long)v[3],
                (unsigned long)v[4], (unsigned long)v[5]);
  Serial.printf("[raw] mask=0x%X  t[µs] A=%.3f B=%.3f C=%.3f D=%.3f\n", mask, t[0] * 1e6, t[1] * 1e6,
                t[2] * 1e6, t[3] * 1e6);
}

static void emit(const Output& o) {
  static const char* L = "ABCD";
  if (o.action == Action::EmitShot) {
    uint16_t n = ++g_shot_no;
    Serial.printf("SKUD #%u  x=%.1f mm  y=%.1f mm  resid=%.2f µs  c=%.1f m/s  sensorer=", n, o.x * 1000,
                  o.y * 1000, o.rms_s * 1e6, o.c_used);
    for (int i = 0; i < 4; i++) if (o.mask & (1 << i)) Serial.print(L[i]);
    Serial.printf("  flags=0x%02X\n", o.flags);
    radio_send_shot(n, o.x, o.y, o.t, o.mask, o.flags, o.rms_s);
    digitalWrite(PIN_LED, HIGH);
  } else if (o.action == Action::EmitMiss) {
    Serial.printf("MISS  sensorer=0x%X  årsag=%u\n", o.mask, o.miss_reason);
    radio_send_miss(g_shot_no, o.mask, o.miss_reason);
  }
}

// ------------------------------------------------------------------ task
static void capture_task(void*) {
  Processor proc;
  uint32_t ver = 0;
  for (;;) {
    // 1) Vent på første flanke (eller på at en parkeret underlydshændelse skal udløses)
    s_state = g_armed ? (s_pending ? CapState::Capturing : CapState::Armed) : CapState::Disarmed;
    if (ver != g_cfg_version) { proc.configure(make_proc_cfg()); ver = g_cfg_version; }
    if (g_series_reset) { proc.reset_series(); g_series_reset = false; }

    s_got = 0;
    xTaskNotifyStateClear(nullptr);
    s_listen = g_armed || s_special != Special::None;

    TickType_t to = pdMS_TO_TICKS(250);  // vågn jævnligt for at opdage konfig/arm-ændringer
    if (proc.has_pending()) {
      int32_t left = (int32_t)(proc.pending_deadline() - millis());
      to = left > 0 ? pdMS_TO_TICKS(left) + 1 : 0;
    }
    uint32_t bits = 0;
    if (xTaskNotifyWait(0, 0xFFFFFFFFu, &bits, to) == pdFALSE) {
      if (proc.has_pending()) {
        Output o = proc.poll(millis());
        if (o.action == Action::EmitShot) {
          s_pending = false;
          emit(o);
          s_state = CapState::Lockout;
          s_lockout_until_ms = millis() + g_cfg.lockout_ms;
          s_listen = false;
          vTaskDelay(pdMS_TO_TICKS(g_cfg.lockout_ms));
          digitalWrite(PIN_LED, LOW);
        }
      }
      continue;
    }

    // 2) Capture-vindue: til alle 4 (inkl. reference for D) er fanget eller vinduet udløber
    s_state = CapState::Capturing;
    s_last_activity_ms = millis();
    const int64_t t_first = esp_timer_get_time();
    const int64_t win_us = (int64_t)g_cfg.window_ms * 1000;
    for (;;) {
      uint32_t got = s_got;
      bool d_ok = (got & (1u << CAP_D)) && (got & ((1u << CAP_AREF) | (1u << CAP_BREF)));
      if ((got & 0x07) == 0x07 && d_ok) break;  // tidlig lukning (ADR-009)
      int64_t left = win_us - (esp_timer_get_time() - t_first);
      if (left <= 0) break;
      xTaskNotifyWait(0, 0xFFFFFFFFu, &bits, pdMS_TO_TICKS((left + 999) / 1000));
    }
    s_listen = false;
    uint32_t got = s_got;
    uint32_t v[CAP_N];
    for (uint32_t i = 0; i < CAP_N; i++) v[i] = s_val[i];

    double t[4];
    uint32_t ticks[4];
    uint8_t mask = build_times(got, v, t, ticks);
    if (g_raw_print) print_raw(got, v, t, mask);

    // 3) Selvtest / autokalibrering: kun registrér
    if (s_special != Special::None) {
      s_special_events++;
      if (s_special == Special::SelfTest) {
        double tmax = 0;
        for (int i = 0; i < 4; i++) if (mask & (1 << i)) tmax = fmax(tmax, t[i]);
        s_st_mask = mask;
        s_st_spread_us = tmax * 1e6;
        xSemaphoreGive(s_st_done);
      }
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }

    // 4) Skudlogik
    if (ver != g_cfg_version) { proc.configure(make_proc_cfg()); ver = g_cfg_version; }
    else { ProcConfig pc = make_proc_cfg(); proc.configure(pc); }  // temperatur opdateres løbende
    Event ev{};
    for (int i = 0; i < 4; i++) ev.t[i] = t[i];
    ev.mask = mask;
    ev.now_ms = millis();
    Output o = proc.on_event(ev);
    s_pending = proc.has_pending();
    emit(o);

    if (o.action == Action::EmitShot) {
      s_state = CapState::Lockout;
      s_lockout_until_ms = millis() + g_cfg.lockout_ms;
      vTaskDelay(pdMS_TO_TICKS(g_cfg.lockout_ms));
      digitalWrite(PIN_LED, LOW);
    } else {
      vTaskDelay(pdMS_TO_TICKS(g_cfg.rearm_ms));  // kort re-arm efter afvist/parkeret hændelse
    }
  }
}

// ------------------------------------------------------------------ offentlige funktioner
bool capture_begin() {
  s_st_done = xSemaphoreCreateBinary();
  for (int g = 0; g < 2; g++) {
    mcpwm_capture_timer_config_t tc = {};
    tc.group_id = g;
    tc.clk_src = MCPWM_CAPTURE_CLK_SRC_DEFAULT;
    if (mcpwm_new_capture_timer(&tc, &s_timer[g]) != ESP_OK) return false;
  }
  // Task oprettes før kanalerne, så ISR'en har et gyldigt handle. Interrupts allokeres på den core,
  // der kalder register_event_callbacks → capture_begin() SKAL kaldes fra core 1 (Arduino setup()).
  xTaskCreatePinnedToCore(capture_task, "capture", 6144, nullptr, configMAX_PRIORITIES - 2, &s_task, 1);
  bool ok = new_channel(0, PIN_CMP_A, CAP_A) && new_channel(0, PIN_CMP_B, CAP_B) &&
            new_channel(0, PIN_CMP_C, CAP_C) && new_channel(1, PIN_CMP_D, CAP_D) &&
            new_channel(1, PIN_CMP_A, CAP_AREF) && new_channel(1, PIN_CMP_B, CAP_BREF);
  if (!ok) return false;
  for (int g = 0; g < 2; g++) {
    if (mcpwm_capture_timer_enable(s_timer[g]) != ESP_OK) return false;
    if (mcpwm_capture_timer_start(s_timer[g]) != ESP_OK) return false;
  }
  mcpwm_capture_timer_get_resolution(s_timer[0], &s_res_hz);
  Serial.printf("MCPWM capture: %lu Hz (%.2f ns/tick)\n", (unsigned long)s_res_hz, 1e9 / s_res_hz);
  return true;
}

CapState capture_state() { return s_state; }
uint32_t capture_idle_ms() { return millis() - s_last_activity_ms; }
uint32_t capture_lockout_left_ms() {
  int32_t l = (int32_t)(s_lockout_until_ms - millis());
  return (s_state == CapState::Lockout && l > 0) ? (uint32_t)l : 0;
}
bool capture_pending() { return s_pending; }
void capture_set_blank(bool on) { s_blank = on; }
uint32_t capture_timer_hz() { return s_res_hz; }

bool capture_selftest(uint8_t* ok_mask, float* spread_us) {
  if (s_special != Special::None) return false;
  xSemaphoreTake(s_st_done, 0);
  s_special = Special::SelfTest;
  vTaskDelay(pdMS_TO_TICKS(300));  // lad en evt. igangværende lockout/ventetid løbe ud → lytter
  // Puls: stigende flanke giver positivt trin, faldende flanke negativt (docs/09 §3.10)
  digitalWrite(PIN_TEST_INJ, HIGH);
  delayMicroseconds(500);
  digitalWrite(PIN_TEST_INJ, LOW);
  bool got = xSemaphoreTake(s_st_done, pdMS_TO_TICKS(100)) == pdTRUE;
  s_special = Special::None;
  uint8_t m = got ? s_st_mask : 0;
  float sp = got ? s_st_spread_us : -1;
  g_status = (g_status & ~0x0F) | (m & 0x0F);
  if (ok_mask) *ok_mask = m;
  if (spread_us) *spread_us = sp;
  return got && m == 0x0F && sp < 5.0f;
}

// Autokalibrering: hæv tærsklen trinvis, indtil der ikke kommer triggere i 2 s. Kræver ro på banen.
static void autocal_task(void*) {
  s_autocal_running = true;
  uint16_t saved = g_cfg.thresh_mV;
  float dv = 30;
  uint16_t found = 0;
  s_special = Special::AutoCal;
  while (dv <= 1500) {
    g_cfg.thresh_mV = (uint16_t)dv;
    dac_apply_threshold();
    vTaskDelay(pdMS_TO_TICKS(100));
    s_special_events = 0;
    vTaskDelay(pdMS_TO_TICKS(2000));
    Serial.printf("autocal: ΔV=%u mV → %lu triggere\n", (unsigned)dv, (unsigned long)s_special_events);
    if (s_special_events == 0) { found = (uint16_t)dv; break; }
    dv *= 1.15f;
  }
  s_special = Special::None;
  if (found) {
    g_cfg.thresh_mV = (uint16_t)fminf(1500, found * 1.6f + 30);
    Serial.printf("autocal: støjgrænse %u mV → tærskel sat til %u mV\n", found, g_cfg.thresh_mV);
    config_changed();
    config_save();
  } else {
    g_cfg.thresh_mV = saved;
    dac_apply_threshold();
    Serial.println("autocal: FEJL – for meget støj selv ved maks. tærskel. Tærskel uændret.");
  }
  s_autocal_running = false;
  vTaskDelete(nullptr);
}

void capture_autocal_start() {
  if (s_autocal_running || s_special != Special::None) return;
  xTaskCreatePinnedToCore(autocal_task, "autocal", 3072, nullptr, 3, nullptr, 0);
}
bool capture_autocal_running() { return s_autocal_running; }
