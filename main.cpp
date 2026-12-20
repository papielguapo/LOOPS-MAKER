#include "BinaryData.h"
#include "vendor/signalsmith-stretch.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <thread>
using namespace juce;
using Buf = AudioBuffer<float>;
using Ptr = std::shared_ptr<Buf>;

String loopKey(const Buf &);
int tuneOffset(String, int);
String shiftedName(String, int);
// Stable IDs in sessions and presets. 1..18 lengthen one bar, 19..54
// place one extra copy. Enumerate the multiset to avoid duplicate choices.
struct FourBars {
  int extra = 0;
  bool repeat = false;
  std::array<int, 4> order{};
  int count() const { return repeat ? 4 : 3; }
  int width(int i) const { return !repeat && order[i] == extra ? 2 : 1; }
  String label() const {
    String t;
    for (int i = 0; i < count(); ++i) {
      if (i)
        t += "  ";
      t += String::charToString(juce_wchar('A' + order[i]));
      if (width(i) == 2)
        t += String::fromUTF8("×2");
    }
    return t;
  }
};
FourBars patternFor(int id) {
  FourBars f;
  id = jlimit(1, 54, id);
  f.repeat = id > 18;
  int pos = id - (f.repeat ? 19 : 1), variants = f.repeat ? 12 : 6;
  f.extra = pos / variants;
  f.order = {0, 1, 2, f.extra};
  auto end = f.order.begin() + f.count();
  std::sort(f.order.begin(), end);
  for (int i = 0; i < pos % variants; ++i)
    std::next_permutation(f.order.begin(), end);
  return f;
}
#include "Producer.h"

