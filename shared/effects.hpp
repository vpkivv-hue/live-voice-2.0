// Input-side effects: noise reduction, howl notches, voice effects. No allocation after construction.
#pragma once
#include <complex>
#include <vector>
#include "engine.hpp"
namespace vlv {
class Effects {
public:
  explicit Effects(float fs) : fs_(fs), ring_(int(fs * .5f), 0.f) {}
  bool nr = false, fb = false;
  int mode = 0; // 0 normal, 1 deep, 2 child, 3 robot, 4 echo
  float mix = 1;
  float run(float x) {
    if (nr) {
      env_ = std::max(std::fabs(x), env_ * .999f);
      floor_ = std::max(.001f, env_ < floor_ ? env_ : floor_ * (1 + .5f / fs_));
      float g = env_ > floor_ * 4 ? 1.f : .25f;
      ng_ += (g - ng_) * .002f;
      x *= ng_;
    }
    if (fb) {
      buf_[fill_] = x;
      if (++fill_ == N) {
        detect();
        std::copy(buf_.begin() + N/2, buf_.end(), buf_.begin());
        fill_ = N/2; // 50% overlap: faster detection
      }
      for (int i = 0; i < used_; ++i) x = notch_[i].run(x);
      duck_ += (1 - duck_) / (1.5f * fs_); // recover over a few seconds
      x = shift(x) * duck_;
    } else { used_ = next_ = fill_ = hits_ = 0; duck_ = 1; }
    if (mode == 0) return x;
    const int size = int(ring_.size());
    float wet = x;
    ring_[w_] = x;
    if (mode == 1 || mode == 2) {
      float win = .03f * fs_, ratio = mode == 1 ? .8f : 1.4f;
      phase_ += (1 - ratio) / win; phase_ -= std::floor(phase_);
      float other = phase_ + .5f; other -= std::floor(other);
      wet = tap(phase_ * win) * std::sin(kPi * phase_) * std::sin(kPi * phase_)
          + tap(other * win) * std::sin(kPi * other) * std::sin(kPi * other);
    } else if (mode == 3) {
      osc_ += 60 / fs_; osc_ -= std::floor(osc_);
      wet = x * std::sin(2 * kPi * osc_);
    } else {
      float d = tap(.18f * fs_);
      ring_[w_] = x + .35f * d;
      wet = x + .5f * d;
    }
    w_ = (w_ + 1) % size;
    return x + (wet - x) * mix;
  }
private:
  static constexpr int N = 2048;
  float tap(float delay) const {
    const int size = int(ring_.size());
    float pos = w_ - delay; if (pos < 0) pos += size;
    int i = int(pos); float f = pos - i;
    return ring_[i % size] * (1 - f) + ring_[(i + 1) % size] * f;
  }
  // A howl is one steady narrow tone: most of the energy in the same bin for ~350 ms.
  void detect() {
    for (int i = 0; i < N; ++i) a_[i] = buf_[i] * (.5f - .5f * std::cos(2 * kPi * i / N));
    for (int i = 1, j = 0; i < N; ++i) {
      int bit = N >> 1;
      for (; j & bit; bit >>= 1) j ^= bit;
      j ^= bit;
      if (i < j) std::swap(a_[i], a_[j]);
    }
    for (int len = 2; len <= N; len <<= 1) {
      auto step = std::polar(1.f, -2 * kPi / len);
      for (int i = 0; i < N; i += len) {
        std::complex<float> t = 1;
        for (int k = 0; k < len / 2; ++k, t *= step) {
          auto u = a_[i + k], v = a_[i + k + len / 2] * t;
          a_[i + k] = u + v; a_[i + k + len / 2] = u - v;
        }
      }
    }
    float total = 1e-9f, best = 0; int bin = 0;
    for (int i = 1; i < N / 2 - 1; ++i) {
      float m = std::norm(a_[i]); total += m;
      if (i * fs_ / N > 300 && m > best) { best = m; bin = i; }
    }
    if (bin < 1) return;
    float share = (std::norm(a_[bin-1]) + best + std::norm(a_[bin+1])) / total;
    bool loud = best > (N * .005f) * (N * .005f);
    hits_ = loud && share > .6f && std::abs(bin - last_) <= 1 ? hits_ + 1 : 0;
    last_ = bin;
    if (hits_ >= 5) { // about 130 ms of steady tone
      duck_ = .25f; hits_ = 0; // cut the loop at once (-12 dB)
      for (int i = 0; i < used_; ++i) if (std::abs(bins_[i] - bin) <= 2) return;
      notch_[next_].peak(bin * fs_ / N, -30, 8, fs_); bins_[next_] = bin;
      next_ = (next_ + 1) % 8; used_ = std::min(used_ + 1, 8);
    }
  }
  // 5 Hz frequency shift (all-pass Hilbert pair): stops a loop building at one pitch.
  struct AllPass {
    float x1=0, x2=0, y1=0, y2=0;
    float run(float x, float a) {
      float y = a*a*(x + y2) - x2; x2=x1; x1=x; y2=y1; y1=y; return y;
    }
  };
  float shift(float x) {
    constexpr float ca[4]{.6923878f,.9360654f,.9882295f,.9987488f};
    constexpr float cb[4]{.4021921f,.8561711f,.9722910f,.9952885f};
    float i = x, q = x;
    for (int k = 0; k < 4; ++k) { i = apA_[k].run(i, ca[k]); q = apB_[k].run(q, cb[k]); }
    float di = prev_; prev_ = i;
    rot_ += 5 / fs_; rot_ -= std::floor(rot_);
    return di * std::cos(2*kPi*rot_) - q * std::sin(2*kPi*rot_);
  }
  std::array<AllPass, 4> apA_, apB_;
  float duck_ = 1, prev_ = 0, rot_ = 0;
  std::array<int, 8> bins_{};
  float fs_, env_ = 0, floor_ = 1, ng_ = 1, phase_ = 0, osc_ = 0;
  int w_ = 0, fill_ = 0, hits_ = 0, last_ = 0, used_ = 0, next_ = 0;
  std::vector<float> ring_;
  std::array<float, N> buf_{};
  std::array<std::complex<float>, N> a_{};
  std::array<Biquad, 8> notch_;
};
}
