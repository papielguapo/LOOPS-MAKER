// Offline operations only. Each render starts from an immutable take.
namespace lab {
struct Chord {
  int root = -1;
  bool minor = false;
  String name() const {
    return root < 0 ? "?"
                    : MidiMessage::getMidiNoteName(60 + root, true, false, 4) +
                          (minor ? "m" : "");
  }
};
Chord analyse(const Buf &b, int a, int z, dsp::FFT &fft) {
  Chroma sum{};
  for (int i = 0; i < 8; i++) {
    int x = a + (z - a) * i / 8;
    auto c = localNotes(b, x, 44100, fft);
    for (int k = 0; k < 12; k++)
      sum[k] += c[k];
  }
  auto h = inferHarmony(sum);
  int k = h.root;
  if (h.confidence < .025f)
    return {};
  return {k, sum[(k + 3) % 12] > sum[(k + 4) % 12]};
}
String harmony(const Buf &b, int bars, File midi = {}) {
  dsp::FFT fft(12);
  StringArray names;
  MidiMessageSequence seq;
  for (int i = 0; i < bars; i++) {
    auto c = analyse(b, int64(b.getNumSamples()) * i / bars,
                     int64(b.getNumSamples()) * (i + 1) / bars, fft);
    names.add(c.name());
    if (c.root >= 0)
      for (int delta : {0, c.minor ? 3 : 4, 7}) {
        int note = 48 + c.root + delta;
        seq.addEvent(MidiMessage::noteOn(1, note, (uint8)90), 3840 * i);
        seq.addEvent(MidiMessage::noteOff(1, note), 3840 * (i + 1) - 1);
      }
  }
  if (midi != File()) {
    seq.addEvent(MidiMessage::endOfTrack(), 3840 * bars);
    MidiFile f;
    f.setTicksPerQuarterNote(960);
    f.addTrack(seq);
    auto out = midi.createOutputStream();
    if (!out || !f.writeTo(*out, 0))
      return "Error MIDI";
  }
  return names.joinIntoString("  ");
}
Ptr part(const Buf &b, int a, int z) {
  auto result = std::make_shared<Buf>(2, z - a);
  for (int c = 0; c < 2; c++)
    result->copyFrom(c, 0, b, c, a, z - a);
  return result;
}
void finish(Buf &b) {
  edgeFade(b, 128);
  float peak = b.getMagnitude(0, b.getNumSamples());
  if (peak > .98f)
    b.applyGain(.98f / peak);
}
double phase(const Buf &b) {
  double ll = 0, lr = 0, rr = 0;
  for (int j = 0; j < b.getNumSamples(); j += 4) {
    double l = b.getSample(0, j), r = b.getSample(1, j);
    ll += l * l;
    rr += r * r;
    lr += l * r;
  }
  return lr / sqrt(1.e-24 + ll * rr);
}
struct Vinyl {
  float wow = .5f, drive = .4f, noise = 0, wear = .3f;
};
void colour(Buf &b, int id, Vinyl v) {
  int n = b.getNumSamples();
  Random rng(714);
  auto dry = part(b, 0, n);
  for (int c = 0; c < 2; c++) {
    float lp = 0;
    auto y = b.getWritePointer(c);
    for (int t = 0; t < n; t++) {
      float u = float(t) / n;
      float x = y[t];
      if (id == 10) {
        double d = 70 * v.wow * sin(t * .000102) + 5 * v.wow * sin(t * .00093);
        auto pos = jlimit(0., double(n - 2), t + d);
        int k = int(pos);
        x = dry->getSample(c, k) +
            (dry->getSample(c, k + 1) - dry->getSample(c, k)) * (pos - k);
        x = tanhf(x * (1 + 3 * v.drive)) / (1 + v.drive) +
            v.noise * (rng.nextFloat() - .5f) * .017f;
      }
      if (id == 10 || id == 11 || id == 12 || id == 15 || id == 17) {
        lp += (x - lp) * (id == 10   ? .85f - .76f * v.wear
                          : id == 11 ? .04f + .6f * u
                                     : .18f);
        x = lp;
      }
      if (id == 11)
        x *= sqrtf(u);
      if (id == 12)
        x *= 1 - u;
      if (id == 13)
        x *= fmodf(u * 4, 1.f) > .68f ? .22f : 1.f;
      if (id == 14)
        x *= .65f + .35f * sinf(u * 6.283185f * 8);
      if (id == 15 && t > 15435)
        x += .36f * y[t - 15435];
      y[t] = x;
    }
  }
}
void envelope(Buf &b, int msIn, int msOut) {
  int n = b.getNumSamples();
  int a = jmin(n / 2, msIn * 44), z = jmin(n / 2, msOut * 44);
  if (a)
    b.applyGainRamp(0, a, 0, 1);
  if (z)
    b.applyGainRamp(n - z, z, 1, 0);
}
void speed(Buf &b, double ratio) {
  int n = b.getNumSamples();
  auto dry = part(b, 0, n);
  for (int c = 0; c < 2; c++)
    for (int i = 0; i < n; i++) {
      double pos = fmod(i * ratio, double(n));
      int k = int(pos);
      b.setSample(c, i,
                  dry->getSample(c, k) * (1 - (pos - k)) +
                      dry->getSample(c, (k + 1) % n) * (pos - k));
    }
}
void trim(Buf &b) {
  int n = b.getNumSamples(), a = 0, z = n;
  float floor = b.getMagnitude(0, n) * .012f;
  while (a < n - 1 &&
         jmax(abs(b.getSample(0, a)), abs(b.getSample(1, a))) < floor)
    a++;
  while (z > a + 1 &&
         jmax(abs(b.getSample(0, z - 1)), abs(b.getSample(1, z - 1))) < floor)
    z--;
  if (z - a > 4096 && z - a < n - 128) {
    auto x = part(b, a, z);
    stretchPhrase(*x, n, 0);
    b.makeCopyOf(*x);
  }
}
void edit(Buf &b, int id, Vinyl vinyl) {
  int n = b.getNumSamples();
  switch (id) {
  case 1:
    b.addFrom(0, 0, b, 1, 0, n);
    b.applyGain(0, 0, n, .5f);
    b.copyFrom(1, 0, b, 0, 0, n);
    break;
  case 2:
    std::swap_ranges(b.getWritePointer(0), b.getWritePointer(0) + n,
                     b.getWritePointer(1));
    break;
  case 3:
    trim(b);
    break;
  case 4:
  case 5:
    speed(b, id == 4 ? .5 : 2.);
    break;
  case 6:
  case 7:
    speed(b, pow(2., (id == 6 ? -10. : 10.) / 1200.));
    break;
  case 8:
    envelope(b, 25, 120);
    break;
  case 9:
    b.reverse(0, n);
    break;
  case 16:
    stretchPhrase(b, n, 7);
    break;
  case 17:
    stretchPhrase(b, n, -5);
    colour(b, id, vinyl);
    break;
  case 18:
    b.applyGain(.7f);
    break;
  case 19:
    b.applyGain(1.4f);
    break;
  case 20:
    b.clear();
    break;
  case 21:
    stretchPhrase(b, n, -12);
    break;
  case 22:
    stretchPhrase(b, n, 12);
    break;
  case 23:
    envelope(b, 100, 0);
    break;
  case 24:
    envelope(b, 0, 260);
    break;
  default:
    colour(b, id, vinyl);
  }
  finish(b);
}
float similarity(const Profile &a, const Profile &b) {
  float d = 0;
  for (int k = 0; k < 28; k++) {
    float x = a.fingerprint[k] - b.fingerprint[k];
    d += x * x;
  }
  return expf(-1.6f * d);
}
struct Region {
  double a = 0, z = 0;
  float merit = 0;
  String label;
};
std::vector<Region> find(MusicMap &m, int64 total, double l, double r, int span,
                         int density) {
  std::vector<Region> all, chosen;
  int64 begin = int64(l * total), end = int64(r * total);
  span = int(jmin<int64>(span, end - begin));
  if (span < 1024)
    return {};
  for (int64 j = begin; j <= end - span;
       j += jmax<int64>(m.hop, (end - begin) / 3000)) {
    auto f = m.evaluate(j, span);
    float change = 0, sum = 0;
    for (int k = 0; k < 8; k++) {
      sum += f.dynamics[k];
      if (k)
        change += std::abs(f.dynamics[k] - f.dynamics[k - 1]);
    }
    float activity = jmin(1.f, change / (sum + .00001f) * 2);
    float score =
        f.merit - (density < 0 ? 0 : .32f * std::abs(activity - density * .5f));
    String label = activity < .22f  ? "Ambient"
                   : activity > .6f ? "Bounce"
                                    : "Melody";
    all.push_back({double(j) / total, double(j + span) / total, score, label});
  }
  std::stable_sort(all.begin(), all.end(),
                   [](auto &a, auto &b) { return a.merit > b.merit; });
  for (auto &a : all) {
    bool ok = true;
    for (auto &b : chosen)
      if (std::abs(a.a - b.a) < .65 * (a.z - a.a))
        ok = false;
    if (ok)
      chosen.push_back(a);
    if (chosen.size() >= 8)
      break;
  }
  return chosen;
}
} // namespace lab
