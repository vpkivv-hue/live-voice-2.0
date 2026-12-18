// VIPIN'S LIVE VOICE - shared DSP core (mono float, real-time safe: no allocation or locks).
// setParams() is NOT thread safe: call it between process() calls.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace vlv {
constexpr float kPi = 3.14159265f;
inline float dbToLin(float db) { return std::pow(10.f, db / 20.f); }
inline float linToDb(float x) { return 20.f * std::log10(std::max(x, 1e-9f)); }
inline float coef(float ms, float fs) { return std::exp(-1.f / (std::max(ms, .01f) * .001f * fs)); }
constexpr std::array<float, 10> kBands{31,62,125,250,500,1000,2000,4000,8000,16000};

struct Params {
  float inputDb = 0, hpfHz = 90;
  bool hpf = true, gate = true, eq = true, comp = true;
  float gateDb = -50, gateAttackMs = 2, gateHoldMs = 150, gateReleaseMs = 200;
  std::array<float, 10> eqDb{};
  float compDb = -20, ratio = 3, compAttackMs = 8, compReleaseMs = 150, makeupDb = 4;
  float outputDb = 0, ceilingDb = -1;
};

inline Params classroomClear() {
  Params p;
  p.eqDb = {-6,-4,-2,-2,0,1,3,3,1,0};
  return p;
}

struct Biquad {
  float b0=1,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
  void set(float B0,float B1,float B2,float A0,float A1,float A2) {
    b0=B0/A0; b1=B1/A0; b2=B2/A0; a1=A1/A0; a2=A2/A0;
  }
  void highPass(float f, float fs) {
    float w=2*kPi*f/fs, c=std::cos(w), al=std::sin(w)/1.41421356f;
    set((1+c)/2, -(1+c), (1+c)/2, 1+al, -2*c, 1-al);
  }
  void peak(float f, float db, float q, float fs) {
    float w=2*kPi*f/fs, c=std::cos(w), al=std::sin(w)/(2*q), A=std::pow(10.f, db/40);
    set(1+al*A, -2*c, 1-al*A, 1+al/A, -2*c, 1-al/A);
  }
  float run(float x) {
    float y=b0*x+z1; z1=b1*x-a1*y+z2; z2=b2*x-a2*y; return y;
  }
};

class Engine {
public:
  explicit Engine(float sampleRate) : fs_(sampleRate) { setParams(classroomClear()); }

  void setParams(const Params& p) {
    p_ = p;
    hpf_.highPass(std::clamp(p.hpfHz, 20.f, 300.f), fs_);
    for (std::size_t i = 0; i < 10; ++i) {
      bool ok = kBands[i] < .45f * fs_;
      eq_[i].peak(ok ? kBands[i] : 1000.f,
                  ok ? std::clamp(p.eqDb[i], -12.f, 12.f) : 0.f, 1.41f, fs_);
    }
  }

  void process(float* buf, std::size_t n) {
    const float in = dbToLin(p_.inputDb), out = dbToLin(p_.outputDb);
    const float ceil = dbToLin(std::min(p_.ceilingDb, 0.f));
    const float ga = coef(p_.gateAttackMs, fs_), gr = coef(p_.gateReleaseMs, fs_);
    const float ca = coef(p_.compAttackMs, fs_), cr = coef(p_.compReleaseMs, fs_);
    const float envR = coef(20, fs_), limR = coef(60, fs_);
    const int hold = int(p_.gateHoldMs * .001f * fs_);
    const float slope = 1.f - 1.f / std::max(p_.ratio, 1.f);
    for (std::size_t i = 0; i < n; ++i) {
      float x = std::isfinite(buf[i]) ? std::clamp(buf[i], -8.f, 8.f) * in : 0.f;
      if (p_.hpf) x = hpf_.run(x);
      if (p_.gate) {
        env_ = std::max(std::fabs(x), env_ * envR);
        if (linToDb(env_) >= p_.gateDb) hold_ = hold;
        float target = hold_ > 0 ? 1.f : 0.f;
        if (hold_ > 0) --hold_;
        float k = target > gateGain_ ? ga : gr;
        gateGain_ = target + k * (gateGain_ - target);
        x *= gateGain_;
      }
      if (p_.eq) for (auto& b : eq_) x = b.run(x);
      if (p_.comp) {
        float over = std::max(linToDb(std::fabs(x)) - p_.compDb, 0.f) * slope;
        float k = over > redDb_ ? ca : cr;
        redDb_ = over + k * (redDb_ - over);
        x *= dbToLin(p_.makeupDb - redDb_);
      }
      x *= out;
      // Limiter is last so the ceiling always holds.
      float need = std::fabs(x) > ceil ? ceil / std::fabs(x) : 1.f;
      lim_ = std::min(need, 1.f - limR * (1.f - lim_));
      buf[i] = std::clamp(x * lim_, -ceil, ceil);
    }
  }

private:
  float fs_, env_=0, gateGain_=0, redDb_=0, lim_=1;
  int hold_=0;
  Params p_;
  Biquad hpf_;
  std::array<Biquad, 10> eq_;
};
} // namespace vlv
