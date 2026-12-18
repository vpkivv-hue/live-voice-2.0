#include "../shared/engine.hpp"
#include <cstdio>
#include <vector>
using namespace vlv;
static int fails = 0;
static void check(bool ok, const char* name) { std::printf("%s %s\n", ok?"PASS":"FAIL", name); fails += !ok; }
static float peakOf(Params p, float hz, float amp) {
  Engine e(48000); e.setParams(p);
  std::vector<float> b(48000);
  for (size_t i=0;i<b.size();++i) b[i]=amp*std::sin(2*kPi*hz*i/48000);
  for (size_t i=0;i<b.size();i+=192) e.process(&b[i], std::min<size_t>(192,b.size()-i));
  float m=0; for (size_t i=24000;i<b.size();++i) m=std::max(m,std::fabs(b[i]));
  return m;
}
int main() {
  Params flat; flat.hpf=flat.gate=flat.eq=flat.comp=false; flat.ceilingDb=0;
  check(std::fabs(peakOf(flat,1000,.5f)-.5f)<.01f, "bypass is transparent");
  Params p=flat; p.hpf=true; p.hpfHz=150;
  check(peakOf(p,30,.5f)<.05f, "high-pass cuts rumble");
  p=flat; p.eq=true; p.eqDb[5]=6;
  check(std::fabs(linToDb(peakOf(p,1000,.2f)/.2f)-6)<.3f, "EQ +6 dB at 1 kHz");
  p=flat; p.gate=true;
  check(peakOf(p,1000,.001f)<.0001f, "gate closes on noise");
  check(peakOf(p,1000,.2f)>.19f, "gate opens on speech");
  p=flat; p.comp=true; p.makeupDb=0;
  check(peakOf(p,1000,.8f)<.5f, "compressor reduces loud signal");
  Params c=classroomClear(); c.inputDb=30;
  check(peakOf(c,1000,1.f)<=dbToLin(-1)+1e-6f, "limiter holds ceiling");
  Engine e(48000); float bad[3]={NAN,INFINITY,.1f}; e.process(bad,3);
  check(std::isfinite(bad[0])&&std::isfinite(bad[1])&&std::isfinite(bad[2]), "NaN/Inf safe");
  return fails;
}
