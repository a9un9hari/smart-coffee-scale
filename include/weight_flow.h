#ifndef WEIGHT_FLOW_H
#define WEIGHT_FLOW_H

#include <stdint.h>

// Weight flow (g/s) from the readings of the last WINDOW_MS, least-squares slope. Shared with the
// LaMardjono espresso machine firmware (src/functional/weight_flow.h, native-tested there):
// Timemore Dot frames arrive in bursts (the value stalls, then jumps), so a two-point
// difference over ~100 ms read up to ~2x the real flow there. Pure logic, no Arduino calls.
class WeightFlow {
public:
  static constexpr uint32_t WINDOW_MS = 1000;
  static constexpr uint32_t MIN_SPAN_MS = 250;   // fewer data than this: no estimate yet (0)
  static constexpr uint8_t MAX_POINTS = 16;      // 100 ms reads: 11 in the window

  void reset() { count_ = 0; }

  void add(uint32_t ms, float grams) {
    if (count_ == MAX_POINTS) drop(1);
    ms_[count_] = ms;
    g_[count_] = grams;
    count_++;
    uint8_t old = 0;   // keep the newest 2 even when they are older than the window
    while (count_ - old > 2 && ms - ms_[old] > WINDOW_MS) old++;
    drop(old);
  }

  float flow() const {
    if (count_ < 2 || ms_[count_ - 1] - ms_[0] < MIN_SPAN_MS) return 0.f;
    // centred on the first point so the sums stay small in float
    float st = 0.f, sg = 0.f;
    for (uint8_t i = 0; i < count_; i++) { st += (float)(ms_[i] - ms_[0]); sg += g_[i]; }
    float mt = st / count_, mg = sg / count_, num = 0.f, den = 0.f;
    for (uint8_t i = 0; i < count_; i++) {
      float dt = (float)(ms_[i] - ms_[0]) - mt;
      num += dt * (g_[i] - mg);
      den += dt * dt;
    }
    if (den <= 0.f) return 0.f;
    float f = num / den * 1000.f;
    return f > 0.f ? f : 0.f;
  }

private:
  void drop(uint8_t n) {
    if (!n) return;
    for (uint8_t i = n; i < count_; i++) { ms_[i - n] = ms_[i]; g_[i - n] = g_[i]; }
    count_ -= n;
  }
  uint32_t ms_[MAX_POINTS];
  float g_[MAX_POINTS];
  uint8_t count_ = 0;
};

#endif
