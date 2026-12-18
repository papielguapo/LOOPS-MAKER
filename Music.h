// Offline phrase analysis. Coordinates always refer to the untransposed source.
struct Motif {
  std::array<float, 12> notes{};
  std::array<float, 8> dynamics{};
  int64 start = -1, span = 0;
  float merit = 0;
};
template <size_t N>
float likeness(const std::array<float, N> &a, const std::array<float, N> &b) {
  float dot = 0, aa = 0, bb = 0;
  for (size_t i = 0; i < N; ++i) {
    dot += a[i] * b[i];
    aa += a[i] * a[i];
    bb += b[i] * b[i];
  }
  return aa * bb > 1.e-14f ? dot / std::sqrt(aa * bb) : 0.f;
}
using Chroma = std::array<float, 12>;
float resolve(const Chroma &tail, const Chroma &head) {
  float shared = likeness(tail, head);
  // Include dominant and subdominant motion, not only identical chords.
  Chroma fifth{}, fourth{};
  for (int i = 0; i < 12; i++) {
    fifth[i] = tail[(i + 7) % 12];
    fourth[i] = tail[(i + 5) % 12];
  }
  return jmax(shared, .87f * likeness(fifth, head),
              .78f * likeness(fourth, head));
}
Chroma localNotes(const Buf &audio, int start, double rate, dsp::FFT &fft) {
  constexpr int n = 4096;
  std::array<float, n * 2> x{};
  Chroma notes{};
  int count = jmin(n, audio.getNumSamples() - start);
  if (count < 512)
    return notes;
  int c =
      audio.getRMSLevel(0, start, count) > audio.getRMSLevel(1, start, count)
          ? 0
          : 1;
  auto y = audio.getReadPointer(c, start);
  for (int j = 0; j < count; j++)
    x[j] = y[j] * (.5f - .5f * std::cos(float(j) * 6.283185307f / count));
  fft.performFrequencyOnlyForwardTransform(x.data(), true);
  for (int j = 2; j < n / 2 - 1; j++) {
    double hz = j * rate / n;
    if (hz > 2100)
      break;
    if (hz < 70 || x[j] <= x[j - 1] || x[j] <= x[j + 1])
      continue;
    hz = (j + .5 * (x[j - 1] - x[j + 1]) / (x[j - 1] + x[j + 1] - 2 * x[j])) *
         rate / n;
    int key = int(std::round(69 + 12 * std::log2(hz / 440.)));
    notes[key % 12] += std::sqrt(x[j]);
  }
  return notes;
}
struct MusicMap {
  int hop = 1;
  int64 origin = 0;
  std::vector<float> envelope;
  std::vector<Chroma> chords;
  float peak = 0;
  bool build(AudioFormatReader &rd, double l, double r,
             const std::atomic<bool> &cancel) {
    origin = int64(rd.lengthInSamples * l);
    int64 total = int64(rd.lengthInSamples * r) - origin;
    if (total < 4096 || rd.sampleRate < 8000)
      return false;
    hop = jmax(80, int(rd.sampleRate * .01));
    // Bound scan memory for long recordings.
    if (total / hop > 720000)
      return false;
    Buf chunk(2, hop * 50 + 4096);
    dsp::FFT fft(12);
    for (int64 j = 0; j < total && !cancel; j += hop * 50) {
      int n = int(jmin<int64>(chunk.getNumSamples(), total - j));
      if (!rd.read(&chunk, 0, n, origin + j, true, true))
        return false;
      for (int k = 0; k < 50 && k * hop < n; k++) {
        int start = k * hop, count = jmin(hop, n - start);
        float amp = jmax(chunk.getRMSLevel(0, start, count),
                         chunk.getRMSLevel(1, start, count));
        peak = jmax(peak, amp);
        envelope.push_back(amp);
        if (k % 10 == 0)
          chords.push_back(localNotes(chunk, start, rd.sampleRate, fft));
      }
    }
    return !cancel && peak > 1.e-6f && !chords.empty();
  }
  float level(int i) const {
    return envelope[size_t(jlimit(0, int(envelope.size()) - 1, i))];
  }
  const Chroma &chord(int i) const {
    return chords[size_t(jlimit(0, int(chords.size()) - 1, i / 10))];
  }
  float avg(int i, int n) const {
    float a = 0;
    for (int j = 0; j < n; ++j)
      a += level(i + j);
    return a / n;
  }
  Motif evaluate(int64 start, int span) const {
    Motif m;
    m.start = start;
    m.span = span;
    int a = int((start - origin) / hop), duration = jmax(1, span / hop),
        z = a + duration;
    float pre = avg(a - 9, 8), body = avg(a + 1, 10), last = avg(z - 6, 6),
          prior = avg(z - 19, 10);
    float scale = peak * .015f + .000001f;
    float attack = jlimit(0.f, 1.f, (body - pre) / (body + pre + scale));
    float release = jlimit(0.f, 1.f, (prior - last) / (last + prior + scale));
    float coverage = 0, mean = 0, contrast = 0, prev = 0;
    for (int k = 0; k < 32; k++) {
      int i = a + int(int64(duration) * (2 * k + 1) / 64);
      auto y = level(i);
      coverage += jmin(1.f, y / (scale * 3));
      mean += y;
      m.dynamics[k / 4] += y;
      if (k)
        contrast += std::abs(y - prev);
      prev = y;
      auto &c = chord(i);
      for (int h = 0; h < 12; h++)
        m.notes[h] += c[h];
    }
    float join = resolve(chord(z - 14), chord(a + 7));
    float cut = jlimit(0.f, 1.f, (last - prior) / (last + prior + scale));
    float movement = jmin(1.f, contrast / (mean + scale) * 2);
    float startBeat = 0;
    for (int k = 1; k < 4; k++) {
      int i = a + duration * k / 4;
      float before = avg(i - 5, 4), after = avg(i, 6);
      startBeat += jmax(0.f, (after - before) / (after + before + scale)) / 3;
    }
    m.merit =
        (.22f * attack + .16f * release + .2f * join + .2f * coverage / 32 +
         .10f * movement + .12f * startBeat - .16f * cut) *
        jmin(1.f, mean / (scale * 64));
    return m;
  }
  Motif choose(int64 first, int64 room, int span, int index, int count,
               bool anchor, int variation, const Motif *reference,
               const std::vector<Motif> *prior) const {
    if (anchor || room == 0)
      return evaluate(first, span);
    int64 left = reference ? 0 : room * index / count,
          right = reference ? room : room * (index + 1) / count;
    // Sample the onset grid. Keep the candidate inside the user's handles.
    int64 stride = jmax<int64>(hop, (right - left) / 12000);
    Random random(73 + index * 7919 + variation * 373);
    float top = -1.e6f;
    Motif picked;
    for (int64 j = left; j <= right; j += stride) {
      auto m = evaluate(first + j, span);
      float score = m.merit;
      if (variation)
        score += .11f * random.nextFloat();
      if (reference)
        score = .36f * score + .43f * likeness(reference->notes, m.notes) +
                .21f * likeness(reference->dynamics, m.dynamics);
      if (prior) {
        float overlap = 0;
        for (auto &q : *prior)
          if (q.start >= 0)
            overlap = jmax(overlap, 1.f - float(std::abs(m.start - q.start)) /
                                              jmax(1, span));
        score -= (reference ? .8f : .36f) * overlap * overlap;
      }
      if (score > top) {
        top = score;
        picked = m;
      }
    }
    return picked;
  }
};
float auditionGain(const Buf &b) {
  int n = b.getNumSamples();
  float rms = std::sqrt(.5f * (std::pow(b.getRMSLevel(0, 0, n), 2.f) +
                               std::pow(b.getRMSLevel(1, 0, n), 2.f)));
  return jmin(.93f / jmax(.001f, b.getMagnitude(0, n)),
              jlimit(.35f, 1.45f, .114f / jmax(.0001f, rms)));
}

