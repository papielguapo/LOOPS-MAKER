#include "BinaryData.h"
#include "vendor/signalsmith-stretch.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
using namespace juce;
using Buf = AudioBuffer<float>;
using Ptr = std::shared_ptr<Buf>;
struct Settings {
  int stretch = 100;
  double left = 0, right = 1;
  String path;
  double tempo = 140;
  bool sync = true;
  int v[8] = {140, 8, 20, -3, 75, 25, 0, 1};
};
void clean(Buf &b, float strength) {
  if (strength <= 0)
    return;
  constexpr int n = 2048, h = 512, k = 1025;
  dsp::FFT fft(11);
  int len = b.getNumSamples(), count = len / h + 5;
  std::vector<float> mag(count * k), w(n), a(n * 2);
  for (int j = 0; j < n; j++)
    w[j] = .5f - .5f * cosf(6.2831853f * j / n);
  for (int c = 0; c < 2; c++) {
    auto src = b.getWritePointer(c);
    std::vector<float> out(len);
    auto frame = [&](int i) {
      int start = i * h - n;
      for (int j = 0; j < n; j++)
        a[j] = (start + j >= 0 && start + j < len) ? src[start + j] * w[j] : 0;
      fft.performRealOnlyForwardTransform(a.data(), true);
    };
    for (int i = 0; i < count; i++) {
      frame(i);
      for (int j = 0; j < k; j++)
        mag[i * k + j] =
            sqrtf(a[j * 2] * a[j * 2] + a[j * 2 + 1] * a[j * 2 + 1]);
    }
    for (int i = 0; i < count; i++) {
      frame(i);
      for (int j = 0; j < k; j++) {
        float t[11], p[11];
        for (int z = 0; z < 11; z++) {
          t[z] = mag[jlimit(0, count - 1, i + z - 5) * k + j];
          p[z] = mag[i * k + jlimit(0, k - 1, j + z - 5)];
        }
        std::nth_element(t, t + 5, t + 11);
        std::nth_element(p, p + 5, p + 11);
        float u = t[5] * t[5], r = u / (u + 3 * p[5] * p[5] + 1e-16f);
        float gain =
            1 - strength + strength * r * jlimit(0.f, 1.f, (j - 3) / 5.f);
        a[j * 2] *= gain;
        a[j * 2 + 1] *= gain;
      }
      fft.performRealOnlyInverseTransform(a.data());
      for (int j = 0; j < n; j++) {
        int pos = i * h - n + j;
        if (pos >= 0 && pos < len)
          out[pos] += a[j] * w[j] / 1.5f;
      }
    }
    std::copy(out.begin(), out.end(), src);
  }
}
Ptr render(AudioFormatReader &rd, Settings s, int index) {
  auto v = s.v;
  int len = round(44100. * 240 * v[1] / s.tempo);
  double step = rd.sampleRate / 44100.;
  int parts = v[1] * v[7], unique = parts > 3 ? (parts + 1) / 2 : parts;
  int span = (len + parts - 1) / parts;
  int search = round(rd.sampleRate * .45);
  int raw = round(span * unique * 100. / s.stretch);
  int needed = ceil(raw * step) + 4 + search;
  int64 first = int64(rd.lengthInSamples * s.left),
        available = int64(rd.lengthInSamples * s.right) - first;
  if (available < 64 || needed > 30000000)
    return {};
  int size = (int)jmin<int64>(available, needed);
  Random rng(1731 + index * 7919 + v[6] * 373);
  int64 start = first + (int64)((available - size) *
                                (index + 0.65 * rng.nextDouble()) / v[2]);
  Buf input(2, size);
  if (!rd.read(&input, 0, size, start, true, true))
    return {};
  if (rd.numChannels == 1)
    input.copyFrom(1, 0, input, 0, 0, size);
  int offset = 0;
  float best = 0;
  if (size == needed) {
    for (int i = 128; i < search; i += 128) {
      float energy = input.getRMSLevel(0, i, 128) -
                     .8f * input.getRMSLevel(0, i - 128, 128);
      if (energy > best) {
        best = energy;
        offset = i - 128;
      }
    }
  }
  Buf phrase(2, raw);
  for (int c = 0; c < 2; c++) {
    auto x = input.getReadPointer(c);
    for (int j = 0; j < phrase.getNumSamples(); j++) {
      double pos = fmod(offset + j * step, size - 1.);
      int m = (int)pos;
      phrase.setSample(c, j, x[m] + float(pos - m) * (x[m + 1] - x[m]));
    }
  }
  clean(phrase, v[4] * .01f);
  if (v[3] || s.stretch != 100) {
    signalsmith::stretch::SignalsmithStretch<float> fx(1234);
    fx.presetDefault(2, 44100);
    fx.setTransposeSemitones(float(v[3]));
    int out = span * unique,
        pad = fx.inputLatency() + fx.outputLatency() * 2 + 2048;
    int extra = round(double(pad) * out / raw);
    Buf padded(2, raw + 2 * pad), converted(2, out + 2 * extra);
    for (int c = 0; c < 2; c++)
      for (int j = 0; j < padded.getNumSamples(); j++)
        padded.setSample(c, j,
                         phrase.getSample(c, (j + raw - pad % raw) % raw));
    auto src = padded.getArrayOfReadPointers();
    auto dst = converted.getArrayOfWritePointers();
    fx.process(src, padded.getNumSamples(), dst, converted.getNumSamples());
    int shift = extra + fx.outputLatency() +
                round(fx.inputLatency() * double(out) / raw);
    // Repeat additional material at the end if the latency exceeds the first
    // padding.
    if (shift + out > converted.getNumSamples())
      shift = converted.getNumSamples() - out;
    phrase.setSize(2, out);
    for (int c = 0; c < 2; c++)
      phrase.copyFrom(c, 0, converted, c, shift, out);
  }
  auto result = std::make_shared<Buf>(2, len);
  for (int i = 0; i < parts; i++) {
    int from = i * len / parts, num = (i + 1) * len / parts - from;
    int part = i < unique ? i
                          : ((i == parts - 1 || rng.nextFloat() < .35f)
                                 ? rng.nextInt(unique)
                                 : i % unique);
    bool rev = rng.nextInt(100) < v[5];
    for (int c = 0; c < 2; c++) {
      auto x = phrase.getReadPointer(c, part * span);
      for (int j = 0; j < num; j++) {
        float env = jmin(1.f, jmin(j / 260.f, (num - 1 - j) / 650.f));
        result->setSample(c, from + j, env * x[rev ? num - 1 - j : j]);
      }
    }
  }
  result->applyGain(
      jmin(20.f, .86f / jmax(.00001f, result->getMagnitude(0, len))));
  return result;
}
bool writeLoop(File file, Ptr b) {
  WavAudioFormat fmt;
  std::unique_ptr<OutputStream> os = file.createOutputStream();
  if (!os)
    return false;
  auto writer = fmt.createWriterFor(os, AudioFormatWriterOptions{}
                                            .withSampleRate(44100)
                                            .withNumChannels(2)
                                            .withBitsPerSample(24));
  return writer &&
         writer->writeFromAudioSampleBuffer(*b, 0, b->getNumSamples());
}
String detectKey(const double *chroma) {
  double best = 0;
  double profiles[2][12] = {
      {6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88},
      {6.33, 2.68, 3.52, 5.38, 2.6, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17}};
  StringArray keys{"C",  "Db", "D",  "Eb", "E",  "F",
                   "Gb", "G",  "Ab", "A",  "Bb", "B"};
  best = 0;
  String key = "?";
  for (int mode = 0; mode < 2; mode++)
    for (int k = 0; k < 12; k++) {
      double score = 0;
      for (int j = 0; j < 12; j++)
        score +=
            chroma[(k + j) % 12] * (profiles[mode][j] - (mode ? 3.709 : 3.482));
      if (score > best) {
        best = score;
        key = keys[k] + (mode ? " menor" : " mayor");
      }
    }

  return key;
}
String loopKey(const Buf &audio) {
  dsp::FFT fft(13);
  std::vector<float> x(16384);
  double notes[12] = {};
  for (int start = 0; start + 8192 < audio.getNumSamples(); start += 4096) {
    for (int j = 0; j < 8192; j++)
      x[j] = .5f *
             (audio.getSample(0, start + j) + audio.getSample(1, start + j)) *
             (.5f - .5f * cosf(.0007669904f * j));
    fft.performFrequencyOnlyForwardTransform(x.data(), true);
    for (int i = 12; i < 370; i++)
      if (x[i] > x[i - 1] && x[i] > x[i + 1]) {
        double f = (i + .5 * (x[i - 1] - x[i + 1]) /
                            (x[i - 1] + x[i + 1] - 2 * x[i])) *
                   44100. / 8192;
        notes[int(round(69 + 12 * log2(f / 440))) % 12] += sqrt(x[i]);
      }
  }
  return detectKey(notes);
}
String analyse(AudioFormatReader &rd, double &bpm, std::atomic<bool> &cancel) {
  int size = int(jmin<int64>(rd.lengthInSamples, rd.sampleRate * 90));
  if (size < rd.sampleRate * 2)
    return "Audio corto";
  Buf in(2, size);
  if (!rd.read(&in, 0, size, (rd.lengthInSamples - size) / 3, true, true))
    return "Error";
  dsp::FFT fft(12);
  std::vector<float> a(8192), last(2048), on;
  double chroma[12] = {};
  int hop = round(rd.sampleRate / 100.);
  for (int i = 0; i + 4096 < size && !cancel; i += hop) {
    for (int j = 0; j < 4096; j++)
      a[j] = in.getSample(0, i + j) * (.5f - .5f * cosf(.0015339808f * j));
    fft.performFrequencyOnlyForwardTransform(a.data(), true);
    float flux = 0;
    for (int j = 2; j < 2047; j++) {
      float m = log1pf(a[j] * 6);
      flux += jmax(0.f, m - last[j]);
      last[j] = m;
      double f = j * rd.sampleRate / 4096;
      if (f > 80 && f < 2400 && a[j] > a[j - 1] && a[j] > a[j + 1]) {
        double peak =
            j + .5 * (a[j - 1] - a[j + 1]) / (a[j - 1] + a[j + 1] - 2 * a[j]);
        int note = round(69 + 12 * log2(peak * rd.sampleRate / (4096 * 440)));
        chroma[note % 12] += sqrt(a[j]);
      }
    }
    on.push_back(flux);
  }
  if (on.size() < 160)
    return "Audio corto";
  double mean = 0;
  for (auto u : on)
    mean += u / on.size();
  for (auto &u : on)
    u = jmax(0.f, float(u - mean));
  double best = 0;
  for (int lag = 33; lag <= 100; lag++) {
    double score = 0;
    for (int i = lag; i < (int)on.size(); i++)
      score += on[i] * on[i - lag];
    if (score > best) {
      best = score;
      bpm = round(60 * rd.sampleRate / hop / lag);
    }
  }
  String key = detectKey(chroma);
  return "Origen estimado    " + String(bpm, 0) + " BPM    /    " + key;
}
class Plugin : public AudioProcessor {
public:
  Plugin()
      : AudioProcessor(
            BusesProperties()

#if !JucePlugin_IsSynth
                .withInput("Input", AudioChannelSet::stereo(), true)
#endif

                .withOutput("Output", AudioChannelSet::stereo(), true)) {
  }
  CriticalSection lock;
  Settings cfg, used;
  std::atomic<double> host{0};
  String info;
  std::array<float, 412> overview{};
  double duration = 0;
  std::array<bool, 32> stars{};
  int variation = 0;
  String keys[32];
  File stemsFolder;
  struct Voice {
    double pos = -1;
    float gain = 0;
    int release = 0;
  };
  Voice voices[12]{};
  void silence() {
    for (auto &x : voices)
      x = Voice{};
  }
  void hit(int k, float v) {
    if (k < 0 || k >= 12 || loops.empty())
      return;
    if (v > 0) {
      playing = false;
      voices[k] = {0, v, 0};
    } else if (voices[k].pos >= 0)
      voices[k].release = 160;
  }
  void separate(File testDir = {}) {
    ScopedLock l(lock);
    if (cfg.path.isEmpty() || busy.exchange(true))
      return;
    cancel = false;
    msg = "Iniciando IA local...";
    pool.addJob([this, s = cfg, testDir] {
      auto home = File(SystemStats::getEnvironmentVariable("LOCALAPPDATA", ""))
                      .getChildFile("papielguapo/LoopsMaker");
      auto python = home.getChildFile("venv/Scripts/python.exe");
      auto script = home.getChildFile("separate.py");
      auto folder =
          File::getSpecialLocation(File::userMusicDirectory)
              .getChildFile("LOOPS MAKER/Stems")
              .getChildFile(
                  File(s.path).getFileNameWithoutExtension().substring(0, 42) +
                  "-" + Uuid().toString().substring(0, 8));
      if (testDir != File())
        folder = testDir;
      ChildProcess proc;
      StringArray args{python.getFullPathName(), "-I",
                       script.getFullPathName(), s.path,
                       folder.getFullPathName(), String(s.left, 9),
                       String(s.right, 9)};
      bool ok = python.existsAsFile() && script.existsAsFile() &&
                home.getChildFile("htdemucs.onnx").existsAsFile() &&
                proc.start(args, 0);
      if (ok) {
        while (proc.isRunning()) {
          if (cancel) {
            proc.kill();
            break;
          }
          auto progress = folder.getChildFile("progress.txt")
                              .loadFileAsString()
                              .getIntValue();
          {
            ScopedLock guard(lock);
            msg = "Separando con IA   " + String(progress) + " %";
          }
          Thread::sleep(180);
        }
        ok = !cancel && proc.getExitCode() == 0 &&
             folder.getChildFile("Sin bateria.wav").existsAsFile();
      }
      ScopedLock guard(lock);
      if (ok)
        stemsFolder = folder;
      msg = ok       ? "5 pistas listas en Musica"
            : cancel ? "Cancelado"
                     : "Revisa el motor IA y el audio";
      busy = false;
    });
  }

