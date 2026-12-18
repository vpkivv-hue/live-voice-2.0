// Thread-safe wrapper: UI writes atomics, audio thread applies them.
// Index: 0 inDb,1 outDb,2 hpfOn,3 hpfHz,4 gateOn,5 gateDb,6 eqOn,7 compOn,8 compDb,9 makeupDb,10-19 EQ.
#pragma once
#include <atomic>
#include "effects.hpp"
#include "ring.hpp"
namespace vlv {
constexpr int kValues = 24; // 20 noise red., 21 feedback, 22 effect, 23 mix
class Processor {
public:
  explicit Processor(float fs) : engine_(fs), rec_(fs), fx_(fs) {
    Params p = classroomClear();
    float d[kValues] = {0,-20,1,p.hpfHz,1,p.gateDb,1,1,p.compDb,p.makeupDb};
    d[23] = 1;
    for (int i = 0; i < 10; ++i) d[10+i] = p.eqDb[i];
    update(d);
  }
  std::atomic<float> inPeak{0}, outPeak{0};
  std::atomic<bool> mute{false}, recording{false};
  Ring ring; // recording: same sound settings, but not affected by speaker volume or mute
  void update(const float* d) {
    for (int i = 0; i < kValues; ++i) v_[i] = std::isfinite(d[i]) ? d[i] : 0.f;
    ++version_;
  }
  void process(const float* in, int inN, float* out, int outN, int ch) {
    int now = version_.load();
    if (now != seen_) { seen_ = now; apply(); }
    float tmp[256], ip = 0, op = 0;
    for (int done = 0; done < outN;) {
      int n = std::min(outN - done, 256);
      for (int k = 0; k < n; ++k) {
        tmp[k] = done + k < inN ? in[done + k] : 0.f;
        ip = std::max(ip, std::fabs(tmp[k]));
      }
      for (int k = 0; k < n; ++k) tmp[k] = fx_.run(std::isfinite(tmp[k]) ? tmp[k] : 0.f);
      if (recording.load()) {
        float r[256]; std::copy(tmp, tmp + n, r);
        rec_.process(r, n);
        for (int k = 0; k < n; ++k) ring.push(r[k]);
      }
      engine_.process(tmp, n);
      for (int k = 0; k < n; ++k) {
        float s = mute.load() ? 0.f : tmp[k];
        op = std::max(op, std::fabs(s));
        for (int c = 0; c < ch; ++c) out[(done + k) * ch + c] = s;
      }
      done += n;
    }
    inPeak = std::max(inPeak.load(), ip); outPeak = std::max(outPeak.load(), op);
  }
private:
  void apply() {
    Params p;
    p.inputDb = v_[0]; p.outputDb = std::min(v_[1].load(), 0.f);
    p.hpf = v_[2] > .5f; p.hpfHz = v_[3];
    p.gate = v_[4] > .5f; p.gateDb = v_[5];
    p.eq = v_[6] > .5f; p.comp = v_[7] > .5f; p.compDb = v_[8]; p.makeupDb = v_[9];
    for (int i = 0; i < 10; ++i) p.eqDb[i] = v_[10+i];
    engine_.setParams(p);
    Params r = p; r.outputDb = 0; rec_.setParams(r);
    fx_.nr = v_[20] > .5f; fx_.fb = v_[21] > .5f;
    fx_.mode = std::clamp(int(v_[22].load()), 0, 4); fx_.mix = std::clamp(v_[23].load(), 0.f, 1.f);
  }
  Engine engine_, rec_;
  Effects fx_;
  std::atomic<float> v_[kValues];
  std::atomic<int> version_{0};
  int seen_ = -1;
};
}