struct Settings {
  int producer = 0;
  int pattern = 1;
  int64 layout = 0;
  int locks = 0;
  double sourceTempo = 0;
  int target = 0;
  bool melodic = false, picked = false, alternative = false;
  int stretch = 100;
  double left = 0, right = 1;
  String path;
  double tempo = 140;
  bool sync = true;
  int v[8] = {140, 8, 20, 0, 0, 0, 0, 1};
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
void stretchPhrase(Buf &phrase, int out, int shiftBy, int modeKey = 0) {
  signalsmith::stretch::SignalsmithStretch<float> fx(1234);
  fx.presetDefault(2, 44100);
  if (!modeKey)
    fx.setTransposeSemitones(float(shiftBy));
  else {
    // Interpolate between scale tones to preserve tuning deviations and keep
    // the frequency map monotone.
    fx.configure(2, 11025, 2205);
    fx.setFreqMap([=](float f) {
      if (f <= 0)
        return f;
      float note = 69 + 12 * std::log2(f * 44100.f / 440.f);
      float degree = note - (modeKey - 1) % 12;
      degree -= 12 * std::floor(degree / 12);
      static constexpr int maj[] = {0, 2, 4, 5, 7, 9, 11, 12},
                           minr[] = {0, 2, 3, 5, 7, 8, 10, 12};
      auto *from = modeKey > 12 ? minr : maj, *to = modeKey > 12 ? maj : minr;
      int i = 0;
      while (i < 6 && degree > from[i + 1])
        ++i;
      float u = (degree - from[i]) / (from[i + 1] - from[i]);
      float offset = to[i] + u * (to[i + 1] - to[i]) - degree;
      float weight = jlimit(0.f, 1.f, (6000.f - f * 44100.f) / 3000.f);
      return f * std::exp2((shiftBy + offset * weight) / 12.f);
    });
  }
  int raw = phrase.getNumSamples();
  int pad = fx.inputLatency() + fx.outputLatency() * 2 + 2048;
  int extra = round(double(pad) * out / raw);
  Buf padded(2, raw + 2 * pad), converted(2, out + 2 * extra);
  for (int c = 0; c < 2; c++)
    for (int j = 0; j < padded.getNumSamples(); j++)
      padded.setSample(c, j, phrase.getSample(c, (j + raw - pad % raw) % raw));
  auto src = padded.getArrayOfReadPointers();
  auto dst = converted.getArrayOfWritePointers();
  fx.process(src, padded.getNumSamples(), dst, converted.getNumSamples());
  int shift =
      extra + fx.outputLatency() + round(fx.inputLatency() * double(out) / raw);
  // Repeat additional material at the end if the latency exceeds the first
  // padding.
  if (shift + out > converted.getNumSamples())
    shift = converted.getNumSamples() - out;
  phrase.setSize(2, out);
  for (int c = 0; c < 2; c++)
    phrase.copyFrom(c, 0, converted, c, shift, out);
}
#include "Music.h"

#include "Bars.h"
#include "Production.h"
Ptr arrangeFour(const Buf &source, int id, int length, int pitch) {
  auto plan = patternFor(id);
  if (id < 0) {
    plan.repeat = true;
    plan.order = orderOf(-1 - id);
  }
  auto out = std::make_shared<Buf>(2, length);
  int n = source.getNumSamples(), pos = 0, bar = 0;
  std::array<Ptr, 3> bank{};
  for (int i = 0; i < plan.count(); ++i) {
    int k = plan.order[i], width = plan.width(i);
    int first = int64(n) * k / 3, last = int64(n) * (k + 1) / 3;
    bar += width;
    int stop = int(std::round(double(bar) * length / 4)), num = stop - pos;
    if (!bank[k]) {
      auto a = std::make_shared<Buf>(2, last - first);
      for (int c = 0; c < 2; ++c)
        a->copyFrom(c, 0, source, c, first, last - first);
      if (num != last - first || pitch)
        stretchPhrase(*a, num, pitch);
      bank[k] = a;
    }
    auto &a = *bank[k];
    int available = a.getNumSamples();
    for (int c = 0; c < 2; ++c) {
      out->copyFrom(c, pos, a, c, 0, jmin(num, available));
      if (num > available)
        out->setSample(c, stop - 1, a.getSample(c, available - 1));
    }
    // Preserve a contiguous unprocessed boundary. Fade only real jumps.
    bool joined = i && plan.order[i - 1] + 1 == k && !pitch &&
                  n * 4LL == length * 3LL && width == 1 &&
                  plan.width(i - 1) == 1;
    if (!joined && pos)
      blendCut(*out, pos);
    pos = stop;
  }
  edgeFade(*out, 128);
  return out;
}
Ptr render(AudioFormatReader &rd, Settings s, int index, String *note = nullptr,
           const MusicMap *music = nullptr, Phrasing *plan = nullptr,
           const std::vector<Motif> *previous = nullptr,
           const Motif *reference = nullptr) {
  auto v = s.v;
  bool four = !s.layout && v[1] == 3 && s.pattern > 0;
  double inputTempo = four && s.sourceTempo >= 40 && s.sourceTempo <= 240
                          ? s.sourceTempo
                          : s.tempo;
  int len = round(44100. * 240 * v[1] / inputTempo);
  double step = rd.sampleRate / 44100.;
  int64 first = int64(rd.lengthInSamples * s.left);
  int64 available = int64(rd.lengthInSamples * s.right) - first;
  if (available < 64 || step <= 0 || len < 512)
    return {};
  if (four) {
    // If the user marked three bars by ear the first take honours both ends.
    int marked = int(jmin(2000000., std::round(available / step)));
    if ((s.picked && index == 0 && !s.alternative && marked <= 44100 * 18) ||
        marked < len) {
      if (marked < 44100)
        return {};
      len = marked;
      s.stretch = 100;
    }
  }
  if (music && !four && s.stretch == 100 && !s.picked && s.sourceTempo >= 60 &&
      s.sourceTempo <= 180) {
    // A single stretch preserves the timing within each phrase. Only snap
    // near whole-bar matches, leaving deliberate stretch settings alone.
    double bars = v[1] * s.sourceTempo / s.tempo;
    int whole = jmax(1, int(std::round(bars)));
    double ratio = bars / whole;
    if (ratio >= .88 && ratio <= 1.12)
      s.stretch = int(std::round(100 * ratio));
  }
  // Prefer whole phrases. When the selection is short, repeat on the grid
  // instead of wrapping the source reader at an arbitrary sample.
  int parts = v[1] * v[7], unique = parts;
  const double capacity = (available - 1) / step * s.stretch * .01;
  if (capacity < len - 2) {
    int bars = int((capacity + 2) * v[1] / len);
    if (bars >= 1) {
      int group = 1;
      while (group * 2 <= bars)
        group *= 2;
      unique = group * v[7];
    } else {
      int div = 1;
      while (div < 16 && capacity * div < len / double(v[1]) - 1)
        div *= 2;
      parts = v[1] * div;
      unique = 1;
    }
  }
  const int period = int(std::round(double(len) * unique / parts));
  const int raw =
      jmin(int(std::round(period * 100. / s.stretch)),
           int(jmin(30000000., std::floor((available - 1) / step) + 1)));
  if (raw < 64 || period > raw * 3LL)
    return {};
  const int required = int(std::ceil((raw - 1) * step)) + 1;
  const bool anchored = s.picked && index == 0 && !s.alternative;
  const int64 room = jmax<int64>(0, available - required);
  // Divide the range of legal start positions across the bank. For a hand
  // selection, take 1 always starts at the user's left marker.
  const int64 zone = room / v[2];
  int search =
      anchored ? 0 : int(jmin<int64>(zone / 2, int64(rd.sampleRate * 1.6)));
  int size = int(jmin<int64>(available, required + search));
  Random rng(1731 + index * 7919 + v[6] * 373);
  int64 start = first;
  if (music && plan) {
    plan->motif = music->choose(first, room, required, index, v[2], anchored,
                                v[6], reference, previous);
    start = plan->motif.start;
    search = 0;
    size = int(jmin<int64>(available, required));
  } else if (!anchored && room > 0) {
    Buf probe(2, jlimit(64, 4096, required / 6));
    float best = -1;
    for (int option = 0; option < 6; ++option) {
      double phase = v[6] || s.alternative ? rng.nextDouble() : .5;
      int64 candidate =
          first + int64(zone * index + (zone - search) * (option + phase) / 6.);
      float score = 0, lo = 1, hi = 0;
      for (int q = 0; q < 5; ++q) {
        int n = jmin(size, probe.getNumSamples());
        if (rd.read(&probe, 0, n, candidate + int64(size - n) * q / 4, true,
                    true)) {
          float level = std::sqrt(
              jmax(probe.getRMSLevel(0, 0, n), probe.getRMSLevel(1, 0, n)));
          score += jmin(.42f, level);
          lo = jmin(lo, level);
          hi = jmax(hi, level);
        }
      }
      score -= .65f * (hi - lo);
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
  // Favour a breath before the onset and sustained sound afterwards.
  // A single loud transient inside a sustained phrase is not a good cue.
  const int hop = jmax(16, int(rd.sampleRate * .005));
  if (search > hop * 10 && required > hop * 25) {
    auto rms = [&](int i, int n) {
      return jmax(input.getRMSLevel(0, i, n), input.getRMSLevel(1, i, n));
    };
    for (int i = hop * 8; i <= search; i += hop) {
      float before = rms(i - 8 * hop, 8 * hop), attack = rms(i, 3 * hop),
            body = rms(i + 3 * hop, 18 * hop);
      float tail = rms(i + required - 6 * hop, 6 * hop);
      float value = (attack - before) * .55f + (body - before) * .45f -
                    .18f * std::abs(tail - before);
      if (value > best && body > .003f) {
        best = value;
        offset = i - hop;
      }
    }
  }
  Buf phrase(2, raw);
  for (int c = 0; c < 2; c++) {
    auto x = input.getReadPointer(c);
    for (int j = 0; j < phrase.getNumSamples(); j++) {
      double pos = jmin(double(size - 1), offset + j * step);
      int m = jmin(size - 2, int(pos));
      phrase.setSample(c, j, x[m] + float(pos - m) * (x[m + 1] - x[m]));
    }
  }
  if (plan && !music) {
    plan->motif.start = start + offset;
    plan->motif.span = required;
  }
  clean(phrase, v[4] * .01f);
  int manualShift = s.target ? 0 : v[3];
  if (s.target || four)
    v[3] = 0;
  if (v[3] || raw != period)
    stretchPhrase(phrase, period, v[3]);
  auto result = std::make_shared<Buf>(2, len);
  // Keep neighbouring forward slices contiguous, including fractional bars.
  // Only intentional jumps and the external loop seam need a short fade.
  int previousEnd = -1;
  bool wasReversed = false;
  for (int i = 0; i < parts; ++i) {
    int from = int(std::round(double(i) * len / parts));
    int num = int(std::round(double(i + 1) * len / parts)) - from;
    int part = i % unique;
    bool rev = rng.nextInt(100) < v[5];
    int begin = int(std::round(double(part) * period / unique));
    if (part > 0 && !rev && !wasReversed)
      begin = previousEnd;
    bool continuous = part > 0 && !rev && !wasReversed;
    for (int c = 0; c < 2; ++c) {
      auto x = phrase.getReadPointer(c);
      auto y = result->getWritePointer(c, from);
      for (int j = 0; j < num; ++j)
        y[j] = x[jmin(period - 1, begin + (rev ? num - 1 - j : j))];
    }
    if (!continuous && from && !(unique < parts && len % period == 0 && !v[5]))
      blendCut(*result, from);
    previousEnd = begin + num;
    wasReversed = rev;
  }
  if (unique < parts && len % period == 0 && !v[5]) {
    for (int j = 0; j < len; j += period) {
      Buf section(result->getArrayOfWritePointers(), 2, j, period);
      edgeFade(section, 160);
    }
  } else
    edgeFade(*result, 160);
  if (four) {
    auto detected = loopKey(*result);
    int change = s.target ? tuneOffset(detected, s.target) : manualShift;
    len = int(std::round(44100. * 960 / s.tempo));
    if (plan) {
      plan->three = result;
      plan->pitch = change;
      plan->originalId = s.pattern;
      plan->picks = recommend(*result, true, s.pattern);
    }
    result = arrangeFour(*result, s.pattern, len, change);
    if (note)
      *note = shiftedName(detected, change);
  } else if (s.target || note) {
    auto detected = loopKey(*result);
    int change = tuneOffset(detected, s.target);
    if (change) {
      stretchPhrase(*result, len, change);
      result->applyGainRamp(0, 128, 0, 1);
      result->applyGainRamp(len - 128, 128, 1, 0);
    }
    if (note)
      *note = shiftedName(detected, change);
  }
  result->applyGain(
      jmin(6.f, .86f / jmax(.00001f, result->getMagnitude(0, len))));
  if (plan && !four)
    plan->picks = recommend(*result, false, 27);
  if (s.layout) {
    auto q = BarSequence::decode(s.layout);
    if (q.valid(v[1])) {
      if (plan) {
        plan->raw = result;
        plan->layout = s.layout;
        plan->locks = s.locks;
      }
      result = assembleBars(*result, v[1], q,
                            int(round(44100. * 240 * q.count / s.tempo)));
    }
  }
  return result;
}
bool writeLoop(File file, Ptr b, int bits = 24) {
  WavAudioFormat fmt;
  std::unique_ptr<OutputStream> os = file.createOutputStream();
  if (!os)
    return false;
  auto writer = fmt.createWriterFor(os, AudioFormatWriterOptions{}
                                            .withSampleRate(44100)
                                            .withNumChannels(2)
                                            .withBitsPerSample(bits));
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
  struct Edit {
    int note = 60, pitch = 0, level = 100;
    bool reverse = false;
  };
  std::array<Edit, 12> settings{};
  int mode = 0;
  Chops() {
    for (int i = 0; i < 12; i++)
      settings[i].note = 60 + i;
  }
  int findNote(int n) const {
    for (int j = 0; j < count; j++)
      if (settings[j].note == n)
        return j;
    return -1;
  }
  void assign(int k, int note) {
    int other = findNote(note);
    if (other >= 0)
      std::swap(settings[other].note, settings[k].note);
    else
      settings[k].note = note;
  }
  int count = 12;
  std::array<int, 13> at{};
  std::array<bool, 12> muted{};
  void grid(int n) {
    count = 12;
    muted.fill(false);
    for (int k = 0; k < 12; k++)
      settings[k] = {60 + k, 0, 100, false};
    for (int i = 0; i <= 12; i++)
      at[i] = int(int64(n) * i / 12);
  }
  void detect(const Buf &a, int sensitivity = 75) {
    int n = a.getNumSamples();
    grid(n);
    if (n < 12000)
      return;
    for (int k = 1; k < 12; k++) {
      int center = at[k], radius = int(n / 28. * sensitivity / 100.);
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
      if (j + 1 < count)
        settings[j] = settings[j + 1];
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
    int freeNote = 60;
    while (findNote(freeNote) >= 0)
      freeNote++;
    for (int j = count; j > k; j--) {
      if (j < count)
        settings[j + 1] = settings[j];
      at[j + 1] = at[j];
      muted[j] = muted[j - 1];
    }
    settings[k + 1] = {freeNote, 0, 100, false};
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
    o.writeInt(300);
    o.writeInt(mode);
    for (auto &e : settings) {
      o.writeInt(e.note);
      o.writeInt(e.pitch);
      o.writeInt(e.level);
      o.writeBool(e.reverse);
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
    if (in.getNumBytesRemaining() >= 164 && in.readInt() == 300) {
      tmp.mode = jlimit(0, 3, in.readInt());
      for (auto &e : tmp.settings) {
        e.note = jlimit(0, 127, in.readInt());
        e.pitch = jlimit(-12, 12, in.readInt());
        e.level = jlimit(0, 150, in.readInt());
        e.reverse = in.readBool();
      }
    }
    if (n - tmp.at[m - 1] >= gap())
      *this = tmp;
  }
};
#include "Studio.h"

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
  double duration = 0, detectedBpm = 0;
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
  int sourceID() const { return ai ? (vocal + 1) : 0; }

  File stemsFolder;
  String sourcePath;
  double startAI = 0, endAI = 0, listenPos = 0;
  int vocal = 0;
  bool ai = false, listening = false;
  Ptr preview[3];
  bool matches() const {
    return preview[0] && preview[1] && preview[2] && sourcePath == cfg.path &&
           startAI == cfg.left && endAI == cfg.right;
  }
  File melody(int k) const {
    return stemsFolder.getChildFile(k == 2 ? "Voz.wav"
                                    : k    ? "Melodia con voz.wav"
                                           : "Melodia sin voz.wav");
  }
  void choose(int withVoice) {
    ScopedLock l(lock);
    vocal = withVoice;
    ai = true;
    msg = matches() ? "Lista para generar" : "Pulsa Separar con IA";
  }
  bool applySource(Settings &s) {
    s.sourceTempo = detectedBpm;
    s.picked = cfg.left > 0 || cfg.right < 1;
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
    int note = -1;
  };
  Voice voices[12]{};
  uint64_t voiceRevision = 0;
  int lastMidi = -1, mouseNote = -1;
  std::array<std::pair<int, int>, 128> outgoing{};
  int outCount = 0;
  bool panic = false;
  void keyPress(int k, float velocity) {
    if (k < 0 || k >= 12 || loops.empty())
      return;
    auto &m = chops[selected];
    bool keyboard = m.mode == 3;
    int slice = keyboard ? jlimit(0, m.count - 1, focus) : k;
    if (velocity > 0 && (slice >= m.count || m.muted[slice]))
      return;
    int note =
        velocity > 0 ? (keyboard ? 60 + k : m.settings[k].note) : mouseNote;
    if (note >= 0) {
      if (outCount < 128)
        outgoing[outCount++] = {note, int(velocity * 127)};
      else
        panic = true;
    }
    mouseNote = velocity > 0 ? note : -1;
    hit(k, velocity);
  }

  void silence() {
    ++voiceRevision;
    originalOn = false;
    for (auto &x : voices)
      x = Voice{};
  }
  void hit(int k, float v) {
    if (k < 0 || k >= 12 || loops.empty())
      return;
    ++voiceRevision;
    if (v > 0) {
      originalOn = false;
      playing = false;
      listening = false;
      bool keyboard = chops[selected].mode == 3;
      int which = keyboard ? jlimit(0, chops[selected].count - 1, focus) : k;
      if (which >= chops[selected].count || chops[selected].muted[which])
        return;
      focus = which;
      if (chops[selected].mode == 2)
        silence();
      voices[k] = {0, v, 0, keyboard ? 60 + k : -1};
    } else if (voices[k].pos >= 0 &&
               (chops[selected].mode == 0 || chops[selected].mode == 3))
      voices[k].release = 160;
  }
  void separate(File testDir = {}, bool thenGenerate = false) {
    ScopedLock l(lock);
    if (cfg.path.isEmpty() || busy.exchange(true))
      return;
    cancel = false;
    listening = false;
    originalOn = false;
    ai = true;
    if (matches() && melody(0).existsAsFile() && melody(1).existsAsFile()) {
      msg = String::fromUTF8("Melodías disponibles");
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
              .getChildFile(String::fromUTF8("LOOPS MAKER/Melodías"))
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
      Ptr demo[3];
      if (ok) {
        AudioFormatManager fm;
        fm.registerBasicFormats();
        int64 first = folder.getChildFile("preview.txt")
                          .loadFileAsString()
                          .getLargeIntValue();
        for (int k = 0; k < 3; k++) {
          auto file = folder.getChildFile(k == 2 ? "Voz.wav"
                                          : k    ? "Melodia con voz.wav"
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
        preview[2] = demo[2];
        listenPos = 0;
        msg = "Lista para escuchar o generar";
      } else
        msg = cancel ? "Cancelado" : "Revisa el motor IA y el audio";
      busy = false;
      if (ok && !cancel && thenGenerate)
        generate();
    });
  }

  struct Mix {
    Ptr dry, wet;
    Rack rack{};
    bool bypass = false;
    int quality = 0, producerData = 0;
    Phrasing phrasing;
    Ptr original;
    int64 form = -1, previousForm = -100;
    int nativeBars = 0;
    std::vector<int64> past, future;
    int locks = 0;
    float gain = .75f;
    String baseNote;
  };
  Mix mixState[32];
  std::shared_ptr<const MusicMap> phrases;
  void installPlan(int i, const Phrasing &plan, float gain) {
    auto &m = mixState[i];
    m.phrasing = plan;
    if (plan.raw) {
      m.original = plan.raw;
      m.form = plan.layout;
      m.locks = plan.locks;
      m.phrasing.raw.reset();
    }
    m.gain = gain;
    m.baseNote = keys[i];
  }
  int nativeBars(int i) const {
    return mixState[i].nativeBars ? mixState[i].nativeBars : used.v[1];
  }
  int letters(int i) const { return jmin(8, nativeBars(i)); }
  void bake(int i, int bars) {
    auto &m = mixState[i];
    m.nativeBars = bars;
    m.form = -1;
    m.original.reset();
    m.previousForm = -100;
    m.past.clear();
    m.future.clear();
    m.phrasing.raw.reset();
    m.phrasing.three.reset();
    m.phrasing.layout = 0;
    untuned[i] = {};
    if (bars == 16)
      for (int k = 0; k < 16; k += 2)
        if (m.locks & (3 << k))
          m.locks |= 3 << k;
  }
  int takeBars(int i) const {
    auto code = mixState[i].form;
    return code >= BarSequence::tag ? BarSequence::decode(code).count
                                    : nativeBars(i);
  }
  BarSequence sequence(int i) const {
    auto &m = mixState[i];
    if (m.form >= BarSequence::tag)
      return BarSequence::decode(m.form);
    BarSequence q;
    q.count = nativeBars(i);
    if (q.count == 16)
      return BarSequence::recipe(8, 16);
    if (q.count == 4 && m.form >= 0) {
      auto a = orderOf(int(m.form));
      for (int j = 0; j < 4; j++)
        q.bar[j] = a[j];
    }
    if (q.count > 8)
      for (int j = 0; j < q.count; j++)
        q.bar[j] = j % 8;
    if (q.count == 8 && m.form >= 0)
      for (int j = 0; j < 8; j++)
        q.bar[j] = barAt(m.form >= eightFlag ? m.form : expandPairs(m.form), j);
    return q;
  }
  struct PatternRender {
    Ptr audio, plain;
    float gain;
  };
  static PatternRender renderPattern(Ptr input, int sourceBars, int length,
                                     int64 code, const Phrasing &plan,
                                     int shift, int modeKey) {
    const bool flexible = code >= BarSequence::tag;
    auto q = flexible ? BarSequence::decode(code) : BarSequence{};
    auto b = flexible     ? assembleBars(*input, sourceBars, q, length)
             : code == -1 ? input
             : plan.three ? arrangeFour(*plan.three, int(-1 - code),
                                        input->getNumSamples(), plan.pitch)
                          : arrangeBlocks(*input, int(code));
    auto plain = b;
    if (shift || modeKey) {
      b = std::make_shared<Buf>();
      b->makeCopyOf(*plain);
      stretchPhrase(*b, b->getNumSamples(), shift, modeKey);
      lab::finish(*b);
    }
    if (plan.three && code != -1)
      b->applyGain(jmin(
          6.f, .86f / jmax(.00001f, b->getMagnitude(0, b->getNumSamples()))));
    return {b, plain, auditionGain(*b)};
  }
  void navigatePattern(bool redo) {
    ScopedLock l(lock);
    if (busy || loops.empty())
      return;
    auto &m = mixState[selected];
    auto &stack = redo ? m.future : m.past;
    if (!stack.empty())
      tryForm(stack.back(), redo ? 1 : -1);
  }
  void tryForm(int64 code, int direction = 0) {
    ScopedLock l(lock);
    if (busy || loops.empty() || dropped[selected])
      return;
    int i = selected;
    auto &m = mixState[i];
    if (!m.original || m.form == -1) {
      m.original = untuned[i].audio ? untuned[i].audio : loops[i];
      m.baseNote = untuned[i].audio ? untuned[i].key : keys[i];
    }
    auto input = m.original;
    auto plan = m.phrasing;
    if (code >= 0 && code < BarSequence::tag && plan.three)
      for (auto k : orderOf(code))
        if (k > 2)
          return;
    bool flexible = code >= BarSequence::tag;
    int sourceBars = letters(i);
    if (flexible && !BarSequence::decode(code).valid(sourceBars))
      return;
    int length =
        flexible ? int(std::round(44100. * 240 *
                                  BarSequence::decode(code).count / used.tempo))
                 : input->getNumSamples();
    if ((code > 255 && !flexible &&
         (code < eightFlag || code >= 2 * eightFlag || used.v[1] != 8 ||
          plan.three)) ||
        code < -55)
      return;
    if (code < -1 && !plan.three)
      return;
    busy = true;
    cancel = false;
    msg = String::fromUTF8("Preparando patrón...");
    auto name = keys[i];
    int shift = untuned[i].delta, modeKey = untuned[i].modeKey;
    cancelPreview();
    auto generation = batchID;
    pool.addJob([this, i, code, input, plan, name, shift, modeKey, length,
                 sourceBars, direction, generation] {
      auto [b, unpitched, gain] =
          renderPattern(input, sourceBars, length, code, plan, shift, modeKey);
      ScopedLock l(lock);
      if (!cancel && generation == batchID && i < int(loops.size()) &&
          mixState[i].original == input) {
        auto &m = mixState[i];
        auto oldSize = loops[i]->getNumSamples(), newSize = b->getNumSamples();
        if (newSize != oldSize) {
          auto &cuts = chops[i];
          for (int c = 1; c < cuts.count; c++)
            cuts.at[c] =
                int(std::round(double(cuts.at[c]) * newSize / oldSize));
          cuts.at[cuts.count] = newSize;
          undo[i] = false;
          if (selected == i)
            cursor *= double(newSize) / oldSize;
        }
        m.dry.reset();
        m.wet.reset();
        if (direction == 0)
          m.future.clear();
        auto &from = direction < 0 ? m.past : m.future;
        if (direction && !from.empty())
          from.pop_back();
        auto &to = direction < 0 ? m.future : m.past;
        if (code != m.form) {
          if (to.size() >= 32)
            to.erase(to.begin());
          to.push_back(m.form);
        }
        m.previousForm = m.form;
        m.form = code;
        m.gain = gain;
        loops[i] = b;
        keys[i] = name;
        if (shift || modeKey)
          untuned[i].audio = unpitched;
        else
          untuned[i] = {};
        if (selected == i) {
          silence();
          playing = true;
          listening = false;
        }
        msg = code == -1
                  ? "Toma original"
                  : String::fromUTF8("Patrón activo para escuchar y exportar");
      }
      busy = false;
    });
  }

  int focus = 0;
  std::atomic<float> meterL{0}, meterR{0};
  std::atomic<int> bankVersion{0};
  std::array<bool, 32> dropped{};
  std::array<File, 32> onDisk;
  std::array<std::weak_ptr<Buf>, 32> archived;
  int batchID = 0;
  struct OriginalTake {
    Ptr audio;
    String key;
    int delta = 0, modeKey = 0;
  };
  std::array<OriginalTake, 32> untuned{};
  void retune(int index, int dest, int manual = 99) {
    ScopedLock l(lock);
    if (busy || index < 0 || index >= int(loops.size()) || dropped[index])
      return;
    cancelPreview();
    auto base = untuned[index];
    if (!base.audio)
      base = {loops[index], keys[index]};
    int src = keyID(base.key);
    if (manual == 99 && dest && src < 1) {
      msg = "No se detecta el tono";
      return;
    }
    int delta = manual != 99 ? jlimit(-12, 12, manual)
                : dest       ? (dest - src + 30) % 12 - 6
                             : 0;
    int modeKey = dest && src > 0 && ((src > 12) != (dest > 12)) ? src : 0;
    base.delta = delta;
    base.modeKey = modeKey;
    if (delta == 0 && !modeKey) {
      loops[index] = base.audio;
      mixState[index].gain = auditionGain(*base.audio);
      keys[index] = base.key;
      untuned[index] = {};
      msg = dest && dest != src ? "Escala relativa: " + base.key
                                : "Tono original";
      return;
    }
    cancel = false;
    busy = true;
    msg = "Afinando loop " + String(index + 1);
    pool.addJob([this, index, base, src, delta, dest] {
      auto b = std::make_shared<Buf>();
      b->makeCopyOf(*base.audio);
      int n = b->getNumSamples();
      stretchPhrase(*b, n, delta, base.modeKey);
      float peak = b->getMagnitude(0, n);
      if (peak > .98f)
        b->applyGain(.98f / peak);
      int fade = jmin(128, n / 2);
      b->applyGainRamp(0, fade, 0, 1);
      b->applyGainRamp(n - fade, fade, 1, 0);
      ScopedLock g(lock);
      if (!cancel && index < int(loops.size())) {
        untuned[index] = base;
        loops[index] = b;
        mixState[index].gain = auditionGain(*b);
        keys[index] = src <= 0 ? base.key
                               : nameKey((src - 1 + delta + 12) % 12 + 1 +
                                         (dest > 12 ? 12 : 0));
        msg = "Loop " + String(index + 1) + "  /  " + keys[index] + "  (" +
              (delta > 0 ? String("+") : String()) + String(delta) + " st)";
      } else
        msg = "Cancelado";
      busy = false;
    });
  }
#include "Tools.inc"
  void resetBatch() {
    cancelPreview();
    queued = referenceTake = -1;
    phrases.reset();
    untuned = {};
    recycle();
    stars.fill(false);
    dropped.fill(false);
    onDisk = {};
    archived = {};
    ++batchID;
  }
  int kept() const {
    return int(loops.size()) -
           int(std::count(dropped.begin(), dropped.end(), true));
  }
  void selectLoop(int i, bool play, bool immediate = false) {
    if (i < 0 || i >= (int)loops.size() || dropped[i])
      return;
    if (!immediate && rolling && follow && play && playing && i != selected &&
        !dropped[selected]) {
      queued = i;
      return;
    }
    queued = -1;
    ++previewToken;
    patternPreview.reset();
    silence();
    listening = false;
    if (!playing || !play || loops.empty())
      cursor = 0;
    else
      cursor *=
          double(loops[i]->getNumSamples()) / loops[selected]->getNumSamples();
    selected = i;
    focus = 0;
    playing = play;
  }
  void stepLoop(int by, bool only = false) {
    int n = int(loops.size());
    for (int j = 1; j <= n; j++) {
      int i = (selected + n + by * j) % n;
      if (!dropped[i] && (!only || stars[i])) {
        selectLoop(i, playing);
        return;
      }
    }
  }
  void discard(int i) {
    ScopedLock l(lock);
    if (busy || i < 0 || i >= int(loops.size()))
      return;
    if (dropped[i]) {
      dropped[i] = false;
      msg = "Toma recuperada";
      return;
    }
    if (stars[i]) {
      msg = "Quita la estrella para descartar";
      return;
    }
    if (kept() == 1) {
      msg = "Queda una toma. Puedes rehacerla.";
      return;
    }
    learn(loops[i], false);
    dropped[i] = true;
    if (selected == i)
      stepLoop(1);
    msg = "Descartada. Recuperable en Papelera.";
  }
  StringArray favouriteFiles(File dir = {}) {
    StringArray paths;
    std::vector<int> choices;
    {
      ScopedLock l(lock);
      if (busy || loops.empty())
        return {};
      for (int i = 0; i < int(loops.size()); i++)
        if (stars[i] && !dropped[i])
          choices.push_back(i);
    }
    for (int i : choices) {
      File f;
      {
        ScopedLock l(lock);
        if (archived[i].lock() == loops[i])
          f = onDisk[i];
      }
      if (!f.existsAsFile())
        f = dragCopy(dir, i);
      if (!f.existsAsFile()) {
        ScopedLock l(lock);
        msg = "No se pudo preparar todo el grupo";
        return {};
      }
      paths.add(f.getFullPathName());
    }
    return paths;
  }
  File testBank;
  File bank() const {
    return testBank == File()
               ? File::getSpecialLocation(File::userMusicDirectory)
                     .getChildFile("LOOPS MAKER/Favoritos")
               : testBank;
  }
  void restoreSound(int i) {
    mixState[i] = {};
    untuned[i] = {};
  }
  void applyRack(Rack amounts) {
    ScopedLock l(lock);
    if (loops.empty() || busy.exchange(true))
      return;
    auto i = selected;
    auto dry = mixState[i].dry ? mixState[i].dry : loops[i];
    msg = "Procesando efectos...";
    pool.addJob([this, i, dry, amounts, tempo = used.tempo] {
      auto b = processRack(dry, amounts, tempo);
      auto key = loopKey(*b);
      auto quality = describe(*b).quality;
      ScopedLock guard(lock);
      if (!mixState[i].dry)
        dryKeys[i] = keys[i];
      wetKeys[i] = key;
      auto &mix = mixState[i];
      bake(i, takeBars(i));
      mix.gain = auditionGain(*b);
      mix.dry = dry;
      mix.wet = b;
      mix.rack = amounts;
      mix.bypass = false;
      mix.quality = int(round(quality));
      loops[i] = b;
      keys[i] = key;
      msg = "Efectos listos. Compara con Original.";
      busy = false;
    });
  }
  void compare() {
    ScopedLock l(lock);
    auto &m = mixState[selected];
    if (busy || loops.empty() || !m.wet)
      return;
    bake(selected, takeBars(selected));
    m.bypass = !m.bypass;
    loops[selected] = m.bypass ? m.dry : m.wet;
    m.gain = auditionGain(*loops[selected]);
    keys[selected] = m.bypass ? dryKeys[selected] : wetKeys[selected];
    msg = m.bypass ? "Original activo" : "Efectos activos";
  }
  String dryKeys[32], wetKeys[32];
  bool midiFile(File file) {
    MidiMessageSequence seq;
    seq.addEvent(MidiMessage::tempoMetaEvent(int(60000000 / used.tempo)), 0);
    auto &m = chops[selected];
    double ticks = 960. * 4 * takeBars(selected) / m.at[m.count];
    for (int j = 0; j < m.count; j++)
      if (!m.muted[j]) {
        seq.addEvent(MidiMessage::noteOn(1, m.settings[j].note, (uint8)112),
                     round(m.at[j] * ticks));
        seq.addEvent(MidiMessage::noteOff(1, m.settings[j].note),
                     round(m.at[j + 1] * ticks) - 1);
      }
    seq.addEvent(MidiMessage::endOfTrack(), 960. * 4 * takeBars(selected));
    MidiFile f;
    f.setTicksPerQuarterNote(960);
    f.addTrack(seq);
    auto stream = file.createOutputStream();
    return stream && f.writeTo(*stream, 0);
  }
  void archive(String label = {}) {
    ScopedLock l(lock);
    if (loops.empty() || busy.exchange(true))
      return;
    int i = selected;
    auto dir = bank();
    auto sample = loops[i];
    auto cuts = chops[i];
    auto base = File::createLegalFileName(label.trim()).substring(0, 42);
    if (base.isEmpty())
      base = "Toma " + String(i + 1);
    auto title = base + " - " + String(used.tempo, 2) + " BPM - " +
                 keys[i].replace("?", "NA") + " - " +
                 Uuid().toString().substring(0, 6);
    MemoryBlock meta;
    {
      MemoryOutputStream o(meta, false);
      o.writeInt(300);
      o.writeDouble(used.tempo);
      o.writeInt(takeBars(i));
      o.writeInt(sources[i]);
      cuts.write(o);
    }
    msg = "Guardando en el banco...";
    pool.addJob([this, dir, title, sample, meta, i] {
      auto file = dir.getChildFile(title + ".wav");
      bool ok = dir.createDirectory().wasOk() && writeLoop(file, sample) &&
                file.withFileExtension("lmk").replaceWithData(meta.getData(),
                                                              meta.getSize());
      ScopedLock g(lock);
      if (ok) {
        learn(sample, true);
        stars[i] = true;
        onDisk[i] = file;
        archived[i] = sample;
        bankVersion++;
      }
      msg = ok ? "Favorito guardado en el banco"
               : "No se pudo guardar en el banco";
      busy = false;
    });
  }
  void recallTake(File file) {
    ScopedLock l(lock);
    if (busy.exchange(true))
      return;
    msg = "Abriendo favorito...";
    pool.addJob([this, file] {
      MemoryBlock bytes;
      auto f = file.withFileExtension("lmk");
      if (f.getSize() < 4096)
        f.loadFileAsData(bytes);
      MemoryInputStream in(bytes, false);
      auto magic = in.readInt();
      double tempo = in.readDouble();
      int bars = in.readInt(), src = in.readInt();
      AudioFormatManager fm;
      fm.registerBasicFormats();
      std::unique_ptr<AudioFormatReader> rd(fm.createReaderFor(file));
      if (!rd || magic != 300 || rd->lengthInSamples < 1024 ||
          rd->lengthInSamples > 5644800 || rd->sampleRate != 44100 ||
          !(tempo >= 30 && tempo <= 400) || bars < 1 || bars > 16 || src < 0 ||
          src > 3) {
        ScopedLock guard(lock);
        msg = "Favorito incompleto";
        busy = false;
        return;
      }
      int n = int(rd->lengthInSamples);
      auto b = std::make_shared<Buf>(2, n);
      if (!rd->read(b.get(), 0, n, 0, true, true)) {
        ScopedLock guard(lock);
        msg = "Error de lectura";
        busy = false;
        return;
      }
      Chops map;
      map.read(in, n);
      auto key = loopKey(*b);
      auto quality = describe(*b).quality;
      ScopedLock guard(lock);
      silence();
      playing = listening = false;
      cursor = 0;
      selected = 0;
      loops = {b};
      used = cfg;
      used.pattern = 0;
      used.layout = used.locks = 0;
      used.tempo = tempo;
      used.v[1] = bars;
      used.v[2] = 1;
      resetBatch();
      stars[0] = true;
      onDisk[0] = file;
      archived[0] = b;
      undo[0] = false;
      chops[0] = map;
      keys[0] = key;
      sources[0] = src;
      for (auto &m : mixState)
        m = {};
      mixState[0].quality = int(round(quality));
      mixState[0].phrasing.picks = recommend(*b, false, 27);
      mixState[0].gain = auditionGain(*b);
      focus = 0;
      msg = "Favorito abierto";
      busy = false;
    });
  }

  void similar() {
    ScopedLock l(lock);
    if (busy || loops.empty() || used.v[1] > 8 || !stars[selected])
      return;
    if (loops.size() >= 32 || !phrases ||
        mixState[selected].phrasing.motif.start < 0) {
      msg = "Sin espacio o sin fuente del lote";
      return;
    }
    auto map = phrases;
    auto reference = mixState[selected].phrasing.motif;
    auto s = used;
    if (s.pattern && s.v[1] == 4)
      s.v[1] = 3;
    s.alternative = true;
    s.target = jmax(0, keyID(keys[selected]));
    s.v[6] = ++variation;
    std::vector<Motif> previous;
    for (int k = 0; k < int(loops.size()); ++k)
      previous.push_back(mixState[k].phrasing.motif);
    busy = true;
    cancel = false;
    msg = "Buscando una frase parecida...";
    pool.addJob([this, map, s, reference, previous, source = sources[selected],
                 old = batchID] {
      AudioFormatManager fm;
      fm.registerBasicFormats();
      std::unique_ptr<AudioFormatReader> rd(
          fm.createReaderFor(File(s.path).createInputStream()));
      Phrasing plan;
      String key;
      auto b =
          rd ? render(*rd, s, 0, &key, map.get(), &plan, &previous, &reference)
             : Ptr{};
      bool same = false;
      for (auto &q : previous)
        if (std::abs(q.start - plan.motif.start) <
            jmax<int64>(1, plan.motif.span / 40))
          same = true;
      float gain = b ? auditionGain(*b) : .75f,
            q = b ? describe(*b).quality : 0;
      ScopedLock l(lock);
      if (!cancel && old == batchID && b && !same && loops.size() < 32) {
        int i = int(loops.size());
        loops.push_back(b);
        keys[i] = key;
        sources[i] = source;
        chops[i].grid(b->getNumSamples());
        undo[i] = false;
        mixState[i] = {};
        installPlan(i, plan, gain);
        mixState[i].quality = int(round(q));
        selectLoop(i, true);
        msg = "Nueva toma sin modificar la favorita";
      } else
        msg = cancel
                  ? "Cancelado"
                  : String::fromUTF8("Amplía la región para buscar otra frase");
      busy = false;
    });
  }
  void reroll() {
    ScopedLock l(lock);
    if (loops.empty() || used.v[1] > 8 || stars[selected] ||
        busy.exchange(true))
      return;
    auto s = used;
    if (s.pattern && s.v[1] == 4)
      s.v[1] = 3;
    s.alternative = true;
    s.v[2] = int(loops.size());
    s.target = projectKey;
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
      String note;
      Phrasing plan;
      MusicMap map;
      bool ok = rd && map.build(*rd, s.left, s.right, cancel);
      auto next = rd && !cancel
                      ? render(*rd, s, i, &note, ok ? &map : nullptr, &plan)
                      : Ptr{};
      auto gain = next ? auditionGain(*next) : .75f;
      int q = next ? int(round(describe(*next).quality)) : 0;
      ScopedLock guard(lock);
      if (next && !cancel) {
        sources[i] = source;
        chops[i].grid(next->getNumSamples());
        undo[i] = false;
        keys[i] = note;
        loops[i] = next;
        restoreSound(i);
        installPlan(i, plan, gain);
        mixState[i].quality = q;
        silence();
        if (selected == i)
          cursor = 0;
        msg = "Loop " + String(i + 1) + " actualizado";
      } else
        msg = cancel ? "Cancelado" : "No se pudo leer el audio";
      busy = false;
    });
  }
  static File playlistDir() {
    return File::getSpecialLocation(File::userMusicDirectory)
        .getChildFile("LOOPS MAKER/Playlist");
  }
  struct CutSource {
    Ptr sample;
    Chops map;
    int focus = 0, index = 0;
  };
  CutSource captureCuts() {
    ScopedLock l(lock);
    if (loops.empty() || dropped[selected])
      return {};
    return {loops[selected], chops[selected], focus, selected};
  }
  static File writeCut(const CutSource &source, int k, bool keyboard,
                       File dir) {
    auto &m = source.map;
    int slice = keyboard ? source.focus : k;
    if (!source.sample || k < 0 || k >= 12 || slice < 0 || slice >= m.count ||
        m.muted[slice])
      return {};
    auto &e = m.settings[slice];
    int start = m.at[slice], length = m.at[slice + 1] - start;
    if (start < 0 || length <= 0 ||
        start + length > source.sample->getNumSamples())
      return {};
    double rate = std::exp2((e.pitch + (keyboard ? k : 0)) / 12.);
    int n = int(std::ceil(length / rate));
    auto out = std::make_shared<Buf>(2, n);
    for (int j = 0; j < n; j++) {
      double pos = j * rate, q = e.reverse ? jmax(0., length - 1 - pos) : pos;
      int a = jlimit(0, length - 1, int(q)), b = jmin(length - 1, a + 1);
      float env = jmin(1.f, float(pos / 80), float((length - pos) / 180)) *
                  .0076f * e.level;
      for (int c = 0; c < 2; c++) {
        auto x = source.sample->getReadPointer(c, start);
        out->setSample(
            c, j,
            jlimit(-1.f, 1.f, env * (x[a] + float(q - a) * (x[b] - x[a]))));
      }
    }
    int note = keyboard ? 60 + k : e.note;
    static const char *names[] = {"C",  "C#", "D",  "D#", "E",  "F",
                                  "F#", "G",  "G#", "A",  "A#", "B"};
    auto name = String(note).paddedLeft('0', 3) + "_" + names[note % 12] +
                String(note / 12) + "_LM" + String(source.index + 1) +
                "_Slice" + String(slice + 1) + "_" +
                Uuid().toString().substring(0, 8) + ".wav";
    if (dir.createDirectory().failed())
      return {};
    auto file = dir.getChildFile(name);
    if (!writeLoop(file, out))
      return {};
    return file;
  }
  void exportNotes(File parent) {
    auto source = captureCuts();
    if (!source.sample || busy.exchange(true))
      return;
    cancel = false;
    msg = "Exportando...";
    pool.addJob([this, source, parent] {
      bool keyboard = source.map.mode == 3;
      int total = keyboard ? 12 : source.map.count, ok = 0;
      bool failed = false;
      auto dir =
          parent.getChildFile("LM_" + String(source.index + 1) + "_WAV_" +
                              Uuid().toString().substring(0, 8));
      for (int k = 0; k < total && !cancel; k++) {
        if (source.map
                .muted[keyboard ? jlimit(0, source.map.count - 1, source.focus)
                                : k])
          continue;
        if (!writeCut(source, k, keyboard, dir).existsAsFile()) {
          failed = true;
          break;
        }
        ++ok;
      }
      ScopedLock l(lock);
      msg = cancel   ? String("Cancelado")
            : failed ? String("Error al crear el WAV")
            : ok     ? "Guardado en " + dir.getFileName()
                     : String("Sin cortes activos");
      busy = false;
    });
  }
  File dragCopy(File destination = {}, int which = -1) {
    Ptr sample;
    String label;
    {
      ScopedLock l(lock);
      if (loops.empty())
        return {};
      int idx = which < 0 ? selected : which;
      if (idx >= int(loops.size()) || dropped[idx])
        return {};
      sample = loops[idx];
      label = "LM_" + String(idx + 1) + "_" + String(used.tempo, 2) + "bpm_" +
              String(takeBars(idx)) + "bars_" +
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
  bool originalOn = false, whole = false;
  double songPos = 0;
  using Song = std::vector<std::array<int16_t, 2>>;
  std::shared_ptr<const Song> song;
  void listenSong(double where = -1) {
    ScopedLock l(lock);
    if (busy || !song || song->empty() || duration <= 0)
      return;
    silence();
    playing = listening = false;
    songPos = where < 0 ? cfg.left : jlimit(0., .999999, where);
    whole = songPos < cfg.left || songPos >= cfg.right;
    originalOn = true;
  }

  bool clickOn = false;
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
    next.target = projectKey;
    if (next.layout || next.v[1] != 3)
      next.pattern = 0;
    if (!scan && !applySource(next))
      return;
    listening = false;
    if (scan) {
      zones.clear();
      song.reset();
      originalOn = false;
      detectedBpm = 0;
      sourcePath.clear();
      stemsFolder = File();
      preview[0].reset();
      preview[1].reset();
      preview[2].reset();
    }
    next.tempo = cfg.sync && host.load() > 0 ? host.load() : manualTempo;
    silence();
    if (scan) {
      loops.clear();
      for (auto &m : mixState)
        m = {};
      resetBatch();
      variation = 0;
      selected = 0;
      duration = 0;
      overview.fill(0);
    }
    playing = false;
    cursor = 0;
    cancel = false;
    msg = "Analizando...";
    pool.addJob([this, s = next, scan, source = sourceID(),
                 backup = historyOn && !scan && !loops.empty()]() mutable {
      if (backup && !checkpoint()) {
        ScopedLock g(lock);
        msg = String::fromUTF8("No se guardó el historial. Lote intacto.");
        busy = false;
        return;
      }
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
        s.sourceTempo = tempo;
        std::array<float, 412> points{};
        Buf chunk(2, 8192);
        int64 total = reader->lengthInSamples;
        int64 stride = jmax<int64>(1, (total + 16777215) / 16777216);
        std::vector<std::array<int16_t, 2>> cache;
        if ((scan || !s.melodic) && total > 0)
          cache.resize(size_t((total + stride - 1) / stride));
        for (int64 j = 0; j < total && !cancel; j += 8192) {
          int count = int(jmin<int64>(8192, total - j));
          if (!reader->read(&chunk, 0, count, j, true, true))
            break;
          if (!cache.empty()) {
            for (int k = 0; k < count; k++) {
              auto idx = (j + k) / stride;
              for (int c = 0; c < 2; ++c) {
                float x = chunk.getSample(c, k);
                if (stride == 1)
                  cache[size_t(idx)][c] = int16_t(32767 * jlimit(-1.f, 1.f, x));
                else
                  cache[size_t(idx)][c] +=
                      int16_t(32767 * jlimit(-1.f, 1.f, x) / stride);
              }
            }
          }
          for (int k = 0; k < count; k += 128) {
            int bin = int((j + k) * 412 / total);
            points[bin] =
                jmax(points[bin], chunk.getMagnitude(k, jmin(128, count - k)));
          }
        }
        ScopedLock guard(lock);
        if (!cancel) {
          song = std::make_shared<Song>(std::move(cache));
          detectedBpm = tempo;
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
      auto map = std::make_shared<MusicMap>();
      {
        ScopedLock l(lock);
        msg = "Buscando frases y acordes...";
      }
      map->producer = s.producer;
      if (!map->build(*reader, s.left, s.right, cancel))
        map.reset();
      int requested = s.v[2];
      if (s.producer)
        s.v[2] = jmin(32, requested + jmin(6, (requested + 1) / 2));
      std::vector<Motif> history;
      std::array<Phrasing, 32> plans{};
      std::array<float, 32> gains{};
      std::vector<Ptr> fresh;
      StringArray newKeys;
      std::vector<Profile> profiles;
      for (int i = 0; i < s.v[2] && !cancel; i++) {
        String note;
        auto b = render(*reader, s, i, &note, map.get(), &plans[i], &history);
        if (b) {
          auto pr = describe(*b);
          history.push_back(plans[i].motif);
          if (map)
            pr.quality = jlimit(
                0.f, 100.f, pr.quality * .75f + 25.f * plans[i].motif.merit);
          if (s.producer)
            pr.quality =
                .55f * pr.quality + .45f * productionScore(pr, s.producer);
          profiles.push_back(pr);
          gains[i] = auditionGain(*b);
        }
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
      if (preferences && taste)
        for (auto &f : profiles)
          f.quality =
              jlimit(0.f, 100.f,
                     .82f * f.quality + 18 * lab::similarity(f, *taste) -
                         (avoid ? 10 * lab::similarity(f, *avoid) : 0.f));
      auto order = rankTakes(profiles, s.picked, &history);
      if (s.picked && !order.empty()) {
        auto it = std::find(order.begin(), order.end(), 0);
        if (it != order.end())
          std::rotate(order.begin(), it, it + 1);
      }
      if (s.producer) {
        std::vector<int> accepted;
        for (int idx : order) {
          const auto &pr = profiles[idx];
          if (pr.silent)
            continue;
          bool manual = s.picked && idx == 0;
          if (!manual && (s.producer & Producer::strict) && pr.weak)
            continue;
          bool duplicate = false;
          for (int prior : accepted)
            if (lab::similarity(pr, profiles[prior]) > .985f ||
                (history[idx].start >= 0 &&
                 history[idx].start == history[prior].start))
              duplicate = true;
          if (!duplicate)
            accepted.push_back(idx);
          if (int(accepted.size()) >= requested)
            break;
        }
        if (accepted.empty()) {
          msg = String::fromUTF8(
              "Sin frases aptas. Amplía el tramo o relaja el filtro.");
          busy = false;
          return;
        }
        order = std::move(accepted);
        s.v[2] = requested;
      }
      if (skipCopies) {
        std::vector<int> unique;
        for (int i : order) {
          bool dup = false;
          for (int j : unique)
            if (lab::similarity(profiles[i], profiles[j]) > .995f)
              dup = true;
          if (!dup)
            unique.push_back(i);
        }
        order = std::move(unique);
      }
      for (auto &m : mixState)
        m = {};
      focus = 0;
      used = s;
      if (s.pattern && s.v[1] == 3)
        used.v[1] = 4;
      loops.clear();
      for (int idx : order)
        loops.push_back(fresh[idx]);
      selected = 0;
      cursor = 0;
      playing = false;
      silence();
      resetBatch();
      phrases = map;
      variation = 0;
      used.v[2] = int(order.size());
      for (int k = 0; k < int(order.size()); k++) {
        keys[k] = newKeys[order[k]];
        installPlan(k, plans[order[k]], gains[order[k]]);
        mixState[k].quality = int(round(profiles[order[k]].quality));
        mixState[k].producerData =
            s.producer ? reportCode(profiles[order[k]]) : 0;
        sources[k] = source;
        chops[k].grid(loops[k]->getNumSamples());
        undo[k] = false;
      }
      msg = s.producer ? String(int(loops.size())) + " / " + String(requested) +
                             " loops"
            : loops.size() == 1
                ? "1 loop disponible"
                : String((int)loops.size()) + " loops disponibles";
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
        if (!dropped[i] && (favourites ? marks[i] : (all || i == n)))
          ok = writeLoop(
              folder.getChildFile(
                  "LoopsMaker_" + String(i + 1).paddedLeft('0', 2) + "_" +
                  String(used.tempo, 2) + "bpm_" + String(takeBars(i)) +
                  "bars_" +
                  keys[i].replaceCharacter(32, 45).replace("?", "NA") + ".wav"),
              loops[i]);
      ScopedLock guard(lock);
      msg = ok ? "Guardado en " + folder.getFileName() : "Error de escritura";
      busy = false;
    });
  }
  struct Playback {
    Ptr clip, demo;
    std::shared_ptr<const Song> song;
    Chops map;
    Voice voices[12]{};
    uint64_t revision = 0;
    int focus = 0;
    bool playing = false, listening = false, originalOn = false, whole = false;
    double cursor = 0, songPos = 0, listenPos = 0, left = 0, right = 1,
           duration = 0;
    float gain = .75f;
    bool click = false;
    int bars = 4, received = -1;
    float clickLevel = 0;
    float last[2]{}, tail[2]{};
    int ramp = 0, rampSize = 128;
    void transition() {
      ramp = rampSize;
      std::copy_n(last, 2, tail);
    }
    bool mono = false;
    int attack = 80, decay = 180;
    void smooth(Buf &buffer) {
      int n = buffer.getNumSamples();
      if (!n)
        return;
      for (int j = 0; j < n && ramp > 0; ++j, --ramp) {
        float a = float(ramp) / rampSize;
        for (int c = 0; c < jmin(2, buffer.getNumChannels()); ++c)
          buffer.setSample(c, j,
                           tail[c] * a + buffer.getSample(c, j) * (1 - a));
      }
      for (int c = 0; c < jmin(2, buffer.getNumChannels()); ++c)
        last[c] = buffer.getSample(c, n - 1);
    }
    void silence() {
      for (auto &x : voices)
        x = Voice{};
    }
    void hit(int k, float velocity) {
      if (k < 0 || k >= map.count)
        return;
      if (velocity > 0) {
        if (map.muted[k])
          return;
        originalOn = listening = playing = false;
        focus = k;
        if (map.mode == 2)
          silence();
        voices[k] = {0, velocity, 0};
      } else if (voices[k].pos >= 0 && map.mode == 0)
        voices[k].release = 160;
    }
    void renderBlock(Buf &b, MidiBuffer &midi, double rate) {
      if (clip && (cursor < 0 || cursor >= clip->getNumSamples()))
        cursor = 0;
      if ((originalOn || listening) && !midi.isEmpty())
        for (auto event : midi)
          if (event.numBytes == 3 && (event.data[0] & 240) == 144 &&
              event.data[2] > 0) {
            originalOn = listening = false;
            break;
          }
      if (originalOn && song && !song->empty() && duration > 0) {
        double first = whole ? 0 : left, end = whole ? 1 : right,
               step = 1. / (rate * duration);
        for (int j = 0; j < b.getNumSamples(); j++) {
          if (songPos < first || songPos >= end)
            songPos = first;
          double at = songPos * song->size();
          size_t k = jmin(song->size() - 1, size_t(at)),
                 nx = jmin(k + 1, song->size() - 1);
          float gain = .8f / 32768.f *
                       jlimit(0.f, 1.f,
                              float(jmin(songPos - first, end - songPos) *
                                    duration * 250));
          for (int c = 0; c < b.getNumChannels(); c++) {
            float a = (*song)[k][c % 2];
            b.setSample(c, j,
                        gain * (a + float(at - k) * ((*song)[nx][c % 2] - a)));
          }
          songPos += step;
        }
        return;
      }
      if (listening && demo) {
        auto &a = *demo;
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
      if (!clip)
        return;
      auto &a = *clip;
      int n = a.getNumSamples();
      double speed[12]{};
      for (int k = 0; k < map.count; ++k)
        speed[k] = 44100. / rate * std::exp2(map.settings[k].pitch / 12.);
      auto it = midi.begin();
      for (int j = 0; j < b.getNumSamples(); ++j) {
        while (it != midi.end() && (*it).samplePosition <= j) {
          auto ev = *it;
          if (ev.numBytes == 3) {
            int status = ev.data[0] & 240;
            if (status == 144 || status == 128) {
              int note = ev.data[1];
              float vel = status == 144 ? ev.data[2] / 127.f : 0;
              if (vel > 0)
                received = note;
              if (map.mode != 3)
                hit(map.findNote(note), vel);
              else if (focus >= 0 && focus < map.count && !map.muted[focus]) {
                if (mono && vel > 0)
                  silence();
                int slot = note % 12;
                if (voices[slot].pos >= 0 && voices[slot].note != note) {
                  for (int i = 0; i < 12; i++)
                    if (voices[i].pos < 0 || voices[i].release) {
                      slot = i;
                      break;
                    }
                }
                for (int i = 0; i < 12; i++)
                  if (voices[i].pos >= 0 && voices[i].note == note) {
                    slot = i;
                    break;
                  }
                auto &v = voices[slot];
                if (vel > 0) {
                  playing = listening = originalOn = false;
                  v = {0, vel, 0, note};
                } else if (v.note == note)
                  v.release = 160;
              }
            }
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
          accumulate(cursor, gain);
          if (click || clickLevel > 0) {
            clickLevel = jlimit(
                0.f, 1.f, clickLevel + float((click ? 4000. : -400.) / rate));
            double beat = cursor * (bars * 4.) / n;
            int k = int(beat);
            double t = (beat - k) * n / (44100. * bars * 4.);
            if (t < .035) {
              float tick = clickLevel *
                           float((k % 4 == 0 ? .17 : .12) *
                                 std::sin(MathConstants<double>::twoPi *
                                          (k % 4 == 0 ? 1760. : 1174.) * t) *
                                 std::exp(-190 * t) * (1 - t / .035));
              for (auto &sample : mix)
                sample = jlimit(-.99f, .99f, sample + tick);
            }
          }
          cursor += 44100. / rate;
          if (cursor >= n)
            cursor -= n;
        }
        for (int k = 0; k < 12; k++) {
          auto &v = voices[k];
          if (v.pos < 0)
            continue;
          auto &m = map;
          int slice = map.mode == 3 ? focus : k;
          if (slice < 0 || slice >= m.count || m.muted[slice]) {
            v.pos = -1;
            continue;
          }
          int begin = m.at[slice], len = m.at[slice + 1] - begin;
          if (v.pos >= len) {
            v.pos = -1;
            continue;
          }
          float env =
              jmin(1.f, float(v.pos / attack), float((len - v.pos) / decay));
          if (v.release)
            env *= v.release / 160.f;
          auto &e = m.settings[slice];
          double q = e.reverse ? jmax(0., len - 1 - v.pos) : v.pos;
          accumulate(begin + q, env * v.gain * .0076f * e.level);
          v.pos += speed[slice] *
                   (map.mode == 3 ? std::exp2((v.note - 60) / 12.) : 1.);
          if (v.pos >= len || (v.release > 0 && --v.release == 0))
            v.pos = -1;
        }
        if (active)
          for (int c = 0; c < b.getNumChannels(); c++)
            b.setSample(c, j, jlimit(-1.f, 1.f, mix[c % 2]));
      }
    }

  } rt;
  int publishedIndex = -1;
  double publishedCursor = -1, publishedSong = -1, publishedDemo = -1;
  bool publishedPlaying = false, publishedOriginal = false,
       publishedListening = false;
  // Retire audio buffers away from processBlock. All access is under lock.
  std::array<std::shared_ptr<const void>, 16> retired{};
  void recycle() {
    for (auto &p : retired)
      p.reset();
  }
  template <typename T>
  void keepOld(std::shared_ptr<T> &dst, const std::shared_ptr<T> &next) {
    if (dst == next)
      return;
    if (dst && dst.use_count() == 1)
      for (auto &slot : retired)
        if (!slot) {
          slot = std::move(dst);
          break;
        }
    dst = next;
  }
  void prepareToPlay(double sr, int) override {
    rate = sr;
    rt.rampSize = jlimit(32, 2048, int(sr * .003));
    rt.ramp = 0;
    rt.last[0] = rt.last[1] = 0;
  }
  void releaseResources() override {}
  void processBlock(Buf &b, MidiBuffer &midi) override {
    struct Meter {
      Plugin &p;
      Buf &b;
      ~Meter() {
        if (b.getNumChannels() >= 2 && b.getNumSamples()) {
          p.meterL = b.getMagnitude(0, 0, b.getNumSamples());
          p.meterR = b.getMagnitude(1, 0, b.getNumSamples());
        }
      }
    } meter{*this, b};
    if (JucePlugin_IsSynth)
      b.clear();
    double ppq = -1, barStart = -1;
    bool running = false;
    if (auto *ph = getPlayHead())
      if (auto pos = ph->getPosition()) {
        if (auto bpm = pos->getBpm())
          if (*bpm >= 30 && *bpm <= 400)
            host.store(*bpm);
        if (auto beat = pos->getPpqPosition()) {
          ppq = *beat;
          running = pos->getIsPlaying();
          barStart = pos->getPpqPositionOfLastBarStart().orFallback(
              std::floor(ppq / 4) * 4);
        }
      }
    juce::ScopedNoDenormals noDenormals;
    // Never wait on the editor. During contention the audio thread keeps
    // advancing the same immutable buffers, transport and MIDI voices.
    CriticalSection::ScopedTryLockType guard(lock);
    if (guard.isLocked()) {
      rolling = running && ppq >= 0;
      if (!follow || !rolling || !playing)
        queued = -1;
      if (follow && rolling && playing && !busy && !patternPreview &&
          queued >= 0 && (barStart > lastPpq || ppq < lastPpq)) {
        int index = queued;
        queued = -1;
        if (index < int(loops.size()) && !dropped[index]) {
          selectLoop(index, true, true);
          cursor = (ppq - barStart) * 44100 * 60 / jmax(30., host.load());
        }
      }
      lastPpq = ppq;
      auto next = loops.empty()    ? Ptr{}
                  : patternPreview ? patternPreview
                                   : loops[selected];
      rt.mono = monoKeys;
      rt.attack = attackMs * 44;
      rt.decay = releaseMs * 44;
      bool changed =
          rt.clip != next || rt.demo != preview[vocal] || rt.song != song;
      bool seek = cursor != publishedCursor || songPos != publishedSong ||
                  listenPos != publishedDemo;
      bool switching = playing != publishedPlaying ||
                       originalOn != publishedOriginal ||
                       listening != publishedListening;
      if ((changed || seek || switching) &&
          (rt.playing || rt.originalOn || rt.listening || playing ||
           originalOn || listening))
        rt.transition();
      if (changed) {
        keepOld(rt.clip, next);
        keepOld(rt.demo, preview[vocal]);
        keepOld(rt.song, song);
      }
      if (cursor != publishedCursor || publishedIndex != selected)
        rt.cursor = cursor;
      if (songPos != publishedSong || originalOn != publishedOriginal)
        rt.songPos = songPos;
      if (listenPos != publishedDemo || listening != publishedListening)
        rt.listenPos = listenPos;
      if (playing != publishedPlaying || voiceRevision != rt.revision)
        rt.playing = playing;
      if (originalOn != publishedOriginal || voiceRevision != rt.revision)
        rt.originalOn = originalOn;
      if (listening != publishedListening || voiceRevision != rt.revision)
        rt.listening = listening;
      if (rt.revision != voiceRevision || publishedIndex != selected) {
        std::copy_n(voices, 12, rt.voices);
        rt.revision = voiceRevision;
      }
      rt.focus = focus;
      rt.map = chops[selected];
      rt.click = clickOn;
      rt.bars = jlimit(1, 16, takeBars(selected));
      rt.gain = patternPreview ? previewGain : mixState[selected].gain;
      rt.whole = whole;
      rt.left = cfg.left;
      rt.right = cfg.right;
      rt.duration = duration;
      publishedIndex = selected;
    }
    rt.renderBlock(b, midi, rate);
    midi.clear();
    if (guard.isLocked()) {
      if (rt.received >= 0)
        lastMidi = rt.received;
      for (int i = 0; i < outCount; i++) {
        auto [note, v] = outgoing[i];
        midi.addEvent(v ? MidiMessage::noteOn(1, note, (uint8)v)
                        : MidiMessage::noteOff(1, note),
                      jmin(i, jmax(0, b.getNumSamples() - 1)));
      }
      if (panic)
        midi.addEvent(MidiMessage::allNotesOff(1),
                      jmax(0, b.getNumSamples() - 1));
      outCount = 0;
      panic = false;
    }
    rt.smooth(b);
    if (guard.isLocked()) {
      publishedCursor = cursor = rt.cursor;
      publishedSong = songPos = rt.songPos;
      publishedDemo = listenPos = rt.listenPos;
      publishedPlaying = playing = rt.playing;
      publishedOriginal = originalOn = rt.originalOn;
      publishedListening = listening = rt.listening;
      focus = rt.focus;
      std::copy_n(rt.voices, 12, voices);
    }
  }
  const String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return true; }
  double getTailLengthSeconds() const override { return 0; }
  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const String getProgramName(int) override { return {}; }
  void changeProgramName(int, const String &) override {}
  bool hasEditor() const override { return true; }
  AudioProcessorEditor *createEditor() override;
  // Rendered audio is immutable. Release the processor lock before copying the
  // sample data so MIDI and playback continue during a project save.
  struct StoredTake {
    Ptr audio;
    Chops cuts;
    String key;
    int source = 0, quality = 0;
    bool star = false, removed = false;
    int64 form = -1;
    int locks = 0, shift = 0, mode = 0, nativeBars = 0;
    Ptr original, plain;
    String base;
    int producerData = 0;
  };
  static uint64 audioHash(const Buf &a) {
    uint64 h = 1469598103934665603ULL;
    for (int c = 0; c < 2; c++) {
      auto x = a.getReadPointer(c);
      for (int j = 0; j < a.getNumSamples(); j++) {
        uint32 word;
        std::memcpy(&word, x + j, 4);
        h = (h ^ word) * 1099511628211ULL;
      }
    }
    return h;
  }
  void getStateInformation(MemoryBlock &b) override {
    std::vector<StoredTake> saved;
    {
      ScopedLock l(lock);
      size_t bytes = 4096;
      for (size_t i = 0; i < loops.size(); i++) {
        saved.push_back({loops[i], chops[i], keys[i], sources[i],
                         mixState[i].quality, stars[i], dropped[i]});
        auto &t = saved.back();
        auto &m = mixState[i];
        t.producerData = m.producerData;
        t.locks = m.locks;
        t.nativeBars = m.nativeBars;
        if ((m.form >= 0 && m.original) || untuned[i].audio) {
          t.form = m.form >= 0 ? m.form : -1;
          t.original = t.form >= 0 ? m.original : nullptr;
          t.base = untuned[i].audio ? untuned[i].key : m.baseNote;
          t.plain = untuned[i].audio;
          t.mode = untuned[i].modeKey;
          t.shift = untuned[i].delta;
        }
        bytes += 512 + size_t(loops[i]->getNumSamples()) * 8;
        for (auto &extra : {t.original, t.plain})
          if (extra)
            bytes += size_t(extra->getNumSamples()) * 8;
      }
      b.ensureSize(bytes);

      MemoryOutputStream o(b, false);
      o.writeString(cfg.path);
      o.writeBool(cfg.sync);
      for (auto v : cfg.v)
        o.writeInt(v);
      o.writeDouble(cfg.left);
      o.writeDouble(cfg.right);
      o.writeInt(cfg.stretch);
      o.writeInt(-390);
      o.writeInt(cfg.producer);
      o.writeInt(used.producer);
      o.writeInt(projectKey);
      o.writeDouble(manualTempo);
      o.writeInt(sourceID());
      o.writeInt(sources[selected]);
      o.writeInt(cfg.pattern);
      o.writeInt64(cfg.layout);
      o.writeInt(cfg.locks);
      o.writeInt(int(saved.size()));
      o.writeInt(selected);
      o.writeInt(focus);
      o.writeDouble(used.tempo);
      o.writeInt(used.v[1]);
    }
    MemoryOutputStream out(b, true);
    for (auto &t : saved) {
      int n = t.audio->getNumSamples();
      out.writeInt(n);
      out.writeString(t.key);
      out.writeInt(t.source);
      out.writeInt(t.quality);
      out.writeInt(t.producerData);
      out.writeBool(t.star);
      out.writeBool(t.removed);
      t.cuts.write(out);
      out.writeInt64(t.form);
      out.writeInt(t.locks);
      out.writeInt(t.nativeBars);
      out.writeBool(t.form >= 0 || t.plain);
      if (t.form >= 0 || t.plain) {
        out.writeString(t.base);
        out.writeInt(t.mode);
        out.writeInt(t.shift);
        for (auto &extra : {t.original, t.plain}) {
          out.writeInt(extra ? extra->getNumSamples() : 0);
          if (!extra)
            continue;
          out.writeInt64(int64(audioHash(*extra)));
          for (int c = 0; c < 2; c++)
            out.write(extra->getReadPointer(c),
                      size_t(extra->getNumSamples()) * 4);
        }
      }
      out.writeInt64(int64(audioHash(*t.audio)));
      for (int c = 0; c < 2; c++)
        out.write(t.audio->getReadPointer(c), size_t(n) * 4);
    }
    out.writeInt(0x4c4d3335);
  }
  bool readBatch(MemoryInputStream &in, bool modern, bool extended,
                 int producerUsed) {
    if (in.getNumBytesRemaining() < 28)
      return false;
    int count = in.readInt(), index = in.readInt(), slice = in.readInt();
    double tempo = in.readDouble();
    int bars = in.readInt();
    if (count < 0 || count > 32 ||
        (count && (index < 0 || index >= count ||
                   !(tempo >= 30 && tempo <= 400) || bars < 1 || bars > 16)))
      return false;
    std::vector<StoredTake> saved;
    for (int i = 0; i < count; i++) {
      StoredTake t;
      int n = in.readInt();
      if (n < 512 || n > 5644800 || in.getNumBytesRemaining() < 8LL * n + 180)
        return false;
      t.key = in.readString();
      t.source = in.readInt();
      t.quality = in.readInt();
      if (producerUsed >= 0)
        t.producerData = jlimit(0, 104060401, in.readInt());
      t.star = in.readBool();
      t.removed = in.readBool();
      if (t.source < 0 || t.source > 3 || (i == index && t.removed))
        return false;
      t.cuts.read(in, n);
      t.form = modern ? in.readInt64() : in.readInt();
      if (modern)
        t.locks = in.readInt();
      if (extended) {
        t.nativeBars = in.readInt();
        if (t.nativeBars < 0 || t.nativeBars > 16 ||
            (t.nativeBars > 8 && t.nativeBars != 16))
          return false;
      }
      bool extras = extended ? in.readBool() : t.form >= 0;
      if (t.form >= 0 && !extras)
        return false;
      if (extras) {
        if (!modern && bars != 6 && bars != 8)
          return false;
        if (t.form >= BarSequence::tag &&
            !BarSequence::decode(t.form).valid(
                jmin(8, t.nativeBars ? t.nativeBars : bars)))
          return false;
        t.base = in.readString();
        t.mode = in.readInt();
        t.shift = in.readInt();
        if (t.mode < 0 || t.mode > 24 || t.shift < -12 || t.shift > 12)
          return false;
        for (auto extra : {&t.original, &t.plain}) {
          int length = in.readInt();
          if (!length)
            continue;
          if (length < 512 || length > 5644800 ||
              in.getNumBytesRemaining() < 8LL * length + 8)
            return false;
          auto expected = uint64(in.readInt64());
          *extra = std::make_shared<Buf>(2, length);
          for (int c = 0; c < 2; c++)
            in.read((*extra)->getWritePointer(c), length * 4);
          if (audioHash(**extra) != expected)
            return false;
        }
        if (t.form >= 0 ? !t.original : !t.plain)
          return false;
      }
      auto hash = uint64(in.readInt64());
      if (in.getNumBytesRemaining() < 8LL * n)
        return false;
      t.audio = std::make_shared<Buf>(2, n);
      for (int c = 0; c < 2; c++)
        if (in.read(t.audio->getWritePointer(c), n * 4) != n * 4)
          return false;
      if (audioHash(*t.audio) != hash)
        return false;
      saved.push_back(std::move(t));
    }
    if (in.readInt() != 0x4c4d3335)
      return false;
    resetBatch();
    loops.clear();
    silence();
    cursor = 0;
    playing = listening = false;
    for (auto &m : mixState)
      m = {};
    used = cfg;
    used.pattern = 0;
    used.layout = used.locks = 0;
    used.tempo = tempo;
    used.producer = jmax(0, producerUsed);
    used.v[1] = bars;
    used.v[2] = count;
    for (int i = 0; i < count; i++) {
      auto &t = saved[i];
      loops.push_back(t.audio);
      chops[i] = t.cuts;
      keys[i] = t.key;
      sources[i] = t.source;
      stars[i] = t.star;
      dropped[i] = t.removed;
      undo[i] = false;
      auto &m = mixState[i];
      m.gain = auditionGain(*t.audio);
      m.quality = t.quality;
      m.producerData = t.producerData;
      m.form = t.form;
      m.nativeBars = t.nativeBars;
      m.locks = t.locks;
      m.original = t.original;
      m.baseNote = t.base;
      if (t.plain)
        untuned[i] = {t.plain, t.base, t.shift, t.mode};
      m.phrasing.picks = recommend(*t.audio, false, 27);
    }
    selected = count ? index : 0;
    focus = count ? jlimit(0, chops[selected].count - 1, slice) : 0;
    msg = count ? "Lote restaurado" : "Carga un audio para empezar";
    return true;
  }
  void setStateInformation(const void *data, int n) override {
    ScopedLock l(lock);
    MemoryInputStream in(data, n, false);
    if (n < 34)
      return;
    auto old = cfg;
    int keyBefore = projectKey, sourceBefore = sources[0], voiceBefore = vocal;
    double bpmBefore = manualTempo, detectedBefore = detectedBpm;
    bool aiBefore = ai;
    bool batch = false;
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
    cfg.pattern = 0;
    bool modern = false, extended = false;
    int producerUsed = -1;
    cfg.producer = 0;
    cfg.layout = cfg.locks = 0;
    detectedBpm = 0;
    if (in.getNumBytesRemaining() >= 24) {
      auto pos = in.getPosition();
      auto marker = in.readInt();
      if (marker == -210 || marker == -310 || marker == -330 ||
          marker == -350 || marker == -360 || marker == -380 ||
          marker == -390) {
        if (marker == -390) {
          cfg.producer = Producer::valid(in.readInt());
          producerUsed = Producer::valid(in.readInt());
        }
        projectKey = jlimit(0, 24, in.readInt());
        if (marker == -210)
          projectKey = 0;
        double bpm = in.readDouble();
        if (bpm >= 40 && bpm <= 240)
          manualTempo = bpm;
        int src = in.readInt();
        ai = src > 0;
        vocal = jlimit(0, 2, src - 1);
        sources[0] = jlimit(0, 3, in.readInt());
        extended = marker == -380 || marker == -390;
        modern = marker == -360 || extended;
        batch = marker == -350 || modern;
        if (marker == -330 || batch)
          cfg.pattern = jlimit(0, 54, in.readInt());
        if (modern) {
          cfg.layout = in.readInt64();
          cfg.locks = in.readInt();
          if (cfg.layout && !BarSequence::decode(cfg.layout).valid(cfg.v[1]))
            cfg.layout = cfg.locks = 0;
        }
      } else
        in.setPosition(pos);
    }
    if (batch && !readBatch(in, modern, extended, producerUsed)) {
      cfg = old;
      projectKey = keyBefore;
      sources[0] = sourceBefore;
      vocal = voiceBefore;
      manualTempo = bpmBefore;
      detectedBpm = detectedBefore;
      ai = aiBefore;
      msg = "Lote incompleto. Se conserva el anterior.";
      return;
    }
    if (busy)
      cancel = true;
    originalOn = false;
    song.reset();
    duration = 0;
    overview.fill(0);
    info.clear();
    if (batch)
      return;
    if (JucePlugin_IsSynth && in.getNumBytesRemaining() > 16) {
      int samples = in.readInt();
      double tempo = in.readDouble();
      int bars = in.readInt();
      String key = in.readString();
      if (samples > 100 && samples <= 5644800 &&
          in.getNumBytesRemaining() >= 8LL * samples && tempo >= 30 &&
          tempo <= 400 && bars >= 1 && bars <= 8) {
        auto dataBuf = std::make_shared<Buf>(2, samples);
        for (int c = 0; c < 2; c++)
          in.read(dataBuf->getWritePointer(c), samples * 4);
        resetBatch();
        loops = {dataBuf};
        for (auto &m : mixState)
          m = {};
        mixState[0].quality = int(round(describe(*dataBuf).quality));
        mixState[0].phrasing.picks = recommend(*dataBuf, false, 27);
        mixState[0].gain = auditionGain(*dataBuf);
        chops[0].read(in, samples);
        undo[0] = false;
        keys[0] = key;
        selected = 0;
        silence();
        cursor = 0;
        playing = false;
        used = cfg;
        used.pattern = 0;
        used.layout = used.locks = 0;
        used.tempo = tempo;
        used.v[1] = bars;
        used.v[2] = 1;
        msg = "Instrumento restaurado";
      }
    }
  }
};
#include "Language.h"
struct Skin : LookAndFeel_V4 {
  Language lang;
  void drawButtonText(Graphics &g, TextButton &b, bool over,
                      bool down) override {
    int icon = int(b.getProperties().getWithDefault("transport", 0));
    if (icon) {
      Graphics::ScopedSaveState save(g);
      bool source = icon == 9;
      bool stop =
          icon == 5 || (source && b.getButtonText() == "Parar original");
      bool pause = icon == 3 && b.getButtonText() == "Pausa";
      auto colour = b.findColour(TextButton::textColourOffId)
                        .withMultipliedAlpha(b.isEnabled() ? 1.f : .46f);
      auto label = lang.text(b.getButtonText());
      float dx = b.getWidth() * .5f,
            dy = b.getHeight() * .5f + (down ? 1.f : -1.f);
      if (source) {
        g.setFont(face(15, true));
        g.setColour(colour);
        int w = lang.english ? 85 : 121;
        dx = (b.getWidth() - w - 24) * .5f + 6;
        g.drawFittedText(label, int(dx) + 16, down ? 1 : -1, w + 4,
                         b.getHeight(), Justification::centredLeft, 1, .85f);
      }
      g.addTransform(AffineTransform::scale(icon == 2 ? -1.f
                                            : source  ? .83f
                                                      : 1.f,
                                            source ? .83f : 1.f)
                         .translated(dx, dy));

      g.setColour(colour);
      if (stop) {
        g.fillRoundedRectangle(-6.5f, -6.5f, 13, 13, 3);
        return;
      }
      if (pause) {
        for (int i : {-1, 1})
          g.fillRoundedRectangle(4.5f * i - 2.5f, -8, 5, 16, 1.8f);
        return;
      }
      if (icon == 2 || icon == 4) {

        g.fillRoundedRectangle(4.5f, -6.7f, 2.4f, 13.4f, 1.2f);
        Path arrow;
        arrow.addTriangle(-6.5f, -7, 4, 0, -6.5f, 7);
        g.fillPath(arrow.createPathWithRoundedCorners(1.7f));
        return;
      }
      Path play;
      play.addTriangle(-6.5f, -10, 10, 0, -6.5f, 10);
      g.fillPath(play.createPathWithRoundedCorners(2.4f));
      return;
    }

    g.setFont(face(15, true));
    g.setColour(b.findColour(b.getToggleState() ? TextButton::textColourOnId
                                                : TextButton::textColourOffId)
                    .withMultipliedAlpha(b.isEnabled() ? 1.f : .46f));
    g.drawFittedText(lang.text(b.getButtonText()),
                     b.getLocalBounds().reduced(3, 1), Justification::centred,
                     1, .75f);
  }
  void drawTooltip(Graphics &g, const String &t, int w, int h) override {
    LookAndFeel_V4::drawTooltip(g, lang.text(t), w, h);
  }
  Rectangle<int> getTooltipBounds(const String &t, Point<int> pt,
                                  Rectangle<int> area) override {
    return LookAndFeel_V4::getTooltipBounds(lang.text(t), pt, area);
  }

  Colour hot{0xffcefc69}, ink{0xff141619}, paper{0xfff4f4f1}, mint{0xffac9bff};
  Font face(float z, bool bold = false) {
    return Font(FontOptions("Segoe UI", z, bold ? Font::bold : Font::plain));
  }
  void drawButtonBackground(Graphics &g, Button &b, const Colour &c, bool over,
                            bool down) override {
    auto colour = (down   ? c.darker(.16f)
                   : over ? c.brighter(.12f)
                          : c)
                      .withMultipliedAlpha(b.isEnabled() ? 1.f : .46f);
    auto box = b.getLocalBounds().toFloat();
    g.setColour(colour.darker(.48f));
    g.fillRoundedRectangle(box, 7);
    if (down)
      box.removeFromTop(2);
    else
      box.removeFromBottom(2);
    g.setGradientFill(ColourGradient(colour.brighter(.09f), 0, 0,
                                     colour.darker(.045f), 0, box.getHeight(),
                                     false));
    g.fillRoundedRectangle(box, 7);
    g.setColour(Colours::white.withAlpha(over ? .22f : .1f));
    g.drawRoundedRectangle(box.reduced(.6f), 7, 1);
  }
  Font getTextButtonFont(TextButton &, int) override { return face(15, true); }
  void drawRotarySlider(Graphics &g, int x, int y, int w, int h, float value,
                        float a, float b, Slider &) override {
    float r = jmin(w, h) * .43f, cx = x + .5f * w, cy = y + .5f * h,
          end = a + value * (b - a);
    g.setColour(Colour(0xff101019));
    g.fillEllipse(cx - r, cy - r, 2 * r, 2 * r);
    for (int k = 0; k < 2; k++) {
      Path arc;
      arc.addCentredArc(cx, cy, r, r, 0, a, k ? end : b, true);
      g.setColour(k ? hot : Colour(0xff45455b));
      g.strokePath(arc, PathStrokeType(4, PathStrokeType::curved,
                                       PathStrokeType::rounded));
    }
    g.setColour(mint);
    g.fillEllipse(cx - 3, cy - 3, 6, 6);
    g.setColour(paper);
    g.drawLine(cx + .36f * r * sinf(end), cy - .36f * r * cosf(end),
               cx + .79f * r * sinf(end), cy - .79f * r * cosf(end), 2.6f);
  }
  void drawLinearSlider(Graphics &g, int x, int y, int w, int h, float pos,
                        float, float, Slider::SliderStyle, Slider &s) override {
    float mid = y + h * .5f;
    auto col = s.findColour(Slider::trackColourId)
                   .withMultipliedAlpha(s.isEnabled() ? 1.f : .28f);
    g.setColour(Colour(0xff42464d));
    g.fillRoundedRectangle(float(x), mid - 2, float(w), 4, 2);
    g.setColour(col);
    g.fillRoundedRectangle(float(x), mid - 2, jmax(0.f, pos - x), 4, 2);
    g.setColour(Colours::black.withAlpha(.42f));
    g.fillEllipse(pos - 8, mid - 6, 16, 16);
    ColourGradient knob(Colour(0xff777b93), pos - 4, mid - 7,
                        Colour(0xff131320), pos + 4, mid + 7, false);
    knob.addColour(.37, Colour(0xff414357));
    g.setGradientFill(knob);
    g.fillEllipse(pos - 8, mid - 8, 16, 16);
    g.setColour(col);
    g.drawEllipse(pos - 6, mid - 6, 12, 12, 1.4f);
    g.fillRoundedRectangle(pos - 1, mid - 4, 2, 6, 1);
  }
};
#include "Composition.h"

class Panel : public Component, public FileDragAndDropTarget, private Timer {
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
    return jlimit(0, p.loops[p.selected]->getNumSamples() - 1,
                  int((origin + (x - 44) / (825. * zoom)) *
                      p.loops[p.selected]->getNumSamples()));
  }
  int nearest(int x) {
    auto &m = p.chops[p.selected];
    for (int i = 1; i < m.count; i++)
      if (std::abs(44 +
                   825. * zoom * (double(m.at[i]) / m.at[m.count] - origin) -
                   x) < 7)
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
    xml.setAttribute("producer", p.cfg.producer);
    xml.setAttribute("pattern", p.cfg.pattern);
    xml.setAttribute("layout", String(p.cfg.layout));
    xml.setAttribute("locks", p.cfg.locks);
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
    {
      ScopedLock l(p.lock);
      p.cfg.producer = Producer::valid(xml->getIntAttribute("producer"));
      p.cfg.pattern = jlimit(0, 54, xml->getIntAttribute("pattern", 0));
      p.cfg.layout = xml->getStringAttribute("layout").getLargeIntValue();
      p.cfg.locks = xml->getIntAttribute("locks");
      previous = 0;
      if (!BarSequence::decode(p.cfg.layout).valid(p.cfg.v[1]))
        p.cfg.layout = p.cfg.locks = 0;
    }
    timeScale.setValue(xml->getIntAttribute("stretch", 100),
                       sendNotificationSync);
    presets.setSelectedId(0, dontSendNotification);
  }
  TextButton lot{"Lote"}, activeList{"Activas"}, topList{"Favoritas"},
      trash{"Papelera"}, drop{"Descartar"}, restoreAll{"Recuperar todas"};
  int lotFilter = 0, lastBatch = -1;
  bool openAfterGenerate = false;
  std::weak_ptr<Buf> previousTake;
  void switchList(int type) {
    ScopedLock l(p.lock);
    lotFilter = type;
    int j = 0;
    for (auto *b : {&activeList, &topList, &trash}) {
      bool on = j++ == type;
      b->setColour(TextButton::buttonColourId,
                   on ? skin.mint : Colour(0xff343447));
      b->setColour(TextButton::textColourOffId, on ? skin.ink : skin.paper);
    }
    if (type == 1 && !p.stars[p.selected])
      p.stepLoop(1, true);
    restoreAll.setVisible(tabNow == 5 && type == 2);
    drop.setVisible(tabNow == 5 && type != 2);
  }
  int visibleIndex(int cell) {
    for (int i = 0; i < (int)p.loops.size(); i++) {
      if (lotFilter == 2 ? !p.dropped[i]
                         : p.dropped[i] || (lotFilter == 1 && !p.stars[i]))
        continue;
      if (cell-- == 0)
        return i;
    }
    return -1;
  }
  void changeStar() {
    ScopedLock l(p.lock);
    if (p.busy || p.loops.empty())
      return;
    if (p.stars[p.selected]) {
      p.stars[p.selected] = false;
      if (lotFilter == 1)
        p.stepLoop(1, true);
      p.msg = "Sin marca. El WAV sigue en el banco.";
    } else
      p.archive();
  }
  void lotSetup() {
    for (auto *b : {&lot, &activeList, &topList, &trash, &drop, &restoreAll}) {
      addAndMakeVisible(b);
      b->setColour(TextButton::buttonColourId, Colour(0xff363648));
      b->setColour(TextButton::textColourOffId, skin.paper);
    }
    basic.setBounds(194, 23, 54, 34);
    lot.setBounds(251, 23, 48, 34);
    advanced.setBounds(302, 23, 66, 34);
    view.setBounds(371, 23, 55, 34);
    fxTab.setBounds(429, 23, 38, 34);
    bankTab.setBounds(470, 23, 57, 34);
    lot.onClick = [this] { page(5); };
    activeList.setBounds(44, 427, 112, 30);
    topList.setBounds(164, 427, 112, 30);
    trash.setBounds(284, 427, 112, 30);
    drop.setBounds(404, 427, 149, 30);
    restoreAll.setBounds(404, 427, 149, 30);
    activeList.onClick = [this] { switchList(0); };
    topList.onClick = [this] { switchList(1); };
    trash.onClick = [this] { switchList(2); };
    drop.onClick = [this] { p.discard(p.selected); };
    restoreAll.onClick = [this] {
      ScopedLock l(p.lock);
      p.dropped.fill(false);
      switchList(0);
    };
  }

  int tabNow = 0;
  TextButton fxTab{"FX"}, bankTab{"Banco"}, applyFX{"Aplicar FX"},
      compareFX{"Original"}, resetFX{"A cero"}, throwMidi{"MIDI"},
      flip{"Reversa"}, less{"-"}, more{"+"}, openTake{"Abrir toma"},
      folderBtn{"Carpeta"}, storeTake{"Guardar WAV + cortes"};
  Slider rack[8], note, pitch, volume, sensitivity;
  ComboBox behaviour, takeList;
  TextEditor takeName;
  Array<File> takes;
  int seenBank = -1;
  float zoom = 1, origin = 0, level[2]{};
  StringArray rackNames{
      "Half Time", "Vinilo", "Cinta",  "Wow",
      "Reverb",    "Delay",  "Filtro", String::fromUTF8("Estéreo")};
  String noteName(int n) const {
    static StringArray nn{"C",  "C#", "D",  "D#", "E",  "F",
                          "F#", "G",  "G#", "A",  "A#", "B"};
    return nn[n % 12] + String(n / 12);
  }
  void refreshBank() {
    auto dir = p.bank();
    takes = dir.findChildFiles(File::findFiles, false, "*.wav");
    takes.sort();
    takeList.clear(dontSendNotification);
    for (int j = 0; j < takes.size(); j++)
      takeList.addItem(takes[j].getFileNameWithoutExtension(), j + 1);
    if (!takes.isEmpty())
      takeList.setSelectedId(1, dontSendNotification);
    seenBank = p.bankVersion.load();
  }
  void visible3() {
    for (auto &k : rack)
      k.setVisible(tabNow == 3);
    for (auto *b : {&applyFX, &resetFX, &compareFX})
      b->setVisible(tabNow == 3);
    for (Component *c : std::array<Component *, 9>{
             &note, &pitch, &volume, &sensitivity, &behaviour, &flip,
             &throwMidi, &less, &more})
      c->setVisible(studio);
    for (Component *c : std::array<Component *, 9>{
             &openTake, &storeTake, &takeList, &takeName, &folderBtn,
             &presetName, &storeBtn, &userList, &timeScale})
      c->setVisible(tabNow == 4);
    if (tabNow == 4) {
      refreshBank();
      listPresets();
    }
  }
  void zoomBy(float amount, float frac) {
    float start = origin + frac / zoom;
    zoom = jlimit(1.f, 12.f, zoom * amount);
    origin = jlimit(0.f, jmax(0.f, 1.f - 1 / zoom), start - frac / zoom);
  }
  void mouseWheelMove(const MouseEvent &e,
                      const MouseWheelDetails &w) override {
    if (studio && e.y >= 216 && e.y <= 292)
      zoomBy(w.deltaY > 0 ? 1.35f : 1 / 1.35f,
             jlimit(0.f, 1.f, (e.x - 44) / 825.f));
  }
  void setup3() {
    for (auto *b :
         {&fxTab, &bankTab, &applyFX, &compareFX, &resetFX, &throwMidi, &flip,
          &less, &more, &openTake, &folderBtn, &storeTake}) {
      addAndMakeVisible(b);
      bool primary = b == &applyFX || b == &storeTake;
      b->setColour(TextButton::buttonColourId,
                   primary ? skin.hot : Colour(0xff393849));
      b->setColour(TextButton::textColourOffId,
                   primary ? skin.ink : skin.paper);
    }
    basic.setButtonText("Crear");
    view.setButtonText("Piano");
    basic.setBounds(202, 23, 61, 34);
    advanced.setBounds(266, 23, 72, 34);
    view.setBounds(341, 23, 61, 34);
    fxTab.setBounds(405, 23, 44, 34);
    bankTab.setBounds(452, 23, 68, 34);
    fxTab.onClick = [this] { page(3); };
    bankTab.onClick = [this] { page(tabNow == 4 ? 5 : 4); };
    StringArray tipsFX{
        "Mezcla la primera mitad a velocidad media, una octava por debajo.",
        "Ruido y chasquidos suaves de disco.",
        String::fromUTF8("Saturación gradual para dar cuerpo."),
        String::fromUTF8("Pequeñas oscilaciones de velocidad y afinación."),
        String::fromUTF8("Añade espacio con una cola que envuelve el loop."),
        String::fromUTF8("Repeticiones estéreo a corchea con puntillo."),
        "Recorta agudos de forma progresiva.",
        String::fromUTF8("Amplía la diferencia entre canales. Un archivo mono "
                         "permanece centrado.")};
    for (int i = 0; i < 8; i++) {
      auto &k = rack[i];
      addAndMakeVisible(k);
      k.setRange(0, 100, 1);
      k.setDoubleClickReturnValue(true, 0);
      k.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
      k.setTextBoxStyle(Slider::TextBoxBelow, false, 61, 21);
      k.setTextValueSuffix(" %");
      k.setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack);
      k.setBounds(42 + i * 105, 484, 88, 93);
      k.setName(rackNames[i]);
      k.setTooltip(tipsFX[i]);
    }
    applyFX.setBounds(700, 589, 164, 34);
    compareFX.setBounds(539, 589, 150, 34);
    resetFX.setBounds(429, 589, 99, 34);
    applyFX.onClick = [this] {
      Rack r;
      for (int j = 0; j < 8; j++)
        r[j] = int(rack[j].getValue());
      p.applyRack(r);
    };
    compareFX.onClick = [this] { p.compare(); };
    resetFX.onClick = [this] {
      for (auto &k : rack)
        k.setValue(0, dontSendNotification);
    };
    for (auto *k : {&note, &pitch, &volume, &sensitivity}) {
      addAndMakeVisible(k);
      k->setSliderStyle(Slider::LinearHorizontal);
      k->setTextBoxStyle(Slider::TextBoxRight, false, 48, 25);
      k->setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack);
      k->setColour(Slider::trackColourId, skin.mint);
    }
    sensitivity.setRange(0, 100, 1);
    sensitivity.setValue(75);
    sensitivity.setBounds(610, 559, 257, 26);
    sensitivity.setTooltip("Aumenta la zona en la que Auto busca cada ataque.");
    note.setRange(0, 127, 1);
    pitch.setRange(-12, 12, 1);
    volume.setRange(0, 150, 1);
    note.setBounds(613, 461, 254, 26);
    pitch.setBounds(613, 492, 254, 26);
    volume.setBounds(613, 524, 254, 26);
    pitch.setDoubleClickReturnValue(true, 0);
    volume.setDoubleClickReturnValue(true, 100);
    note.setTooltip(String::fromUTF8(
        "Número MIDI del corte. Si está ocupado intercambia las notas."));
    for (auto *k : {&note, &pitch, &volume}) {
      k->onDragStart = [this] {
        ScopedLock l(p.lock);
        if (!p.loops.empty())
          p.remember();
      };
      k->onValueChange = [this, k] {
        ScopedLock l(p.lock);
        if (p.loops.empty())
          return;
        auto &c = p.chops[p.selected];
        int i = jlimit(0, c.count - 1, p.focus);
        int x = int(k->getValue());
        if (!k->isMouseButtonDown())
          p.remember();
        if (k == &note)
          c.assign(i, x);
        else if (k == &pitch)
          c.settings[i].pitch = x;
        else
          c.settings[i].level = x;
      };
    }
    addAndMakeVisible(behaviour);
    behaviour.addItemList({"Gate", "One Shot", "Choke", "Teclado"}, 1);
    behaviour.setBounds(509, 426, 114, 30);
    behaviour.setTooltip(String::fromUTF8(
        "Teclado afina un corte en cada tecla. Gate sigue la pulsación. One "
        "Shot reproduce el corte completo. Choke corta la nota anterior."));
    behaviour.onChange = [this] {
      ScopedLock l(p.lock);
      if (p.loops.empty())
        return;
      p.remember();
      p.silence();
      p.chops[p.selected].mode = behaviour.getSelectedId() - 1;
    };
    flip.setBounds(631, 426, 114, 30);
    throwMidi.setBounds(753, 426, 114, 30);
    flip.onClick = [this] {
      ScopedLock l(p.lock);
      if (p.loops.empty())
        return;
      p.remember();
      auto &c = p.chops[p.selected];
      auto &r = c.settings[jlimit(0, c.count - 1, p.focus)].reverse;
      r = !r;
    };
    throwMidi.setTooltip("Exporta una secuencia MIDI de los cortes en orden.");
    throwMidi.onClick = [this] {
      chooser = std::make_unique<FileChooser>(
          skin.lang.text("Guardar secuencia MIDI"),
          File::getSpecialLocation(File::userMusicDirectory)
              .getChildFile("LOOPS MAKER.mid"),
          "*.mid");
      chooser->launchAsync(
          FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles,
          [this](const FileChooser &fc) {
            auto file = fc.getResult();
            if (file == File())
              return;
            file = file.withFileExtension("mid").getNonexistentSibling();
            ScopedLock l(p.lock);
            if (!p.loops.empty())
              p.msg = p.midiFile(file) ? "MIDI guardado: " + file.getFileName()
                                       : "No se pudo guardar";
          });
    };
    autoBtn.setBounds(509, 593, 103, 30);
    uniform.setBounds(619, 593, 110, 30);
    undoBtn.setBounds(737, 593, 131, 30);
    less.setBounds(385, 426, 32, 28);
    more.setBounds(424, 426, 32, 28);
    for (auto *b : {&less, &more})
      b->onClick = [this, b] {
        ScopedLock l(p.lock);
        if (p.loops.empty())
          return;
        auto &m = p.chops[p.selected];
        int i = jlimit(0, m.count - 1, p.focus);
        zoom = jlimit(1.f, 12.f, zoom * (b == &more ? 1.6f : .625f));
        origin = jlimit(0.f, 1 - 1 / zoom,
                        float(m.at[i] + m.at[i + 1]) / (2 * m.at[m.count]) -
                            .5f / zoom);
      };
    addAndMakeVisible(takeName);
    addAndMakeVisible(takeList);
    takeList.setTextWhenNothingSelected("Marca una estrella para empezar");
    takeName.setTextToShowWhenEmpty("Nombre de la nueva toma",
                                    Colours::lightgrey);
    takeName.setBounds(45, 473, 381, 32);
    storeTake.setBounds(45, 514, 381, 33);
    takeList.setBounds(45, 557, 381, 30);
    openTake.setBounds(45, 596, 240, 30);
    folderBtn.setBounds(293, 596, 133, 30);
    openTake.setTooltip("Sustituye el lote por el favorito guardado.");
    storeTake.onClick = [this] { p.archive(takeName.getText()); };
    openTake.onClick = [this] {
      int k = takeList.getSelectedItemIndex();
      if (k >= 0 && k < takes.size())
        p.recallTake(takes[k]);
    };
    folderBtn.onClick = [this] {
      auto dir = p.bank();
      if (dir.createDirectory().wasOk())
        dir.startAsProcess();
    };
    timeScale.setBounds(597, 468, 267, 32);
  }
  void update3(bool ready) {
    for (auto *b : {&applyFX, &storeTake, &throwMidi, &flip, &less, &more})
      b->setEnabled(ready);
    for (auto *k : {&note, &pitch, &volume})
      k->setEnabled(ready);
    behaviour.setEnabled(ready);
    if (tabNow == 4 && seenBank != p.bankVersion.load())
      refreshBank();
    openTake.setEnabled(!p.busy && !takes.isEmpty());
    auto &m = p.chops[p.selected];
    int i = jlimit(0, m.count - 1, p.focus);
    auto &e = m.settings[i];
    if (!note.isMouseButtonDown())
      note.setValue(m.mode == 3 ? 60 : e.note, dontSendNotification);
    note.setEnabled(ready && m.mode != 3);
    if (!volume.isMouseButtonDown())
      volume.setValue(e.level, dontSendNotification);
    if (!pitch.isMouseButtonDown())
      pitch.setValue(e.pitch, dontSendNotification);
    behaviour.setSelectedId(m.mode + 1, dontSendNotification);
    flip.setButtonText(e.reverse ? "Reversa ON" : "Reversa");
    auto &fx = p.mixState[p.selected];
    compareFX.setEnabled(ready && fx.wet != nullptr);
    compareFX.setButtonText(fx.bypass ? "Escuchar FX" : "Original");
    level[0] = jmax(p.meterL.load(), level[0] * .86f);
    level[1] = jmax(p.meterR.load(), level[1] * .86f);
  }

  TextButton sixButtons[2];
  ComboBox bars8[8];
  std::array<int, 4> sixPicks(bool eight) const {
    BarSequence first, second, third, fourth;
    if (eight) {
      first = BarSequence::expand(true);
      second = BarSequence::expand(false);
      third = first;
      fourth = first;
      third.bar = {0, 1, 2, 8, 3, 4, 5, 8};
      fourth.bar = {0, 1, 0, 2, 3, 4, 3, 5};
    } else {
      first.bar = {0, 1, 0, 3, 4, 5};
      second.bar = {0, 8, 2, 3, 8, 5};
      third.bar = {3, 4, 5, 0, 1, 2};
      fourth.bar = {0, 1, 2, 0, 1, 5};
    }
    return {first.encode(), second.encode(), third.encode(), fourth.encode()};
  }
  void setSixLength(int n) {
    ScopedLock l(p.lock);
    if (p.busy || p.loops.empty() || p.used.v[1] != 6)
      return;
    auto q = p.sequence(p.selected);
    if (q.count != n)
      p.tryForm(q.resized(n).encode());
  }

  int currentEight() const {
    int id = displayCode();
    return id >= eightFlag ? id : expandPairs(id);
  }
  TextButton boxes{"Patrones"}, backForm{"Original"}, cells[16], picks[4];
  struct Dice : TextButton {
    void paintButton(Graphics &g, bool over, bool down) override {
      g.setColour(Colour(over ? 0xffcefc69 : 0xffac9bff));
      g.fillRoundedRectangle(getLocalBounds().toFloat(), 7);
      g.setColour(Colour(0xff141619));
      g.drawRoundedRectangle(15, 8, 20, 20, 4, 2);
      for (int j : {0, 2, 4, 6, 8})
        g.fillEllipse(18.5f + (j % 3) * 5, 11.5f + (j / 3) * 5, 3, 3);
      g.setFont(Font(FontOptions("Segoe UI", 15, Font::bold)));
      g.drawText(getButtonText(), 42, 0, 105, 36, Justification::centred,
                 false);
    }
  } dice;
  int choiceId(int id, bool eight) const {
    return eight && id >= 0 && id < 256 ? expandPairs(id) : id;
  }
  void shufflePicks() {
    ScopedLock l(p.lock);
    if (p.busy || p.loops.empty())
      return;
    auto &m = p.mixState[p.selected];
    auto &plan = m.phrasing;
    bool eight = p.used.v[1] == 8 && !plan.three;
    auto previous = plan.picks;
    for (auto &v : previous)
      v = choiceId(v, eight);
    auto &rng = Random::getSystemRandom();
    for (int j = 0; j < 4; j++) {
      int code;
      do {
        if (p.used.v[1] == 6) {
          BarSequence q;
          q.count = p.takeBars(p.selected);
          int k = 0;
          for (int i = 0; i < 6; i++) {
            q.bar[k++] = (i + rng.nextInt(6)) % 6;
            if (q.count == 8 && (i == 0 || i == 3)) {
              q.bar[k] = rng.nextBool() ? 8 : q.bar[k - 1];
              k++;
            }
          }
          code = q.encode();
        } else if (plan.three)
          code = 1 + rng.nextInt(54);
        else {
          int count = eight ? 8 : 4;
          int letters[] = {0, 1, 2, 3, 4, 5, 6, 7};
          for (int i = count - 1; i > 0; --i)
            std::swap(letters[i], letters[rng.nextInt(i + 1)]);
          if (j % 2)
            letters[count - 1] = letters[0];
          code = eight ? 1 : 0;
          for (int i = 0; i < count; i++)
            code = code * count + letters[i];
        }
      } while (std::find(previous.begin(), previous.end(), code) !=
                   previous.end() ||
               std::find(plan.picks.begin(), plan.picks.begin() + j, code) !=
                   plan.picks.begin() + j ||
               (plan.three ? (code == plan.originalId || -1 - code == m.form)
                           : code == (eight ? currentEight() : displayCode())));
      plan.picks[j] = code;
    }
    syncBoxes();
    repaint();
  }

  int lastPage = 1;
  int displayCode() const {
    auto &m = p.mixState[p.selected];
    if (m.form >= 0)
      return m.form;
    if (!m.phrasing.three)
      return 27;
    auto plan = patternFor(m.form == -1 ? m.phrasing.originalId : -1 - m.form);
    int code = 0;
    for (int j = 0; j < plan.count(); j++)
      for (int k = 0; k < plan.width(j); ++k)
        code = code * 4 + plan.order[j];
    return code;
  }
  void setupBoxes() {
    for (int i = 0; i < 2; i++) {
      auto &button = sixButtons[i];
      addChildComponent(button);
      button.setBounds(425 + 158 * i, 426, 151, 29);
      button.setButtonText(i ? "8 compases" : "6 compases");
      button.onClick = [this, i] { setSixLength(i ? 8 : 6); };
    }
    for (int i = 0; i < 8; i++) {
      auto &b = bars8[i];
      addChildComponent(b);
      b.setBounds(44 + i * 105, 488, 90, 38);
      for (int j = 0; j < 8; j++)
        b.addItem(String::charToString('A' + j), j + 1);
      b.setColour(ComboBox::backgroundColourId, Colour(0xff343447));
      b.setColour(ComboBox::textColourId, skin.hot);
      b.setColour(ComboBox::outlineColourId, Colours::transparentBlack);
      b.onChange = [this, i] {
        ScopedLock l(p.lock);
        int k = bars8[i].getSelectedId() - 1;
        if (k < 0 || p.busy || p.loops.empty() ||
            (p.used.v[1] != 8 && p.used.v[1] != 6))
          return;
        auto q = p.sequence(p.selected);
        if (i >= q.count || q.bar[i] == k)
          return;
        q.bar[i] = k;
        p.tryForm(q.encode());
      };
    }
    addChildComponent(dice);
    dice.setBounds(712, 565, 157, 36);
    dice.onClick = [this] { shufflePicks(); };
    addAndMakeVisible(boxes);
    boxes.setBounds(425, 96, 132, 34);
    boxes.setColour(TextButton::buttonColourId, skin.mint);
    boxes.setColour(TextButton::textColourOffId, skin.ink);
    boxes.setTooltip("Reordena esta toma sin regenerar el lote.");
    boxes.onClick = [this] {
      if (tabNow == 6)
        page(lastPage);
      else {
        lastPage = tabNow;
        page(6);
      }
    };
    addChildComponent(backForm);
    backForm.setBounds(747, 426, 121, 29);
    backForm.onClick = [this] { p.tryForm(-1); };
    for (int j = 0; j < 16; ++j) {
      auto &b = cells[j];
      addChildComponent(b);
      b.setButtonText(String::charToString(juce_wchar('A' + j % 4)));
      b.onClick = [this, j] {
        ScopedLock l(p.lock);
        if (p.busy || p.loops.empty())
          return;
        int shift = (3 - j / 4) * 2;
        p.tryForm((displayCode() & ~(3 << shift)) | ((j % 4) << shift));
      };
    }
    for (int j = 0; j < 4; ++j) {
      auto &b = picks[j];
      addChildComponent(b);
      b.setBounds(44 + j * 167, 565, 157, 36);
      b.onClick = [this, j] {
        ScopedLock l(p.lock);
        if (p.busy || p.loops.empty())
          return;
        auto &plan = p.mixState[p.selected].phrasing;
        int id = plan.picks[j];
        p.tryForm(plan.three         ? -1 - id
                  : p.used.v[1] == 8 ? choiceId(id, true)
                                     : id);
      };
    }
  }
  Composer composer;
  int64 previous = 0;
  int prevLocks = 0;
  void syncComposer() {
    bool full = tabNow == 6, visible = showShape() || full;
    composer.setVisible(visible);
    if (!visible)
      return;
    ScopedLock l(p.lock);
    int n = full ? p.letters(p.selected) : p.cfg.v[1];
    if (n < 1 || n > 8) {
      composer.setVisible(false);
      return;
    }
    auto &m = p.mixState[p.selected];
    auto a = full ? p.sequence(p.selected) : BarSequence::decode(p.cfg.layout);
    if (!full && (!p.cfg.layout || !a.valid(n))) {
      a = BarSequence::recipe(n, n);
      if (n == 3 && p.cfg.pattern) {
        auto f = patternFor(p.cfg.pattern);
        a.count = 4;
        int pos = 0;
        for (int k = 0; k < f.count(); k++)
          for (int j = 0; j < f.width(k); j++)
            a.bar[pos++] = j ? 8 : f.order[k];
      }
    }
    composer.setEnabled(
        !p.busy && (!full || (!p.loops.empty() && !p.dropped[p.selected])));
    composer.setBounds(full ? 25 : 467, 416, full ? 864 : 422, 222);
    int current =
        full && p.playing && !p.loops.empty()
            ? int(p.cursor * a.count / p.loops[p.selected]->getNumSamples())
            : -1;
    if (current != composer.active) {
      composer.active = current;
      composer.repaint();
    }
    composer.canUndo = full ? !m.past.empty() : previous != 0;
    composer.canRedo = full && !m.future.empty();
    if (full && !p.loops.empty() && !p.busy)
      composer.analyseJoins(m.original ? m.original : p.loops[p.selected], n);
    composer.sync(n, a, full ? m.locks : p.cfg.locks, full, skin.lang.english);
  }
  void setupComposer() {
    addChildComponent(composer);
    composer.preview = [this](BarSequence q) { p.previewPattern(q); };
    composer.endPreview = [this] { p.cancelPreview(); };
    composer.fx = [this](int j) { openTools(j); };
    composer.more = [this] { showPatterns(); };
    composer.edit = [this](BarSequence q, int locks) {
      ScopedLock l(p.lock);
      if (p.busy)
        return;
      if (tabNow == 6) {
        auto &m = p.mixState[p.selected];
        m.locks = locks;
        if (q.pack() != p.sequence(p.selected).pack())
          p.tryForm(q.pack());
      } else {
        previous = composer.q.pack();
        prevLocks = p.cfg.locks;
        p.cfg.layout = q.pack();
        p.cfg.pattern = 0;
        p.cfg.locks = locks;
        p.msg = String(q.count) + (skin.lang.english ? " bars" : " compases");
      }
      syncComposer();
      repaint();
    };
    composer.redo = [this] { p.navigatePattern(true); };
    composer.undo = [this] {
      ScopedLock l(p.lock);
      if (p.busy)
        return;
      if (tabNow == 6)
        p.navigatePattern(false);
      else if (previous)
        composer.edit(BarSequence::decode(previous), prevLocks);
    };
    composer.reset = [this] {
      ScopedLock l(p.lock);
      if (p.busy)
        return;
      if (tabNow == 6) {
        p.mixState[p.selected].locks = 0;
        p.tryForm(-1);
      } else {
        composer.edit(BarSequence::recipe(composer.n, composer.n), 0);
        p.cfg.layout = 0;
      }
    };
  }
  void syncBoxes() {
    ScopedLock l(p.lock);
    boxes.setVisible(!p.loops.empty() && tabNow != 6 && p.used.v[1] <= 8);
    boxes.setButtonText("Patrones");
    boxes.setEnabled(!p.busy);
    auto &plan = p.mixState[p.selected].phrasing;
    if (p.used.v[1] == 6 && plan.picks[0] < BarSequence::tag)
      plan.picks = sixPicks(p.takeBars(p.selected) == 8);
    syncComposer();
  }
  void page(int tab) {
    p.cancelPreview();
    tabNow = tab;
    syncBoxes();
    bankTab.setVisible(tab == 5 || tab == 4);
    bankTab.setButtonText(tab == 4 ? "Volver al lote" : "Mis guardados");

    buttons[1].setTooltip(tab == 5
                              ? "Avanza y escucha sin cambiar el lote. Para "
                                "generar, vuelve a Crear."
                              : "Crea un lote nuevo y sustituye el actual.");
    for (auto *b : {&activeList, &topList, &trash, &drop, &restoreAll})
      b->setVisible(tab == 5);
    if (tab == 5)
      switchList(0);
    else
      lotFilter = 0;
    easy = tab == 0;
    studio = tab == 2;
    for (auto *b : {&autoBtn, &uniform, &undoBtn})
      b->setVisible(studio);
    int i = 0;
    for (auto *item : {&basic, &advanced, &view, &fxTab, &bankTab, &lot}) {
      bool current = (item == &basic ? tab == 1
                      : item == &lot ? tab >= 4
                                     : i == tab);
      ++i;
      item->setColour(TextButton::buttonColourId,
                      current ? skin.mint : Colour(0xff2b2b3c));
      item->setColour(TextButton::textColourOffId,
                      current ? skin.ink : skin.paper);
    }
    for (int j = 0; j < 8; j++) {
      knobs[j].setVisible(tab < 2 && (!easy || j == 1 || j == 2));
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
    visible3();
    knobs[3].setVisible(tab == 1 && !p.projectKey);
    syncShape();
    syncProducer();
    presets.setVisible(tab < 2);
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

  // Cache a lit, orthographic rendering of the two interlocking toruses.
  static Image makeEmblem() {
    constexpr int size = 144;
    Image result(Image::ARGB, size, size, true);
    Image::BitmapData target(result, Image::BitmapData::writeOnly);
    auto sdf = [](float x, float y, float z, int k) {
      float a = .83f * x - .55776f * y + (k ? -.43f : .43f),
            b = .55776f * x + .83f * y;
      float u = .707107f * (b + (k ? z : -z)),
            v = .707107f * (z + (k ? -b : b));
      float d = std::sqrt(a * a + u * u) - .73f;
      return std::sqrt(d * d + v * v) - .185f;
    };
    for (int j = 0; j < size; j++)
      for (int i = 0; i < size; i++) {
        float x = (i + .5f - size * .5f) * 2.65f / size,
              y = (j + .5f - size * .5f) * 2.65f / size, z = 1.2f;
        for (int step = 0; step < 54 && z > -1.2f; step++) {
          float a = sdf(x, y, z, 0), b = sdf(x, y, z, 1), distance = jmin(a, b);
          if (distance > .001f) {
            z -= distance;
            continue;
          }
          int k = b < a;
          float e = .001f;
          float nx = (sdf(x + e, y, z, k) - distance) / e,
                ny = (sdf(x, y + e, z, k) - distance) / e,
                nz = (sdf(x, y, z + e, k) - distance) / e;
          float light = jlimit(
              0.f, 1.f, .49f + .56f * (-.42f * nx - .67f * ny + .60f * nz));
          float spec = std::pow(
              jlimit(0.f, 1.f, -.23f * nx - .38f * ny + .895f * nz), 21.f);
          float rim = .22f * std::pow(1 - jlimit(0.f, 1.f, nz), 2.f);
          float ao = jlimit(.55f, 1.f, .55f + 2.7f * jmax(a, b));
          Colour c = k ? Colour(0xffad98ff) : Colour(0xffceff60);
          target.setPixelColour(
              i, j,
              c.withMultipliedBrightness((.27f + .87f * light) * ao)
                  .interpolatedWith(Colours::white,
                                    jmin(1.f, .76f * spec + rim)));
          break;
        }
      }
    return result;
  }
  Image emblem = makeEmblem();

  Skin skin;
  Symbol gear{false}, metro{true};
  File langFile() {
    return File::getSpecialLocation(File::userApplicationDataDirectory)
        .getChildFile("papielguapo/LOOPS MAKER/language.txt");
  }
  void language(bool en, bool save) {
    skin.lang.english = en;
    for (auto &b : bars8)
      b.clear(dontSendNotification);
    behaviour.changeItemText(4, en ? "Keyboard" : "Teclado");
    dice.setButtonText(en ? "Shuffle" : "Otras cuatro");
    dice.setTooltip(
        en ? "Refresh all four suggestions without changing the loop"
           : "Cambia las cuatro sugerencias sin tocar el loop");
    if (save) {
      auto file = langFile();
      file.getParentDirectory().createDirectory();
      file.replaceWithText(en ? "en" : "es");
    }
    auto fill = [&](ComboBox &b, StringArray list) {
      int id = b.getSelectedId();
      b.clear(dontSendNotification);
      for (auto t : list)
        b.addItem(skin.lang.text(t), b.getNumItems() + 1);
      b.setSelectedId(id, dontSendNotification);
    };
    StringArray keys{"Libre"};
    for (int k = 1; k <= 24; k++)
      keys.add(Plugin::nameKey(k));
    fill(keyOut, keys);
    fill(stem, {"Sin IA", String::fromUTF8("IA: Melodía"),
                String::fromUTF8("IA: Melodía + voz"), "IA: Solo voz"});
    fill(presets, {"Atlanta oscuro", String::fromUTF8("Melodía limpia"),
                   String::fromUTF8("Cortes rápidos"), "Textura inversa"});
    presets.setTextWhenNothingSelected(en ? "Custom" : "Personalizado");
    userList.setTextWhenNothingSelected(en ? "My presets" : "Mis presets");
    takeList.setTextWhenNothingSelected(en ? "Star a loop to start"
                                           : "Marca una estrella para empezar");
    takeName.setTextToShowWhenEmpty(
        en ? "New take name" : "Nombre de la nueva toma", Colours::lightgrey);
    presetName.setTextToShowWhenEmpty(en ? "Preset name" : "Nombre del preset",
                                      Colours::lightgrey);
    metro.setTooltip(
        en ? "Metronome for loop preview only"
           : String::fromUTF8("Metrónomo solo para escuchar el loop"));
    for (auto *c : getChildren())
      c->repaint();
    repaint();
  }
#include "StudioMenu.inc"
  void setupIcons() {
    setWantsKeyboardFocus(true);
    addChildComponent(toolsBtn);
    toolsBtn.setBounds(324, 96, 93, 34);
    toolsBtn.onClick = [this] { openTools(); };
    addAndMakeVisible(gear);
    gear.setBounds(852, 24, 37, 38);
    gear.setTooltip("Idioma / Language");
    gear.onClick = [this] {
      PopupMenu menu;
      menu.addSectionHeader("Idioma / Language");
      menu.addItem(1, String::fromUTF8("Español"), true, !skin.lang.english);
      menu.addItem(2, "English", true, skin.lang.english);
      menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&gear),
                         [safe = Component::SafePointer<Panel>(this)](int id) {
                           if (safe && id)
                             safe->language(id == 2, true);
                         });
    };
    addAndMakeVisible(metro);
    metro.setBounds(284, 305, 44, 34);
    metro.setClickingTogglesState(true);
    metro.setToggleState(p.clickOn, dontSendNotification);
    metro.onClick = [this] {
      ScopedLock l(p.lock);
      p.clickOn = metro.getToggleState();
    };
    language(langFile().loadFileAsString().trim() == "en", false);
  }

  TextButton producerBtn;
  void syncProducer() {
    int mode = p.cfg.producer;
    bool en = skin.lang.english;
    producerBtn.setVisible(tabNow == 1);
    producerBtn.setEnabled(!p.busy);
    String label = mode
                       ? (en ? "Producer  /  " : "Productor  /  ") +
                             Producer::name(mode, en)
                       : Producer::name(0, en) + (en ? "  /  Off" : "  /  Off");
    if (label != producerBtn.getButtonText()) {
      producerBtn.setButtonText(label);
      producerBtn.setColour(TextButton::buttonColourId,
                            mode ? skin.hot : Colour(0xff39394d));
      producerBtn.setColour(TextButton::textColourOffId,
                            mode ? skin.ink : skin.paper);
      producerBtn.setTooltip(
          en ? "Rank phrases by musical style and space in the mix."
             : "Elige el estilo y el espacio para voz y 808.");
    }
  }
  void producerMenu() {
    PopupMenu menu;
    bool en = skin.lang.english;
    int mode = p.cfg.producer;
    auto tr = [&](const char *es, const char *english) {
      return String::fromUTF8(en ? english : es);
    };
    menu.addSectionHeader(
        tr("Productor · Selección musical", "Producer · Musical selection"));
    menu.addItem(10, tr("Desactivado", "Off"), true, !mode);
    for (int k = 1; k <= 4; k++) {
      StringArray hints =
          en ? StringArray{"Minor colours and hooks", "Connected phrases",
                           "Sustained sounds", "Rhythmic contrasts"}
             : StringArray{"Tonos menores y motivos", "Frases enlazadas",
                           "Sonidos sostenidos",
                           String::fromUTF8("Contraste rítmico")};
      menu.addItem(
          k, Producer::name(k, en) + String::fromUTF8("   ·   ") + hints[k - 1],
          true, (mode & 7) == k);
    }
    menu.addSeparator();
    menu.addSectionHeader(
        tr("Prioridades del próximo lote", "Priorities for the next batch"));
    menu.addItem(Producer::bass,
                 tr("Dejar espacio al 808", "Leave room for 808"), mode != 0,
                 (mode & Producer::bass) != 0);
    menu.addItem(Producer::voice,
                 tr("Dejar espacio a la voz", "Leave room for vocals"),
                 mode != 0, (mode & Producer::voice) != 0);
    menu.addItem(Producer::hook, tr("Priorizar el hook", "Prefer hooks"),
                 mode != 0, (mode & Producer::hook) != 0);
    menu.addItem(Producer::strict,
                 tr("Filtro exigente · Puede dar menos loops",
                    "Strict filter · May return fewer loops"),
                 mode != 0, (mode & Producer::strict) != 0);
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&producerBtn),
                       [s = SafePointer<Panel>(this)](int id) {
                         if (!s || !id)
                           return;
                         auto &p = s->p;
                         ScopedLock guard(p.lock);
                         if (p.busy)
                           return;
                         int &v = p.cfg.producer;
                         if (id == 10)
                           v = 0;
                         else if (id <= 4)
                           v = id | (v ? v & ~7
                                       : Producer::bass | Producer::voice |
                                             Producer::hook | Producer::strict);
                         else if (v)
                           v ^= id;
                         p.msg =
                             s->skin.lang.english ? "Next batch" : "Nuevo lote";
                         s->syncProducer();
                         s->repaint();
                       });
  }
  ComboBox presets;
  TooltipWindow tips{this, 450};

  std::weak_ptr<Buf> cached;
  float peaks[412]{}, lastZoom = 0, lastOrigin = 0;
  Slider knobs[8];
  TextButton star{"Favorito"}, redo{"Rehacer uno"},
      marked{"Exportar favoritos"}, reset{"Todo"};
  int handle = 0;
  bool dragging = false;
  int dragKey = -1;
  bool fromWave = false;
  static String clockText(double sec) {
    return String(int(sec) / 60) + ":" +
           String(int(sec) % 60).paddedLeft('0', 2) + "." +
           String(int(sec * 10) % 10);
  }

  TextButton buttons[9];
  ToggleButton sync{"Sync"};
  Label bpmField, keyField;
  ComboBox keyOut, stem;
  TextButton thisKey, originalBtn{"Escuchar original"};
  void showPitchMenu() {
    ScopedLock l(p.lock);
    int i = p.selected;
    if (p.loops.empty() || p.busy)
      return;
    int version = p.batchID;
    auto base = p.untuned[i].audio ? p.untuned[i].key : p.keys[i];
    int from = Plugin::keyID(base);
    PopupMenu menu;
    menu.addSectionHeader("Loop " + String(i + 1));
    menu.addItem(25, "Original  /  " + skin.lang.text(base));
    int current = Plugin::keyID(p.keys[i]);
    int delta = p.untuned[i].delta;
    PopupMenu steps;
    for (int k = -12; k <= 12; k++)
      steps.addItem(113 + k,
                    (k > 0 ? String("+") : String()) + String(k) + " st", true,
                    k == delta);
    menu.addSubMenu(skin.lang.text("Semitonos") + "  (" +
                        (delta > 0 ? String("+") : String()) + String(delta) +
                        ")",
                    steps);
    if (from > 0) {
      for (int mode = 0; mode < 2; mode++) {
        PopupMenu scale;
        for (int j = 1; j <= 12; j++) {
          int k = j + mode * 12;
          scale.addItem(k, skin.lang.text(Plugin::nameKey(k)), true,
                        k == current);
        }
        menu.addSubMenu(skin.lang.english ? (mode ? "Minor" : "Major")
                                          : (mode ? "Menor" : "Mayor"),
                        scale);
      }
      menu.addItem(
          26, skin.lang.english
                  ? (current > 12 ? "Convert to major ~" : "Convert to minor ~")
                  : (current > 12 ? "Pasar a mayor ~" : "Pasar a menor ~"));
    }
    menu.showMenuAsync(
        PopupMenu::Options().withTargetComponent(&thisKey),
        [safe = Component::SafePointer<Panel>(this), i, version, current,
         delta](int id) {
          if (!safe || !id)
            return;
          auto &proc = safe->p;
          ScopedLock g(proc.lock);
          if (proc.batchID == version && proc.selected == i) {
            if (id >= 101)
              proc.retune(i, current, id - 113);
            else if (id == 26)
              proc.retune(i, current > 12 ? current - 12 : current + 12, delta);
            else
              proc.retune(i, id == 25 ? 0 : id);
          }
        });
  }
  TextButton rhythm, barButtons[8], lengthModes[3], sourceBars[3], toggleShape;
  bool transformInstead = false;
  bool showShape() const { return tabNow == 1 && !transformInstead; }

public:
  static int simplePattern(int mode, int extra) {
    if (!mode)
      return 0;
    for (int id = mode == 1 ? 1 : 19; id <= (mode == 1 ? 18 : 54); id++) {
      auto f = patternFor(id);
      if (f.extra == extra &&
          std::is_sorted(f.order.begin(), f.order.begin() + f.count()))
        return id;
    }
    return 0;
  }

private:
  void selectShape(int id) {
    ScopedLock l(p.lock);
    if (p.busy)
      return;
    p.cfg.pattern = id;
    p.msg = id ? "Salida de 4 compases" : "Salida de 3 compases";
    presets.setSelectedId(0, dontSendNotification);
    syncShape();
    repaint();
  }
  void syncShape() {
    bool edit = showShape();
    if (tabNow == 1)
      knobs[1].setVisible(false);
    for (int i = 0; i < 8; i++) {
      auto &b = barButtons[i];
      b.setVisible(tabNow == 1);
      b.setEnabled(!p.busy);
      bool on = p.cfg.v[1] == i + 1;
      b.setColour(TextButton::buttonColourId,
                  on ? skin.hot : Colour(0xff363648));
      b.setColour(TextButton::textColourOffId, on ? skin.ink : skin.paper);
    }
    for (int i = 4; i < 8; i++)
      knobs[i].setVisible(tabNow == 1 && !edit);
    toggleShape.setVisible(tabNow == 1);
    toggleShape.setButtonText(edit ? String::fromUTF8("Transformación")
                              : skin.lang.english
                                  ? "Composition"
                                  : String::fromUTF8("Composición"));
    syncComposer();
    if (edit)
      toggleShape.toFront(false);
  }
  Colour barColour(int i) const {
    return i == 0 ? skin.hot : i == 1 ? skin.mint : Colour(0xff67e4d7);
  }
  void setupShape() {
    for (int i = 0; i < 8; i++) {
      auto &b = barButtons[i];
      addChildComponent(b);
      b.setBounds(188 + 30 * i, 510, 27, 30);
      b.setButtonText(String(i + 1));
      b.onClick = [this, i] {
        transformInstead = false;
        knobs[1].setValue(i + 1, sendNotificationSync);
        syncShape();
        repaint();
      };
    }
    for (int i = 0; i < 3; i++) {
      auto &b = lengthModes[i];
      addChildComponent(b);
      b.setBounds(487 + 129 * i, 466, 123, 30);
      b.setButtonText(i == 0 ? "Mantener 3" : i == 1 ? "Estirar" : "Repetir");
      b.onClick = [this, i] {
        auto id = p.cfg.pattern;
        if (id && i == (id <= 18 ? 1 : 2))
          return;
        selectShape(simplePattern(i, id ? patternFor(id).extra : 0));
      };
      auto &c = sourceBars[i];
      addChildComponent(c);
      c.setBounds(644 + i * 48, 505, 42, 29);
      c.setButtonText(String::charToString('A' + i));
      c.onClick = [this, i] {
        selectShape(simplePattern(p.cfg.pattern > 18 ? 2 : 1, i));
      };
    }
    addChildComponent(toggleShape);
    toggleShape.setBounds(711, 425, 157, 30);
    toggleShape.onClick = [this] {
      transformInstead = !transformInstead;
      syncShape();
      repaint();
    };
  }

  void showPatterns() {
    PopupMenu menu;
    int current = p.cfg.pattern;
    menu.addItem(1, skin.lang.text("Mantener 3 compases"), true, current == 0);
    for (int type = 0; type < 2; type++) {
      menu.addSectionHeader(skin.lang.text(String::fromUTF8(
          type ? "Repetir un compás" : "Estirar sin cambiar el tono")));
      for (int k = 0; k < 3; k++) {
        PopupMenu choices;
        int n = type ? 12 : 6;
        int first = (type ? 19 : 1) + k * n;
        for (int j = 0; j < n; ++j) {
          int id = first + j;
          auto text = patternFor(id).label().replace(
              String::fromUTF8("×2"),
              skin.lang.english ? " (long)" : " (largo)");
          choices.addItem(id + 1, text, true, id == current);
        }
        menu.addSubMenu(skin.lang.text(type ? "Repetir " : "Estirar ") +
                            String::charToString(juce_wchar('A' + k)),
                        choices, true, Image(),
                        current >= first && current < first + n);
      }
    }
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&composer),
                       [safe = Component::SafePointer<Panel>(this)](int id) {
                         if (!safe || !id)
                           return;
                         ScopedLock l(safe->p.lock);
                         if (safe->tabNow != 1 || safe->composer.n != 3)
                           return;
                         auto f = patternFor(id - 1);
                         BarSequence q;
                         q.count = id == 1 ? 3 : 4;
                         int pos = 0;
                         if (id > 1)
                           for (int k = 0; k < f.count(); k++)
                             for (int j = 0; j < f.width(k); j++)
                               q.bar[pos++] = j ? 8 : f.order[k];
                         safe->composer.apply(q);
                         safe->p.msg = id == 1 ? "Salida de 3 compases"
                                               : "Salida de 4 compases";
                         safe->refreshFields();
                       });
  }
  void refreshFields() {
    syncShape();
    auto bpm = p.cfg.sync ? p.host.load() : p.manualTempo;
    if (!bpmField.isBeingEdited())
      bpmField.setText(bpm > 0 ? String(bpm, 2) : "Play", dontSendNotification);
    keyOut.setSelectedId(p.projectKey + 1, dontSendNotification);
    stem.setSelectedId(p.sourceID() + 1, dontSendNotification);
    stem.setEnabled(!p.busy);
    keyOut.setEnabled(!p.busy);
    thisKey.setVisible(!p.loops.empty());
    thisKey.setEnabled(!p.busy);
    if (!p.loops.empty())
      thisKey.setButtonText(p.keys[p.selected] + String::fromUTF8("  ▾"));
    knobs[3].setEnabled(p.projectKey == 0);
    knobs[3].setVisible(tabNow == 1 && !p.projectKey);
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
    AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> check(
        formats.createReaderFor(f.createInputStream()));
    if (!check || check->lengthInSamples < 512) {
      ScopedLock l(p.lock);
      p.msg = "No se pudo leer el audio. Prueba WAV o MP3.";
      return;
    }
    {
      ScopedLock l(p.lock);
      if (!f.existsAsFile()) {
        p.msg = "No se pudo leer el audio";
        return;
      }
      p.cfg.path = f.getFullPathName();
      p.info.clear();
      p.cfg.left = 0;
      p.cfg.right = 1;
      page(1);
    }
    p.generate(true);
  }
  void browse(int mode) {
    chooser = std::make_unique<FileChooser>(
        skin.lang.text(mode ? "Exportar a carpeta" : "Abrir audio"),
        File::getSpecialLocation(File::userDesktopDirectory),
        mode ? "" : "*.wav;*.mp3;*.mpeg;*.flac;*.aif;*.aiff;*.ogg");
    chooser->launchAsync(FileBrowserComponent::openMode |
                             (mode ? FileBrowserComponent::canSelectDirectories
                                   : FileBrowserComponent::canSelectFiles),
                         [this, mode](const FileChooser &fc) {
                           auto f = fc.getResult();
                           if (f == File())
                             return;
                           if (mode == 4) {
                             ScopedLock l(p.lock);
                             p.exportNotes(f);
                           } else if (mode)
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
      if (tabNow == 1 && p.cfg.path.isEmpty()) {
        browse(0);
        return;
      }
      if (studio) {
        if (p.loops.empty())
          page(1);
        else if (!p.busy)
          browse(4);
        return;
      }
      if (tabNow == 6) {
        page(lastPage);
        return;
      }
      if (tabNow == 5) {
        if (p.busy)
          return;
        if (p.loops.empty()) {
          page(1);
          return;
        }
        if (lotFilter == 2 ||
            (lotFilter == 1 &&
             std::count(p.stars.begin(), p.stars.end(), true) == 0))
          switchList(0);
        action(4);
        p.playing = true;
        return;
      }
      if (p.cfg.sync && p.host.load() == 0) {
        ScopedLock l(p.lock);
        p.msg = "Pulsa Play en FL o usa BPM manual";
        return;
      }
      lastBatch = p.batchID;
      openAfterGenerate = true;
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
    p.originalOn = false;
    int n = (int)p.loops.size();
    if (!n)
      return;
    if (i == 2 || i == 4) {
      p.listening = false;
      p.silence();
      p.stepLoop(i == 2 ? -1 : 1, lotFilter == 1);
      return;
    }
    if (i == 3) {
      p.listening = false;
      p.playing = !p.playing;
      return;
    }
    if (i == 5) {
      p.silence();
      p.listening = false;
      p.listening = false;
      p.playing = false;
    }

    p.cursor = 0;
  }
  void timerCallback() override {
    ScopedLock l(p.lock);
    p.recycle();
    p.checkTempo();
    for (int i = 0; i < 9; i++)
      buttons[i].setEnabled(
          i == 6 ? p.busy.load()
                 : (i < 2 ? !p.busy &&
                                !(i == 1 && p.cfg.path.isEmpty() && tabNow != 1)
                          : !p.loops.empty() && (i < 7 || !p.busy)));
    bool loaded = !p.loops.empty(),
         start = tabNow == 1 && !loaded && p.cfg.path.isEmpty();
    buttons[0].setVisible(!start);
    for (int j : {2, 3, 4, 5, 7, 8})
      buttons[j].setVisible(loaded);
    for (auto *b : {&star, &redo, &marked})
      b->setVisible(loaded);
    syncProducer();
    toolsBtn.setVisible(!start);
    toolsBtn.setEnabled(!p.busy);
    originalBtn.setVisible(!start);
    reset.setVisible(!start);
    metro.setVisible(loaded);
    originalBtn.setEnabled(!p.busy && p.song && !p.song->empty());
    originalBtn.setButtonText(p.originalOn ? "Parar original"
                                           : "Escuchar original");
    originalBtn.setColour(TextButton::textColourOffId,
                          p.originalOn ? skin.hot : skin.paper);
    buttons[5].setEnabled(p.originalOn || !p.loops.empty());
    buttons[3].setButtonText(p.playing ? "Pausa" : "Escuchar");
    for (int k = 2; k <= 5; k++) {
      auto t = skin.lang.text(k == 2      ? "Toma anterior"
                              : k == 4    ? "Toma siguiente"
                              : k == 5    ? "Parar y volver al inicio"
                              : p.playing ? "Pausa"
                                          : "Escuchar");
      buttons[k].setTooltip(t);
      buttons[k].setTitle(t);
    }
    buttons[6].setVisible(p.busy && p.msg != "Exportando...");
    refreshFields();
    knobs[0].setEnabled(!sync.getToggleState());
    bool ready = !p.loops.empty() && !p.busy;
    int count = (int)std::count(p.stars.begin(), p.stars.end(), true);
    if (lastBatch != p.batchID) {
      if (openAfterGenerate && !p.loops.empty()) {
        p.selectLoop(0, true);
        page(5);
      }
      lastBatch = p.batchID;
      openAfterGenerate = false;
      zoom = 1;
      origin = 0;
      if (tabNow == 5)
        switchList(0);
    }
    if (!p.busy)
      openAfterGenerate = false;
    if (ready && previousTake.lock() != p.loops[p.selected]) {
      previousTake = p.loops[p.selected];
      for (int j = 0; j < 8; j++)
        rack[j].setValue(p.mixState[p.selected].rack[j], dontSendNotification);
    }
    drop.setEnabled(ready && !p.stars[p.selected] && p.kept() > 1);
    restoreAll.setEnabled(!p.busy);
    activeList.setButtonText("Activas " + String(p.kept()));
    trash.setButtonText("Papelera " + String((int)p.loops.size() - p.kept()));
    buttons[8].setButtonText(p.kept() == (int)p.loops.size()
                                 ? "Exportar todos"
                                 : "Exportar activas");
    update3(ready);
    star.setEnabled(ready);
    redo.setEnabled(
        ready && (!p.stars[p.selected] || (p.phrases && p.loops.size() < 32)));
    redo.setButtonText(p.stars[p.selected] ? String::fromUTF8("Más como este")
                                           : "Rehacer uno");
    redo.setTooltip(p.stars[p.selected]
                        ? "Busca otra frase del lote y conserva la favorita. "
                          "Hasta 32 tomas."
                        : "Cambia solo esta toma.");
    autoBtn.setEnabled(ready);
    uniform.setEnabled(ready);
    undoBtn.setEnabled(ready && p.undo[p.selected]);
    star.setButtonText(p.stars[p.selected] ? String::fromUTF8("★ Favorito")
                                           : String::fromUTF8("☆ Favorito"));
    star.setColour(TextButton::textColourOffId,
                   p.stars[p.selected] ? skin.hot : skin.paper);
    marked.setButtonText("Exportar favoritos (" + String(count) + ")");
    marked.setEnabled(ready && count > 0);
    topList.setButtonText("Favoritas " + String(count));
    for (int k = 0; k < 3; k++) {
      bool active = k == (!p.ai ? 2 : p.vocal ? 1 : 0);
      modes[k].setEnabled(!p.busy);
      modes[k].setColour(TextButton::buttonColourId,
                         active ? skin.mint : Colour(0xff343447));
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
    if (tabNow == 1 && !p.busy) {
      bool empty = p.cfg.path.isEmpty();
      buttons[1].setButtonText(empty                  ? "Elegir audio"
                               : p.ai && !p.matches() ? "Separar y escuchar"
                                                      : "Crear y escuchar");
      buttons[1].setTooltip(empty ? "Selecciona una pista para empezar."
                                  : "Crea el lote y escucha la primera toma.");
    }
    syncBoxes();
    if (studio) {
      buttons[1].setEnabled(!p.busy);
      buttons[1].setButtonText(p.busy            ? "Procesando..."
                               : p.loops.empty() ? "Ir a Crear"
                                                 : "Exportar WAV por nota");
      buttons[1].setTooltip(
          "Guarda las teclas activas en archivos WAV individuales.");
    }
    bool back = tabNow == 6;
    buttons[1].setBounds(back ? 693 : 641, 654, back ? 176 : 228, 44);
    if (tabNow == 6) {
      buttons[1].setEnabled(!p.busy);
      buttons[1].setButtonText(lastPage == 5 ? "Volver al banco" : "Volver");
      buttons[1].setTooltip(
          String::fromUTF8("La toma conserva el patrón seleccionado."));
    }
    if (tabNow == 1 && !p.busy && !p.loops.empty()) {
      buttons[1].setButtonText("Crear otro lote");
      buttons[1].setTooltip("Sustituye el lote actual. Guarda antes las tomas "
                            "que quieras conservar.");
    }
    if (tabNow == 5 && !p.busy) {
      buttons[1].setEnabled(true);
      buttons[1].setButtonText(!ready ? "Ir a Crear"
                               : lotFilter == 1 && count
                                   ? "Siguiente favorita"
                                   : "Escuchar siguiente");
    }
    knobs[4].setEnabled(!p.ai);
    if (p.listening && !p.matches())
      p.listening = false;

    openStems.setEnabled(p.stemsFolder != File());
    reset.setEnabled(p.duration > 0 && !p.busy);
    repaint();
  }

public:
  Panel(Plugin &proc) : p(proc) {
    setLookAndFeel(&skin);
    setSize(914, 746);
    for (auto *b : {&star, &redo, &marked, &reset}) {
      addAndMakeVisible(b);
      b->setColour(TextButton::buttonColourId, Colour(0xff353548));
      b->setColour(TextButton::textColourOffId, skin.paper);
    }
    star.setBounds(44, 353, 124, 34);
    redo.setBounds(176, 353, 124, 34);
    marked.setBounds(308, 353, 185, 34);
    reset.setBounds(802, 148, 67, 31);
    reset.onClick = [this] {
      ScopedLock l(p.lock);
      p.cfg.left = 0;
      p.cfg.right = 1;
    };
    star.onClick = [this] { changeStar(); };
    marked.onClick = [this] { browse(3); };
    redo.onClick = [this] {
      ScopedLock l(p.lock);
      if (p.stars[p.selected]) {
        if (tabNow == 5)
          switchList(0);
        p.similar();
      } else
        p.reroll();
    };
    redo.setTooltip(
        "Sustituye el loop actual. Conserva el tempo y los compases del lote.");
    star.setTooltip("Guarda el WAV y sus cortes en el banco. Al desmarcarlo se "
                    "conserva el archivo.");
    int lo[] = {40, 1, 1, -12, 0, 0, 0, 1},
        hi[] = {240, 8, 32, 12, 100, 100, 999, 4};
    StringArray hints{
        String::fromUTF8(
            "Tempo de salida cuando el enlace al proyecto está apagado."),
        String::fromUTF8(
            "Elige 3 para estirar o repetir un compás y obtener cuatro."),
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
        if (i == 1) {
          previous = 0;
          p.cfg.layout = p.cfg.locks = p.cfg.pattern = 0;
          transformInstead = false;
          syncShape();
          repaint();
        }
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
    // Shared 8 px gutters. Give the primary transport key more weight,
    // with equal targets for previous, next, stop and metronome.
    int xy[][3] = {{757, 96, 112},  {641, 538, 228}, {44, 233, 44},
                   {96, 233, 76},   {180, 233, 44},  {232, 233, 44},
                   {533, 538, 100}, {565, 233, 148}, {721, 233, 148}};
    for (int i = 0; i < 9; i++) {
      auto &b = buttons[i];
      addAndMakeVisible(b);
      b.setButtonText(names[i]);
      if (i >= 2 && i <= 5)
        b.getProperties().set("transport", i);
      b.setBounds(xy[i][0],
                  xy[i][1] + (xy[i][1] >= 500 ? 116
                              : i == 0        ? 0
                                              : 72),
                  xy[i][2], i == 1 ? 44 : 34);
      bool hot = i == 1 || i == 3;
      b.setColour(TextButton::buttonColourId,
                  hot ? skin.hot : Colour(0xff363648));
      b.setColour(TextButton::textColourOffId, hot ? skin.ink : skin.paper);
      b.onClick = [this, i] { action(i); };
    }
    addChildComponent(rhythm);
    setupShape();
    rhythm.setBounds(731, 596, 137, 29);
    rhythm.setButtonText(String::fromUTF8("Más órdenes..."));
    rhythm.setColour(TextButton::buttonColourId, Colour(0xff363648));
    rhythm.setColour(TextButton::textColourOffId, skin.mint);
    rhythm.setTooltip(String::fromUTF8(
        "A, B y C son los tres compases de origen. ×2 alarga uno. Una letra "
        "doble lo repite. Pulsa Sacar loops para aplicar."));
    rhythm.onClick = [this] { showPatterns(); };
    addChildComponent(producerBtn);
    producerBtn.setBounds(264, 658, 211, 35);
    producerBtn.onClick = [this] { producerMenu(); };
    addAndMakeVisible(presets);
    presets.setBounds(44, 658, 210, 35);
    presets.addItemList({"Atlanta oscuro", String::fromUTF8("Melodía limpia"),
                         String::fromUTF8("Cortes rápidos"), "Textura inversa"},
                        1);
    presets.setTextWhenNothingSelected("Personalizado");
    if (p.cfg.v[3] == -3 && p.cfg.v[7] == 1 && p.cfg.v[5] == 0 &&
        p.cfg.v[4] == 35 && p.cfg.stretch == 100)
      presets.setSelectedId(1, dontSendNotification);
    if (!p.cfg.v[3] && !p.cfg.v[4] && !p.cfg.v[5] && !p.cfg.v[6] &&
        p.cfg.v[7] == 1 && p.cfg.stretch == 100)
      presets.setSelectedId(2, dontSendNotification);
    presets.setColour(ComboBox::backgroundColourId, Colour(0xff2b2b3c));
    presets.setColour(ComboBox::outlineColourId, Colours::transparentBlack);
    presets.onChange = [this] {
      int recipes[][7] = {{8, 20, -3, 35, 0, 0, 1},
                          {4, 10, 0, 0, 0, 0, 1},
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
      field->setColour(Label::backgroundColourId, Colour(0xff222234));
      field->setColour(Label::textColourId,
                       field == &bpmField ? skin.hot : skin.mint);
      field->setFont(skin.face(17, true));
      field->setJustificationType(Justification::centred);
    }
    bpmField.setBounds(618, 32, 104, 31);
    keyField.setBounds(731, 32, 114, 31);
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
    keyField.setVisible(false);
    for (auto *c : {&keyOut, &stem}) {
      addAndMakeVisible(c);
      c->setColour(ComboBox::backgroundColourId, Colour(0xff222234));
      c->setColour(ComboBox::outlineColourId, Colours::transparentBlack);
      c->setColour(ComboBox::textColourId, skin.mint);
    }
    addAndMakeVisible(originalBtn);
    originalBtn.setBounds(565, 96, 184, 34);
    originalBtn.getProperties().set("transport", 9);
    originalBtn.setColour(TextButton::buttonColourId, Colour(0xff363648));
    originalBtn.setTooltip("Escucha el tramo en bucle. Clic en la onda para "
                           "saltar. Arrastra los extremos para recortar.");
    originalBtn.onClick = [this] {
      ScopedLock l(p.lock);
      if (p.originalOn)
        p.originalOn = false;
      else
        p.listenSong();
    };
    addAndMakeVisible(thisKey);
    thisKey.setBounds(501, 353, 132, 34);
    thisKey.setColour(TextButton::buttonColourId, Colour(0xff303042));
    thisKey.setColour(TextButton::textColourOffId, skin.mint);
    thisKey.setTooltip(
        "Cambia el tono solo de este loop o recupera el original.");
    thisKey.onClick = [this] { showPitchMenu(); };
    keyOut.setBounds(731, 32, 114, 31);
    keyOut.addItem("Libre", 1);
    for (int i = 1; i <= 24; i++)
      keyOut.addItem(Plugin::nameKey(i), i + 1);
    keyOut.setTooltip(
        "Al generar, ajusta la escala por semitonos. Si cambia el modo usa la "
        "relativa. Libre permite ajustar semitonos.");
    keyOut.onChange = [this] {
      ScopedLock l(p.lock);
      p.projectKey = jlimit(0, 24, keyOut.getSelectedId() - 1);
      p.msg = "Key para los nuevos loops";
      refreshFields();
      repaint();
    };
    stem.setBounds(386, 23, 140, 34);
    stem.addItemList({"Sin IA", String::fromUTF8("IA: Melodía"),
                      String::fromUTF8("IA: Melodía + voz"), "IA: Solo voz"},
                     1);
    stem.onChange = [this] {
      ScopedLock l(p.lock);
      int k = stem.getSelectedId() - 1;
      if (k > 0) {
        p.choose(k - 1);
        p.msg = "IA al generar loops";
      } else {
        p.ai = false;
        p.listening = false;
        p.msg = "Audio original";
      }
      refreshFields();
    };
    basic.onClick = [this] { page(1); };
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
    buttons[1].setTooltip("Crea un lote nuevo. Sustituye el lote actual.");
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
                   b == &autoBtn ? skin.mint : Colour(0xff353548));
      b->setColour(TextButton::textColourOffId,
                   b == &autoBtn ? skin.ink : skin.paper);
    }
    autoBtn.setBounds(509, 486, 114, 30);
    uniform.setBounds(631, 486, 114, 30);
    undoBtn.setBounds(753, 486, 114, 30);
    autoBtn.setTooltip(
        "Busca 12 ataques cercanos a las divisiones y reactiva las notas.");
    uniform.setTooltip("Recupera los 12 cortes iguales.");
    autoBtn.onClick = [this] {
      ScopedLock l(p.lock);
      if (p.loops.empty())
        return;
      p.remember();
      p.chops[p.selected].detect(*p.loops[p.selected],
                                 int(sensitivity.getValue()));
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
    setupBoxes();
    setupComposer();
    setup3();
    lotSetup();
    advanced.setVisible(false);
    fxTab.setVisible(false);
    basic.setBounds(194, 23, 60, 34);
    lot.setBounds(258, 23, 60, 34);
    lot.setButtonText("Banco");
    view.setBounds(322, 23, 60, 34);
    bankTab.setBounds(44, 654, 150, 44);
    bankTab.setButtonText("Mis guardados");

    setupIcons();
    page(1);
    timerCallback();
    startTimerHz(24);
  }
  ~Panel() override {
    stopTimer();
    p.cancelPreview();
    setLookAndFeel(nullptr);
    ScopedLock l(p.lock);
    p.keyPress(mouseKey, 0);
    p.listening = false;
    p.playing = false;
  }
  bool isInterestedInFileDrag(const StringArray &f) override {
    return !p.busy && f.size() == 1;
  }
  void filesDropped(const StringArray &f, int x, int y) override {
    if (f.size() && tabNow == 6 && x >= 45 && x < 869 &&
        ((y >= 502 && y < 538) || (y >= 216 && y < 292))) {
      int block = (x - 45) * composer.q.count / 824;
      p.studio(37, block, File(f[0]));
      return;
    }
    if (f.size())
      load(File(f[0]));
  }
  static Rectangle<int> dragWavArea() { return {641, 353, 228, 34}; }
  static Rectangle<int> dragGroupArea() { return {561, 427, 308, 30}; }
  void mouseDown(const MouseEvent &e) override {
    ScopedLock l(p.lock);
    grabKeyboardFocus();
    handle = 0;
    if (tabNow == 1 && !p.busy && p.loops.empty()) {
      if (p.cfg.path.isEmpty() &&
          Rectangle<int>(44, 98, 825, 205).contains(e.getPosition())) {
        browse(0);
        return;
      }
      if (p.cfg.path.isNotEmpty() &&
          Rectangle<int>(44, 216, 825, 76).contains(e.getPosition())) {
        action(1);
        return;
      }
    }
    mouseKey = -1;
    marker = -1;
    dragging = false;
    if (tabNow == 1 && !p.busy && !p.loops.empty()) {
      buttons[1].setButtonText("Crear otro lote");
      buttons[1].setTooltip("Sustituye el lote actual. Guarda antes las tomas "
                            "que quieras conservar.");
    }
    if (tabNow == 5 && !p.busy) {
      if (dragGroupArea().contains(e.getPosition())) {
        handle = 6;
        return;
      }
      if (e.x >= 44 && e.x < 868 && e.y >= 467 && e.y < 623) {
        int cell = (e.y - 467) / 39 * 8 + (e.x - 44) / 103,
            i = visibleIndex(cell);
        if (i < 0)
          return;
        if (lotFilter == 2) {
          p.discard(i);
          return;
        }
        int local = (e.x - 44) % 103;
        if (e.mods.isRightButtonDown() || local >= 78) {
          p.discard(i);
          return;
        }
        if (local >= 54) {
          if (i != p.selected)
            p.selectLoop(i, p.playing);
          changeStar();
          return;
        }
        p.selectLoop(i, i != p.selected || !p.playing);
        handle = 3;
        return;
      }
    }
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
          p.msg = String::fromUTF8("Máximo 12. Deja espacio entre marcas");
        return;
      }
      if (id > 0) {
        p.remember();
        marker = id;
        return;
      }
    }
    mouseKey = piano(e.x, e.y);
    dragKey = mouseKey;
    fromWave = e.y >= 216 && e.y < 292;
    if (mouseKey >= 0 && !p.loops.empty() && p.chops[p.selected].mode == 3) {
      if (e.y < 292) {
        p.silence();
        p.focus = mouseKey;
        mouseKey = 0;
      }
      p.keyPress(mouseKey, .94f);
      return;
    }
    if (mouseKey >= 0 && e.mods.isRightButtonDown() && !p.loops.empty() &&
        !p.busy) {
      auto &m = p.chops[p.selected];
      if (mouseKey < m.count) {
        p.remember();
        m.muted[mouseKey] = !m.muted[mouseKey];
        p.msg = noteName(m.settings[mouseKey].note) +
                (m.muted[mouseKey] ? " silenciada" : " activa");
      }
      mouseKey = -1;
      return;
    }
    if (mouseKey >= 0) {
      p.keyPress(mouseKey, .94f);
      return;
    }
    dragging = false;
    if (e.y >= 140 && e.y < 187 && e.x >= 44 && e.x <= 620 && p.duration > 0 &&
        !p.busy) {
      double q = (e.x - 45) / 574.;
      double dl = std::abs(q - p.cfg.left), dr = std::abs(q - p.cfg.right);
      if (jmin(dl, dr) < 9. / 574.)
        handle = dl < dr ? 1 : 2;
      else {
        p.listenSong(q);
        return;
      }
    } else if (dragWavArea().contains(e.getPosition()) && !p.loops.empty())
      handle = 3;
    else if (e.y >= 216 && e.y < 292 && e.x >= 44 && e.x < 869 &&
             !p.loops.empty())
      handle = 4;
    mouseDrag(e);
  }
  void mouseUp(const MouseEvent &e) override {
    ScopedLock l(p.lock);
    if (handle == 4 && !dragging && !p.loops.empty()) {
      p.cursor = jlimit(0., .999999, (e.x - 45) / 824.) *
                 p.loops[p.selected]->getNumSamples();
      p.silence();
      p.listening = false;
      p.playing = true;
    }

    p.keyPress(mouseKey, 0);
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
    if (mouseKey >= 0 && !dragging && dragKey >= 0 &&
        e.getDistanceFromDragStart() > 7) {
      dragging = true;
      auto src = p.captureCuts();
      {
        ScopedLock l(p.lock);
        p.keyPress(mouseKey, 0);
        mouseKey = -1;
      }
      auto file =
          Plugin::writeCut(src, dragKey, !fromWave && src.map.mode == 3,
                           Plugin::playlistDir().getChildFile("Slices"));
      if (file.existsAsFile())
        DragAndDropContainer::performExternalDragDropOfFiles(
            {file.getFullPathName()}, false, this);
      else {
        ScopedLock l(p.lock);
        p.msg = "Sin cortes activos o error al guardar";
      }
      return;
    }
    if (mouseKey >= 0)
      return;
    if (handle == 6 && !dragging && e.getDistanceFromDragStart() > 4) {
      dragging = true;
      auto paths = p.favouriteFiles();
      if (!paths.isEmpty())
        DragAndDropContainer::performExternalDragDropOfFiles(paths, false,
                                                             this);
      return;
    }
    if ((handle == 3 || handle == 4) && !dragging &&
        e.getDistanceFromDragStart() > 6) {
      dragging = true;
      auto file = p.dragCopy();
      if (file.existsAsFile())
        DragAndDropContainer::performExternalDragDropOfFiles(
            {file.getFullPathName()}, false, this);
      return;
    }
    ScopedLock l(p.lock);

    if (p.busy || p.duration <= 0)
      return;
    double q = (e.x - 45) / 574., gap = jmin(1., jmax(.001, 1. / p.duration));
    if (e.mods.isShiftDown() && p.detectedBpm > 0) {
      auto unit = 240. / (p.detectedBpm * p.duration);
      double anchor = handle == 2 ? p.cfg.left : 0.;
      q = anchor + round((q - anchor) / unit) * unit;
    }
    if (e.mods.isAltDown() && p.song && !p.song->empty()) {
      auto &s = *p.song;
      int n = int(s.size());
      int target = int(jlimit(0., 1., q) * (n - 1)),
          radius = jlimit(4, 8192, int(n * .12 / p.duration));
      float best = -1;
      for (int k = jmax(1, target - radius); k < jmin(n, target + radius);
           k++) {
        float attack = std::abs(int(s[k][0])) - std::abs(int(s[k - 1][0]));
        if (attack > best) {
          best = attack;
          q = double(k) / n;
        }
      }
    }
    if (handle == 1 || handle == 2)
      p.whole = false;
    if (handle == 1)
      p.cfg.left = jlimit(0., jmax(0., p.cfg.right - gap), q);
    if (handle == 2)
      p.cfg.right = jlimit(jmin(1., p.cfg.left + gap), 1., q);
    if (p.originalOn && handle == 1)
      p.songPos = p.cfg.left;
    if (p.originalOn && handle == 2)
      p.songPos = jmax(p.cfg.left, p.cfg.right - 2. / p.duration);
  }
  bool checkPreset(File dir) {
    testLibrary = dir;
    timeScale.setValue(125, sendNotificationSync);
    writePreset("Test");
    timeScale.setValue(75, sendNotificationSync);
    recall(0);
    return p.cfg.stretch == 125;
  }
  void demoBars(int n) {
    page(1);
    knobs[1].setValue(n, sendNotificationSync);
    knobs[2].setValue(1, sendNotificationSync);
    timeScale.setValue(100, sendNotificationSync);
  }
  void showRack(Rack vals) {
    page(3);
    for (int j = 0; j < 8; j++)
      rack[j].setValue(vals[j], dontSendNotification);
  }
  void showBank() { page(4); }
  void demoProducer() {
    page(1);
    knobs[2].setValue(p.cfg.v[2], dontSendNotification);
    for (int k = 3; k <= 7; k++)
      knobs[k].setValue(p.cfg.v[k], dontSendNotification);
    presets.setSelectedId(2, dontSendNotification);
  }
  void showLot() { page(5); }
  bool transportFits() {
    for (auto *b : {&buttons[2], &buttons[4], &buttons[5]})
      if (b->getWidth() != metro.getWidth())
        return false;
    if (buttons[3].getWidth() <= buttons[2].getWidth() ||
        buttons[7].getWidth() != buttons[8].getWidth())
      return false;
    for (auto row : {std::vector<Component *>{&buttons[2], &buttons[3],
                                              &buttons[4], &buttons[5], &metro},
                     std::vector<Component *>{&star, &redo, &marked, &thisKey},
                     std::vector<Component *>{&buttons[7], &buttons[8]}}) {
      for (size_t i = 1; i < row.size(); i++)
        if (row[i]->getX() - row[i - 1]->getRight() != 8 ||
            row[i]->getHeight() != row[i - 1]->getHeight())
          return false;
    }
    return thisKey.getRight() + 8 == dragWavArea().getX() &&
           buttons[8].getRight() == dragWavArea().getRight();
  }
  void demoRoll() { shufflePicks(); }
  void demoLength(int n) { setSixLength(n); }
  void demoLanguage(bool en) { language(en, false); }
  void showBoxes() { page(6); }
  void showStudio() { page(2); }
  void showEasy() { page(0); }
  void refresh() { timerCallback(); }
  void paint(Graphics &g) override {
    struct Snapshot {
      Settings cfg, used;
      StringArray chords;
      std::vector<lab::Region> zones;
      String info, msg, keys[32];
      double duration, cursor, playhead;
      std::array<float, 412> overview;
      std::vector<Ptr> loops;
      bool listening, busy, playing;
      int focus, quality, producerData = 0;
      std::array<bool, 32> stars{}, dropped{};
      int scores[32]{};
      int selected, source, sources[32]{}, patternCode = 0, lastMidi = -1;
      BarSequence sequence;
      Chops chops[32];
      Plugin::Voice voices[12];
      int sourceID() const { return source; }
    } frame;
    {
      ScopedLock l(p.lock);
      frame.cfg = p.cfg;
      frame.stars = p.stars;
      frame.dropped = p.dropped;
      for (int i = 0; i < 32; i++)
        frame.scores[i] = p.mixState[i].quality;
      frame.focus = jlimit(0, p.chops[p.selected].count - 1, p.focus);
      frame.quality = p.mixState[p.selected].quality;
      frame.producerData = p.mixState[p.selected].producerData;
      frame.used = p.used;
      if (!p.loops.empty() && p.analysed.lock() == p.loops[p.selected])
        frame.chords = p.chordNames;
      frame.zones = p.zones;
      frame.sequence = p.sequence(p.selected);
      frame.info = p.info;
      frame.msg = p.msg;
      frame.duration = p.duration;
      frame.playhead = p.originalOn ? p.songPos : -1;
      frame.overview = p.overview;
      frame.lastMidi = p.lastMidi;
      frame.cursor = p.cursor;
      if (tabNow == 6 && !p.loops.empty())
        frame.patternCode = p.used.v[1] == 8 ? currentEight() : displayCode();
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
    g.fillAll(Colour(0xff101017));
    g.setGradientFill(ColourGradient(Colour(0xff1a1b29), 0, 0,
                                     Colour(0xff101017), 0, 86, false));
    g.fillRect(0, 0, 914, 86);

    auto txt = [&](String text, int x, int y, int width, float size,
                   Colour colour, bool bold = false) {
      g.setColour(colour);
      g.setFont(skin.face(size, bold));
      g.drawFittedText(
          y == 86 && frame.cfg.path.isNotEmpty() ? text : skin.lang.text(text),
          x, y, width, 30, Justification::centredLeft, 1, .82f);
    };
    auto card = [&](float x, float y, float w, float h) {
      g.setColour(Colours::black.withAlpha(.25f));
      g.fillRoundedRectangle(x, y + 3, w, h, 13);
      g.setGradientFill(ColourGradient(Colour(0xff232434), x, y,
                                       Colour(0xff191a27), x + w * .4f, y + h,
                                       false));
      g.fillRoundedRectangle(x, y, w, h, 13);
      g.setColour(Colour(0xff303042));
      g.drawRoundedRectangle(x, y, w, h, 13, 1);
    };
    // A pair of rails echoes the two interlocking rings, with the playhead
    // changing the balance of the two colours.
    float pos =
        frame.loops.empty()
            ? .5f
            : jlimit(0.f, 1.f,
                     float(frame.cursor /
                           frame.loops[frame.selected]->getNumSamples()));
    g.setColour(orange);
    g.fillRoundedRectangle(26.f, 71.f, 861.f * pos, 2.f, 1.f);
    g.setColour(mint);
    g.fillRoundedRectangle(26.f + 861.f * pos, 71.f, 861.f * (1 - pos), 2.f,
                           1.f);
    g.drawImage(emblem, Rectangle<float>(18, 12, 53, 53));
    txt("LOOPS MAKER", 73, 13, 129, 20, paper, true);
    txt(JucePlugin_IsSynth ? "papielguapo / INST" : "papielguapo / FX", 74, 36,
        128, 12, mint, true);
    txt("BPM", 620, 4, 100, 13, muted, true);
    txt("TONALIDAD", 738, 4, 167, 13, muted, true);
    card(25, 79, 864, 326);
    bool start = tabNow == 1 && frame.cfg.path.isEmpty() && frame.loops.empty();
    if (start) {
      g.setColour(Colour(0xff141520));
      g.fillRoundedRectangle(44, 98, 825, 205, 12);
      g.setColour(Colour(0xff464659));
      g.drawRoundedRectangle(44, 98, 825, 205, 12, 1);
      for (int side = 0; side < 2; side++)
        for (int layer = 0; layer < 13; layer++) {
          Path wave;
          for (int j = 0; j <= 215; j++) {
            float t = j / 215.f;
            float x = side ? 854 - j : 59 + j;
            float y = 199 + (36 + layer) * std::sin(3.14f * t) *
                                std::sin(10 * t + layer * .21f + side * 2);
            if (!j)
              wave.startNewSubPath(x, y);
            else
              wave.lineTo(x, y);
          }
          g.setColour((side ? mint : orange).withAlpha(.18f + .059f * layer));
          g.strokePath(wave, PathStrokeType(1.2f));
        }
      g.drawImage(emblem, Rectangle<float>(427, 117, 60, 60));
      g.setColour(paper);
      g.setFont(skin.face(25, true));
      g.drawText(skin.lang.text(String::fromUTF8("Arrastra una canción aquí")),
                 258, 177, 398, 33, Justification::centred, false);
      g.setColour(muted);
      g.setFont(skin.face(15));
      g.drawText(skin.lang.text("O pulsa para abrir un archivo"), 265, 211, 384,
                 25, Justification::centred, false);
      g.setColour(mint);
      g.setFont(skin.face(13, true));
      g.drawText(String::fromUTF8(
                     "WAV    ·    MP3    ·    FLAC    ·    AIFF    ·    OGG"),
                 265, 258, 384, 20, Justification::centred, false);
    } else {

      txt(frame.cfg.path.isEmpty()
              ? String::fromUTF8("Arrastra una canción aquí")
              : File(frame.cfg.path).getFileName(),
          45, 86, 274, 18, paper, true);
      txt(frame.info.isEmpty()
              ? String::fromUTF8(
                    "WAV   •   MP3   •   FLAC   •   AIFF   •   OGG")
              : frame.info,
          45, 109, 274, 15, mint);
      g.setColour(Colour(0xff12121e));
      g.fillRoundedRectangle(44, 143, 578, 42, 5);
      if (frame.duration > 0) {
        for (auto &z : frame.zones) {
          g.setColour(mint.withAlpha(.65f));
          g.fillRect(float(45 + 574 * z.a), 143.f, float(574 * (z.z - z.a)),
                     3.f);
        }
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
        if (frame.playhead >= 0) {
          g.setColour(paper);
          g.drawVerticalLine(int(45 + 574 * frame.playhead), 143, 185);
        }
        txt(clockText(frame.cfg.left * frame.duration) + "  -  " +
                clockText(frame.cfg.right * frame.duration),
            636, 148, 166, 16, paper, true);
      } else
        txt("Selecciona el tramo de origen con los dos extremos", 60, 149, 535,
            14, muted);
      g.setColour(muted);
      txt("LOOP", 45, 186, 100, 13, mint, true);
      if (tabNow == 5 && !frame.listening && frame.producerData &&
          frame.used.producer) {
        int code = frame.producerData - 1;
        String line = Producer::name(frame.used.producer, skin.lang.english);
        for (auto t :
             {String("Hook"), String(skin.lang.english ? "Flow" : "Enlace"),
              String("808"), String(skin.lang.english ? "Voice" : "Voz")}) {
          line += "   /   " + t + " " + String(code % 101);
          code /= 101;
        }
        txt(line, 105, 186, 515, 14, mint, true);
      } else
        txt(frame.listening ? String::fromUTF8("Escuchando la melodía separada")
            : frame.loops.empty()
                ? "Clic para escuchar. Arrastra los extremos verdes."
            : studio ? String::fromUTF8(
                           "Arrastra un corte o una tecla al DAW · Mueve "
                           "las marcas para editar")
                     : String::fromUTF8(
                           "Clic para escuchar · Arrastra la onda al DAW"),
            110, 186, 455, 14, muted);
      StringArray sourceNames{"Original", String::fromUTF8("Melodía sola"),
                              String::fromUTF8("Con voz"), "Solo voz"};
      int shown = frame.loops.empty() || frame.listening
                      ? frame.sourceID()
                      : frame.sources[frame.selected];
      txt((frame.listening       ? String("Prueba: ")
           : frame.loops.empty() ? String("Fuente: ")
                                 : String("Loop: ")) +
              sourceNames[shown] +
              (frame.loops.empty()
                   ? String()
                   : "    /    " +
                         String(frame.loops[frame.selected]->getNumSamples() /
                                    44100.,
                                2) +
                         " s"),
          628, 186, 243, 14, mint, true);
      {
        Graphics::ScopedSaveState saveState(g);
        g.setOrigin(0, 72);
        g.setGradientFill(ColourGradient(Colour(0xff0d0e17), 0, 144,
                                         Colour(0xff161622), 0, 220, false));
        g.fillRoundedRectangle(44, 144, 825, 76, 6);
        g.setColour(Colour(0xff35364a));
        g.drawRoundedRectangle(44, 144, 825, 76, 6, 1);
        if (!studio)
          for (int i = 1; i < 16; i++) {
            g.setColour(Colour(i % 4 ? 0xff21262b : 0xff34383e));
            g.drawVerticalLine(44 + i * 825 / 16, 145, 219);
          }
        if (!frame.loops.empty()) {
          auto &a = *frame.loops[frame.selected];
          int n = a.getNumSamples();
          double scale = studio ? zoom : 1, base = studio ? origin : 0;
          if (cached.lock() != frame.loops[frame.selected] ||
              scale != lastZoom || base != lastOrigin) {
            lastZoom = float(scale);
            lastOrigin = float(base);
            for (int i = 0; i < 412; i++) {
              int q = jlimit(0, n - 1, int((base + i / (412. * scale)) * n));
              peaks[i] = a.getMagnitude(
                  q, jmin(n - q, jmax(1, int(n / (412. * scale)))));
            }
            cached = frame.loops[frame.selected];
          }
          {
            Graphics::ScopedSaveState region(g);
            g.reduceClipRegion(44, 144, 825, 76);
            auto &m = frame.chops[frame.selected];
            auto zoneColour = [&](int k) {
              return Colour::fromHSV(std::fmod(.60f + .137f * k, 1.f), .48f,
                                     .98f, 1.f);
            };
            if (tabNow == 6) {
              int parts = frame.sequence.count;
              for (int i = 0; i < parts; i++) {
                int x = 44 + 825 * i / parts,
                    w = 825 * (i + 1) / parts - 825 * i / parts;
                bool current =
                    frame.playing && int(frame.cursor * parts / n) == i;
                int letter = frame.sequence.bar[i];
                int owner = i;
                while (owner > 0 && frame.sequence.bar[owner] == 8)
                  --owner;
                int tint = frame.sequence.bar[owner];
                g.setColour(current ? orange.withAlpha(.15f)
                                    : zoneColour(tint).withAlpha(.07f));
                g.fillRect(x, 144, w, 76);
                g.setColour(current ? orange : zoneColour(tint));
                g.drawVerticalLine(x, 144, 220);
                g.setFont(skin.face(14, true));
                g.drawText(i < frame.chords.size()
                               ? frame.chords[i]
                               : String(i + 1) + "  /  " +
                                     (letter == 8
                                          ? String::fromUTF8("—")
                                          : String::charToString('A' + letter)),
                           x, 144, w, 18, Justification::centred, false);
              }
            }
            if (studio) {
              for (int k = 0; k < m.count; k++) {
                int x = 44 + int(825. * scale * (double(m.at[k]) / n - base)),
                    right = 44 + int(825. * scale *
                                     (double(m.at[k + 1]) / n - base));
                bool lit =
                    m.mode == 3 ? k == frame.focus : frame.voices[k].pos >= 0;
                g.setColour(lit          ? orange.withAlpha(.25f)
                            : m.muted[k] ? Colour(0xff191a1c)
                                         : zoneColour(k).withAlpha(
                                               k == frame.focus ? .30f : .10f));
                g.fillRect(x, 144, right - x, 76);
                g.setColour(lit ? orange : zoneColour(k));
                if (m.muted[k])
                  g.setColour(muted);
                g.setFont(skin.face(13, true));
                g.drawText(noteName(m.settings[k].note) +
                               (right - x >= 56
                                    ? "  " + String(m.settings[k].note)
                                    : String()),
                           x + 1, 145, right - x - 2, 18,
                           Justification::centred, false);
              }
            }
            for (int i = 0; i < 412; i++) {
              int k = m.find(int((base + i / (412. * scale)) * n));
              float h = ((studio || tabNow == 6) ? 27 : 38) * peaks[i],
                    mid = (studio || tabNow == 6) ? 191.f : 182.f;
              bool active = frame.voices[k].pos >= 0;
              if (studio && m.mode == 3)
                active = k == frame.focus;
              g.setColour(studio
                              ? (m.muted[k] ? muted.withAlpha(.35f)
                                 : active   ? orange
                                            : zoneColour(k))
                              : (i * n / 412 < frame.cursor ? orange : mint));
              g.drawVerticalLine(45 + 2 * i, mid - h, mid + 1 + h);
            }
            if (studio)
              for (int k = 0; k < m.count; k++) {
                float x = 44 + 825 * scale * (double(m.at[k]) / n - base);
                if (k > 0) {
                  g.setColour(paper.withAlpha(.72f));
                  g.drawVerticalLine(int(x), 145, 220);
                  g.fillRoundedRectangle(x - 3, 144, 6, 9, 2);
                }
                if (m.mode != 3 && frame.voices[k].pos >= 0) {
                  g.setColour(paper);
                  g.drawVerticalLine(int(x + 825 * scale *
                                                 (m.settings[k].reverse
                                                      ? m.at[k + 1] - m.at[k] -
                                                            frame.voices[k].pos
                                                      : frame.voices[k].pos) /
                                                 n),
                                     163, 219);
                }
              }
            if (!studio || frame.playing) {
              g.setColour(paper);
              g.drawVerticalLine(
                  45 + int(823 * scale * (frame.cursor / n - base)), 146, 218);
            }
          }
          txt("Loop  " + String(frame.selected + 1) + " / " +
                  String((int)frame.loops.size()) +
                  String::fromUTF8("     •     ") +
                  String(frame.used.tempo, 2) + " BPM",
              342, 234, 215, 15, paper, true);
        } else {
          for (int side = 0; side < 2; side++)
            for (int layer = 0; layer < 9; layer++) {
              Path wave;
              for (int j = 0; j <= 210; j++) {
                float t = j / 210.f;
                float x = side ? 850 - j : 63 + j;
                float y = 182 + (19 + layer) * std::sin(3.14f * t) *
                                    std::sin(9 * t + layer * .21f + side * 2);
                if (!j)
                  wave.startNewSubPath(x, y);
                else
                  wave.lineTo(x, y);
              }
              g.setColour(
                  (side ? mint : orange).withAlpha(.23f + .068f * layer));
              g.strokePath(wave, PathStrokeType(1.15f));
            }
          auto title = frame.busy ? String::fromUTF8("Procesando audio…")
                       : frame.cfg.path.isEmpty()
                           ? String::fromUTF8("Arrastra una canción aquí")
                           : String("Crear y escuchar");
          g.setFont(skin.face(19, true));
          g.setColour(paper);
          g.drawText(skin.lang.text(title), 278, 155, 358, 25,
                     Justification::centred, false);
          g.setFont(skin.face(14));
          g.setColour(muted);
          g.drawText(skin.lang.text(String::fromUTF8(
                         "Elige el tramo · Escucha · Arrastra al DAW")),
                     275, 183, 362, 22, Justification::centred, false);
        }
      }
    }
    if (frame.loops.empty() && tabNow == 1 && !frame.busy) {
      for (int i = 0; i < 3; i++) {
        int x = 62 + 277 * i;
        bool current = i == (start ? 0 : 1);
        g.setColour(current ? orange : Colour(0xff343448));
        g.fillEllipse(x, 337, 29, 29);
        g.setColour(current ? skin.ink : paper);
        g.setFont(skin.face(16, true));
        g.drawText(String(i + 1), x, 337, 29, 29, Justification::centred,
                   false);
        txt(i == 0   ? "Elige el tramo"
            : i == 1 ? "Crea y escucha"
                     : "Arrastra al DAW",
            x + 40, 336, 210, 17, current ? paper : muted, true);
      }
    }
    if (!frame.loops.empty()) {
      g.setColour(mint);
      g.fillRoundedRectangle(dragWavArea().toFloat(), 7);
      g.setColour(skin.ink);
      g.setFont(skin.face(15, true));
      g.drawText(skin.lang.text("Arrastrar WAV al Playlist"), dragWavArea(),
                 Justification::centred, false);
    }

    if (studio) {
      card(25, 416, 457, 222);
      card(490, 416, 399, 222);
      auto &cut = frame.chops[frame.selected];
      bool keyboard = cut.mode == 3;
      bool pressed[12]{};
      for (int z = 0; z < 12; z++)
        if (frame.voices[z].pos >= 0)
          pressed[keyboard && frame.voices[z].note >= 0
                      ? frame.voices[z].note % 12
                      : z] = true;

      txt("Corte " + String(frame.focus + 1) + "   /   " +
              noteName(cut.settings[frame.focus].note),
          44, 425, 200, 18, mint, true);
      txt("Zoom  " + String(zoom, 1) + "x", 271, 425, 112, 14, muted);
      txt(keyboard ? skin.lang.text("Elige un corte en la onda") +
                         (frame.lastMidi >= 0
                              ? "    MIDI  " + noteName(frame.lastMidi)
                              : String())
          : frame.lastMidi >= 0 ? "MIDI  " + noteName(frame.lastMidi) +
                                      "  /  " + String(frame.lastMidi) +
                                      (cut.findNote(frame.lastMidi) < 0
                                           ? skin.lang.text("   Sin asignar")
                                           : String())
                                : String("Clic derecho: silenciar tecla    /   "
                                         " Rueda: ampliar onda"),
          44, 447, 419, 14, muted);
      for (int i = 0; i < 7; i++) {
        int k = 2 * i - (i > 2 ? 1 : 0);
        auto white = !keyboard && (k >= cut.count || cut.muted[k])
                         ? Colour(0xff777b83)
                     : pressed[k] ? orange
                                  : paper;
        g.setColour(white.darker(.46f));
        g.fillRoundedRectangle(float(44 + 60 * i), 478, 58, 138, 5);
        ColourGradient ivory(white.darker(.28f), 0, 478, white, 0, 607, false);
        ivory.addColour(.63, white.brighter(.11f));
        g.setGradientFill(ivory);
        g.fillRoundedRectangle(float(44 + 60 * i), 478, 58,
                               pressed[k] ? 136 : 131, 5);
        g.setColour(Colours::white.withAlpha(.6f));
        g.drawHorizontalLine(606, 49 + 60 * i, 97 + 60 * i);
        txt(keyboard         ? noteName(60 + k)
            : k >= cut.count ? "-"
                             : noteName(cut.settings[k].note),
            59 + 60 * i, 581, 43, 15, skin.ink, true);
      }
      for (int i : {1, 2, 4, 5, 6}) {
        int k = i * 2 - (i > 3 ? 2 : 1);
        auto black = pressed[k] ? orange : skin.ink;
        float x = 26 + 60 * i;
        g.setColour(Colours::black.withAlpha(.34f));
        g.fillRoundedRectangle(x + 2, 480, 38, 86, 5);
        g.setColour(black.darker(.62f));
        g.fillRoundedRectangle(x, 478, 36, 82, 4);
        ColourGradient ebony(black.brighter(.35f), x, 478, black, x + 27, 548,
                             false);
        ebony.addColour(.5, black.brighter(.06f));
        g.setGradientFill(ebony);
        g.fillRoundedRectangle(x + 2, 478, 32, pressed[k] ? 81 : 76, 4);
        g.setColour(Colours::white.withAlpha(.28f));
        g.drawHorizontalLine(552, x + 4, x + 32);
        g.setColour(!keyboard && (k >= cut.count || cut.muted[k])
                        ? muted.withAlpha(.5f)
                    : pressed[k] ? skin.ink
                                 : paper);
        g.setFont(skin.face(13, true));
        g.drawText(keyboard         ? noteName(60 + k)
                   : k >= cut.count ? "-"
                                    : noteName(cut.settings[k].note),
                   26 + 60 * i, 530, 36, 23, Justification::centred, false);
      }
      StringArray names{keyboard ? skin.lang.text("Nota base")
                                 : String("Nota MIDI"),
                        "Semitonos", "Volumen %", "Sensibilidad"};
      for (int j = 0; j < 4; j++)
        txt(names[j], 509, 459 + j * 32, 110, 14, paper);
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
    } else if (tabNow == 1) {
      card(25, 300, 422, 222);
      card(467, 300, 422, 222);
      txt("01    Estructura", 45, 312, 300, 19, orange, true);
      bool shape = !transformInstead;
      if (!shape)
        txt(String::fromUTF8("02    Transformación"), 487, 312, 220, 19, mint,
            true);
      for (int i = 0; i < (shape ? 4 : 8); i++)
        txt(i == 3 && !knobs[3].isVisible() ? "Tono" : labels[i],
            45 + 442 * (i / 4), 354 + 40 * (i % 4), 145, 16,
            knobs[i].isEnabled() ? paper : muted);
    }
    if (tabNow == 1 && !knobs[3].isVisible())
      txt("Auto  /  " + keyOut.getText(), 188, 474, 239, 16, mint, true);
    if (tabNow == 3) {
      card(25, 300, 864, 222);
      txt("Efectos de la toma", 45, 308, 220, 19, orange, true);
      txt("Ajusta los controles y pulsa Aplicar FX. El original se conserva en "
          "esta toma.",
          285, 309, 580, 14, muted);
      for (int i = 0; i < 8; i++) {
        g.setColour(paper);
        g.setFont(skin.face(15, true));
        g.drawText(skin.lang.text(rackNames[i]), 42 + 105 * i, 340, 88, 26,
                   Justification::centred);
      }
      txt(String::fromUTF8(
              "La escucha y la exportación usan la versión activa."),
          45, 474, 380, 14, muted);
    }
    if (tabNow == 4) {
      card(25, 300, 422, 222);
      card(467, 300, 422, 222);
      txt("Favoritos   /   " + String(takes.size()), 45, 311, 365, 19, orange,
          true);
      txt("Tiempo y presets", 487, 311, 346, 19, mint, true);
      txt("Stretch", 487, 351, 113, 16, paper);
      txt(String::fromUTF8("Guardar ajustes de generación"), 508, 410, 361, 15,
          muted);
    }
    if (tabNow == 6) {
    }
    if (tabNow == 5) {
      card(25, 300, 864, 222);
      int count = int(std::count(frame.stars.begin(), frame.stars.end(), true));
      g.setColour(count ? skin.hot : Colour(0xff353548));
      g.fillRoundedRectangle(dragGroupArea().translated(0, -116).toFloat(), 7);
      g.setColour(count ? skin.ink : muted);
      g.setFont(skin.face(15, true));
      g.drawText(
          skin.lang.text("Arrastrar favoritos al DAW  (" + String(count) + ")"),
          dragGroupArea().translated(0, -116), Justification::centred, false);
      int cell = 0;
      for (int i = 0; i < int(frame.loops.size()); i++) {
        if (lotFilter == 2
                ? !frame.dropped[i]
                : frame.dropped[i] || (lotFilter == 1 && !frame.stars[i]))
          continue;
        int x = 44 + 103 * (cell % 8), y = 351 + 39 * (cell / 8);
        ++cell;
        bool sel = frame.selected == i;
        g.setColour(sel ? Colour(0xff494361) : Colour(0xff302f42));
        g.fillRoundedRectangle(x, y, 98, 34, 6);
        if (sel) {
          g.setColour(mint);
          g.drawRoundedRectangle(x + .5f, y + .5f, 97, 33, 6, 1.3f);
        }
        txt(String(i + 1).paddedLeft('0', 2), x + 6, y + 2, 25, 16,
            sel ? mint : paper, true);
        txt(String(frame.scores[i]), x + 31, y + 2, 24, 12, muted);
        if (lotFilter == 2)
          txt("+", x + 72, y + 1, 19, 21, mint, true);
        else {
          txt(String::fromUTF8(frame.stars[i] ? "★" : "☆"), x + 56, y + 2, 22,
              18, frame.stars[i] ? orange : muted, true);
          txt(String::fromUTF8("×"), x + 79, y + 1, 18, 19,
              frame.stars[i] ? muted.withAlpha(.3f) : Colour(0xffff9a97), true);
        }
      }
      if (!cell)
        txt(lotFilter == 2   ? "No hay descartes."
            : lotFilter == 1 ? "Marca tus mejores tomas con la estrella."
                             : "Genera un lote para comparar las tomas.",
            59, 384, 720, 17, muted);
    }
    txt(frame.msg,
        tabNow == 6   ? 44
        : tabNow >= 4 ? 204
        : tabNow != 1 ? 44
                      : 486,
        545,
        tabNow == 6   ? 490
        : tabNow >= 4 ? 335
        : tabNow != 1 ? 490
                      : 148,
        tabNow == 1 ? 13 : 16, muted);
    g.setColour(Colour(0xff32353a));
    g.drawHorizontalLine(592, 25, 889);
    if (tabNow == 6)
      txt("Original recupera la toma de partida. La copia del banco se "
          "conserva.",
          27, 600, 673, 14, muted);
    else if (tabNow == 5)
      txt(String::fromUTF8("Número: escuchar o arrastrar    /    ★ guardar    "
                           "/    × descartar    /    + recuperar"),
          27, 600, 673, 14, muted);
    else
      txt(String::fromUTF8(
              "Pasa el ratón sobre cada ajuste para ver su función. "
              "   •    Doble clic para restablecer."),
          27, 600, 651, 14, muted);
    txt(String::fromUTF8("WAV   /   24 BIT    •    v3.9"), 714, 600, 181, 14,
        mint, true);
  }
};
class HostWindow : public AudioProcessorEditor {
public:
  Panel panel;
  HostWindow(Plugin &p) : AudioProcessorEditor(p), panel(p) {
    addAndMakeVisible(panel);
    setResizable(true, true);
    setResizeLimits(640, 522, 1828, 1492);
    getConstrainer()->setFixedAspectRatio(914. / 746.);
    setSize(914, 746);
  }
  void resized() override {
    panel.setTransform(
        AffineTransform::scale(jmin(getWidth() / 914.f, getHeight() / 746.f)));
  }
};
AudioProcessorEditor *Plugin::createEditor() { return new HostWindow(*this); }
AudioProcessor *JUCE_CALLTYPE createPluginFilter() { return new Plugin(); }

String shiftedName(String detected, int by) {
  int id = Plugin::keyID(detected);
  return id <= 0 ? detected
                 : Plugin::nameKey(1 + (id - 1 + by + 12) % 12 +
                                   (id > 12 ? 12 : 0));
}
int tuneOffset(String detected, int goal) {
  int src = Plugin::keyID(detected);
  if (src <= 0 || goal <= 0)
    return 0;
  auto scale = [](int id) { return (id - 1 + (id > 12 ? 3 : 0)) % 12; };
  return (scale(goal) - scale(src) + 18) % 12 - 6;
}
int runLoopsTest() {
  if (tuneOffset("C mayor", Plugin::keyID("Dm")) != 5 ||
      tuneOffset("A menor", Plugin::keyID("Gm")) != -2)
    return 71;

  {
    Chroma tonic{}, dominant{}, noise{};
    noise.fill(1);
    tonic[0] = tonic[4] = tonic[7] = 1;
    dominant[7] = dominant[11] = dominant[2] = 1;
    if (cadence(inferHarmony(dominant), inferHarmony(tonic)) < .8f ||
        inferHarmony(noise).confidence > .01)
      return 152;
    Buf step(2, 2048);
    for (int c = 0; c < 2; c++)
      for (int j = 0; j < 2048; j++)
        step.setSample(c, j, j < 1024 ? .8f : -.6f);
    blendCut(step, 1024);
    edgeFade(step, 160);
    float jump = 0;
    for (int j = 1; j < 2048; j++)
      jump =
          jmax(jump, std::abs(step.getSample(0, j) - step.getSample(0, j - 1)));
    if (jump > .02f || step.getSample(0, 0) != 0 ||
        step.getSample(0, 2047) != 0 || step.getSample(0, 300) != .8f)
      return 153;
    std::cout << "Cadence + 6 bar choices + seam jump " << jump << std::endl;
  }
  ScopedJuceInitialiser_GUI gui;
  for (int key : {1, 13}) {
    Buf chord(2, 88200);
    double third = key == 1 ? 329.62756 : 311.12698,
           goal = key == 1 ? 311.12698 : 329.62756;
    for (int j = 0; j < 88200; j++)
      for (int c = 0; c < 2; c++) {
        double t = MathConstants<double>::twoPi * j / 44100;
        chord.setSample(
            c, j,
            .2 * (sin(t * 261.62556) + sin(t * third) + sin(t * 391.99544)));
      }
    stretchPhrase(chord, 88200, 0, key);
    auto power = [&](double freq) {
      double a = 0, b = 0;
      for (int j = 22050; j < 66150; j++) {
        double phase = freq * MathConstants<double>::twoPi * j / 44100;
        a += sin(phase) * chord.getSample(0, j);
        b += cos(phase) * chord.getSample(0, j);
      }
      return std::hypot(a, b) / 22050;
    };
    std::cout << "Mode test " << key << " root " << power(261.62556)
              << " third " << power(goal) << " old " << power(third)
              << " fifth " << power(391.99544) << std::endl;
    if (power(goal) < .03 || power(goal) < 2 * power(third) ||
        power(261.62556) < .03 || power(391.99544) < .03)
      return 125;
  }
  for (int mode = 1; mode <= 2; mode++)
    for (int k = 0; k < 3; k++) {
      auto id = Panel::simplePattern(mode, k);
      auto f = patternFor(id);
      if (!id || f.extra != k || f.repeat != (mode == 2))
        return 151;
    }
  Plugin p;
  std::unique_ptr<AudioProcessorEditor> ui(p.createEditor());
  AudioFormatManager fm;
  fm.registerBasicFormats();
  auto snap = [&](String path) {
    (&static_cast<HostWindow *>(ui.get())->panel)->refresh();
    auto image = ui->createComponentSnapshot(ui->getLocalBounds(), true, 1.5f);
    FileOutputStream stream(
        File::getCurrentWorkingDirectory().getChildFile(path));
    stream.setPosition(0);
    stream.truncate();
    PNGImageFormat().writeImageToStream(image, stream);
  };
  static_cast<HostWindow *>(ui.get())->panel.demoLanguage(false);
  p.host = 137.5;
  if (!static_cast<HostWindow *>(ui.get())->panel.transportFits())
    return 180;
  std::cout << "Button sizes + hit areas OK" << std::endl;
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
  static_cast<HostWindow *>(ui.get())->panel.demoLanguage(false);
  p.host = 137.5;
  p.projectKey = Plugin::keyID("F#m");
  if (p.projectKey != 19 || Plugin::keyID("Am") != 22 ||
      Plugin::keyID("Gb menor") != 19 || Plugin::keyID("bad") != -1)
    return 23;
  p.cfg.v[2] = 20;
  if (!(&static_cast<HostWindow *>(ui.get())->panel)
           ->checkPreset(
               file.getParentDirectory().getChildFile("test-presets")))
    return 15;
  std::cout << "Preset OK" << std::endl;
  if (SystemStats::getEnvironmentVariable("LOOPS_CHECK_AI", "") == "1") {
    p.cfg.left = .21;
    p.cfg.right = .234;
    p.generate(true);
    while (p.busy)
      Thread::sleep(20);
    {
      p.prepareToPlay(48000, 512);
      p.listenSong();
      if (!p.originalOn || p.songPos != p.cfg.left)
        return 81;
      Buf b(2, 512);
      MidiBuffer m;
      float peak = 0;
      for (int k = 0; k < 50; k++) {
        p.processBlock(b, m);
        peak = jmax(peak, b.getMagnitude(0, 512));
      }
      if (peak <= 0 || p.songPos <= p.cfg.left)
        return 82;
      p.songPos = p.cfg.right - .000001;
      p.processBlock(b, m);
      if (p.songPos < p.cfg.left || p.songPos >= p.cfg.left + .001)
        return 83;
      p.listenSong(.5);
      if (!p.whole || p.songPos != .5)
        return 84;
      p.originalOn = false;
      std::cout << "Original + seek + region wrap OK" << std::endl;
    }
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
    p.choose(2);
    p.generate();
    while (p.busy)
      Thread::sleep(20);
    if (p.used.path != p.melody(2).getFullPathName() || p.loops.size() != 2)
      return 72;
    std::cout << "Solo voz OK" << std::endl;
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

  {
    Settings st;
    st.v[1] = 1;
    st.v[4] = st.v[5] = 0;
    st.tempo = 120;
    st.target = Plugin::keyID("B mayor");
    auto out = render(*testReader, st, 0);
    if (!out || out->getNumSamples() != 88200)
      return 73;
    int n = 0;
    for (int j = 22051; j <= 66150; ++j)
      if (out->getSample(0, j - 1) <= 0 && out->getSample(0, j) > 0)
        ++n;
    std::cout << "Key B " << n << " Hz" << std::endl;
    if (abs(n - 494) > 4)
      return 74;
  }
  {
    Settings t;
    t.tempo = 120;
    t.v[1] = 3;
    t.pattern = 0;
    t.v[7] = 4;
    auto full = render(*testReader, t, 0);
    if (!full || full->getNumSamples() != 264600)
      return 90;
    double worst = 0;
    for (int j = 200; j < 264400; ++j)
      worst =
          jmax(worst, std::abs(double(full->getSample(0, j)) -
                               .86 * std::sin(6.283185307 * 440 * j / 44100.)));
    std::cout << "Continuous phrase peak error " << worst << std::endl;
    if (worst > .004)
      return 91;
    t.v[1] = 8;
    t.v[7] = 1;
    t.right = .36;
    auto repeat = render(*testReader, t, 0);
    if (!repeat || repeat->getNumSamples() != 705600)
      return 92;
    for (int j = 88200; j < 705600; j++)
      if (std::abs(repeat->getSample(0, j) - repeat->getSample(0, j - 88200)) >
          .0001f)
        return 93;
    std::cout << "Short region + bar repeats OK" << std::endl;
    t.picked = true;
    t.left = .123;
    t.right = .97;
    t.v[1] = 2;
    t.v[2] = 20;
    auto manual = render(*testReader, t, 0);
    if (!manual)
      return 94;
    int first = int(t.left * testReader->lengthInSamples);
    for (int j = 256; j < manual->getNumSamples() - 256; j += 37)
      if (std::abs(manual->getSample(0, j) -
                   .86 * std::sin(6.283185307 * 440 * (first + j) / 44100.)) >
          .004)
        return 95;
    std::cout << "Manual phrase aligned OK" << std::endl;
  }
  {
    Settings t;
    t.v[1] = 3;
    t.tempo = 120;
    t.sourceTempo = 120;
    for (int id : {1, 19}) {
      t.pattern = id;
      auto test = render(*testReader, t, 0);
      if (!test || test->getNumSamples() != 352800)
        return 100;
      for (int i = 0; i < 4; i++) {
        int n = 0;
        for (int j = 22051 + i * 88200; j <= 66150 + i * 88200; ++j)
          if (test->getSample(0, j - 1) <= 0 && test->getSample(0, j) > 0)
            ++n;
        if (abs(n - 440) > 4)
          return 101;
      }
    }
    StringArray seen;
    Buf abc(2, 44100);
    for (int c = 0; c < 2; c++)
      for (int j = 0; j < 44100; ++j)
        abc.setSample(c, j,
                      .4f * std::sin(6.283185307 * (300 + 300 * (j / 14700)) *
                                     j / 44100.));
    for (int id = 1; id <= 54; ++id) {
      auto f = patternFor(id);
      auto label = f.label();
      if (seen.contains(label))
        return 102;
      seen.add(label);
      auto out = arrangeFour(abc, id, 58800, 0);
      int bar = 0;
      for (int i = 0; i < f.count(); ++i) {
        for (int q = 0; q < f.width(i); ++q, ++bar) {
          int n = 0;
          for (int j = bar * 14700 + 3676; j <= bar * 14700 + 11025; ++j)
            if (out->getSample(0, j - 1) <= 0 && out->getSample(0, j) > 0)
              ++n;
          if (abs(n - (f.order[i] + 1) * 50) > 3) {
            std::cout << "Wrong tone " << id << " " << bar << " " << n
                      << std::endl;
            return 103;
          }
        }
      }
      if (bar != 4)
        return 104;
    }
    std::cout << "54 patterns + pitch + duration OK" << std::endl;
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
  for (int j = 0; j < 20; j++)
    if (tuneOffset(p.keys[j], p.projectKey) != 0)
      return 88;
  std::cout << "20 target scales OK" << std::endl;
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
  auto priorKey = p.keys[0];
  int from = Plugin::keyID(priorKey);
  if (from <= 0)
    return 77;
  int dest = from % 12 + 1 + (from > 12 ? 12 : 0);
  auto untouched = p.loops[1];
  p.playing = true;
  p.cursor = 800;
  p.retune(0, dest);
  while (p.busy)
    Thread::sleep(10);
  if (!p.playing || p.cursor != 800 || p.loops[0] == original ||
      p.loops[1] != untouched ||
      p.loops[0]->getNumSamples() != original->getNumSamples() ||
      p.keys[0] != Plugin::nameKey(dest))
    return 78;
  p.retune(0, 0);
  if (p.loops[0] != original || p.keys[0] != priorKey)
    return 79;
  std::cout << "Retune one + restore OK" << std::endl;
  p.cursor = 0;
  p.msg = "20 loops disponibles";
  p.prepareToPlay(48000, 512);
  p.playing = true;
  Buf buffer(2, 512);
  MidiBuffer midi;
  p.processBlock(buffer, midi);
  if (buffer.getMagnitude(0, 512) <= 0)
    return 3;
  {
    // Hold the real editor lock while rendering 32 consecutive blocks.
    std::atomic<bool> held{false}, done{false};
    std::thread editor([&] {
      ScopedLock l(p.lock);
      held = true;
      while (!done)
        Thread::sleep(1);
    });
    while (!held)
      Thread::sleep(1);
    double pos = p.cursor;
    float diff = 0;
    for (int block = 0; block < 32; block++) {
      buffer.clear();
      p.processBlock(buffer, midi);
      for (int j = 0; j < 512; j++) {
        int q = int(pos);
        auto x = p.loops[0]->getReadPointer(0);
        float ref =
            p.mixState[0].gain * (x[q] + float(pos - q) * (x[q + 1] - x[q]));
        diff = jmax(diff, std::abs(buffer.getSample(0, j) - ref));
        pos += 44100. / 48000.;
      }
    }
    done = true;
    editor.join();
    p.processBlock(buffer, midi);
    std::cout << "32 busy blocks error " << diff << std::endl;
    if (diff > .000001f ||
        std::abs(p.cursor - pos - 512 * 44100. / 48000.) > .001)
      return 96;
    float last = buffer.getSample(0, 511);
    p.cursor = 1234;
    p.processBlock(buffer, midi);
    if (std::abs(last - buffer.getSample(0, 0)) > .00001f)
      return 97;
    last = buffer.getSample(0, 511);
    p.playing = false;
    buffer.clear();
    p.processBlock(buffer, midi);
    if (std::abs(last - buffer.getSample(0, 0)) > .00001f ||
        buffer.getMagnitude(160, 352) > .00001f)
      return 98;
    p.playing = true;
    std::cout << "Seek + pause smoothing OK" << std::endl;
  }
  p.cursor = p.loops[0]->getNumSamples() * .32;
  snap(JucePlugin_IsSynth ? "instrument-loops.png" : "loops.png");

  (&static_cast<HostWindow *>(ui.get())->panel)->showStudio();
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
  {
    if (!p.acceptsMidi() || !p.producesMidi())
      return 126;
    int old = slices.mode;
    slices.mode = 3;
    p.focus = 0;
    p.silence();
    buffer.clear();
    midi.clear();
    for (int k : {60, 64, 67, 72})
      midi.addEvent(MidiMessage::noteOn(2, k, .9f), 32);
    p.processBlock(buffer, midi);
    if (p.voices[0].pos <= 0 || p.voices[4].pos <= p.voices[0].pos ||
        p.voices[7].pos <= p.voices[4].pos || buffer.getMagnitude(32, 480) <= 0)
      return 127;
    if (p.voices[1].note != 72)
      return 130;
    snap("teclado.png");
    for (int k : {60, 64, 67, 72})
      midi.addEvent(MidiMessage::noteOff(2, k), 0);
    p.processBlock(buffer, midi);
    if (p.voices[0].pos >= 0 || p.voices[4].pos >= 0 || p.voices[7].pos >= 0)
      return 128;
    p.keyPress(3, .9f);
    p.keyPress(3, 0);
    p.processBlock(buffer, midi);
    if (midi.getNumEvents() != 2)
      return 129;
    midi.clear();
    p.silence();
    slices.mode = old;
    auto folder = file.getSiblingFile("slices-test");
    auto testCuts = p.captureCuts();
    testCuts.map.settings[0].pitch = 12;
    testCuts.map.settings[0].reverse = true;
    auto wave = Plugin::writeCut(testCuts, 0, false, folder);
    WavAudioFormat fmt;
    std::unique_ptr<AudioFormatReader> reader(
        fmt.createReaderFor(wave.createInputStream().release(), true));
    if (!reader || reader->bitsPerSample != 24 ||
        reader->lengthInSamples != (testCuts.map.at[1] + 1) / 2 ||
        !wave.getFileName().startsWith("060_C5_"))
      return 131;
    p.exportNotes(folder);
    while (p.busy)
      Thread::sleep(5);
    if (folder.findChildFiles(File::findFiles, true, "*.wav").size() != 13)
      return 132;
    std::cout << "12 cuts + reverse pitch + MIDI filenames OK" << std::endl;
    std::cout << "MIDI in chord + note off + output OK" << std::endl;
  }
  {
    MemoryBlock block;
    p.getStateInformation(block);
    Plugin otherPlugin;
    file.getSiblingFile("state.bin")
        .replaceWithData(block.getData(), block.getSize());
    otherPlugin.setStateInformation(block.getData(), int(block.getSize()));
    otherPlugin.prepareToPlay(48000, 512);
    if (otherPlugin.loops.size() != p.loops.size() ||
        otherPlugin.stars != p.stars || otherPlugin.selected != p.selected ||
        otherPlugin.focus != p.focus ||
        otherPlugin.chops[0].at != p.chops[0].at ||
        otherPlugin.cfg.pattern != p.cfg.pattern ||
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
    for (size_t i = 0; i < p.loops.size(); i++)
      if (Plugin::audioHash(*p.loops[i]) !=
              Plugin::audioHash(*otherPlugin.loops[i]) ||
          otherPlugin.keys[i] != p.keys[i] ||
          otherPlugin.chops[i].at != p.chops[i].at)
        return 141;
    auto first = otherPlugin.loops[0];
    otherPlugin.setStateInformation(block.getData(),
                                    int(block.getSize()) - 256);
    if (first != otherPlugin.loops[0])
      return 142;
    std::cout << "MIDI + full batch + truncation OK " << block.getSize()
              << std::endl;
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
  if (!p.msg.startsWith("Guardado"))
    return 4;
  auto &panel = static_cast<HostWindow *>(ui.get())->panel;
  panel.demoLanguage(true);
  snap("english.png");
  panel.demoLanguage(false);
  auto dry = p.loops[0];
  if (!writeLoop(file.getSiblingFile("ABCD.wav"), dry))
    return 115;
  p.tryForm(18);
  while (p.busy)
    Thread::sleep(10);
  if (!writeLoop(file.getSiblingFile("ABAC.wav"), p.loops[0]))
    return 116;
  panel.showBoxes();
  snap("patrones.png");
  auto unchanged = p.loops[0];
  for (int attempt = 0; attempt < 24; attempt++) {
    auto old = p.mixState[0].phrasing.picks;
    panel.demoRoll();
    auto fresh = p.mixState[0].phrasing.picks;
    for (int id : fresh)
      if (std::find(old.begin(), old.end(), id) != old.end() ||
          std::count(fresh.begin(), fresh.end(), id) != 1 ||
          p.loops[0] != unchanged)
        return 121;
  }
  {
    Plugin::Playback test;
    test.bars = 8;
    test.click = true;
    test.playing = true;
    test.clip = std::make_shared<Buf>(2, 44100 * 16);
    test.clip->clear();
    Buf result(2, 44100 * 16);
    result.clear();
    MidiBuffer empty;
    test.renderBlock(result, empty, 44100);
    for (int i = 0; i < 32; i++) {
      float peak = result.getMagnitude(i * 22050, 22050);
      if (peak < .08f || peak > .18f ||
          result.getMagnitude(i * 22050 + 1600, 20000) > 0 ||
          ((i % 4 == 0) != (peak > .13f)))
        return 122;
    }
    if (test.clip->getMagnitude(0, 44100 * 16) > 0)
      return 123;
    std::cout << "Dice + 32 clicks + clean source OK" << std::endl;
  }

  if (p.used.v[1] == 8) {
    if (eightLabel(expandPairs(27)) != "ABCDEFGH")
      return 119;
    p.tryForm(eightFlag | 076543210);
    while (p.busy)
      Thread::sleep(10);
    if (p.mixState[0].form != (eightFlag | 076543210) ||
        p.loops[0]->getNumSamples() != dry->getNumSamples())
      return 120;
    panel.demoLanguage(true);
    snap("patterns-en.png");
    panel.demoLanguage(false);
  }

  p.tryForm(-1);
  while (p.busy)
    Thread::sleep(10);
  if (dry != p.loops[0])
    return 117;
  auto a = describe(*dry);
  Profile b = a;
  b.quality -= 3;
  for (auto &x : b.fingerprint)
    x += .8f;
  auto ord = rankTakes({a, a, b});
  if (ord.size() != 3 || ord[1] != 2)
    return 41;
  std::cout << "Ranking OK " << a.quality << std::endl;
  for (int k = 0; k < 8; k++) {
    Rack single{};
    single[k] = 60;
    auto processed = processRack(dry, single, p.used.tempo);
    if (processed->getNumSamples() != size ||
        processed->getMagnitude(0, size) > .951f)
      return 42;
    double diff = 0;
    for (int j = 0; j < size; j += 21)
      diff += std::abs(processed->getSample(0, j) - dry->getSample(0, j));
    std::cout << "FX " << k << " diff " << diff << std::endl;
    if (!std::isfinite(diff) || (k != 7 && diff < .0001))
      return 43;
  }
  Rack values{35, 12, 42, 18, 26, 38, 22, 47};
  p.applyRack(values);
  while (p.busy)
    Thread::sleep(20);
  auto wet = p.loops[0];
  p.compare();
  if (p.loops[0] != dry)
    return 44;
  p.compare();
  if (p.loops[0] != wet)
    return 45;
  panel.showRack(values);
  snap("rack.png");
  slices.assign(0, 48);
  slices.settings[0].reverse = true;
  slices.settings[0].pitch = 4;
  slices.settings[0].level = 83;
  p.silence();
  slices.mode = 1;
  p.hit(0, 1);
  p.hit(0, 0);
  if (p.voices[0].release)
    return 46;
  slices.mode = 2;
  p.hit(1, 1);
  if (p.voices[0].pos >= 0)
    return 47;
  p.silence();
  auto dir =
      file.getParentDirectory().getNonexistentChildFile("bank-test", "", true);
  p.testBank = dir;
  p.archive("Nocturno");
  while (p.busy)
    Thread::sleep(20);
  if (!p.midiFile(dir.getChildFile("slices.mid")))
    return 48;
  auto list = dir.findChildFiles(File::findFiles, false, "*.wav");
  if (list.size() != 1)
    return 49;
  p.discard(2);
  p.discard(7);
  p.discard(11);
  p.discard(0);
  if (p.kept() != 17 || p.dropped[0])
    return 51;
  p.selectLoop(1, false);
  p.stepLoop(1);
  if (p.selected != 3)
    return 52;
  p.selectLoop(0, false);
  auto drag = p.favouriteFiles(dir.getChildFile("group"));
  if (drag.size() != 2 || !File(drag[0]).existsAsFile() ||
      !File(drag[1]).existsAsFile())
    return 53;
  p.save(dir, true);
  while (p.busy)
    Thread::sleep(10);
  if (dir.findChildFiles(File::findFiles, true, "*.wav").size() != 19)
    return 54;
  p.msg = "17 tomas activas. Dos favoritas listas para arrastrar.";
  panel.showLot();
  snap("lote.png");
  {
    auto before = p.loops[0];
    auto neighbour = p.loops[1];
    p.playing = true;
    p.cursor = 998;
    p.stepLoop(1);
    if (p.cursor != 998)
      return 108;
    p.selectLoop(0, true);
    Buf markers(2, 8192);
    for (int j = 0; j < 8192; j++)
      for (int c = 0; c < 2; c++)
        markers.setSample(c, j, float(j / 1024));
    for (int i = 0; i < 8; i++)
      for (int k = 0; k < 8; k++) {
        int code = eightFlag | (k << (3 * (7 - i)));
        if (arrangeBlocks(markers, code)->getSample(0, i * 1024 + 512) != k)
          return 124;
      }

    for (int j = 0; j < 8192; j++)
      for (int c = 0; c < 2; c++)
        markers.setSample(c, j, float(1 + j / 2048) * .1f);
    for (int i = 0; i < 256; ++i) {
      auto arranged = arrangeBlocks(markers, i);
      for (int k = 0; k < 4; k++)
        if (std::abs(arranged->getSample(0, k * 2048 + 1024) -
                     .1f * (1 + ((i >> (6 - 2 * k)) & 3))) > .0001f)
          return 119;
      auto seq = orderOf(i);
      if (((seq[0] * 4 + seq[1]) * 4 + seq[2]) * 4 + seq[3] != i)
        return 109;
    }
    p.tryForm(18);
    while (p.busy)
      Thread::sleep(10);
    if (p.loops[0] == before || p.loops[1] != neighbour ||
        p.loops[0]->getNumSamples() != before->getNumSamples())
      return 110;
    panel.showBoxes();
    auto suggestions = p.mixState[0].phrasing.picks;
    std::sort(suggestions.begin(), suggestions.end());
    if (std::adjacent_find(suggestions.begin(), suggestions.end()) !=
        suggestions.end())
      return 118;
    p.tryForm(-1);
    while (p.busy)
      Thread::sleep(10);
    if (p.loops[0] != before)
      return 111;
    std::cout << "256 orders + sync + restore OK" << std::endl;
    panel.showLot();
  }
  p.discard(2);
  if (p.kept() != 18)
    return 55;
  std::cout << "Discard + restore + drag group + export 17 OK" << std::endl;
  panel.showBank();
  snap("banco.png");
  if (!p.ai) {
    auto fav = p.loops[0];
    p.similar();
    while (p.busy)
      Thread::sleep(10);
    if (p.loops.size() != 21 || p.loops[0] != fav || !p.stars[0])
      return 112;
    std::cout << "More like this + favourite safe OK" << std::endl;
  }
  p.recallTake(list[0]);
  while (p.busy)
    Thread::sleep(20);
  if (p.loops.size() != 1 || p.chops[0].findNote(48) != 0 ||
      !p.chops[0].settings[0].reverse || p.chops[0].settings[0].pitch != 4 ||
      p.chops[0].mode != 2)
    return 50;
  std::cout << "FX A/B + MIDI file + bank round trip OK" << std::endl;
  panel.demoBars(6);
  p.projectKey = 0;
  p.generate();
  while (p.busy)
    Thread::sleep(10);
  if (p.used.v[1] != 6 || p.loops.size() != 1)
    return 160;
  auto sixBase = p.loops[0];
  panel.showBoxes();
  snap("seis.png");
  panel.demoLength(8);
  while (p.busy)
    Thread::sleep(10);
  if (p.takeBars(0) != 8 ||
      p.loops[0]->getNumSamples() != int(round(44100. * 1920 / 137.5)) ||
      p.chops[0].at[p.chops[0].count] != p.loops[0]->getNumSamples())
    return 161;
  snap("ocho.png");
  auto extended = p.loops[0];
  if (!writeLoop(file.getSiblingFile("extend.wav"), extended))
    return 162;
  {
    MemoryBlock data;
    p.getStateInformation(data);
    Plugin copy;
    copy.setStateInformation(data.getData(), int(data.getSize()));
    if (copy.takeBars(0) != 8 || copy.loops.size() != 1 ||
        Plugin::audioHash(*copy.loops[0]) != Plugin::audioHash(*extended))
      return 163;
    copy.tryForm(-1);
    while (copy.busy)
      Thread::sleep(5);
    if (Plugin::audioHash(*copy.loops[0]) != Plugin::audioHash(*sixBase))
      return 164;
  }
  p.tryForm(BarSequence::expand(false).encode());
  while (p.busy)
    Thread::sleep(10);
  if (!writeLoop(file.getSiblingFile("twice.wav"), p.loops[0]) ||
      Plugin::audioHash(*p.loops[0]) == Plugin::audioHash(*extended))
    return 165;
  panel.demoRoll();
  for (int id : p.mixState[0].phrasing.picks)
    if (!BarSequence::decode(id).valid(6))
      return 166;
  p.tryForm(-1);
  while (p.busy)
    Thread::sleep(10);
  if (p.loops[0] != sixBase || p.takeBars(0) != 6)
    return 167;
  std::cout << "Six to eight stretch + repeat + restore + state OK"
            << std::endl;
  panel.demoBars(3);
  p.projectKey = 0;
  for (int pattern : {1, 19}) {
    p.cfg.pattern = pattern;
    p.generate();
    while (p.busy)
      Thread::sleep(20);
    if (p.used.v[1] != 4 || p.loops.size() != 1 ||
        p.loops[0]->getNumSamples() != int(round(44100. * 960 / 137.5)))
      return 105;
    if (!writeLoop(file.getSiblingFile(pattern == 1 ? "stretchABC.wav"
                                                    : "repeatAABC.wav"),
                   p.loops[0]))
      return 106;
    if (pattern == 1) {
      snap("ritmo.png");
      auto prevPattern = p.cfg.pattern;
      p.cfg.pattern = 19;
      snap("repetir.png");
      p.cfg.pattern = prevPattern;
      auto orig = p.loops[0];
      auto choice = p.mixState[0].phrasing.picks[0];
      p.tryForm(-1 - choice);
      while (p.busy)
        Thread::sleep(10);
      if (p.loops[0] == orig ||
          p.loops[0]->getNumSamples() != orig->getNumSamples())
        return 113;
      p.tryForm(-1);
      while (p.busy)
        Thread::sleep(10);
      if (p.loops[0] != orig)
        return 114;
      p.tryForm(18);
      while (p.busy)
        Thread::sleep(10);
      if (p.loops[0] == orig ||
          p.loops[0]->getNumSamples() != orig->getNumSamples())
        return 120;
      panel.showBoxes();
      snap("patrones3.png");
      panel.showLot();
    }
  }
  for (int n = 1; n <= 8; n++)
    for (int dest : {n, 2, 4, 8, 16})
      if (dest >= n)
        for (bool stretch : {true, false}) {
          auto q = BarSequence::recipe(n, dest, stretch);
          if (!q.valid(n) || BarSequence::decode(q.pack()).label() != q.label())
            return 180;
        }
  {
    Composer c;
    c.sync(6, BarSequence::recipe(6, 8), 3, true, false);
    for (int i = 0; i < 20; i++) {
      c.roll();
      if (c.total != 4)
        return 183;
      for (auto a : c.picks)
        if (!c.allowed(a) || a.bar[0] != 0 || a.bar[1] != 8)
          return 184;
    }
    c.sync(6, c.q, 255, true, false);
    if (c.total)
      return 185;
  }
  panel.demoBars(8);
  p.cfg.pattern = 0;
  p.cfg.layout = BarSequence::recipe(8, 16).pack();
  p.cfg.locks = 3;
  p.generate();
  while (p.busy)
    Thread::sleep(10);
  if (p.loops.size() != 1 || p.takeBars(0) != 16 ||
      p.loops[0]->getNumSamples() != int(round(44100. * 3840 / 137.5)))
    return 181;
  panel.showBoxes();
  snap("dieciseis.png");
  {
    MemoryBlock data;
    p.getStateInformation(data);
    Plugin copy;
    copy.setStateInformation(data.getData(), int(data.getSize()));
    if (copy.loops.size() != 1 || copy.takeBars(0) != 16 ||
        copy.mixState[0].locks != 3 || !copy.mixState[0].original)
      return 182;
    auto h = Plugin::audioHash(*copy.loops[0]);
    copy.tryForm(-1);
    while (copy.busy)
      Thread::sleep(5);
    if (copy.takeBars(0) != 8)
      return 186;
    copy.tryForm(copy.mixState[0].previousForm);
    while (copy.busy)
      Thread::sleep(5);
    if (copy.takeBars(0) != 16 || Plugin::audioHash(*copy.loops[0]) != h)
      return 187;
  }
  {
    auto original = p.loops[0];
    auto hash = Plugin::audioHash(*original);
    p.studio(9, 3);
    while (p.busy)
      Thread::sleep(5);
    if (p.loops.size() != 2 || Plugin::audioHash(*original) != hash ||
        Plugin::audioHash(*p.loops[1]) == hash)
      return 188;
    p.selectLoop(0, true);
    p.studio(31);
    while (p.busy)
      Thread::sleep(5);
    if (p.loops.size() != 3)
      return 189;
    for (int k = 0; k < original->getNumSamples() / 8; k++)
      if (original->getSample(0, k) != p.loops[2]->getSample(0, k))
        return 190;
    if (!writeLoop(file.getSiblingFile("float-test.wav"), original, 32))
      return 191;
    if (lab::harmony(*original, 16, file.getSiblingFile("harm-test.mid"))
            .isEmpty())
      return 192;
    std::cout << "Studio lock + edit + MIDI + float OK" << std::endl;
  }
  p.testStudio = file.getSiblingFile("studio-tests");
  p.studio(70);
  while (p.busy)
    Thread::sleep(5);
  if (p.chordNames.size() != 16)
    return 193;
  p.smartFind();
  while (p.busy)
    Thread::sleep(5);
  if (p.zones.empty())
    return 194;
  p.studio(74);
  while (p.busy)
    Thread::sleep(5);
  if (p.testStudio.getChildFile("History")
          .findChildFiles(File::findFiles, false, "*.lmkbatch")
          .isEmpty())
    return 195;
  snap("studio.png");
  {
    Plugin probe;
    MemoryBlock saved;
    p.getStateInformation(saved);
    probe.setStateInformation(saved.getData(), int(saved.getSize()));
    if (probe.loops.size() != 3 || probe.takeBars(1) != 16)
      return 201;
    auto wait = [&] {
      while (probe.busy)
        Thread::sleep(5);
    };
    probe.selectLoop(1, false);
    auto hash = Plugin::audioHash(*probe.loops[1]);
    auto q = BarSequence::recipe(8, 16);
    std::swap(q.bar[2], q.bar[6]);
    probe.tryForm(q.pack());
    wait();
    if (Plugin::audioHash(*probe.mixState[1].original) != hash)
      return 202;
    probe.navigatePattern(false);
    wait();
    if (Plugin::audioHash(*probe.loops[1]) != hash)
      return 203;
    probe.retune(1, 0, 3);
    wait();
    probe.cursor = 1234;
    probe.previewPattern(q);
    for (int j = 0; j < 2000; j++) {
      Thread::sleep(5);
      ScopedLock g(probe.lock);
      if (probe.patternPreview)
        break;
    }
    Ptr preview;
    {
      ScopedLock g(probe.lock);
      preview = probe.patternPreview;
    }
    if (!preview)
      return 204;
    probe.cancelPreview();
    if (probe.cursor != 1234)
      return 205;
    probe.tryForm(q.pack());
    wait();
    if (Plugin::audioHash(*preview) != Plugin::audioHash(*probe.loops[1]))
      return 206;
    auto q2 = q;
    std::swap(q2.bar[0], q2.bar[4]);
    probe.tryForm(q2.pack());
    wait();
    probe.navigatePattern(false);
    wait();
    probe.navigatePattern(false);
    wait();
    if (probe.mixState[1].form != -1)
      return 207;
    probe.navigatePattern(true);
    wait();
    if (probe.sequence(1).pack() != q.pack())
      return 208;
    probe.fitTempo(150);
    wait();
    if (probe.used.tempo != 150 || probe.loops[1]->getNumSamples() != 1128960 ||
        probe.chops[1].at[probe.chops[1].count] != 1128960)
      return 209;
    struct SimulatedHost : AudioPlayHead {
      PositionInfo pos;
      Optional<PositionInfo> getPosition() const override { return pos; }
    } transport;
    transport.pos.setIsPlaying(true);
    transport.pos.setBpm(150.);
    transport.pos.setPpqPosition(3.95);
    transport.pos.setPpqPositionOfLastBarStart(0.);
    probe.setPlayHead(&transport);
    probe.prepareToPlay(48000, 512);
    probe.follow = true;
    Buf bus(2, 512);
    bus.clear();
    MidiBuffer midi;
    probe.selectLoop(1, true);
    probe.processBlock(bus, midi);
    probe.selectLoop(0, true);
    if (probe.selected != 1 || probe.queued != 0)
      return 211;
    transport.pos.setPpqPosition(3.98);
    probe.processBlock(bus, midi);
    if (probe.selected != 1)
      return 212;
    transport.pos.setPpqPosition(4.005);
    transport.pos.setPpqPositionOfLastBarStart(4.);
    probe.processBlock(bus, midi);
    if (probe.selected != 0 || probe.queued != -1 ||
        std::abs(probe.cursor -
                 (.005 * 44100 * 60 / 150 + 512. * 44100 / 48000)) > 1)
      return 213;
    probe.setPlayHead(nullptr);
    probe.testStudio = file;
    probe.historyOn = true;
    probe.fitTempo(130);
    wait();
    if (probe.used.tempo != 150)
      return 210;
    std::cout
        << "Preview / edit parity, undo x2, tempo fit and failed backup OK"
        << std::endl;
  }

  p.selectLoop(0, true);
  auto initial = p.loops.size();
  p.studio(37, 4, file.getSiblingFile("float-test.wav"));
  while (p.busy)
    Thread::sleep(5);
  if (p.loops.size() != initial + 1)
    return 196;
  for (int id : {1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12,
                 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24}) {
    auto x = lab::part(*p.loops[0], 0, 44100);
    lab::edit(*x, id, {});
    if (x->getNumSamples() != 44100 ||
        !std::isfinite(x->getMagnitude(0, 44100)) ||
        x->getMagnitude(0, 44100) > 1.001)
      return 197;
  }
  for (int id : {71, 72, 73, 75, 76, 77, 79, 33, 34, 35, 30}) {
    p.studio(id);
    while (p.busy)
      Thread::sleep(5);
  }
  if (p.loops.size() != initial + 12 || !p.preferences)
    return 198;
  std::cout << "Fusion + 24 transformations + sections + MIDI + profile OK"
            << std::endl;
  std::cout << "Regions + history + chords OK" << std::endl;
  std::cout << "1-8 to 16 + state OK" << std::endl;
  std::cout << "3 to 4 batch + export OK" << std::endl;
  // Compare identical audio, tempo, selection and transformations. Only the
  // producer flag differs.
  {
    p.ai = false;
    p.projectKey = 0;
    p.cfg.path = file.getFullPathName();
    p.cfg.left = 0;
    p.cfg.right = 1;
    p.cfg.stretch = 100;
    panel.demoBars(8);
    p.cfg.pattern = p.cfg.locks = 0;
    p.cfg.layout = 0;
    p.cfg.v[2] = 6;
    p.cfg.v[3] = p.cfg.v[4] = p.cfg.v[5] = p.cfg.v[6] = 0;
    p.cfg.v[7] = 1;
    p.cfg.producer = 0;
    p.generate();
    while (p.busy)
      Thread::sleep(10);
    if (p.loops.size() != 6)
      return 221;
    std::vector<int64> positions;
    auto measure = [&](bool before) {
      float sum = 0;
      for (int i = 0; i < int(p.loops.size()); i++) {
        auto pr = describe(*p.loops[i]);
        sum += productionScore(pr, 121);
        if (before)
          positions.push_back(p.mixState[i].phrasing.motif.start);
      }
      std::cout << (before ? "Default" : "Atlanta") << " takes "
                << p.loops.size() << " mean profile fit "
                << sum / p.loops.size() << std::endl;
    };
    measure(true);
    if (!writeLoop(file.getSiblingFile("standard.wav"), p.loops[0]))
      return 222;
    p.cfg.producer = 121;
    p.generate();
    while (p.busy)
      Thread::sleep(10);
    if (!p.loops.size() || p.loops.size() > 6 || p.used.producer != 121)
      return 223;
    int novel = 0;
    for (int i = 0; i < int(p.loops.size()); i++) {
      if (!p.mixState[i].producerData)
        return 224;
      auto pos = p.mixState[i].phrasing.motif.start;
      if (std::find(positions.begin(), positions.end(), pos) == positions.end())
        novel++;
    }
    std::cout << "Map " << bool(p.phrases) << " starts ";
    for (auto x : positions)
      std::cout << x << " ";
    for (int k = 0; k < int(p.loops.size()); ++k)
      std::cout << "new " << p.mixState[k].phrasing.motif.start << " ";
    std::cout << std::endl;
    if (!novel)
      return 225;
    measure(false);
    std::cout << "Different starts " << novel << std::endl;
    if (!writeLoop(file.getSiblingFile("atlanta.wav"), p.loops[0]))
      return 226;
    panel.demoProducer();
    snap("productor.png");
    panel.showLot();
    snap("seleccion.png");
    MemoryBlock data;
    p.getStateInformation(data);
    Plugin restored;
    restored.setStateInformation(data.getData(), int(data.getSize()));
    if (restored.cfg.producer != 121 || restored.used.producer != 121 ||
        restored.mixState[0].producerData != p.mixState[0].producerData)
      return 227;
    Buf silence(2, 44100);
    silence.clear();
    if (!describe(silence).silent)
      return 228;
    Buf low(2, 44100), high(2, 44100);
    for (int j = 0; j < 44100; j++)
      for (int c = 0; c < 2; c++) {
        low.setSample(
            c, j,
            .4f * std::sin(j * 2. * MathConstants<double>::pi * 65 / 44100));
        high.setSample(
            c, j,
            .4f * std::sin(j * 2. * MathConstants<double>::pi * 880 / 44100));
      }
    if (describe(low).report.low + .5f > describe(high).report.low)
      return 229;
    if (!p.phrases)
      return 231;
    auto &map = *p.phrases;
    for (int style = 1; style <= 4; style++) {
      auto a = map.evaluate(0, 44100);
      if (!std::isfinite(a.merit) ||
          !std::isfinite(productionScore(describe(*p.loops[0]), style | 120)))
        return 230;
    }
    std::cout << "Producer ranking + state + 808 separation metric OK"
              << std::endl;
  }

  return 0;
}