  void reroll() {
    ScopedLock l(lock);
    if (loops.empty() || stars[selected] || busy.exchange(true))
      return;
    auto s = used;
    s.v[6] = (s.v[6] + ++variation) % 1000;
    s.stretch = cfg.stretch;
    s.left = cfg.left;
    s.right = cfg.right;
    for (int k : {3, 4, 5, 7})
      s.v[k] = cfg.v[k];
    cancel = false;
    msg = "Creando alternativa...";
    pool.addJob([this, s, i = selected]() {
      AudioFormatManager fm;
      fm.registerBasicFormats();
      std::unique_ptr<AudioFormatReader> rd(
          fm.createReaderFor(File(s.path).createInputStream()));
      auto next = rd ? render(*rd, s, i) : Ptr{};
      auto note = next ? loopKey(*next) : String();
      ScopedLock guard(lock);
      if (next && !cancel) {
        keys[i] = note;
        loops[i] = next;
        silence();
        if (selected == i)
          cursor = 0;
        msg = "Loop " + String(i + 1) + " actualizado";
      } else
        msg = cancel ? "Cancelado" : "No se pudo leer el audio";
      busy = false;
    });
  }
  File dragCopy(File destination = {}) {
    Ptr sample;
    String label;
    {
      ScopedLock l(lock);
      if (loops.empty())
        return {};
      sample = loops[selected];
      label = "LM_" + String(selected + 1) + "_" + String(used.tempo, 2) +
              "bpm_" + String(used.v[1]) + "bars_" +
              Uuid().toString().substring(0, 8);
    }
    auto dir = File::getSpecialLocation(File::userMusicDirectory)
                   .getChildFile("LOOPS MAKER")
                   .getChildFile("Playlist");
    if (destination != File())
      dir = destination;
    auto file = dir.getChildFile(label + ".wav");
    if (dir.createDirectory().failed() || !writeLoop(file, sample)) {
      ScopedLock l(lock);
      msg = "Error al crear el WAV";
      return {};
    }
    return file;
  }

