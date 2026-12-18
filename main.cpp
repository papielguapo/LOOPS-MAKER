#include "BinaryData.h"
#include "vendor/signalsmith-stretch.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
using namespace juce;
using Buf = AudioBuffer<float>;
using Ptr = std::shared_ptr<Buf>;
struct Settings {
  bool melodic = false;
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
  if (s.melodic && available > size) {
    // Choose an audible phrase within this loop's zone, keeping temporal
    // variety.
    Buf probe(2, 4096);
    float best = -1;
    for (int option = 0; option < 6; option++) {
      int64 candidate =
          first + int64((available - size) *
                        (index + (option + rng.nextDouble()) / 6.) / v[2]);
      float score = 0;
      for (int q = 0; q < 5; q++) {
        int len = jmin(size, 4096);
        if (rd.read(&probe, 0, len, candidate + (size - len) * q / 5, true,
                    true))
          score += std::sqrt(probe.getRMSLevel(0, 0, len) +
                             probe.getRMSLevel(1, 0, len));
      }
      if (score > best) {
        best = score;
        start = candidate;
      }
    }
  }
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
struct Chops {
  int count = 12;
  std::array<int, 13> at{};
  std::array<bool, 12> muted{};
  void grid(int n) {
    count = 12;
    muted.fill(false);
    for (int i = 0; i <= 12; i++)
      at[i] = int(int64(n) * i / 12);
  }
  void detect(const Buf &a) {
    int n = a.getNumSamples();
    grid(n);
    if (n < 12000)
      return;
    for (int k = 1; k < 12; k++) {
      int center = at[k], radius = n / 38;
      float best = 0;
      for (int j = center - radius; j < center + radius; j += 128) {
        float before =
            a.getRMSLevel(0, j - 256, 256) + a.getRMSLevel(1, j - 256, 256);
        float after = a.getRMSLevel(0, j, 256) + a.getRMSLevel(1, j, 256);
        float weight = 1 - .46f * abs(j - center) / radius;
        float score = weight * (after - before);
        if (score > best) {
          best = score;
          at[k] = j;
        }
      }
    }
  }
  int find(int sample) const {
    int k = 0;
    while (k + 1 < count && sample >= at[k + 1])
      ++k;
    return k;
  }
  int gap() const { return jmax(1, at[count] / 48); }
  bool move(int i, int sample) {
    if (i < 1 || i >= count)
      return false;
    at[i] = jlimit(at[i - 1] + gap(), at[i + 1] - gap(), sample);
    return true;
  }
  bool erase(int i) {
    if (i < 1 || i >= count)
      return false;
    for (int j = i; j < count; j++) {
      at[j] = at[j + 1];
      if (j + 1 < count)
        muted[j] = muted[j + 1];
    }
    muted[--count] = false;
    return true;
  }
  bool insert(int sample) {
    if (count >= 12)
      return false;
    int k = find(sample);
    if (sample - at[k] < gap() || at[k + 1] - sample < gap())
      return false;
    for (int j = count; j > k; j--) {
      at[j + 1] = at[j];
      muted[j] = muted[j - 1];
    }
    at[k + 1] = sample;
    muted[k + 1] = false;
    count++;
    return true;
  }
  void write(MemoryOutputStream &o) const {
    o.writeInt(count);
    for (int j = 0; j < count; j++) {
      o.writeInt(at[j]);
      o.writeBool(muted[j]);
    }
  }
  void read(MemoryInputStream &in, int n) {
    grid(n);
    if (in.getNumBytesRemaining() < 4)
      return;
    int m = in.readInt();
    if (m < 1 || m > 12 || in.getNumBytesRemaining() < m * 5)
      return;
    Chops tmp;
    tmp.count = m;
    tmp.at[m] = n;
    for (int j = 0; j < m; j++) {
      int x = in.readInt();
      if (x < 0 || x >= n || (j == 0 ? x != 0 : x - tmp.at[j - 1] < gap()))
        return;
      tmp.at[j] = x;
      tmp.muted[j] = in.readBool();
    }
    if (n - tmp.at[m - 1] >= gap())
      *this = tmp;
  }
};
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
  Chops chops[32], previous[32];
  bool undo[32]{};
  void remember() {
    silence();
    playing = false;
    listening = false;
    previous[selected] = chops[selected];
    undo[selected] = true;
  }
  String keys[32];
  int sources[32]{};
  int projectKey = 0;
  double manualTempo = 140;
  static String nameKey(int id) {
    if (id < 1 || id > 24)
      return "Sin definir";
    static const StringArray names{"C",  "Db", "D",  "Eb", "E",  "F",
                                   "Gb", "G",  "Ab", "A",  "Bb", "B"};
    return names[(id - 1) % 12] + (id > 12 ? " menor" : " mayor");
  }
  static int keyID(String text) {
    auto t = text.trim().toLowerCase().removeCharacters(" ");
    if (t.isEmpty() || t == "-" || t == "sindefinir")
      return 0;
    bool minor = t.endsWith("menor") || t.endsWith("minor") ||
                 t.endsWith("min") || t.endsWith("m");
    for (auto suffix : {"menor", "minor", "major", "mayor", "maj", "min", "m"})
      if (t.endsWith(suffix)) {
        t = t.dropLastCharacters(int(strlen(suffix)));
        break;
      }
    StringArray aliases{"c",  "c#", "d",  "d#", "e",  "f",
                        "f#", "g",  "g#", "a",  "a#", "b"};
    StringArray flats{"do", "db",  "re", "eb", "mi", "fa",
                      "gb", "sol", "ab", "la", "bb", "si"};
    int index = jmax(aliases.indexOf(t), flats.indexOf(t));
    return index < 0 ? -1 : index + 1 + (minor ? 12 : 0);
  }
  int sourceID() const { return ai ? (vocal ? 2 : 1) : 0; }

