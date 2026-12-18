#include "../shared/processor.hpp"
#include <cstdio>
#include <vector>
int main() {
  vlv::Processor p(48000); int fails = 0;
  auto check = [&](bool ok, const char* n) { std::printf("%s %s\n", ok?"PASS":"FAIL", n); fails += !ok; };
  std::vector<float> in(1000), out(2000, 9.f);
  for (int i = 0; i < 1000; ++i) in[i] = .3f * std::sin(2*vlv::kPi*1000*i/48000);
  p.process(in.data(), 1000, out.data(), 1000, 2);
  bool same = true; for (int i = 0; i < 1000; ++i) same &= out[2*i] == out[2*i+1];
  check(same && p.outPeak > 0 && p.inPeak > .29f, "mono to stereo with meters");
  p.mute = true; p.process(in.data(), 1000, out.data(), 1000, 2);
  bool silent = true; for (float s : out) silent &= s == 0; check(silent, "mute is silent");
  p.mute = false; p.process(in.data(), 0, out.data(), 1000, 2);
  check(std::fabs(out[1999]) < .01f, "missing input does not read buffer");
  float d[vlv::kValues] = {0,-20,0,90,0,-50,0,0,-20,0};
  auto peak = [&](float outDb) { d[1] = outDb; p.update(d); p.outPeak = 0;
    p.process(in.data(), 1000, out.data(), 1000, 2); return p.outPeak.load(); };
  float lo = peak(-20), hi = peak(0), over = peak(20);
  check(std::fabs(hi / lo - 10) < .5f, "live update changes volume");
  check(over <= hi + .001f, "volume above 0 dB is blocked");
  d[1] = -40; p.update(d); p.mute = true; p.recording = true;
  p.process(in.data(), 1000, out.data(), 1000, 2);
  std::vector<short> wav(2000); int got = p.ring.read(wav.data(), 2000), top = 0;
  for (int i = 0; i < got; ++i) top = std::max(top, std::abs(int(wav[i])));
  check(got == 1000 && top > 8000, "recording ignores mute and speaker volume");
  return fails;
}