  std::vector<Ptr> loops;
  String msg = "Carga un audio para empezar";
  int selected = 0;
  bool playing = false;
  double cursor = 0, rate = 44100;
  std::atomic<bool> busy{false}, cancel{false};
  ThreadPool pool{1};
  ~Plugin() override {
    cancel = true;
    pool.removeAllJobs(true, -1);
  }
  void generate(bool scan = false) {
    if (busy.exchange(true))
      return;
    ScopedLock l(lock);
    used = cfg;
    used.tempo = cfg.sync && host.load() > 0 ? host.load() : cfg.v[0];
    silence();
    loops.clear();
    stars.fill(false);
    variation = 0;
    if (scan) {
      duration = 0;
      overview.fill(0);
    }
    playing = false;
    selected = 0;
    cursor = 0;
    cancel = false;
    msg = "Analizando...";
    pool.addJob([this, s = used, scan]() {
      AudioFormatManager fm;
      fm.registerBasicFormats();
      std::unique_ptr<AudioFormatReader> reader(
          fm.createReaderFor(File(s.path).createInputStream()));
      if (!reader) {
        ScopedLock guard(lock);
        msg = "No se pudo leer el audio. Prueba WAV o MP3.";
        busy = false;
        return;
      }
      double tempo = 0;
      String estimate;
      bool need = false;
      {
        ScopedLock guard(lock);
        estimate = info;
        need = scan || duration == 0;
      }
      if (need) {
        estimate = analyse(*reader, tempo, cancel);
        std::array<float, 412> points{};
        Buf chunk(2, 8192);
        int64 total = reader->lengthInSamples;
        for (int64 j = 0; j < total && !cancel; j += 8192) {
          int count = int(jmin<int64>(8192, total - j));
          if (!reader->read(&chunk, 0, count, j, true, true))
            break;
          for (int k = 0; k < count; k += 128) {
            int bin = int((j + k) * 412 / total);
            points[bin] =
                jmax(points[bin], chunk.getMagnitude(k, jmin(128, count - k)));
          }
        }
        ScopedLock guard(lock);
        if (!cancel) {
          duration = total / reader->sampleRate;
          overview = points;
        }
      }
      {
        ScopedLock guard(lock);
        info = estimate;
        if (scan || cancel) {
          msg = cancel ? "Cancelado" : "Listo para generar";
          busy = false;
          return;
        }
      }
      for (int i = 0; i < s.v[2] && !cancel; i++) {
        auto b = render(*reader, s, i);
        auto note = b ? loopKey(*b) : String();
        ScopedLock guard(lock);
        if (!b) {
          msg = "Error de lectura";
          busy = false;
          return;
        }
        keys[i] = note;
        loops.push_back(b);
        msg = "Generados  " + String(i + 1) + " / " + String(s.v[2]);
      }
      ScopedLock guard(lock);
      msg = String((int)loops.size()) + " loops disponibles";
      busy = false;
    });
  }
  void save(File dir, bool all, bool favourites = false) {
    ScopedLock l(lock);
    if (loops.empty() || busy.exchange(true))
      return;
    msg = "Exportando...";
    pool.addJob([this, dir, all, favourites, n = selected, marks = stars]() {
      auto folder = dir.getNonexistentChildFile(
          "Loops Maker " + String(used.tempo, 2) + " BPM", "", true);
      bool ok = folder.createDirectory().wasOk();
      for (int i = 0; i < (int)loops.size() && ok; i++)
        if (favourites ? marks[i] : (all || i == n))
          ok = writeLoop(
              folder.getChildFile(
                  "LoopsMaker_" + String(i + 1).paddedLeft('0', 2) + "_" +
                  String(used.tempo, 2) + "bpm_" + String(used.v[1]) + "bars_" +
                  keys[i].replaceCharacter(32, 45).replace("?", "NA") + ".wav"),
              loops[i]);
      ScopedLock guard(lock);
      msg = ok ? "Guardado en " + folder.getFileName() : "Error de escritura";
      busy = false;
    });
  }
  void prepareToPlay(double sr, int) override { rate = sr; }
  void releaseResources() override {}
  void processBlock(Buf &b, MidiBuffer &midi) override {
    if (JucePlugin_IsSynth)
      b.clear();
    if (auto *ph = getPlayHead())
      if (auto pos = ph->getPosition())
        if (auto bpm = pos->getBpm())
          if (*bpm >= 30 && *bpm <= 400)
            host.store(*bpm);
    CriticalSection::ScopedTryLockType l(lock);
    if (!l.isLocked() || loops.empty())
      return;
    auto &a = *loops[selected];
    int n = a.getNumSamples();
    auto it = midi.begin();
    for (int j = 0; j < b.getNumSamples(); ++j) {
      while (it != midi.end() && (*it).samplePosition <= j) {
        auto ev = *it;
        if (ev.numBytes == 3) {
          int status = ev.data[0] & 240;
          if (status == 144 || status == 128)
            hit(int(ev.data[1]) - 60, status == 144 ? ev.data[2] / 127.f : 0);
          if (status == 176 && (ev.data[1] == 123 || ev.data[1] == 120))
            silence();
        }
        ++it;
      }
      float mix[2]{};
      bool active = false;
      auto accumulate = [&](double pos, float gain) {
        active = true;
        int q = int(pos);
        for (int c = 0; c < 2; c++) {
          auto x = a.getReadPointer(c);
          mix[c] += gain * (x[q] + float(pos - q) * (x[(q + 1) % n] - x[q]));
        }
      };
      if (playing) {
        accumulate(cursor, .75f);
        cursor += 44100. / rate;
        if (cursor >= n)
          cursor -= n;
      }
      for (int k = 0; k < 12; k++) {
        auto &v = voices[k];
        if (v.pos < 0)
          continue;
        int begin = k * n / 12, len = (k + 1) * n / 12 - begin;
        float env = jmin(1.f, float(v.pos / 80), float((len - v.pos) / 180));
        if (v.release)
          env *= v.release / 160.f;
        accumulate(begin + v.pos, env * v.gain * .76f);
        v.pos += 44100. / rate;
        if (v.pos >= len || (v.release > 0 && --v.release == 0))
          v.pos = -1;
      }
      if (active)
        for (int c = 0; c < b.getNumChannels(); c++)
          b.setSample(c, j, jlimit(-1.f, 1.f, mix[c % 2]));
    }
  }
  const String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return JucePlugin_IsSynth; }
  bool producesMidi() const override { return false; }
  double getTailLengthSeconds() const override { return 0; }
  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const String getProgramName(int) override { return {}; }
  void changeProgramName(int, const String &) override {}
  bool hasEditor() const override { return true; }
  AudioProcessorEditor *createEditor() override;
  void getStateInformation(MemoryBlock &b) override {
    ScopedLock l(lock);
    MemoryOutputStream o(b, false);
    o.writeString(cfg.path);
    o.writeBool(cfg.sync);
    for (auto v : cfg.v)
      o.writeInt(v);
    o.writeDouble(cfg.left);
    o.writeDouble(cfg.right);
    o.writeInt(cfg.stretch);
    if (JucePlugin_IsSynth && !loops.empty()) {
      auto &a = *loops[selected];
      int samples = a.getNumSamples();
      o.writeInt(samples);
      o.writeDouble(used.tempo);
      o.writeInt(used.v[1]);
      o.writeString(keys[selected]);
      for (int c = 0; c < 2; c++)
        o.write(a.getReadPointer(c), size_t(samples) * 4);
    }
  }
  void setStateInformation(const void *data, int n) override {
    ScopedLock l(lock);
    MemoryInputStream in(data, n, false);
    cfg.path = in.readString();
    cfg.sync = in.readBool();
    int lo[] = {40, 1, 1, -12, 0, 0, 0, 1},
        hi[] = {240, 8, 32, 12, 100, 100, 999, 4};
    for (int i = 0; i < 8; i++)
      cfg.v[i] = jlimit(lo[i], hi[i], in.readInt());
    cfg.left = 0;
    cfg.right = 1;
    if (in.getNumBytesRemaining() >= 16) {
      auto x = in.readDouble(), y = in.readDouble();
      if (x >= 0 && y <= 1 && y - x >= .001) {
        cfg.left = x;
        cfg.right = y;
      }
    }
    if (in.getNumBytesRemaining() >= 4)
      cfg.stretch = jlimit(50, 200, in.readInt());
    if (JucePlugin_IsSynth && in.getNumBytesRemaining() > 16) {
      int samples = in.readInt();
      double tempo = in.readDouble();
      int bars = in.readInt();
      String key = in.readString();
      if (samples > 100 && samples <= 2822400 &&
          in.getNumBytesRemaining() >= 8LL * samples && tempo >= 30 &&
          tempo <= 400 && bars >= 1 && bars <= 8) {
        auto dataBuf = std::make_shared<Buf>(2, samples);
        for (int c = 0; c < 2; c++)
          in.read(dataBuf->getWritePointer(c), samples * 4);
        loops = {dataBuf};
        keys[0] = key;
        selected = 0;
        silence();
        cursor = 0;
        playing = false;
        used = cfg;
        used.tempo = tempo;
        used.v[1] = bars;
        used.v[2] = 1;
        msg = "Instrumento restaurado";
      }
    }
  }
};
struct Skin : LookAndFeel_V4 {
  Colour hot{0xffff974f}, ink{0xff141619}, paper{0xfff4f4f1}, mint{0xff82dfc4};
  Font face(float z, bool bold = false) {
    return Font(FontOptions("Segoe UI", z, bold ? Font::bold : Font::plain));
  }
  void drawButtonBackground(Graphics &g, Button &b, const Colour &c, bool over,
                            bool down) override {
    g.setColour((down   ? c.darker(.15f)
                 : over ? c.brighter(.11f)
                        : c)
                    .withMultipliedAlpha(b.isEnabled() ? 1.f : .46f));
    g.fillRoundedRectangle(b.getLocalBounds().toFloat(), 7);
  }
  Font getTextButtonFont(TextButton &, int) override { return face(15, true); }
  void drawLinearSlider(Graphics &g, int x, int y, int w, int h, float pos,
                        float, float, Slider::SliderStyle, Slider &s) override {
    float mid = y + h * .5f;
    auto col = s.findColour(Slider::trackColourId)
                   .withMultipliedAlpha(s.isEnabled() ? 1.f : .28f);
    g.setColour(Colour(0xff42464d));
    g.fillRoundedRectangle(float(x), mid - 2, float(w), 4, 2);
    g.setColour(col);
    g.fillRoundedRectangle(float(x), mid - 2, jmax(0.f, pos - x), 4, 2);
    g.fillEllipse(pos - 6, mid - 6, 12, 12);
  }
};
class Panel : public AudioProcessorEditor,
              public FileDragAndDropTarget,
              private Timer {
  Plugin &p;
  bool studio = false;
  TextButton view{"Estudio"}, separateBtn{"Separar con IA"},
      openStems{"Carpeta"}, storeBtn{"Guardar"}, useBtn{"Usar pista"};
  ComboBox stems, userList;
  TextEditor presetName;
  Slider timeScale;
  int mouseKey = -1;
  File testLibrary;
  File library() {
    if (testLibrary != File())
      return testLibrary;
    return File::getSpecialLocation(File::userApplicationDataDirectory)
        .getChildFile("papielguapo/LOOPS MAKER/Presets");
  }
  Array<File> files;
  void listPresets() {
    files = library().findChildFiles(File::findFiles, false, "*.xml");
    userList.clear(dontSendNotification);
    for (int i = 0; i < files.size(); i++)
      userList.addItem(files[i].getFileNameWithoutExtension(), i + 1);
  }
  void writePreset(String name) {
    ScopedLock l(p.lock);
    name = File::createLegalFileName(name.trim()).substring(0, 54);
    if (name.isEmpty()) {
      p.msg = "Escribe un nombre";
      return;
    }
    XmlElement xml("LOOPSPRESET");
    for (int i = 0; i < 8; i++)
      xml.setAttribute("v" + String(i), p.cfg.v[i]);
    xml.setAttribute("stretch", p.cfg.stretch);
    xml.setAttribute("sync", p.cfg.sync);
    auto folder = library();
    if (folder.createDirectory().failed() ||
        !xml.writeTo(folder.getNonexistentChildFile(name, ".xml", true))) {
      p.msg = "No se pudo guardar";
      return;
    }
    listPresets();
    p.msg = "Preset guardado";
  }
  void recall(int index) {
    if (index < 0 || index >= files.size())
      return;
    auto xml = XmlDocument::parse(files[index]);
    if (!xml || !xml->hasTagName("LOOPSPRESET"))
      return;
    for (int i = 0; i < 8; i++)
      knobs[i].setValue(xml->getIntAttribute("v" + String(i)),
                        sendNotificationSync);
    sync.setToggleState(xml->getBoolAttribute("sync"), sendNotificationSync);
    timeScale.setValue(xml->getIntAttribute("stretch", 100),
                       sendNotificationSync);
    presets.setSelectedId(0, dontSendNotification);
  }
  void changeView() {
    studio = !studio;
    view.setButtonText(studio ? "Ajustes" : "Estudio");
    for (auto &k : knobs)
      k.setVisible(!studio);
    for (Component *c : std::array<Component *, 8>{
             &timeScale, &presetName, &storeBtn, &userList, &separateBtn,
             &openStems, &stems, &useBtn})
      c->setVisible(studio);
    repaint();
  }
  int piano(int x, int y) {
    if (!studio || x < 44 || x >= 464 || y < 478 || y >= 616)
      return -1;
    if (y < 560)
      for (int i : {1, 2, 4, 5, 6})
        if (std::abs(x - 44 - 60 * i) < 18)
          return i * 2 - (i > 3 ? 2 : 1);
    int k = (x - 44) / 60;
    return k * 2 - (k > 2 ? 1 : 0);
  }

  Skin skin;
  ComboBox presets;
  TooltipWindow tips{this, 450};
  Image logo =
      ImageCache::getFromMemory(BinaryData::logo_png, BinaryData::logo_pngSize);
  std::weak_ptr<Buf> cached;
  float peaks[412]{};
  Slider knobs[8];
  TextButton star{"Favorito"}, redo{"Rehacer uno"},
      marked{"Exportar favoritos"}, reset{"Todo"};
  int handle = 0;
  bool dragging = false;
  static String clockText(double sec) {
    return String(int(sec) / 60) + ":" +
           String(int(sec) % 60).paddedLeft('0', 2) + "." +
           String(int(sec * 10) % 10);
  }

  TextButton buttons[9];
  ToggleButton sync{"BPM del proyecto"};
  std::unique_ptr<FileChooser> chooser;
  StringArray labels{"BPM manual",
                     "Compases",
                     "Loops",
                     "Semitonos",
                     String::fromUTF8("Reducir batería"),
                     "Reversa",
                     String::fromUTF8("Variación"),
                     String::fromUTF8("Cortes / compás")};
  Colour mint{0xff99f5c2}, bg{0xff11141b};
  void load(File f) {
    if (p.busy)
      return;
    {
      ScopedLock l(p.lock);
      p.cfg.path = f.getFullPathName();
      p.info.clear();
      p.cfg.left = 0;
      p.cfg.right = 1;
    }
    p.generate(true);
  }
  void browse(int mode) {
    chooser = std::make_unique<FileChooser>(
        mode ? "Exportar a carpeta" : "Abrir audio",
        File::getSpecialLocation(File::userDesktopDirectory),
        mode ? "" : "*.wav;*.mp3;*.mpeg;*.flac;*.aif;*.aiff;*.ogg");
    chooser->launchAsync(FileBrowserComponent::openMode |
                             (mode ? FileBrowserComponent::canSelectDirectories
                                   : FileBrowserComponent::canSelectFiles),
                         [this, mode](const FileChooser &fc) {
                           auto f = fc.getResult();
                           if (f == File())
                             return;
                           if (mode)
                             p.save(f, mode == 2, mode == 3);
                           else
                             load(f);
                         });
  }
  void action(int i) {
    if (i == 0) {
      browse(0);
      return;
    }
    if (i == 1) {
      if (p.cfg.sync && p.host.load() == 0) {
        ScopedLock l(p.lock);
        p.msg = "Pulsa Play en FL o usa BPM manual";
        return;
      }
      p.generate();
      return;
    }
    if (i == 6) {
      p.cancel = true;
      return;
    }
    if (i == 7 || i == 8) {
      browse(i - 6);
      return;
    }
    ScopedLock l(p.lock);
    int n = (int)p.loops.size();
    if (!n)
      return;
    if (i == 2 || i == 4)
      p.selected = (p.selected + n + (i == 2 ? -1 : 1)) % n;
    if (i == 3) {
      p.playing = !p.playing;
      return;
    }
    if (i == 5) {
      p.silence();
      p.playing = false;
    }

    p.cursor = 0;
  }
  void timerCallback() override {
    ScopedLock l(p.lock);
    for (int i = 0; i < 9; i++)
      buttons[i].setEnabled(
          i == 6 ? p.busy.load()
                 : (i < 2 ? !p.busy && !(i == 1 && p.cfg.path.isEmpty())
                          : !p.loops.empty() && (i < 7 || !p.busy)));
    buttons[3].setButtonText(p.playing ? "Pausa" : "Escuchar");
    buttons[6].setVisible(p.busy && p.msg != "Exportando...");
    knobs[0].setEnabled(!sync.getToggleState());
    bool ready = !p.loops.empty() && !p.busy;
    int count = (int)std::count(p.stars.begin(), p.stars.end(), true);
    star.setEnabled(ready);
    redo.setEnabled(ready && !p.stars[p.selected]);
    star.setButtonText(p.stars[p.selected] ? String::fromUTF8("★ Favorito")
                                           : String::fromUTF8("☆ Favorito"));
    star.setColour(TextButton::textColourOffId,
                   p.stars[p.selected] ? skin.hot : skin.paper);
    marked.setButtonText("Exportar favoritos (" + String(count) + ")");
    marked.setEnabled(ready && count > 0);
    separateBtn.setEnabled(!p.busy && !p.cfg.path.isEmpty());
    useBtn.setEnabled(!p.busy && p.stemsFolder != File());
    openStems.setEnabled(p.stemsFolder != File());
    reset.setEnabled(p.duration > 0 && !p.busy);
    repaint();
  }

public:
  Panel(Plugin &proc) : AudioProcessorEditor(proc), p(proc) {
    setLookAndFeel(&skin);
    setSize(914, 746);
    for (auto *b : {&star, &redo, &marked, &reset}) {
      addAndMakeVisible(b);
      b->setColour(TextButton::buttonColourId, Colour(0xff363a40));
      b->setColour(TextButton::textColourOffId, skin.paper);
    }
    star.setBounds(44, 353, 115, 33);
    redo.setBounds(167, 353, 124, 33);
    marked.setBounds(300, 353, 193, 33);
    reset.setBounds(802, 148, 67, 31);
    reset.onClick = [this] {
      ScopedLock l(p.lock);
      p.cfg.left = 0;
      p.cfg.right = 1;
    };
    star.onClick = [this] {
      ScopedLock l(p.lock);
      if (!p.busy && !p.loops.empty())
        p.stars[p.selected] = !p.stars[p.selected];
    };
    marked.onClick = [this] { browse(3); };
    redo.onClick = [this] { p.reroll(); };
    redo.setTooltip(
        "Sustituye el loop actual. Conserva el tempo y los compases del lote.");
    star.setTooltip("Protege este loop de Rehacer uno. Exporta antes de "
                    "generar otro lote.");
    int lo[] = {40, 1, 1, -12, 0, 0, 0, 1},
        hi[] = {240, 8, 32, 12, 100, 100, 999, 4};
    StringArray hints{
        String::fromUTF8(
            "Tempo de salida cuando el enlace al proyecto está apagado."),
        String::fromUTF8("Duración de cada WAV en compases de 4/4."),
        "Cantidad de variaciones que quieres generar.",
        "Sube o baja el tono por remuestreo. 0 conserva el tono original.",
        String::fromUTF8(
            "Atenúa golpes y graves. Al 0 % se conserva la batería original."),
        "Probabilidad de invertir cada corte.",
        String::fromUTF8(
            "Cambia los fragmentos elegidos sin tocar los demás ajustes."),
        String::fromUTF8("Número de fragmentos por compás. Más cortes crean "
                         "más movimiento.")};
    for (int i = 0; i < 8; i++) {
      auto &k = knobs[i];
      addAndMakeVisible(k);
      k.setRange(lo[i], hi[i], 1);
      k.setValue(p.cfg.v[i], dontSendNotification);
      k.setName(labels[i]);
      k.setTooltip(hints[i]);
      k.setDoubleClickReturnValue(true, Settings{}.v[i]);
      k.setSliderStyle(Slider::LinearHorizontal);
      k.setTextBoxStyle(Slider::TextBoxRight, false, 57, 27);
      k.setColour(Slider::trackColourId, i < 4 ? skin.hot : skin.mint);
      k.setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack);
      k.setColour(Slider::textBoxBackgroundColourId, Colour(0xff15171b));
      if (i == 4 || i == 5)
        k.setTextValueSuffix(" %");
      k.setBounds(188 + 442 * (i / 4), 470 + 40 * (i % 4), 239, 30);
      k.onValueChange = [this, i] {
        ScopedLock l(p.lock);
        p.cfg.v[i] = (int)knobs[i].getValue();
      };
    }
    addAndMakeVisible(sync);
    sync.setToggleState(p.cfg.sync, dontSendNotification);
    sync.setBounds(492, 24, 183, 32);
    sync.setColour(ToggleButton::tickColourId, skin.hot);
    sync.onClick = [this] {
      ScopedLock l(p.lock);
      p.cfg.sync = sync.getToggleState();
    };
    StringArray names{"Abrir audio",
                      "Generar loops",
                      "<",
                      "Escuchar",
                      ">",
                      "Stop",
                      "Cancelar",
                      "Exportar uno",
                      "Exportar todos"};
    int xy[][3] = {{757, 96, 112},  {656, 538, 233}, {44, 233, 38},
                   {88, 233, 110},  {204, 233, 38},  {248, 233, 65},
                   {547, 538, 100}, {565, 233, 136}, {711, 233, 158}};
    for (int i = 0; i < 9; i++) {
      auto &b = buttons[i];
      addAndMakeVisible(b);
      b.setButtonText(names[i]);
      b.setBounds(xy[i][0],
                  xy[i][1] + (xy[i][1] >= 500 ? 116
                              : i == 0        ? 0
                                              : 72),
                  xy[i][2], i == 1 ? 44 : 34);
      bool hot = i == 1 || i == 3;
      b.setColour(TextButton::buttonColourId,
                  hot ? skin.hot : Colour(0xff383c44));
      b.setColour(TextButton::textColourOffId, hot ? skin.ink : skin.paper);
      b.onClick = [this, i] { action(i); };
    }
    addAndMakeVisible(presets);
    presets.setBounds(44, 658, 210, 35);
    presets.addItemList({"Atlanta oscuro", String::fromUTF8("Melodía limpia"),
                         String::fromUTF8("Cortes rápidos"), "Textura inversa"},
                        1);
    presets.setTextWhenNothingSelected("Elegir un preset");
    presets.setColour(ComboBox::backgroundColourId, Colour(0xff30343b));
    presets.setColour(ComboBox::outlineColourId, Colours::transparentBlack);
    presets.onChange = [this] {
      int recipes[][7] = {{8, 20, -3, 75, 25, 0, 1},
                          {4, 10, 0, 60, 0, 0, 1},
                          {4, 16, -2, 70, 10, 7, 4},
                          {8, 12, -5, 85, 100, 4, 2}};
      int n = presets.getSelectedId() - 1;
      if (n < 0)
        return;
      for (int i = 1; i < 8; i++)
        knobs[i].setValue(recipes[n][i - 1], sendNotificationSync);
    };
    for (auto *b : {&view, &storeBtn, &separateBtn, &openStems, &useBtn}) {
      addAndMakeVisible(b);
      b->setColour(TextButton::buttonColourId, b == &view || b == &separateBtn
                                                   ? skin.mint
                                                   : Colour(0xff3b4149));
      b->setColour(TextButton::textColourOffId,
                   b == &view || b == &separateBtn ? skin.ink : skin.paper);
    }
    view.setBounds(324, 24, 128, 34);
    view.onClick = [this] { changeView(); };
    addAndMakeVisible(timeScale);
    timeScale.setBounds(625, 451, 243, 29);
    timeScale.setRange(50, 200, 1);
    timeScale.setTextBoxStyle(Slider::TextBoxRight, false, 62, 27);
    timeScale.setTextValueSuffix(" %");
    timeScale.setColour(Slider::trackColourId, skin.hot);
    timeScale.setValue(p.cfg.stretch, dontSendNotification);
    timeScale.onValueChange = [this] {
      ScopedLock l(p.lock);
      p.cfg.stretch = int(timeScale.getValue());
    };
    timeScale.setDoubleClickReturnValue(true, 100);
    timeScale.setTooltip("150 % alarga el material de origen sin cambiar su "
                         "tono. El WAV conserva los compases elegidos.");
    separateBtn.setBounds(508, 486, 210, 29);
    openStems.setBounds(727, 486, 141, 29);
    separateBtn.onClick = [this] { p.separate(); };
    openStems.onClick = [this] {
      ScopedLock l(p.lock);
      p.stemsFolder.startAsProcess();
    };
    addAndMakeVisible(stems);
    stems.setBounds(508, 522, 209, 29);
    stems.addItemList({"Sin bateria", "Otros", "Bajo", "Voz", "Bateria"}, 1);
    stems.setSelectedId(1);
    useBtn.setBounds(727, 522, 141, 29);
    useBtn.onClick = [this] {
      File f;
      {
        ScopedLock l(p.lock);
        f = p.stemsFolder.getChildFile(stems.getText() + ".wav");
      }
      if (f.existsAsFile()) {
        knobs[4].setValue(0, sendNotificationSync);
        load(f);
      }
    };
    addAndMakeVisible(presetName);
    presetName.setBounds(508, 562, 209, 29);
    presetName.setTextToShowWhenEmpty("Nombre del preset", Colours::lightgrey);
    storeBtn.setBounds(727, 562, 141, 29);
    storeBtn.onClick = [this] { writePreset(presetName.getText()); };
    addAndMakeVisible(userList);
    userList.setBounds(508, 598, 360, 29);
    userList.setTextWhenNothingSelected("Mis presets");
    listPresets();
    userList.onChange = [this] { recall(userList.getSelectedItemIndex()); };
    studio = true;
    changeView();
    timerCallback();
    startTimerHz(15);
  }
  ~Panel() override {
    stopTimer();
    setLookAndFeel(nullptr);
    ScopedLock l(p.lock);
    p.hit(mouseKey, 0);
    p.playing = false;
  }
  bool isInterestedInFileDrag(const StringArray &f) override {
    return !p.busy && f.size() == 1;
  }
  void filesDropped(const StringArray &f, int, int) override {
    if (f.size())
      load(File(f[0]));
  }
  void mouseDown(const MouseEvent &e) override {
    ScopedLock l(p.lock);
    handle = 0;
    mouseKey = piano(e.x, e.y);
    if (mouseKey >= 0) {
      p.hit(mouseKey, .94f);
      return;
    }
    dragging = false;
    if (e.y >= 140 && e.y < 187 && e.x >= 44 && e.x <= 620 && p.duration > 0 &&
        !p.busy) {
      double q = (e.x - 45) / 574.;
      handle = q < (p.cfg.left + p.cfg.right) * .5 ? 1 : 2;
    } else if (e.y >= 354 && e.y <= 386 && e.x >= 645 && !p.loops.empty())
      handle = 3;
    else if (e.y >= 216 && e.y <= 292)
      handle = 4;
    mouseDrag(e);
  }
  void mouseUp(const MouseEvent &) override {
    ScopedLock l(p.lock);
    p.hit(mouseKey, 0);
    mouseKey = -1;
    handle = 0;
  }
  void mouseDrag(const MouseEvent &e) override {
    if (mouseKey >= 0) {
      ScopedLock l(p.lock);
      int k = piano(e.x, e.y);
      if (k >= 0 && k != mouseKey) {
        p.hit(mouseKey, 0);
        mouseKey = k;
        p.hit(k, .94f);
      }
      return;
    }
    if (handle == 3 && !dragging && e.getDistanceFromDragStart() > 4) {
      dragging = true;
      auto file = p.dragCopy();
      if (file.existsAsFile())
        DragAndDropContainer::performExternalDragDropOfFiles(
            {file.getFullPathName()}, false, this);
      return;
    }
    ScopedLock l(p.lock);
    if (handle == 4 && !p.loops.empty())
      p.cursor = jlimit(0., .999999, (e.x - 45) / 824.) *
                 p.loops[p.selected]->getNumSamples();
    if (p.busy || p.duration <= 0)
      return;
    double q = (e.x - 45) / 574., gap = jmin(1., jmax(.001, 1. / p.duration));
    if (handle == 1)
      p.cfg.left = jlimit(0., jmax(0., p.cfg.right - gap), q);
    if (handle == 2)
      p.cfg.right = jlimit(jmin(1., p.cfg.left + gap), 1., q);
  }
  bool checkPreset(File dir) {
    testLibrary = dir;
    timeScale.setValue(125, sendNotificationSync);
    writePreset("Test");
    timeScale.setValue(75, sendNotificationSync);
    recall(0);
    return p.cfg.stretch == 125;
  }
  void showStudio() {
    if (!studio)
      changeView();
  }
  void refresh() { timerCallback(); }
  void paint(Graphics &g) override {
    ScopedLock l(p.lock);
    auto muted = Colour(0xffb0b6c1), paper = skin.paper, orange = skin.hot,
         mint = skin.mint;
    g.fillAll(Colour(0xff121417));
    auto txt = [&](String text, int x, int y, int width, float size,
                   Colour colour, bool bold = false) {
      g.setColour(colour);
      g.setFont(skin.face(size, bold));
      g.drawText(text, x, y, width, 30, Justification::centredLeft, true);
    };
    auto card = [&](float x, float y, float w, float h) {
      g.setColour(Colour(0xff202328));
      g.fillRoundedRectangle(x, y, w, h, 13);
    };
    g.drawImageWithin(logo, 25, 7, 54, 62, RectanglePlacement::centred);
    txt("LOOPS MAKER", 89, 14, 223, 29, paper, true);
    txt(JucePlugin_IsSynth ? "papielguapo    /    INSTRUMENT"
                           : "papielguapo    /    FX",
        91, 39, 200, 15, orange, true);
    double host = p.host.load();
    double out = p.cfg.sync ? host : p.cfg.v[0];
    txt(out > 0 ? String(out, 2) + " BPM" : "Pulsa Play", 689, 25, 197, 24,
        orange, true);
    card(25, 79, 864, 326);
    txt(p.cfg.path.isEmpty() ? String::fromUTF8("Arrastra una canción aquí")
                             : File(p.cfg.path).getFileName(),
        45, 86, 675, 18, paper, true);
    txt(p.info.isEmpty()
            ? String::fromUTF8("WAV   •   MP3   •   FLAC   •   AIFF   •   OGG")
            : p.info,
        45, 109, 669, 15, mint);
    g.setColour(Colour(0xff14171b));
    g.fillRoundedRectangle(44, 143, 578, 42, 5);
    if (p.duration > 0) {
      float l = 45 + 574 * p.cfg.left, r = 45 + 574 * p.cfg.right;
      g.setColour(orange.withAlpha(.12f));
      g.fillRect(l, 144.f, r - l, 40.f);
      for (int i = 0; i < 412; i++) {
        float x = 45 + 574 * i / 412.f, h = 18 * sqrtf(p.overview[i]);
        g.setColour(x >= l && x <= r ? orange : muted.withAlpha(.4f));
        g.drawVerticalLine(int(x), 164 - h, 165 + h);
      }
      g.setColour(orange);
      for (float x : {l, r})
        g.fillRoundedRectangle(x - 2, 143.f, 4, 42, 2);
      txt(clockText(p.cfg.left * p.duration) + "  -  " +
              clockText(p.cfg.right * p.duration),
          636, 148, 166, 16, paper, true);
    } else
      txt("Selecciona el tramo de origen con los dos extremos", 60, 149, 535,
          14, muted);
    g.setColour(muted);
    txt("LOOP", 45, 186, 100, 13, mint, true);
    txt("Pulsa sobre la onda para escuchar desde ese punto", 120, 186, 604, 14,
        muted);
    {
      Graphics::ScopedSaveState saveState(g);
      g.setOrigin(0, 72);
      g.setColour(Colour(0xff14171b));
      g.fillRoundedRectangle(44, 144, 825, 76, 6);
      for (int i = 1; i < 16; i++) {
        g.setColour(Colour(i % 4 ? 0xff21262b : 0xff34383e));
        g.drawVerticalLine(44 + i * 825 / 16, 145, 219);
      }
      if (!p.loops.empty()) {
        auto &a = *p.loops[p.selected];
        int n = a.getNumSamples();
        if (cached.lock() != p.loops[p.selected]) {
          for (int i = 0; i < 412; i++)
            peaks[i] = a.getMagnitude(i * n / 412, n / 412);
          cached = p.loops[p.selected];
        }
        for (int i = 0; i < 412; i++) {
          float h = 38 * peaks[i];
          g.setColour(i * n / 412 < p.cursor ? orange : mint);
          g.drawVerticalLine(45 + 2 * i, 182 - h, 183 + h);
        }
        g.setColour(paper);
        g.drawVerticalLine(45 + int(823 * p.cursor / n), 146, 218);
        txt("Loop  " + String(p.selected + 1) + " / " +
                String((int)p.loops.size()) + String::fromUTF8("     •     ") +
                String(p.used.tempo, 2) + " BPM",
            328, 234, 232, 15, paper, true);
      } else
        txt(p.busy ? String::fromUTF8("Procesando audio…")
                   : String::fromUTF8("Aquí verás la onda del loop"),
            348, 166, 320, 16, muted);
    }
    g.setColour(p.loops.empty() ? Colour(0xff31343b) : mint);
    g.fillRoundedRectangle(644, 353, 225, 33, 7);
    txt("Arrastrar WAV al Playlist", 673, 354, 192, 15,
        p.loops.empty() ? muted : skin.ink, true);
    if (!p.loops.empty())
      txt(p.keys[p.selected], 515, 354, 125, 17, mint, true);
    if (studio) {
      card(25, 416, 457, 222);
      card(490, 416, 399, 222);
      txt("Piano  /  12 chops", 44, 427, 214, 19, mint, true);
      txt(JucePlugin_IsSynth ? "MIDI  60 - 71"
                             : String::fromUTF8("Toca con el ratón"),
          290, 427, 182, 15, muted);
      StringArray names{"C", "D", "E", "F", "G", "A", "B"};
      for (int i = 0; i < 7; i++) {
        int k = 2 * i - (i > 2 ? 1 : 0);
        g.setColour(p.voices[k].pos >= 0 ? orange : paper);
        g.fillRoundedRectangle(float(44 + 60 * i), 478, 58, 138, 5);
        txt(names[i], 68 + 60 * i, 581, 25, 15, skin.ink, true);
      }
      for (int i : {1, 2, 4, 5, 6}) {
        int k = i * 2 - (i > 3 ? 2 : 1);
        g.setColour(p.voices[k].pos >= 0 ? orange : skin.ink);
        g.fillRoundedRectangle(float(26 + 60 * i), 478, 36, 82, 4);
      }
      txt("Tiempo  /  IA local  /  Presets", 508, 420, 360, 18, orange, true);
      txt("Stretch", 508, 451, 103, 16, paper);
    }
    g.setOrigin(0, 116);
    if (!studio) {
      card(25, 300, 422, 222);
      card(467, 300, 422, 222);
      txt("01    Estructura", 45, 312, 300, 19, orange, true);
      txt(String::fromUTF8("02    Transformación"), 487, 312, 324, 19, mint,
          true);
      for (int i = 0; i < 8; i++)
        txt(labels[i], 45 + 442 * (i / 4), 354 + 40 * (i % 4), 145, 16,
            knobs[i].isEnabled() ? paper : muted);
    }
    txt(p.msg, 268, 545, 277, 15, muted);
    g.setColour(Colour(0xff32353a));
    g.drawHorizontalLine(592, 25, 889);
    txt(String::fromUTF8("Pasa el ratón sobre cada ajuste para ver su función. "
                         "   •    Doble clic para restablecer."),
        27, 600, 651, 14, muted);
    txt(String::fromUTF8("WAV   /   24 BIT    •    v2.0"), 714, 600, 181, 14,
        mint, true);
  }
};
AudioProcessorEditor *Plugin::createEditor() { return new Panel(*this); }
AudioProcessor *JUCE_CALLTYPE createPluginFilter() { return new Plugin(); }