  File stemsFolder;
  String sourcePath;
  double startAI = 0, endAI = 0, listenPos = 0;
  bool vocal = false, ai = true, listening = false;
  Ptr preview[2];
  bool matches() const {
    return preview[0] && preview[1] && sourcePath == cfg.path &&
           startAI == cfg.left && endAI == cfg.right;
  }
  File melody(int k) const {
    return stemsFolder.getChildFile(k ? "Melodia con voz.wav"
                                      : "Melodia sin voz.wav");
  }
  void choose(bool withVoice) {
    ScopedLock l(lock);
    vocal = withVoice;
    ai = true;
    msg = matches() ? "Lista para generar" : "Pulsa Separar con IA";
  }
  bool applySource(Settings &s) {
    s.path = cfg.path;
    s.left = cfg.left;
    s.right = cfg.right;
    if (!ai)
      return true;
    if (!matches() || !melody(vocal).existsAsFile()) {
      msg = "Separa el tramo elegido con IA";
      busy = false;
      return false;
    }
    s.path = melody(vocal).getFullPathName();
    s.left = 0;
    s.right = 1;
    s.v[4] = 0;
    s.melodic = true;
    return true;
  }
  void audition() {
    ScopedLock l(lock);
    if (!matches())
      return;
    silence();
    playing = false;
    listenPos = 0;
    listening = !listening;
  }
  struct Voice {
    double pos = -1;
    float gain = 0;
    int release = 0;
  };
  Voice voices[12]{};
  bool releasePending = false;
  void silence() {
    for (auto &x : voices)
      x = Voice{};
  }
  void hit(int k, float v) {
    if (k < 0 || k >= 12 || loops.empty())
      return;
    if (v > 0) {
      playing = false;
      listening = false;
      if (k >= chops[selected].count || chops[selected].muted[k])
        return;
      voices[k] = {0, v, 0};
    } else if (voices[k].pos >= 0)
      voices[k].release = 160;
  }
  void separate(File testDir = {}, bool thenGenerate = false) {
    ScopedLock l(lock);
    if (cfg.path.isEmpty() || busy.exchange(true))
      return;
    cancel = false;
    listening = false;
    ai = true;
    if (matches() && melody(0).existsAsFile() && melody(1).existsAsFile()) {
      msg = "Melodias disponibles";
      busy = false;
      return;
    }
    msg = "Iniciando IA local...";
    pool.addJob([this, s = cfg, testDir, thenGenerate] {
      auto home = File(SystemStats::getEnvironmentVariable("LOCALAPPDATA", ""))
                      .getChildFile("papielguapo/LoopsMaker");
      auto python = home.getChildFile("venv/Scripts/python.exe");
      auto script = home.getChildFile("melodies.py");
      auto folder =
          File::getSpecialLocation(File::userMusicDirectory)
              .getChildFile("LOOPS MAKER/Melodias")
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
        ok = !cancel && proc.getExitCode() == 0;
      }
      Ptr demo[2];
      if (ok) {
        AudioFormatManager fm;
        fm.registerBasicFormats();
        int64 first = folder.getChildFile("preview.txt")
                          .loadFileAsString()
                          .getLargeIntValue();
        for (int k = 0; k < 2; k++) {
          auto file = folder.getChildFile(k ? "Melodia con voz.wav"
                                            : "Melodia sin voz.wav");
          std::unique_ptr<AudioFormatReader> rd(fm.createReaderFor(file));
          if (!rd || rd->lengthInSamples <= first || first < 0) {
            ok = false;
            break;
          }
          int count = int(jmin<int64>(rd->lengthInSamples - first, 44100 * 15));
          demo[k] = std::make_shared<Buf>(2, count);
          if (!rd->read(demo[k].get(), 0, count, first, true, true)) {
            ok = false;
            break;
          }
          int fade = jmin(count / 2, 1200);
          if (fade > 0) {
            demo[k]->applyGainRamp(0, fade, 0, 1);
            demo[k]->applyGainRamp(count - fade, fade, 1, 0);
          }
        }
      }
      ScopedLock guard(lock);
      if (ok && !cancel) {
        stemsFolder = folder;
        sourcePath = s.path;
        startAI = s.left;
        endAI = s.right;
        preview[0] = demo[0];
        preview[1] = demo[1];
        listenPos = 0;
        msg = "Lista para escuchar o generar";
      } else
        msg = cancel ? "Cancelado" : "Revisa el motor IA y el audio";
      busy = false;
      if (ok && !cancel && thenGenerate)
        generate();
    });
  }

  void reroll() {
    ScopedLock l(lock);
    if (loops.empty() || stars[selected] || busy.exchange(true))
      return;
    auto s = used;
    s.melodic = false;
    s.v[6] = (s.v[6] + ++variation) % 1000;
    s.stretch = cfg.stretch;
    s.left = cfg.left;
    s.right = cfg.right;
    for (int k : {3, 4, 5, 7})
      s.v[k] = cfg.v[k];
    cancel = false;
    if (!applySource(s))
      return;
    listening = false;
    msg = "Creando alternativa...";
    pool.addJob([this, s, i = selected, source = sourceID()]() {
      AudioFormatManager fm;
      fm.registerBasicFormats();
      std::unique_ptr<AudioFormatReader> rd(
          fm.createReaderFor(File(s.path).createInputStream()));
      auto next = rd ? render(*rd, s, i) : Ptr{};
      auto note = next ? loopKey(*next) : String();
      ScopedLock guard(lock);
      if (next && !cancel) {
        sources[i] = source;
        chops[i].grid(next->getNumSamples());
        undo[i] = false;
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
    ScopedLock l(lock);
    if (busy.exchange(true))
      return;
    Settings next = cfg;
    if (!scan && !applySource(next))
      return;
    listening = false;
    if (scan) {
      sourcePath.clear();
      stemsFolder = File();
      preview[0].reset();
      preview[1].reset();
    }
    next.tempo = cfg.sync && host.load() > 0 ? host.load() : manualTempo;
    silence();
    if (scan) {
      loops.clear();
      stars.fill(false);
      variation = 0;
      selected = 0;
      duration = 0;
      overview.fill(0);
    }
    playing = false;
    cursor = 0;
    cancel = false;
    msg = "Analizando...";
    pool.addJob([this, s = next, scan, source = sourceID()]() {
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
      std::vector<Ptr> fresh;
      StringArray newKeys;
      for (int i = 0; i < s.v[2] && !cancel; i++) {
        auto b = render(*reader, s, i);
        auto note = b ? loopKey(*b) : String();
        ScopedLock guard(lock);
        if (!b) {
          msg = "Error de lectura";
          busy = false;
          return;
        }
        newKeys.add(note);
        fresh.push_back(b);
        msg = "Generados  " + String(i + 1) + " / " + String(s.v[2]);
      }
      ScopedLock guard(lock);
      if (cancel) {
        msg = "Cancelado. Lote anterior intacto.";
        busy = false;
        return;
      }
      used = s;
      loops.swap(fresh);
      selected = 0;
      cursor = 0;
      playing = false;
      silence();
      stars.fill(false);
      variation = 0;
      for (int k = 0; k < newKeys.size(); k++) {
        keys[k] = newKeys[k];
        sources[k] = source;
        chops[k].grid(loops[k]->getNumSamples());
        undo[k] = false;
      }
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
    if (!l.isLocked()) {
      if (!midi.isEmpty())
        releasePending = true;
      return;
    }
    if (releasePending) {
      silence();
      releasePending = false;
    }
    if (listening && preview[vocal]) {
      auto &a = *preview[vocal];
      int n = a.getNumSamples();
      b.clear();
      for (int j = 0; j < b.getNumSamples(); j++) {
        int q = int(listenPos);
        for (int c = 0; c < b.getNumChannels(); c++) {
          auto x = a.getReadPointer(c % 2);
          b.setSample(c, j,
                      .8f * (x[q] + float(listenPos - q) *
                                        (x[jmin(q + 1, n - 1)] - x[q])));
        }
        listenPos += 44100. / rate;
        if (listenPos >= n) {
          listening = false;
          listenPos = 0;
          break;
        }
      }
      return;
    }
    if (loops.empty())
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
        auto &m = chops[selected];
        if (k >= m.count || m.muted[k]) {
          v.pos = -1;
          continue;
        }
        int begin = m.at[k], len = m.at[k + 1] - begin;
        if (v.pos >= len) {
          v.pos = -1;
          continue;
        }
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
    o.writeInt(-210);
    o.writeInt(projectKey);
    o.writeDouble(manualTempo);
    o.writeInt(sourceID());
    o.writeInt(sources[selected]);
    if (JucePlugin_IsSynth && !loops.empty()) {
      auto &a = *loops[selected];
      int samples = a.getNumSamples();
      o.writeInt(samples);
      o.writeDouble(used.tempo);
      o.writeInt(used.v[1]);
      o.writeString(keys[selected]);
      for (int c = 0; c < 2; c++)
        o.write(a.getReadPointer(c), size_t(samples) * 4);
      chops[selected].write(o);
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
    manualTempo = cfg.v[0];
    ai = false;
    vocal = false;
    projectKey = 0;
    if (in.getNumBytesRemaining() >= 24) {
      auto pos = in.getPosition();
      if (in.readInt() == -210) {
        projectKey = jlimit(0, 24, in.readInt());
        double bpm = in.readDouble();
        if (bpm >= 40 && bpm <= 240)
          manualTempo = bpm;
        int src = in.readInt();
        ai = src > 0;
        vocal = src == 2;
        sources[0] = jlimit(0, 2, in.readInt());
      } else
        in.setPosition(pos);
    }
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
        chops[0].read(in, samples);
        undo[0] = false;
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
  bool easy = true;
  TextButton basic{String::fromUTF8("Fácil")}, advanced{"Ajustes"}, modes[3];
  int recipe = 0;

  TextButton view{"Estudio"}, separateBtn{"Separar con IA"},
      openStems{"Carpeta"}, storeBtn{"Guardar"}, useBtn{"Usar pista"};
  ComboBox userList;
  TextEditor presetName;
  Slider timeScale;
  int mouseKey = -1, marker = -1;
  TextButton autoBtn{"Auto"}, uniform{"Iguales"}, undoBtn{"Deshacer"};
  StringArray midiLabels{"C5",  "C#5", "D5",  "D#5", "E5",  "F5",
                         "F#5", "G5",  "G#5", "A5",  "A#5", "B5"};
  int waveSample(int x) {
    return jlimit(
        0, p.loops[p.selected]->getNumSamples() - 1,
        int(double(x - 44) * p.loops[p.selected]->getNumSamples() / 825.));
  }
  int nearest(int x) {
    auto &m = p.chops[p.selected];
    for (int i = 1; i < m.count; i++)
      if (std::abs(44 + 825. * m.at[i] / m.at[m.count] - x) < 7)
        return i;
    return -1;
  }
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
    xml.setAttribute("manualTempo", p.manualTempo);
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
    knobs[0].setValue(
        xml->getDoubleAttribute("manualTempo", knobs[0].getValue()),
        sendNotificationSync);
    sync.setToggleState(xml->getBoolAttribute("sync"), sendNotificationSync);
    timeScale.setValue(xml->getIntAttribute("stretch", 100),
                       sendNotificationSync);
    presets.setSelectedId(0, dontSendNotification);
  }
  void page(int tab) {
    easy = tab == 0;
    studio = tab == 2;
    for (auto *b : {&autoBtn, &uniform, &undoBtn})
      b->setVisible(studio);
    int i = 0;
    for (auto *item : {&basic, &advanced, &view}) {
      bool current = i++ == tab;
      item->setColour(TextButton::buttonColourId,
                      current ? skin.mint : Colour(0xff30343b));
      item->setColour(TextButton::textColourOffId,
                      current ? skin.ink : skin.paper);
    }
    for (int j = 0; j < 8; j++) {
      knobs[j].setVisible(!studio && (!easy || j == 1 || j == 2));
      knobs[j].setBounds(easy ? 608 : 188 + 442 * (j / 4),
                         easy ? 510 + j * 39 : 470 + 40 * (j % 4),
                         easy ? 260 : 239, 30);
    }
    for (auto &m : modes)
      m.setVisible(easy);
    for (auto *item : {&separateBtn, &useBtn, &openStems})
      item->setVisible(easy);
    for (Component *c : std::array<Component *, 4>{&timeScale, &presetName,
                                                   &storeBtn, &userList})
      c->setVisible(studio);
    presets.setVisible(!studio);
    presets.setBounds(easy ? 487 : 44, easy ? 462 : 658, easy ? 381 : 210, 35);
    repaint();
  }
  int piano(int x, int y) {
    if (studio && x >= 44 && x < 869 && y >= 216 && y < 292 && !p.loops.empty())
      return p.chops[p.selected].find(waveSample(x));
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
  ToggleButton sync{"Sync"};
  Label bpmField, keyField;
  void refreshFields() {
    auto bpm = p.cfg.sync ? p.host.load() : p.manualTempo;
    if (!bpmField.isBeingEdited())
      bpmField.setText(bpm > 0 ? String(bpm, 2) : "Play", dontSendNotification);
    if (!keyField.isBeingEdited())
      keyField.setText(Plugin::nameKey(p.projectKey), dontSendNotification);
  }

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
      ScopedLock guard(p.lock);
      if (p.cfg.sync && p.host.load() == 0) {
        ScopedLock l(p.lock);
        p.msg = "Pulsa Play en FL o usa BPM manual";
        return;
      }
      if (p.ai && !p.matches())
        p.separate({}, true);
      else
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
    if (i == 2 || i == 4) {
      p.listening = false;
      p.silence();
      p.selected = (p.selected + n + (i == 2 ? -1 : 1)) % n;
    }
    if (i == 3) {
      p.listening = false;
      p.playing = !p.playing;
      return;
    }
    if (i == 5) {
      p.silence();
      p.listening = false;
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
    refreshFields();
    knobs[0].setEnabled(!sync.getToggleState());
    bool ready = !p.loops.empty() && !p.busy;
    int count = (int)std::count(p.stars.begin(), p.stars.end(), true);
    star.setEnabled(ready);
    redo.setEnabled(ready && !p.stars[p.selected]);
    autoBtn.setEnabled(ready);
    uniform.setEnabled(ready);
    undoBtn.setEnabled(ready && p.undo[p.selected]);
    star.setButtonText(p.stars[p.selected] ? String::fromUTF8("★ Favorito")
                                           : String::fromUTF8("☆ Favorito"));
    star.setColour(TextButton::textColourOffId,
                   p.stars[p.selected] ? skin.hot : skin.paper);
    marked.setButtonText("Exportar favoritos (" + String(count) + ")");
    marked.setEnabled(ready && count > 0);
    for (int k = 0; k < 3; k++) {
      bool active = k == (!p.ai ? 2 : p.vocal ? 1 : 0);
      modes[k].setEnabled(!p.busy);
      modes[k].setColour(TextButton::buttonColourId,
                         active ? skin.mint : Colour(0xff373c44));
      modes[k].setColour(TextButton::textColourOffId,
                         active ? skin.ink : skin.paper);
    }
    separateBtn.setEnabled(!p.busy && p.ai && !p.cfg.path.isEmpty() &&
                           !p.matches());
    separateBtn.setButtonText(p.ai && p.matches() ? "IA lista"
                                                  : "Separar con IA");
    useBtn.setEnabled(p.ai && p.matches() && !p.busy);
    useBtn.setButtonText(p.listening ? "Parar prueba" : "Escuchar IA");
    buttons[1].setButtonText(p.busy                 ? "Procesando..."
                             : p.ai && !p.matches() ? "Separar y sacar loops"
                                                    : "Sacar loops");
    knobs[4].setEnabled(!p.ai);
    if (p.listening && !p.matches())
      p.listening = false;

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
        "Sube o baja el tono sin cambiar el tiempo. 0 conserva el tono.",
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
      k.setRange(lo[i], hi[i], i == 0 ? .01 : 1);
      k.setValue(i == 0 ? p.manualTempo : p.cfg.v[i], dontSendNotification);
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
        if (i == 0)
          p.manualTempo = knobs[0].getValue();
        if (i >= 3)
          presets.setSelectedId(0, dontSendNotification);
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
    presets.setTextWhenNothingSelected("Personalizado");
    if (p.cfg.v[3] == -3 && p.cfg.v[7] == 1 && p.cfg.v[5] == 25 &&
        p.cfg.stretch == 100)
      presets.setSelectedId(1, dontSendNotification);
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
      for (int i = 3; i < 8; i++)
        knobs[i].setValue(recipes[n][i - 1], sendNotificationSync);
      timeScale.setValue(100, sendNotificationSync);
      presets.setSelectedId(n + 1, dontSendNotification);
    };
    for (auto *b : {&view, &storeBtn, &separateBtn, &openStems, &useBtn}) {
      addAndMakeVisible(b);
      b->setColour(TextButton::buttonColourId, b == &view || b == &separateBtn
                                                   ? skin.mint
                                                   : Colour(0xff3b4149));
      b->setColour(TextButton::textColourOffId,
                   b == &view || b == &separateBtn ? skin.ink : skin.paper);
    }
    addAndMakeVisible(basic);
    addAndMakeVisible(advanced);
    basic.setBounds(275, 24, 76, 34);
    advanced.setBounds(355, 24, 78, 34);
    view.setBounds(437, 24, 78, 34);
    sync.setBounds(533, 24, 80, 34);
    for (auto *field : {&bpmField, &keyField}) {
      addAndMakeVisible(field);
      field->setEditable(false, true, true);
      field->setColour(Label::backgroundColourId, Colour(0xff24272c));
      field->setColour(Label::textColourId,
                       field == &bpmField ? skin.hot : skin.mint);
      field->setFont(skin.face(17, true));
      field->setJustificationType(Justification::centred);
    }
    bpmField.setBounds(618, 32, 104, 31);
    keyField.setBounds(736, 32, 153, 31);
    bpmField.setTooltip(
        "Doble clic para editar el BPM manual. Desactiva Sync primero.");
    keyField.setTooltip("Doble clic. Ejemplos: Am, F# menor, Db mayor. "
                        "Referencia local, sin transponer.");
    bpmField.onTextChange = [this] {
      ScopedLock l(p.lock);
      auto t = bpmField.getText().trim().replaceCharacter(',', '.');
      double bpm = t.getDoubleValue();
      if (p.cfg.sync)
        p.msg = "Desactiva Sync para editar el BPM";
      else if (bpm >= 40 && bpm <= 240 && t.containsOnly("0123456789.") &&
               t.lastIndexOfChar('.') == t.indexOfChar('.')) {
        knobs[0].setValue(bpm, sendNotificationSync);
        p.msg = "BPM manual para el siguiente lote";
      } else
        p.msg = "Escribe de 40 a 240 BPM";
      refreshFields();
    };
    keyField.onTextChange = [this] {
      ScopedLock l(p.lock);
      int k = Plugin::keyID(keyField.getText());
      if (k >= 0) {
        p.projectKey = k;
        p.msg = "Key de referencia. El audio sigue igual.";
      } else
        p.msg = "Prueba Am, C mayor o F# menor";
      refreshFields();
    };

    basic.onClick = [this] { page(0); };
    advanced.onClick = [this] { page(1); };
    view.onClick = [this] { page(2); };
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
      presets.setSelectedId(0, dontSendNotification);
    };
    timeScale.setDoubleClickReturnValue(true, 100);
    timeScale.setTooltip("150 % alarga el material de origen sin cambiar su "
                         "tono. El WAV conserva los compases elegidos.");
    StringArray modeNames{String::fromUTF8("Melodía sola"),
                          String::fromUTF8("Con voz"), "Sin IA"};
    for (int j = 0; j < 3; j++) {
      auto &m = modes[j];
      addAndMakeVisible(m);
      m.setBounds(44, 462 + j * 38, 140, 31);
      m.setButtonText(modeNames[j]);
      m.onClick = [this, j] {
        ScopedLock l(p.lock);
        if (j == 2) {
          p.ai = false;
          p.listening = false;
          p.msg = "Usando el original";
        } else
          p.choose(j == 1);
      };
    }
    separateBtn.setBounds(44, 587, 142, 33);
    useBtn.setBounds(193, 587, 116, 33);
    openStems.setBounds(316, 587, 111, 33);
    separateBtn.onClick = [this] { p.separate(); };
    openStems.onClick = [this] { p.stemsFolder.startAsProcess(); };
    useBtn.onClick = [this] { p.audition(); };
    separateBtn.setTooltip(
        "Prepara las dos versiones sin cambiar tus loops actuales.");
    useBtn.setTooltip(
        "Compara las dos mezclas durante un fragmento de hasta 15 segundos.");
    openStems.setTooltip("Abre la carpeta con los dos WAV separados.");
    buttons[1].setTooltip(
        "Crea un lote nuevo. Exporta tus favoritos antes de sustituirlo.");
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
    for (auto *b : {&autoBtn, &uniform, &undoBtn}) {
      addAndMakeVisible(b);
      b->setColour(TextButton::buttonColourId,
                   b == &autoBtn ? skin.mint : Colour(0xff363a40));
      b->setColour(TextButton::textColourOffId,
                   b == &autoBtn ? skin.ink : skin.paper);
    }
    autoBtn.setBounds(508, 486, 99, 30);
    uniform.setBounds(616, 486, 105, 30);
    undoBtn.setBounds(729, 486, 139, 30);
    autoBtn.setTooltip(
        "Busca 12 ataques cercanos a las divisiones y reactiva las notas.");
    uniform.setTooltip("Recupera los 12 cortes iguales.");
    autoBtn.onClick = [this] {
      ScopedLock l(p.lock);
      if (p.loops.empty())
        return;
      p.remember();
      p.chops[p.selected].detect(*p.loops[p.selected]);
      p.msg = "12 cortes ajustados a los ataques";
    };
    uniform.onClick = [this] {
      ScopedLock l(p.lock);
      if (p.loops.empty())
        return;
      p.remember();
      p.chops[p.selected].grid(p.loops[p.selected]->getNumSamples());
      p.msg = "12 cortes iguales";
    };
    undoBtn.onClick = [this] {
      ScopedLock l(p.lock);
      if (!p.undo[p.selected])
        return;
      p.silence();
      std::swap(p.chops[p.selected], p.previous[p.selected]);
      p.msg = "Marcas intercambiadas";
    };
    page(0);
    timerCallback();
    startTimerHz(24);
  }
  ~Panel() override {
    stopTimer();
    setLookAndFeel(nullptr);
    ScopedLock l(p.lock);
    p.hit(mouseKey, 0);
    p.listening = false;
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
    mouseKey = -1;
    marker = -1;
    if (studio && !p.loops.empty() && e.x >= 44 && e.x < 869 && e.y >= 216 &&
        e.y < 292) {
      if (p.busy)
        return;
      int id = nearest(e.x);
      auto &m = p.chops[p.selected];
      if (e.getNumberOfClicks() > 1 || e.mods.isRightButtonDown()) {
        p.remember();
        if (id > 0) {
          m.erase(id);
          p.msg = "Cortes unidos";
        } else if (m.insert(waveSample(e.x)))
          p.msg = "Marca nueva";
        else
          p.msg = "Maximo 12. Deja espacio entre marcas";
        return;
      }
      if (id > 0) {
        p.remember();
        marker = id;
        return;
      }
    }
    mouseKey = piano(e.x, e.y);
    if (mouseKey >= 0 && e.mods.isRightButtonDown() && !p.loops.empty() &&
        !p.busy) {
      auto &m = p.chops[p.selected];
      if (mouseKey < m.count) {
        p.remember();
        m.muted[mouseKey] = !m.muted[mouseKey];
        p.msg = midiLabels[mouseKey] +
                (m.muted[mouseKey] ? " silenciada" : " activa");
      }
      mouseKey = -1;
      return;
    }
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
    marker = -1;
    handle = 0;
  }
  void mouseDrag(const MouseEvent &e) override {
    if (marker > 0) {
      ScopedLock l(p.lock);
      if (!p.busy && !p.loops.empty()) {
        p.silence();
        p.chops[p.selected].move(marker, waveSample(e.x));
      }
      return;
    }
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
  void showStudio() { page(2); }
  void showEasy() { page(0); }
  void refresh() { timerCallback(); }
  void paint(Graphics &g) override {
    struct Snapshot {
      Settings cfg, used;
      String info, msg, keys[32];
      double duration, cursor;
      std::array<float, 412> overview;
      std::vector<Ptr> loops;
      bool listening, busy, playing;
      int selected, source, sources[32]{};
      Chops chops[32];
      Plugin::Voice voices[12];
      int sourceID() const { return source; }
    } frame;
    {
      ScopedLock l(p.lock);
      frame.cfg = p.cfg;
      frame.used = p.used;
      frame.info = p.info;
      frame.msg = p.msg;
      frame.duration = p.duration;
      frame.overview = p.overview;
      frame.cursor = p.cursor;
      frame.loops = p.loops;
      frame.listening = p.listening;
      frame.playing = p.playing;
      frame.busy = p.busy.load();
      frame.selected = p.selected;
      frame.source = p.sourceID();
      frame.sources[p.selected] = p.sources[p.selected];
      frame.keys[p.selected] = p.keys[p.selected];
      frame.chops[p.selected] = p.chops[p.selected];
      std::copy_n(p.voices, 12, frame.voices);
    }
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
    txt("BPM", 620, 4, 100, 13, muted, true);
    txt("KEY  /  REFERENCIA", 738, 4, 167, 13, muted, true);
    card(25, 79, 864, 326);
    txt(frame.cfg.path.isEmpty() ? String::fromUTF8("Arrastra una canción aquí")
                                 : File(frame.cfg.path).getFileName(),
        45, 86, 675, 18, paper, true);
    txt(frame.info.isEmpty()
            ? String::fromUTF8("WAV   •   MP3   •   FLAC   •   AIFF   •   OGG")
            : frame.info,
        45, 109, 669, 15, mint);
    g.setColour(Colour(0xff14171b));
    g.fillRoundedRectangle(44, 143, 578, 42, 5);
    if (frame.duration > 0) {
      float l = 45 + 574 * frame.cfg.left, r = 45 + 574 * frame.cfg.right;
      g.setColour(orange.withAlpha(.12f));
      g.fillRect(l, 144.f, r - l, 40.f);
      for (int i = 0; i < 412; i++) {
        float x = 45 + 574 * i / 412.f, h = 18 * sqrtf(frame.overview[i]);
        g.setColour(x >= l && x <= r ? orange : muted.withAlpha(.4f));
        g.drawVerticalLine(int(x), 164 - h, 165 + h);
      }
      g.setColour(orange);
      for (float x : {l, r})
        g.fillRoundedRectangle(x - 2, 143.f, 4, 42, 2);
      txt(clockText(frame.cfg.left * frame.duration) + "  -  " +
              clockText(frame.cfg.right * frame.duration),
          636, 148, 166, 16, paper, true);
    } else
      txt("Selecciona el tramo de origen con los dos extremos", 60, 149, 535,
          14, muted);
    g.setColour(muted);
    txt("LOOP", 45, 186, 100, 13, mint, true);
    txt(frame.listening ? String::fromUTF8("Escuchando la melodía separada")
        : frame.loops.empty() ? "Elige un tramo arriba o usa toda la pista"
        : studio              ? "Toca un corte o arrastra una marca"
                              : "Usa las flechas para comparar los loops",
        110, 186, 455, 14, muted);
    StringArray sourceNames{"Original", String::fromUTF8("Melodía sola"),
                            String::fromUTF8("Con voz")};
    int shown = frame.loops.empty() || frame.listening
                    ? frame.sourceID()
                    : frame.sources[frame.selected];
    txt((frame.listening       ? String("Prueba: ")
         : frame.loops.empty() ? String("Fuente: ")
                               : String("Loop: ")) +
            sourceNames[shown],
        628, 186, 243, 14, mint, true);
    {
      Graphics::ScopedSaveState saveState(g);
      g.setOrigin(0, 72);
      g.setColour(Colour(0xff14171b));
      g.fillRoundedRectangle(44, 144, 825, 76, 6);
      if (!studio)
        for (int i = 1; i < 16; i++) {
          g.setColour(Colour(i % 4 ? 0xff21262b : 0xff34383e));
          g.drawVerticalLine(44 + i * 825 / 16, 145, 219);
        }
      if (!frame.loops.empty()) {
        auto &a = *frame.loops[frame.selected];
        int n = a.getNumSamples();
        if (cached.lock() != frame.loops[frame.selected]) {
          for (int i = 0; i < 412; i++)
            peaks[i] = a.getMagnitude(i * n / 412, n / 412);
          cached = frame.loops[frame.selected];
        }
        auto &m = frame.chops[frame.selected];
        if (studio) {
          for (int k = 0; k < m.count; k++) {
            int x = 44 + int(825. * m.at[k] / n),
                right = 44 + int(825. * m.at[k + 1] / n);
            bool lit = frame.voices[k].pos >= 0;
            g.setColour(lit          ? orange.withAlpha(.25f)
                        : m.muted[k] ? Colour(0xff191a1c)
                                     : Colour(k % 2 ? 0xff263038 : 0xff1a2529));
            g.fillRect(x, 144, right - x, 76);
            g.setColour(lit ? orange : mint);
            if (m.muted[k])
              g.setColour(muted);
            g.setFont(skin.face(13, true));
            g.drawText(midiLabels[k] +
                           (right - x >= 56 ? "  " + String(60 + k) : String()),
                       x + 1, 145, right - x - 2, 18, Justification::centred,
                       false);
          }
        }
        for (int i = 0; i < 412; i++) {
          int k = m.find(i * n / 412);
          float h = (studio ? 27 : 38) * peaks[i], mid = studio ? 191.f : 182.f;
          bool active = frame.voices[k].pos >= 0;
          g.setColour(studio ? (m.muted[k] ? muted.withAlpha(.35f)
                                : active   ? orange
                                           : mint)
                             : (i * n / 412 < frame.cursor ? orange : mint));
          g.drawVerticalLine(45 + 2 * i, mid - h, mid + 1 + h);
        }
        if (studio)
          for (int k = 0; k < m.count; k++) {
            float x = 44 + 825.f * m.at[k] / n;
            if (k > 0) {
              g.setColour(paper.withAlpha(.72f));
              g.drawVerticalLine(int(x), 145, 220);
              g.fillRoundedRectangle(x - 3, 144, 6, 9, 2);
            }
            if (frame.voices[k].pos >= 0) {
              g.setColour(paper);
              g.drawVerticalLine(int(x + 825 * frame.voices[k].pos / n), 163,
                                 219);
            }
          }
        if (!studio || frame.playing) {
          g.setColour(paper);
          g.drawVerticalLine(45 + int(823 * frame.cursor / n), 146, 218);
        }
        txt("Loop  " + String(frame.selected + 1) + " / " +
                String((int)frame.loops.size()) +
                String::fromUTF8("     •     ") + String(frame.used.tempo, 2) +
                " BPM",
            328, 234, 232, 15, paper, true);
      } else
        txt(frame.busy ? String::fromUTF8("Procesando audio…")
                       : String::fromUTF8("Aquí verás la onda del loop"),
            348, 166, 320, 16, muted);
    }
    g.setColour(frame.loops.empty() ? Colour(0xff31343b) : mint);
    g.fillRoundedRectangle(644, 353, 225, 33, 7);
    txt("Arrastrar WAV al Playlist", 673, 354, 192, 15,
        frame.loops.empty() ? muted : skin.ink, true);
    if (!frame.loops.empty())
      txt(frame.keys[frame.selected], 515, 354, 125, 17, mint, true);
    if (studio) {
      card(25, 416, 457, 222);
      card(490, 416, 399, 222);
      auto &cut = frame.chops[frame.selected];
      txt("Piano  /  " + String(cut.count) + " chops", 44, 427, 214, 19, mint,
          true);
      txt(JucePlugin_IsSynth ? "MIDI  60 - " + String(59 + cut.count)
                             : String::fromUTF8("Toca con el ratón"),
          290, 427, 182, 15, muted);
      txt("Clic derecho en una tecla para silenciarla o activarla", 44, 449,
          410, 14, muted);
      for (int i = 0; i < 7; i++) {
        int k = 2 * i - (i > 2 ? 1 : 0);
        g.setColour(k >= cut.count || cut.muted[k] ? Colour(0xff777b83)
                    : frame.voices[k].pos >= 0     ? orange
                                                   : paper);
        g.fillRoundedRectangle(float(44 + 60 * i), 478, 58, 138, 5);
        txt(k >= cut.count ? "-" : midiLabels[k], 63 + 60 * i, 581, 36, 15,
            skin.ink, true);
      }
      for (int i : {1, 2, 4, 5, 6}) {
        int k = i * 2 - (i > 3 ? 2 : 1);
        g.setColour(frame.voices[k].pos >= 0 ? orange : skin.ink);
        g.fillRoundedRectangle(float(26 + 60 * i), 478, 36, 82, 4);
        g.setColour(k >= cut.count || cut.muted[k] ? muted.withAlpha(.5f)
                    : frame.voices[k].pos >= 0     ? skin.ink
                                                   : paper);
        g.setFont(skin.face(13, true));
        g.drawText(k >= cut.count ? "-" : midiLabels[k], 26 + 60 * i, 530, 36,
                   23, Justification::centred, false);
      }
      txt("Cortes, tiempo y presets", 508, 420, 360, 18, orange, true);
      txt("Stretch", 508, 451, 103, 16, paper);
    }
    g.setOrigin(0, 116);
    if (easy) {
      card(25, 300, 422, 222);
      card(467, 300, 422, 222);
      txt(String::fromUTF8("1    ¿Qué quieres extraer?"), 44, 312, 376, 19,
          mint, true);
      txt(String::fromUTF8("Sin voz, bajo ni batería"), 197, 346, 235, 15,
          paper);
      txt(String::fromUTF8("Melodía y voz, sin bajo ni batería"), 197, 384, 242,
          14.5f, paper);
      txt("Usa el audio original", 197, 422, 235, 15, paper);
      txt("2    Elige un estilo", 487, 312, 358, 19, orange, true);
      StringArray hints{
          String::fromUTF8("Tu mezcla de ajustes. Cambia el tono en Ajustes."),
          String::fromUTF8("Más grave, con algunos cortes al revés."),
          String::fromUTF8("Tono original, frases largas y sin reversa."),
          String::fromUTF8("Cuatro cortes por compás para crear movimiento."),
          String::fromUTF8("Sonido grave y todos los cortes al revés.")};
      txt(hints[presets.getSelectedId()], 487, 382, 390, 15, muted);
      txt(String(frame.cfg.v[3]) +
              (abs(frame.cfg.v[3]) == 1 ? " semitono   /   "
                                        : " semitonos   /   ") +
              String(frame.cfg.v[5]) + " % reversa   /   " +
              String(frame.cfg.v[7]) +
              String::fromUTF8(frame.cfg.v[7] == 1 ? " corte por compás"
                                                   : " cortes por compás"),
          487, 404, 383, 14, mint);
      txt("Compases", 487, 433, 120, 16, paper);
      txt("Loops", 487, 472, 120, 16, paper);
    } else if (!studio) {
      card(25, 300, 422, 222);
      card(467, 300, 422, 222);
      txt("01    Estructura", 45, 312, 300, 19, orange, true);
      txt(String::fromUTF8("02    Transformación"), 487, 312, 324, 19, mint,
          true);
      for (int i = 0; i < 8; i++)
        txt(labels[i], 45 + 442 * (i / 4), 354 + 40 * (i % 4), 145, 16,
            knobs[i].isEnabled() ? paper : muted);
    }
    if (studio) {
      txt("Doble clic en la onda para quitar o insertar marcas", 508, 407, 370,
          14, muted);
    }
    txt(frame.msg, easy || studio ? 44 : 268, 545, easy || studio ? 490 : 277,
        16, muted);
    g.setColour(Colour(0xff32353a));
    g.drawHorizontalLine(592, 25, 889);
    txt(String::fromUTF8("Pasa el ratón sobre cada ajuste para ver su función. "
                         "   •    Doble clic para restablecer."),
        27, 600, 651, 14, muted);
    txt(String::fromUTF8("WAV   /   24 BIT    •    v2.1"), 714, 600, 181, 14,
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
  snap(JucePlugin_IsSynth ? "inicio-midi.png" : "inicio.png");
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
  p.projectKey = Plugin::keyID("F#m");
  if (p.projectKey != 19 || Plugin::keyID("Am") != 22 ||
      Plugin::keyID("Gb menor") != 19 || Plugin::keyID("bad") != -1)
    return 23;
  p.cfg.v[2] = 20;
  if (!static_cast<Panel *>(ui.get())->checkPreset(
          file.getParentDirectory().getChildFile("test-presets")))
    return 15;
  std::cout << "Preset OK" << std::endl;
  if (SystemStats::getEnvironmentVariable("LOOPS_CHECK_AI", "") == "1") {
    p.cfg.left = .21;
    p.cfg.right = .234;
    p.generate(true);
    while (p.busy)
      Thread::sleep(20);
    p.cfg.v[2] = 2;
    p.choose(false);
    p.separate(file.getParentDirectory().getChildFile("check-melodies"), true);
    while (p.busy)
      Thread::sleep(80);
    std::cout << p.msg.toStdString() << std::endl;
    if (!p.matches() || !p.melody(1).existsAsFile() || p.loops.size() != 2 ||
        p.used.path != p.melody(0).getFullPathName())
      return 16;
    p.audition();
    p.choose(true);
    if (!p.listening || !p.vocal)
      return 21;
    p.audition();
    p.generate();
    while (p.busy)
      Thread::sleep(20);
    if (p.used.path != p.melody(1).getFullPathName() || p.loops.size() != 2 ||
        p.used.v[4] != 0)
      return 22;
    std::cout << "IA: ambas melodias + preview + generacion OK" << std::endl;
    p.cfg.v[2] = 20;
    p.choose(false);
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

  if (!p.matches()) {
    p.ai = false;
    p.cfg.left = .08;
    p.cfg.right = .64;
  }
  p.generate();
  while (p.busy)
    Thread::sleep(20);
  if (p.loops.size() != 20)
    return 2;
  auto prior = p.loops[0];
  p.generate();
  p.cancel = true;
  while (p.busy)
    Thread::sleep(10);
  if (p.loops.size() != 20 || p.loops[0] != prior)
    return 24;
  std::cout << "Cancel + key OK" << std::endl;
  p.msg = "20 loops disponibles";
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
  p.msg = "20 loops disponibles";
  p.prepareToPlay(48000, 512);
  p.playing = true;
  Buf buffer(2, 512);
  MidiBuffer midi;
  p.processBlock(buffer, midi);
  if (buffer.getMagnitude(0, 512) <= 0)
    return 3;
  p.cursor = p.loops[0]->getNumSamples() * .32;
  snap(JucePlugin_IsSynth ? "instrument-loops.png" : "loops.png");
  static_cast<Panel *>(ui.get())->showStudio();
  auto &slices = p.chops[0];
  int size = p.loops[0]->getNumSamples();
  slices.detect(*p.loops[0]);
  if (slices.at[0] != 0 || slices.at[12] != size)
    return 25;
  for (int k = 0; k < 12; k++)
    if (slices.at[k + 1] <= slices.at[k])
      return 26;
  int old = slices.at[4];
  if (!slices.erase(4) || slices.count != 11 || !slices.insert(old) ||
      slices.count != 12)
    return 27;
  slices.move(4, old + 500);
  if (slices.at[4] != old + 500)
    return 28;
  p.selected = 1;
  if (p.chops[1].at[4] == slices.at[4])
    return 30;
  p.selected = 0;
  if (p.chops[p.selected].at[4] != old + 500)
    return 31;
  slices.muted[3] = true;
  p.silence();
  p.hit(3, 1);
  if (p.voices[3].pos >= 0)
    return 29;
  slices.muted[3] = false;
  std::cout << "Auto + merge + split + drag + mute OK" << std::endl;
  p.hit(3, 1);
  snap(JucePlugin_IsSynth ? "instrument.png" : "estudio.png");
  p.silence();
  if (JucePlugin_IsSynth) {
    MemoryBlock block;
    p.getStateInformation(block);
    Plugin otherPlugin;
    otherPlugin.setStateInformation(block.getData(), int(block.getSize()));
    otherPlugin.prepareToPlay(48000, 512);
    if (otherPlugin.loops.size() != 1 ||
        otherPlugin.chops[0].at != p.chops[0].at ||
        otherPlugin.projectKey != p.projectKey ||
        otherPlugin.manualTempo != p.manualTempo || otherPlugin.ai != p.ai ||
        otherPlugin.vocal != p.vocal)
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
