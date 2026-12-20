// Offline phrase analysis. Coordinates always refer to the untransposed source.
struct Motif {
  std::array<float, 12> notes{};
  std::array<float, 8> dynamics{};
  std::array<float, 8> harmony{};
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
Chroma localNotes(const Buf &audio, int start, double rate, dsp::FFT &fft,
                  Producer::Band *band = nullptr) {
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
  if (band) {
    float sum = 1.e-12f;
    for (int k = 1; k < n / 2; k++) {
      double f = k * rate / n;
      if (f < 28 || f > 10000)
        continue;
      float e = x[k] * x[k];
      sum += e;
      if (f < 135)
        band->sub += e;
      if (f >= 300 && f <= 3500)
        band->mid += e;
      if (f > 1800)
        band->bright += e;
    }
    band->sub /= sum;
    band->mid /= sum;
    band->bright /= sum;
  }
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
// Chord templates are a confidence-weighted ranking hint only.
// Ambiguous frames (noise, percussion, single notes) do not force a key.
struct HarmonicFrame {
  int root = 0;
  float confidence = 0;
};
HarmonicFrame inferHarmony(const Chroma &c) {
  float sum = 0;
  for (auto v : c)
    sum += v;
  if (sum < 1.e-6f)
    return {};
  float best = 0, runner = 0;
  int root = 0;
  for (int k = 0; k < 12; k++) {
    float third = jmax(c[(k + 3) % 12], c[(k + 4) % 12]),
          fifth = c[(k + 7) % 12];
    float score =
        (c[k] + third + .9f * fifth + .7f * jmin(c[k], third, fifth)) / sum;
    if (score > best) {
      runner = best;
      best = score;
      root = k;
    } else
      runner = jmax(runner, score);
  }
  float support = jmin(c[root], jmax(c[(root + 3) % 12], c[(root + 4) % 12]),
                       c[(root + 7) % 12]) /
                  sum;
  return {root,
          jlimit(0.f, 1.f, (best - runner) * 4) * jmin(1.f, support * 15)};
}
float cadence(HarmonicFrame last, HarmonicFrame first) {
  int move = (last.root - first.root + 12) % 12;
  return jmin(first.confidence, last.confidence) * (move == 7   ? 1.f
                                                    : move == 5 ? .8f
                                                    : move == 0 ? .55f
                                                                : 0.f);
}
// Remove the step between endpoints without inserting silence or shifting
// timing. Use the same short smoothstep window on both stereo channels.
void blendCut(Buf &b, int at) {
  int n = b.getNumSamples(), w = jmin(88, at, n - at);
  if (w < 2)
    return;
  for (int c = 0; c < 2; c++) {
    auto x = b.getWritePointer(c);
    float midpoint = .5f * (x[at - 1] + x[at]);
    for (int j = 0; j < w; j++) {
      float t = j / float(w - 1), a = t * t * (3 - 2 * t);
      for (int i : {at - 1 - j, at + j})
        x[i] = midpoint + a * (x[i] - midpoint);
    }
  }
}
void edgeFade(Buf &b, int width) {
  int n = b.getNumSamples();
  width = jmin(width, n / 2);
  for (int j = 0; j < width; j++) {
    float u = j / float(jmax(1, width - 1)), gain = u * u * (3 - 2 * u);
    for (int c = 0; c < 2; c++) {
      auto x = b.getWritePointer(c);
      x[j] *= gain;
      x[n - 1 - j] *= gain;
    }
  }
}
struct MusicMap {
  int producer = 0;
  std::vector<Producer::Band> bands;
  int hop = 1;
  int64 origin = 0;
  std::vector<float> envelope;
  std::vector<Chroma> chords;
  std::vector<HarmonicFrame> harmonic;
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
      if (n < chunk.getNumSamples())
        chunk.clear();
      if (!rd.read(&chunk, 0, n, origin + j, true, true)) {
        // Compressed streams can report a padded final frame.
        if (j > 0 && total - j <= chunk.getNumSamples() + hop * 50)
          break;
        return false;
      }
      for (int k = 0; k < 50 && k * hop < n; k++) {
        int start = k * hop, count = jmin(hop, n - start);
        float amp = jmax(chunk.getRMSLevel(0, start, count),
                         chunk.getRMSLevel(1, start, count));
        peak = jmax(peak, amp);
        envelope.push_back(amp);
        if (k % 10 == 0) {
          Producer::Band *band = nullptr;
          if (producer) {
            bands.emplace_back();
            band = &bands.back();
          }
          chords.push_back(localNotes(chunk, start, rd.sampleRate, fft, band));
        }
      }
    }
    for (int i = 0; i < int(chords.size()); i++) {
      Chroma window{};
      for (int j = jmax(0, i - 1); j <= jmin(int(chords.size()) - 1, i + 1);
           j++)
        for (int k = 0; k < 12; k++)
          window[k] += chords[j][k] * (j == i ? 2.f : 1.f);
      harmonic.push_back(inferHarmony(window));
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
    float resolution = 0, stability = 0;
    if (!harmonic.empty()) {
      auto frame = [&](int i) {
        return harmonic[size_t(jlimit(0, int(harmonic.size()) - 1, i / 10))];
      };
      auto first = frame(a + 7);
      resolution = cadence(frame(z - 14), first);
      for (int k = 0; k < 8; k++) {
        int start = a + k * duration / 8;
        auto h = frame(start + duration / 16);
        auto h2 = frame(start + duration / 12);
        if (h.root == h2.root)
          stability += jmin(h.confidence, h2.confidence) / 8;
        m.harmony[k] = likeness(chord(start + duration / 16), chord(a + 7));
      }
    }
    // Penalise an attack split between the tail and the next downbeat.
    float split = jlimit(
        0.f, 1.f, (avg(z - 3, 3) - avg(z - 12, 7)) / (prior + last + scale));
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
         .10f * movement + .12f * startBeat - .16f * cut + .09f * resolution +
         .05f * stability - .09f * split) *
        jmin(1.f, mean / (scale * 64));
    if (producer && !bands.empty()) {
      Producer::Report report;
      float repeat = 0, change = 0, progression = 0, low = 0, mid = 0,
            bright = 0;
      for (int k = 0; k < 8; k++) {
        int pos = a + (2 * k + 1) * duration / 16;
        const auto &c = chord(pos);
        const auto &next =
            chord(k == 7 ? a + duration / 16 : pos + duration / 8);
        if (k < 4)
          repeat += likeness(c, chord(pos + duration / 2)) * .25f;
        change += (1 - likeness(c, next)) * .125f;
        progression += resolve(c, next) * .125f;
        auto &b = bands[size_t(jlimit(0, int(bands.size()) - 1, pos / 10))];
        low += b.sub * .125f;
        mid += b.mid * .125f;
        bright += b.bright * .125f;
      }
      float shape = 0;
      for (int k = 0; k < 4; k++)
        shape += .25f * (1 - std::abs(m.dynamics[k] - m.dynamics[k + 4]) /
                                 (m.dynamics[k] + m.dynamics[k + 4] + scale));
      report.hook = (.7f * repeat + .3f * shape) *
                    (.4f + .6f * Producer::unit(change * 4 + movement * .6f));
      report.flow = .7f * progression + .3f * join;
      report.low = 1 - Producer::unit(sqrtf(low) * 1.25f);
      report.vocal = 1 - Producer::unit(.68f * mid + .32f * movement);
      report.fit = Producer::fit(producer, 1 - Producer::unit(bright * 3),
                                 Producer::minorColour(m.notes), movement,
                                 report.hook, report.flow);
      float bodyFit = Producer::unit(coverage / 27.f);
      m.merit = Producer::unit(
          .56f * m.merit + .44f * Producer::score(producer, report) * bodyFit -
          .07f * split);
    }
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
        score = .36f * score + .31f * likeness(reference->notes, m.notes) +
                .12f * likeness(reference->harmony, m.harmony) +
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
  Ptr three, raw;
  int64 layout = 0;
  int locks = 0;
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
    if (i && order[i - 1] + 1 != order[i])
      blendCut(*out, a);
  }
  edgeFade(*out, 128);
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