int runLoopsTest() {
  ScopedJuceInitialiser_GUI gui;
  Plugin p;
  std::unique_ptr<AudioProcessorEditor> ui(p.createEditor());
  AudioFormatManager fm;
  fm.registerBasicFormats();
  auto snap = [&](String path) {
    static_cast<Panel *>(ui.get())->refresh();
    auto image = ui->createComponentSnapshot(ui->getLocalBounds(), true, 1.5f);
    FileOutputStream stream(
        File::getCurrentWorkingDirectory().getChildFile(path));
    stream.setPosition(0);
    stream.truncate();
    PNGImageFormat().writeImageToStream(image, stream);
  };
  p.host = 137.5;
  snap("inicio.png");
  auto file = File::getCurrentWorkingDirectory().getChildFile("test.mpeg");
  std::unique_ptr<AudioFormatReader> rd(
      fm.createReaderFor(file.createInputStream()));
  if (!rd)
    return 1;
  double bpm = 0;
  auto info = analyse(*rd, bpm, p.cancel);
  std::cout << info.toStdString() << std::endl;
  p.cfg.path = file.getFullPathName();
  p.host = 137.5;
  p.cfg.v[2] = 20;
  if (!static_cast<Panel *>(ui.get())->checkPreset(
          file.getParentDirectory().getChildFile("test-presets")))
    return 15;
  std::cout << "Preset OK" << std::endl;
  if (SystemStats::getEnvironmentVariable("LOOPS_CHECK_AI", "") == "1") {
    p.cfg.left = .21;
    p.cfg.right = .234;
    p.separate(file.getParentDirectory().getChildFile("integration-stems"));
    while (p.busy)
      Thread::sleep(80);
    std::cout << p.msg.toStdString() << std::endl;
    if (!p.stemsFolder.getChildFile("Sin bateria.wav").existsAsFile())
      return 16;
  }
  auto sine = std::make_shared<Buf>(2, 44100 * 6);
  for (int j = 0; j < sine->getNumSamples(); j++)
    for (int c = 0; c < 2; c++)
      sine->setSample(c, j, .4f * sinf(6.283185307f * j * 440.f / 44100.f));
  auto ref = file.getParentDirectory().getNonexistentChildFile(
      "pitch-reference", ".wav");
  if (!writeLoop(ref, sine))
    return 17;
  std::unique_ptr<AudioFormatReader> testReader(
      fm.createReaderFor(ref.createInputStream()));
  if (!testReader)
    return 18;
  for (int amount : {75, 150}) {
    Settings st;
    st.v[1] = 1;
    st.v[3] = 12;
    st.v[4] = st.v[5] = 0;
    st.tempo = 120;
    st.stretch = amount;
    auto out = render(*testReader, st, 0);
    if (!out || out->getNumSamples() != 88200)
      return 19;
    auto channel = out->getReadPointer(0);
    int cycles = 0;
    for (int j = 22051; j <= 66150; j++)
      if (channel[j - 1] <= 0 && channel[j] > 0)
        cycles++;
    std::cout << "Stretch " << amount << " pitch " << cycles << std::endl;
    if (abs(cycles - 880) > 4)
      return 20;
  }

  p.cfg.left = .08;
  p.cfg.right = .64;
  p.generate();
  while (p.busy)
    Thread::sleep(20);
  if (p.loops.size() != 20)
    return 2;
  p.stars[0] = true;
  p.stars[4] = true;
  auto original = p.loops[0];
  auto other = p.loops[1];
  p.reroll();
  if (p.busy)
    return 5;
  p.selected = 1;
  p.reroll();
  while (p.busy)
    Thread::sleep(20);
  if (other == p.loops[1] || original != p.loops[0])
    return 6;
  p.selected = 0;
  p.prepareToPlay(48000, 512);
  p.playing = true;
  Buf buffer(2, 512);
  MidiBuffer midi;
  p.processBlock(buffer, midi);
  if (buffer.getMagnitude(0, 512) <= 0)
    return 3;
  p.cursor = p.loops[0]->getNumSamples() * .32;
  snap("loops.png");
  static_cast<Panel *>(ui.get())->showStudio();
  p.hit(3, 1);
  snap(JucePlugin_IsSynth ? "instrument.png" : "estudio.png");
  p.silence();
  if (JucePlugin_IsSynth) {
    MemoryBlock block;
    p.getStateInformation(block);
    Plugin otherPlugin;
    otherPlugin.setStateInformation(block.getData(), int(block.getSize()));
    otherPlugin.prepareToPlay(48000, 512);
    if (otherPlugin.loops.size() != 1)
      return 11;
    for (int k = 0; k < 12; k++) {
      otherPlugin.silence();
      buffer.clear();
      midi.clear();
      midi.addEvent(MidiMessage::noteOn(1, 60 + k, 0.8f), 50);
      otherPlugin.processBlock(buffer, midi);
      if (buffer.getMagnitude(0, 50) > 0 || buffer.getMagnitude(50, 462) <= 0)
        return 12;
    }
    std::cout << "MIDI + state OK" << std::endl;
  }
  std::cout << "Key " << p.keys[0] << std::endl;
  if (!p.dragCopy(file.getParentDirectory().getChildFile("drag-test"))
           .existsAsFile())
    return 7;
  p.save(file.getParentDirectory(), false, true);
  while (p.busy)
    Thread::sleep(20);
  p.save(file.getParentDirectory(), true);
  while (p.busy)
    Thread::sleep(20);
  std::cout << p.msg.toStdString() << std::endl;
  return p.msg.startsWith("Guardado") ? 0 : 4;
}
