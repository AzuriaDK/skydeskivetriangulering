// SPDX-License-Identifier: GPL-3.0-or-later
#include "processor.h"
#include <math.h>
#include <string.h>

namespace tdoa {

void Processor::configure(const ProcConfig& cfg) {
  bool geom_changed = cfg.dx_m != cfg_.dx_m || cfg.dy_m != cfg_.dy_m;
  bool ballistics_changed = cfg.v_bullet != cfg_.v_bullet || cfg.mode != cfg_.mode;
  cfg_ = cfg;
  geom_ = geometry_from_dxdy(cfg.dx_m, cfg.dy_m);
  if (geom_changed || ballistics_changed) reset_series();
}

void Processor::reset_series() { ser_n_ = 0; ser_head_ = 0; c_fit_ = 0; }

bool Processor::is_supersonic() const {
  double c = speed_of_sound(cfg_.temp_c);
  switch (cfg_.mode) {
    case MODE_SUPERSONIC: return true;
    case MODE_SUBSONIC:   return false;
    default:              return cfg_.v_bullet > c * 1.001;
  }
}

double Processor::current_speed() const {
  double c = speed_of_sound(cfg_.temp_c);
  if (!is_supersonic()) return c;
  if (c_fit_ > 0) return c_fit_;
  if (cfg_.v_bullet > c * 1.001) return effective_speed(c, cfg_.v_bullet);
  return c;  // overlyd valgt men ingen hastighed kendt endnu – seriefit retter det
}

Processor::Classified Processor::classify(const Event& ev) const {
  Classified c{};
  Output& o = c.out;
  o.mask = ev.mask;
  memcpy(o.t, ev.t, sizeof(o.t));
  int n = popcount4(ev.mask);

  // spredning i ankomsttider
  double tmin = 1e9, tmax = -1e9;
  for (int i = 0; i < 4; i++)
    if (ev.mask & (1 << i)) { tmin = fmin(tmin, ev.t[i]); tmax = fmax(tmax, ev.t[i]); }
  c.plane_like = n >= 3 && (tmax - tmin) < cfg_.plane_spread_s;

  if (n < 3) {
    c.valid = false;
    o.action = n >= 2 ? Action::EmitMiss : Action::None;  // 1 kanal = støj, ikke værd at melde
    o.miss_reason = MISS_TOO_FEW_SENSORS;
    return c;
  }

  double spd = current_speed();
  o.c_used = spd;
  SolveResult r = solve(ev.t, ev.mask, geom_, spd);
  if (!r.ok) {
    c.valid = false; o.action = Action::EmitMiss; o.miss_reason = MISS_DIVERGED; return c;
  }
  o.x = r.x; o.y = r.y; o.rms_s = r.rms_s;
  if (n == 3) o.flags |= FLAG_3SENSOR;
  if (!is_supersonic()) o.flags |= FLAG_SUBSONIC;
  if (is_supersonic() && c_fit_ > 0) o.flags |= FLAG_CEFF_FIT;
  if (is_supersonic() && c_fit_ <= 0 && cfg_.v_bullet < speed_of_sound(cfg_.temp_c) * 1.2)
    o.flags |= FLAG_LOWQUAL;  // transonisk eller ukendt hastighed

  double hx = cfg_.dx_m / 2 * (1 + cfg_.frame_margin), hy = cfg_.dy_m / 2 * (1 + cfg_.frame_margin);
  bool inside = fabs(r.x) <= hx && fabs(r.y) <= hy;
  if (!inside) {
    // Langt uden for → afvis (nabobane, ekko, refleksion). Lidt uden for → meld som skud med flag.
    if (fabs(r.x) > 2 * hx || fabs(r.y) > 2 * hy) {
      c.valid = false; o.action = Action::None; o.miss_reason = MISS_RESIDUAL; return c;
    }
    o.flags |= FLAG_OUTSIDE;
  }
  if (n == 4 && r.rms_s > cfg_.resid_limit_s) {
    if (r.rms_s > 3 * cfg_.resid_limit_s) {
      c.valid = false; o.action = Action::EmitMiss; o.miss_reason = MISS_RESIDUAL; return c;
    }
    o.flags |= FLAG_LOWQUAL;
  }
  c.valid = true;
  o.action = Action::EmitShot;
  return c;
}

Output Processor::on_event(const Event& ev) {
  Classified c = classify(ev);

  if (is_supersonic()) {
    // Chokbølgen ankommer altid før mundingsknaldet → første gyldige hændelse er skuddet.
    if (c.valid) add_to_series(c.out);
    return c.out;
  }

  // ---- Underlyd (.22LR): mundingsknaldet ankommer FØR træffet --------------------------
  // Et plan-agtigt (alle ankomster næsten samtidig) gyldigt resultat kan være enten mundingsknald
  // forfra ELLER et træf tæt på centrum. Det parkeres; kommer der et gyldigt træf inden for
  // chain_ms, var det første mundingsknaldet og kasseres.
  if (pending_) {
    if (c.valid) { pending_ = false; return c.out; }  // senere gyldigt træf vinder
    Output none; none.action = Action::Hold; return none;
  }
  if (c.valid && c.plane_like) {
    pending_ = true;
    pending_out_ = c.out;
    pending_deadline_ = ev.now_ms + cfg_.chain_ms;
    Output hold; hold.action = Action::Hold; return hold;
  }
  return c.out;
}

Output Processor::poll(uint32_t now_ms) {
  Output o;
  if (pending_ && (int32_t)(now_ms - pending_deadline_) >= 0) {
    pending_ = false;
    o = pending_out_;  // intet senere træf → det var et centrumstræf
  }
  return o;
}

void Processor::add_to_series(const Output& o) {
  if (!cfg_.series_fit || o.mask != 0x0F) return;
  // kun skud med information om c: mindst 15 cm fra centrum
  if (hypot(o.x, o.y) < 0.15) return;
  memcpy(ser_t_[ser_head_], o.t, sizeof(o.t));
  ser_m_[ser_head_] = o.mask;
  ser_head_ = (ser_head_ + 1) % kSeries;
  if (ser_n_ < kSeries) ser_n_++;
  if (ser_n_ >= 4) {
    double c = speed_of_sound(cfg_.temp_c);
    double rms = 0;
    double cf = fit_speed_series(ser_t_, ser_m_, ser_n_, geom_, c * 1.0, c * 2.5, &rms);
    if (cf > 0 && rms < cfg_.resid_limit_s) c_fit_ = cf;
  }
}

}  // namespace tdoa
