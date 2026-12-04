// SPDX-License-Identifier: GPL-3.0-or-later
// processor.h – skudlogik: løsning, validering, tilstand (over-/underlyd), .22LR-kæde, c_eff-seriefit.
// Ren C++ (ingen Arduino) → testes på PC i test/host/.
// Dokumentation: docs/10-fase3-firmware-tx.md §4
#pragma once
#include <stdint.h>
#include "solver.h"
#include "protocol.h"

namespace tdoa {

struct ProcConfig {
  double   dx_m = 1.6, dy_m = 1.6;   // mikrofonkvadrat
  double   temp_c = 15.0;            // aktuel temperatur
  double   v_bullet = 0;             // [m/s] ved skiven, 0 = ukendt/underlyd
  uint8_t  mode = MODE_AUTO;         // AmmoMode
  double   resid_limit_s = 20e-6;    // RMS-residual-grænse (4 sensorer)
  double   frame_margin = 0.10;      // tilladt uden for mikrofonkvadrat (andel)
  double   plane_spread_s = 150e-6;  // "plan-agtig" hvis alle ankomster inden for dette
  uint32_t chain_ms = 80;            // underlyd: vent så længe på et senere træf efter mundingsknald
  bool     series_fit = true;        // seriebaseret c_eff (kun overlyd)
};

struct Event {        // én capture-hændelse
  double   t[4];      // ankomsttider [s], relative (fælles nulpunkt)
  uint8_t  mask;      // gyldige sensorer
  uint32_t now_ms;    // tidspunkt for hændelsen (millis)
};

enum class Action : uint8_t {
  None,         // intet at sende; kort re-arm
  Hold,         // underlyd: hændelse parkeret (mulig mundingsknald); kort re-arm
  EmitShot,     // send PKT_SHOT; fuld lockout
  EmitMiss      // send PKT_MISS; kort re-arm
};

struct Output {
  Action   action = Action::None;
  double   x = 0, y = 0;   // [m]
  double   rms_s = 0;
  uint8_t  mask = 0;
  uint8_t  flags = 0;      // ShotFlags
  uint8_t  miss_reason = 0;
  double   t[4] = {0, 0, 0, 0};
  double   c_used = 0;
};

class Processor {
 public:
  void configure(const ProcConfig& cfg);
  const ProcConfig& config() const { return cfg_; }
  Output on_event(const Event& ev);
  Output poll(uint32_t now_ms);     // underlyd: udløs parkeret hændelse efter chain_ms
  void   reset_series();            // ny serie (nulstil c_eff-fit)
  bool   is_supersonic() const;
  double current_speed() const;     // c eller c_eff der bruges nu
  double fitted_speed() const { return c_fit_; }
  bool   has_pending() const { return pending_; }
  uint32_t pending_deadline() const { return pending_deadline_; }

 private:
  struct Classified { Output out; bool valid; bool plane_like; };
  Classified classify(const Event& ev) const;
  void add_to_series(const Output& o);

  ProcConfig cfg_;
  Geometry   geom_{};
  bool       pending_ = false;
  Output     pending_out_;
  uint32_t   pending_deadline_ = 0;

  static const int kSeries = 12;
  double  ser_t_[kSeries][4];
  uint8_t ser_m_[kSeries];
  int     ser_n_ = 0, ser_head_ = 0;
  double  c_fit_ = 0;
};

}  // namespace tdoa
