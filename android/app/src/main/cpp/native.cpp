#include <jni.h>
#include <oboe/Oboe.h>
#include <memory>
#include <string>
#include "processor.hpp"

struct Duplex : oboe::FullDuplexStream, oboe::AudioStreamErrorCallback {
  std::unique_ptr<vlv::Processor> proc;
  std::shared_ptr<oboe::AudioStream> in, out;
  std::atomic<bool> failed{false};
  bool started = false;
  oboe::DataCallbackResult onBothStreamsReady(const void* i, int ni, void* o, int no) override {
    proc->process(static_cast<const float*>(i), ni, static_cast<float*>(o), no, out->getChannelCount());
    return oboe::DataCallbackResult::Continue;
  }
  void onErrorAfterClose(oboe::AudioStream*, oboe::Result) override { failed = true; }
};
static std::shared_ptr<Duplex> g;

static void stopAll() {
  if (!g) return;
  if (g->started) g->stop();
  if (g->out) { g->out->close(); g->out.reset(); }
  if (g->in) { g->in->close(); g->in.reset(); }
  g->setInputStream(nullptr); g->setOutputStream(nullptr);
  g.reset();
}

static std::string startAll(int inId, int outId, bool low) {
  stopAll();
  auto d = std::make_shared<Duplex>();
  auto mode = low ? oboe::PerformanceMode::LowLatency : oboe::PerformanceMode::None;
  auto share = low ? oboe::SharingMode::Exclusive : oboe::SharingMode::Shared;
  auto common = [&](oboe::AudioStreamBuilder& b) {
    b.setFormat(oboe::AudioFormat::Float)->setPerformanceMode(mode)->setSharingMode(share)
     ->setFormatConversionAllowed(true)->setChannelConversionAllowed(true)
     ->setSampleRateConversionQuality(oboe::SampleRateConversionQuality::Medium)
     ->setErrorCallback(std::static_pointer_cast<oboe::AudioStreamErrorCallback>(d));
  };
  oboe::AudioStreamBuilder ob, ib;
  common(ob); common(ib);
  ob.setDirection(oboe::Direction::Output)->setChannelCount(2)->setDeviceId(outId)
    ->setUsage(oboe::Usage::Media)
    ->setDataCallback(std::static_pointer_cast<oboe::AudioStreamDataCallback>(d));
  if (ob.openStream(d->out) != oboe::Result::OK) return "Output stream could not be opened.";
  ib.setDirection(oboe::Direction::Input)->setChannelCount(1)->setDeviceId(inId)
    ->setSampleRate(d->out->getSampleRate())
    ->setInputPreset(oboe::InputPreset::VoicePerformance)
    ->setBufferCapacityInFrames(d->out->getBufferCapacityInFrames() * 2);
  g = d;
  if (ib.openStream(d->in) != oboe::Result::OK) { stopAll(); return "USB microphone stream could not be opened."; }
  if (d->in->getDeviceId() != inId || d->out->getDeviceId() != outId) {
    stopAll(); return "Android did not route audio to the selected devices. Stopped.";
  }
  d->out->setBufferSizeInFrames(d->out->getFramesPerBurst() * (low ? 2 : 8));
  d->proc = std::make_unique<vlv::Processor>(d->out->getSampleRate());
  d->setInputStream(d->in.get()); d->setOutputStream(d->out.get()); // works in all Oboe versions
  d->setNumInputBurstsCushion(low ? 0 : 1);
  d->started = true;
  if (d->start() != oboe::Result::OK) { stopAll(); return "Audio could not start."; }
  return "";
}

#define FN(r, n) extern "C" JNIEXPORT r JNICALL Java_com_vipin_livevoice_NativeAudio_##n
FN(jstring, start)(JNIEnv* e, jobject, jint i, jint o, jboolean low) {
  return e->NewStringUTF(startAll(i, o, low).c_str());
}
FN(void, stop)(JNIEnv*, jobject) { stopAll(); }
FN(void, set)(JNIEnv* e, jobject, jfloatArray a, jboolean mute) {
  if (!g || !g->proc || e->GetArrayLength(a) != vlv::kValues) return;
  float d[vlv::kValues]; e->GetFloatArrayRegion(a, 0, vlv::kValues, d);
  g->proc->mute = mute; g->proc->update(d);
}
FN(void, record)(JNIEnv*, jobject, jboolean on) {
  if (!g || !g->proc) return;
  if (on) g->proc->ring.clear();
  g->proc->recording = on;
}
FN(jint, drain)(JNIEnv* e, jobject, jshortArray a) {
  if (!g || !g->proc) return 0;
  jshort tmp[8192];
  int n = g->proc->ring.read(tmp, std::min<int>(e->GetArrayLength(a), 8192));
  e->SetShortArrayRegion(a, 0, n, tmp); return n;
}
FN(jfloatArray, stats)(JNIEnv* e, jobject) {
  float s[7] = {};
  if (g && g->proc) {
    auto state = g->out->getState();
    bool run = !g->failed && (state == oboe::StreamState::Starting || state == oboe::StreamState::Started)
               && g->in->getState() != oboe::StreamState::Disconnected;
    auto a = g->out->calculateLatencyMillis(); auto x = g->out->getXRunCount();
    s[0] = g->proc->inPeak.exchange(0); s[1] = g->proc->outPeak.exchange(0); s[2] = run;
    s[3] = g->out->getSampleRate(); s[4] = a ? a.value() : -1;
    s[5] = x ? x.value() : -1; s[6] = g->out->getBufferSizeInFrames();
  }
  auto arr = e->NewFloatArray(7); e->SetFloatArrayRegion(arr, 0, 7, s); return arr;
}
