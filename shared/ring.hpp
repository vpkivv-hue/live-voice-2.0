// Single-producer single-consumer ring: audio thread writes, UI thread reads. Drops when full.
#pragma once
#include <atomic>
#include <cstddef>
#include <vector>
namespace vlv {
class Ring {
public:
  void push(float x) {
    size_t w = w_.load(), r = r_.load();
    if (w - r >= buf_.size()) return;
    buf_[w % buf_.size()] = x; w_.store(w + 1);
  }
  int read(short* out, int max) {
    size_t r = r_.load(), w = w_.load(); int n = 0;
    for (; n < max && r < w; ++n, ++r) {
      float x = buf_[r % buf_.size()];
      out[n] = short((x > 1 ? 1 : x < -1 ? -1 : x) * 32767);
    }
    r_.store(r); return n;
  }
  void clear() { r_.store(w_.load()); }
private:
  std::vector<float> buf_ = std::vector<float>(1 << 18);
  std::atomic<size_t> w_{0}, r_{0};
};
}
