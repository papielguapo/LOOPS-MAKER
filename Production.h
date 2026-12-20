// Offline processing at the internal rate of 44100 Hz.
struct Profile {
  std::array<float, 28> fingerprint{};
  float quality = 0;
  Producer::Report report;
  bool silent = false, weak = false;
};
Profile describe(const Buf &audio) {
  Profile p;
  constexpr int n = 2048;
  dsp::FFT fft(11);
  std::array<float, 4096> x{};
  float harmony[8][12]{}, previousPower = 0, transients = 0;
  float tone = 0, rough = 0, mean = 0, peak = 0, edge[2]{}, energy[16]{};
  float bottom = 0, centre = 0, brightness = 0;
  int audible = 0;
  int span = audio.getNumSamples() - n;
  if (span <= 0)
    return p;
  for (int f = 0; f < 64; f++) {
    int start = int(int64(span) * f / 63);
    int ch = audio.getRMSLevel(0, start, n) >= audio.getRMSLevel(1, start, n)
                 ? 0
                 : 1;
    auto y = audio.getReadPointer(ch, start);
    float level = audio.getRMSLevel(ch, start, n);
    peak = jmax(peak, level);
    mean += level;
    energy[f / 4] += level;
    if (f < 4)
      edge[0] += level;
    if (f >= 60)
      edge[1] += level;
    for (int j = 0; j < n; j++)
      x[j] = y[j] * (.5f - .5f * cosf(MathConstants<float>::twoPi * j / n));
    fft.performFrequencyOnlyForwardTransform(x.data(), true);
    float sum = 1.e-9f, peaks = 0, high = 0;
    for (int i = 4; i < 460; i++) {
      float q = x[i] * x[i];
      sum += q;
      if (i > 200)
        high += q;
      if (i < 110 && x[i] > x[i - 1] && x[i] > x[i + 1]) {
        int note = round(69 + 12 * log2(i * 44100. / (440 * n)));
        p.fingerprint[note % 12] += x[i];
        harmony[f / 8][note % 12] += x[i];
        peaks += q;
      }
    }
    float power = 1.e-12f, sub = 0, mid = 0, top = 0;
    for (int k = 2; k < 460; k++) {
      float e = x[k] * x[k];
      power += e;
      if (k <= 6)
        sub += e;
      if (k >= 14 && k < 163)
        mid += e;
      if (k >= 84)
        top += e;
    }
    if (level > .0001f) {
      bottom += sub / power;
      centre += mid / power;
      brightness += top / power;
      audible++;
    }
    if (f > 0)
      transients += jmax(0.f, (sum - previousPower) / (sum + previousPower));
    previousPower = sum;
    tone += peaks / sum;
    rough += high / sum;
  }
  float continuity = 0;
  for (int i = 0; i < 16; i++) {
    continuity += jmin(1.f, energy[i] / (peak + .00001f));
    p.fingerprint[i + 12] = energy[i] / (4 * peak + .00001f);
  }
  float mag = 1e-8f;
  for (int i = 0; i < 12; i++)
    mag += p.fingerprint[i] * p.fingerprint[i];
  for (int i = 0; i < 12; i++)
    p.fingerprint[i] *= 2.f / sqrtf(mag);
  float edgeFit =
      1 - std::abs(edge[0] - edge[1]) / (edge[0] + edge[1] + .00001f);

  float coherence = 0, change = 0, seam = 0;
  for (int k = 0; k < 8; k++) {
    float maxTriad = 0, total = 1e-6f;
    for (int j = 0; j < 12; j++) {
      total += harmony[k][j];
      maxTriad = jmax(maxTriad, harmony[k][j] + harmony[k][(j + 7) % 12] +
                                    jmax(harmony[k][(j + 3) % 12],
                                         harmony[k][(j + 4) % 12]));
    }
    coherence += maxTriad / total;
    float cross = 0, a = 1e-8f, b = 1e-8f;
    for (int j = 0; j < 12; j++) {
      float x = harmony[k][j], y = harmony[(k + 1) % 8][j];
      cross += x * y;
      a += x * x;
      b += y * y;
    }
    float affinity = cross / sqrtf(a * b);
    if (k == 7)
      seam = affinity;
    else
      change += 1 - affinity;
  }
  float movement = jlimit(0.f, 1.f, 1 - std::abs(change / 7 - .35f) / .4f);
  float score = .21f * jmin(1.f, tone / 43) + .16f * continuity / 16 +
                .1f * edgeFit + .1f * seam + .2f * coherence / 8 +
                .12f * movement +
                .11f * jmax(0.f, 1 - rough / 20 - transients / 36);
  p.quality = mean < .0064f ? 0 : 100 * jlimit(0.f, 1.f, score);
  auto &r = p.report;
  float repeated = 0, pulse = 0;
  for (int k = 0; k < 4; k++) {
    Chroma first{}, second{};
    for (int j = 0; j < 12; j++) {
      first[j] = harmony[k][j];
      second[j] = harmony[k + 4][j];
    }
    repeated += likeness(first, second) * .25f;
  }
  for (int j = 0; j < 8; j++)
    pulse += .125f * (1 - std::abs(energy[j] - energy[j + 8]) /
                              (energy[j] + energy[j + 8] + .00001f));
  float variation = Producer::unit(transients / 16);
  r.hook = (.72f * repeated + .28f * pulse) *
           (.3f + .7f * Producer::unit(change * .65f + variation));
  r.flow = Producer::unit(.42f * coherence / 8 + .34f * seam + .24f * movement);
  r.low = 1 - Producer::unit(sqrtf(bottom / jmax(1, audible)) * 1.25f);
  r.vocal = 1 - Producer::unit(.68f * centre / jmax(1, audible) +
                               .32f * continuity / 16);
  r.fit = 1 - Producer::unit(brightness / jmax(1, audible) * 3);
  p.silent = audible < 4 || mean < .0064f;
  p.weak = p.silent || continuity < 2.8f || audible < 20 ||
           (edgeFit < .12f && seam < .18f) || p.quality < 36;
  return p;
}
float productionScore(const Profile &p, int mode) {
  auto r = p.report;
  Chroma notes{};
  std::copy_n(p.fingerprint.begin(), 12, notes.begin());
  float motion = 0;
  for (int k = 13; k < 28; k++)
    motion += std::abs(p.fingerprint[k] - p.fingerprint[k - 1]);
  r.fit = Producer::fit(mode, r.fit, Producer::minorColour(notes),
                        Producer::unit(motion / 2.5f), r.hook, r.flow);
  return p.silent ? 0 : 100 * Producer::score(mode, r);
}
int reportCode(const Profile &p) {
  auto pct = [](float v) { return int(round(100 * Producer::unit(v))); };
  return 1 + pct(p.report.hook) +
         101 * (pct(p.report.flow) +
                101 * (pct(p.report.low) + 101 * pct(p.report.vocal)));
}
std::vector<int> rankTakes(const std::vector<Profile> &all, bool pin = false,
                           const std::vector<Motif> *spans = nullptr) {
  std::vector<int> order;
  std::vector<float> penalties(all.size());
  for (int pass = 0; pass < (int)all.size(); pass++) {
    int winner = -1;
    float top = -1e8;
    for (int i = 0; i < (int)all.size(); i++)
      if (all[i].quality - penalties[i] > top) {
        top = all[i].quality - penalties[i];
        winner = i;
      }
    if (pin && pass == 0)
      winner = 0;
    order.push_back(winner);
    penalties[winner] = 1.e9f;
    for (int i = 0; i < (int)all.size(); i++) {
      float d = 0;
      for (int j = 0; j < 28; j++) {
        float x = all[i].fingerprint[j] - all[winner].fingerprint[j];
        d += x * x;
      }
      penalties[i] = jmax(penalties[i], 48 * expf(-d * 1.6f));
      if (spans && (*spans)[winner].span > 0) {
        auto &prev = (*spans)[winner];
        auto &now = (*spans)[i];
        float shared = jmax(0.f, 1.f - float(std::abs(prev.start - now.start)) /
                                           prev.span);
        penalties[i] = jmax(penalties[i], 42 * shared * shared);
      }
    }
  }
  return order;
}
using Rack = std::array<int, 8>;
Ptr processRack(const Ptr &original, Rack knobs, double bpm) {
  if (knobs == Rack{})
    return original;
  int n = original->getNumSamples();
  auto out = std::make_shared<Buf>(2, n);
  Random rng(98231);
  const float half = knobs[0] * .01f, vinyl = knobs[1] * .01f,
              tape = knobs[2] * .01f, wow = knobs[3] * .01f;
  const float space = knobs[4] * .01f, echo = knobs[5] * .01f,
              cut = knobs[6] * .01f, width = knobs[7] * .01f;
  int lag = int(44100 * 45 / bpm);
  float alpha = 1 - expf(-MathConstants<float>::twoPi * 20000.f *
                         powf(.012f, cut) / 44100);
  for (int c = 0; c < 2; c++) {
    auto x = original->getReadPointer(c);
    auto y = out->getWritePointer(c);
    float lp = 0, crackle = 0;
    for (int i = 0; i < n; i++) {
      float t = i / 44100.f;
      double warp = wow * (56 * sin(3.9 * t) + 4 * sin(48 * t));
      auto read = [&](double pos) {
        double q = fmod(n + pos + warp, n);
        int j = int(q);
        return x[j] + float(q - j) * (x[(j + 1) % n] - x[j]);
      };
      double sample = read(i) * (1 - half) + half * read(.5 * i);
      if (vinyl > 0) {
        crackle =
            crackle * .73f +
            (rng.nextFloat() < .00032f ? (rng.nextFloat() - .5f) * .24f : 0);
        sample += vinyl * (crackle + .008f * (rng.nextFloat() - .5f));
      }
      if (tape > 0)
        sample +=
            tape * (tanhf(float(sample) * (1 + 5 * tape)) * .79f - sample);
      lp += alpha * (sample - lp);
      y[i] = cut > 0 ? lp : float(sample);
    }
  }
  if (echo > 0 || space > 0) {
    Buf dry;
    dry.makeCopyOf(*out);
    for (int c = 0; c < 2; c++) {
      auto y = out->getWritePointer(c);
      for (int k = 1; k <= 5 && echo > 0; k++) {
        auto x = dry.getReadPointer((c + k) % 2);
        int delay = (lag * k) % n;
        float gain = echo * .56f * powf(.49f, k - 1);
        for (int i = 0; i < n; i++)
          y[i] += gain * x[(i + n - delay) % n];
      }
    }
    if (space > 0) {
      Reverb reverb;
      reverb.setSampleRate(44100);
      Reverb::Parameters prm;
      prm.roomSize = .48f + .43f * space;
      prm.damping = .5f;
      prm.wetLevel = .48f * space;
      prm.dryLevel = .5f - .16f * space;
      reverb.setParameters(prm);
      Buf pre;
      pre.makeCopyOf(*out);
      int warm = jmin(n, 88200);
      reverb.processStereo(pre.getWritePointer(0, n - warm),
                           pre.getWritePointer(1, n - warm), warm);
      reverb.processStereo(out->getWritePointer(0), out->getWritePointer(1), n);
    }
  }
  for (int i = 0; i < n; i++) {
    auto a = out->getSample(0, i), b = out->getSample(1, i);
    float side = (a - b) * .5f * width;
    float ramp = jmin(1.f, jmin(i / 160.f, (n - 1 - i) / 240.f));
    out->setSample(0, i, ramp * (a + side));
    out->setSample(1, i, ramp * (b - side));
  }
  out->applyGain(jmin(1.f, .95f / jmax(.000001f, out->getMagnitude(0, n))));
  return out;
}