struct Phrasing {
  Motif motif;
  Ptr three;
  int pitch = 0, originalId = 0;
  std::array<int, 4> picks{};
};
std::array<int, 4> orderOf(int code) {
  return {(code >> 6) & 3, (code >> 4) & 3, (code >> 2) & 3, code & 3};
}
String formName(int code) {
  String name;
  for (int k : orderOf(code))
    name += String::charToString(juce_wchar('A' + k));
  return name;
}
constexpr int eightFlag = 1 << 24;
int expandPairs(int code) {
  int seq = 0;
  for (int k : orderOf(code))
    seq = (seq << 6) | (2 * k << 3) | (2 * k + 1);
  return eightFlag | seq;
}
int barAt(int code, int i) { return (code >> (3 * (7 - i))) & 7; }
String eightLabel(int code) {
  String name;
  for (int i = 0; i < 8; i++)
    name += String::charToString('A' + barAt(code, i));
  return name;
}
Ptr arrangeBlocks(const Buf &source, int code) {
  int n = source.getNumSamples();
  int count = code >= eightFlag ? 8 : 4;
  int order[8]{};
  for (int i = 0; i < count; i++)
    order[i] = count == 8 ? barAt(code, i) : orderOf(code)[i];
  auto out = std::make_shared<Buf>(2, n);
  for (int i = 0; i < count; i++) {
    int a = int64(n) * i / count, z = int64(n) * (i + 1) / count,
        x = int64(n) * order[i] / count, y = int64(n) * (order[i] + 1) / count;
    for (int c = 0; c < 2; ++c) {
      out->copyFrom(c, a, source, c, x, jmin(z - a, y - x));
      if (y - x < z - a)
        out->setSample(c, z - 1, source.getSample(c, y - 1));
    }
    if (!i || order[i - 1] + 1 != order[i]) {
      if (i)
        out->applyGainRamp(a - 128, 128, 1, 0);
      out->applyGainRamp(a, 128, 0, 1);
    }
  }
  out->applyGainRamp(n - 128, 128, 1, 0);
  return out;
}
// Score joins including the wrap back to the first block. The manual
// catalogue remains exhaustive, even when automatic suggestions avoid stutters.
std::array<int, 4> recommend(const Buf &source, bool three, int original) {
  dsp::FFT fft(12);
  Chroma heads[4], tails[4];
  float start[4]{}, end[4]{}, motion[4]{};
  int count = three ? 3 : 4, n = source.getNumSamples();
  for (int k = 0; k < count; k++) {
    int a = int64(k) * n / count, z = int64(k + 1) * n / count;
    int w = jmin(4096, (z - a) / 3);
    if (w < 1)
      return {};
    heads[k] = localNotes(source, a, 44100, fft);
    tails[k] = localNotes(source, z - w, 44100, fft);
    start[k] = source.getRMSLevel(0, a, w);
    end[k] = source.getRMSLevel(0, z - w, w);
    motion[k] = 1 - likeness(heads[k], tails[k]);
  }
  std::vector<std::pair<float, int>> scores;
  for (int code = three ? 1 : 0; code <= (three ? 54 : 255); ++code) {
    if (code == original)
      continue;
    auto f = patternFor(three ? code : 1);
    auto order = three ? f.order : orderOf(code);
    int length = three ? f.count() : 4;
    int seen[4]{}, different = 0;
    float value = order[0] == 0 ? .36f : 0.f;
    for (int i = 0; i < length; ++i) {
      int k = order[i], next = order[(i + 1) % length];
      if (!seen[k]++)
        ++different;
      value += .62f * resolve(tails[k], heads[next]) +
               .38f * (1 - std::abs(start[next] - end[k]) /
                               (start[next] + end[k] + .00001f));
      if (next == k)
        value -= .25f;
      if (next == k + 1)
        value += .19f;
    }
    if (different < 3)
      continue;
    value /= length;
    if (three && !f.repeat)
      value += .10f * (1 - motion[f.extra]);
    scores.emplace_back(-value, code);
  }
  std::sort(scores.begin(), scores.end());
  std::array<int, 4> best{};
  int j = 0;
  for (auto &pair : scores) {
    if (three && j < 2 && ((pair.second <= 18) != (j == 0)))
      continue;
    best[j++] = pair.second;
    if (j == 4)
      break;
  }
  // Fill up if all of one family ranked ahead of the other.
  for (auto &pair : scores)
    if (j < 4 && std::find(best.begin(), best.begin() + j, pair.second) ==
                     best.begin() + j)
      best[j++] = pair.second;
  return best;
}
