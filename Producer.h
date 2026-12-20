// Source analysis uses normalised energy ratios. "Space" is an estimate
// of spectral occupancy, never a claim that a stem has been removed.
struct Producer {
  static constexpr int bass = 8, voice = 16, hook = 32, strict = 64;
  static int valid(int v) {
    return v > 0 && v < 128 && (v & 7) >= 1 && (v & 7) <= 4 ? v : 0;
  }
  static String name(int mode, bool english) {
    switch (mode & 7) {
    case 1:
      return english ? "Dark Atlanta" : "Atlanta oscuro";
    case 2:
      return english ? "Soulful" : "Soul emotivo";
    case 3:
      return english ? "Ambient" : "Ambiental";
    case 4:
      return "Bounce";
    default:
      return english ? "Producer" : "Productor";
    }
  }
  static float unit(float x) { return jlimit(0.f, 1.f, x); }
  struct Band {
    float sub = 0, mid = 0, bright = 0;
  };
  struct Report {
    float hook = 0, flow = 0, low = 0, vocal = 0, fit = 0;
  };
  static float fit(int mode, float darkness, float minor, float motion,
                   float repeats, float flow) {
    switch (mode & 7) {
    case 1:
      return .34f * darkness + .23f * minor + .27f * repeats +
             .16f * (1 - std::abs(motion - .4f));
    case 2:
      return .34f * flow + .25f * (1 - std::abs(motion - .55f)) + .22f * minor +
             .19f * darkness;
    case 3:
      return .4f * (1 - motion) + .28f * darkness + .32f * flow;
    default:
      return .48f * motion + .34f * repeats + .18f * (1 - darkness);
    }
  }
  static float score(int mode, const Report &r) {
    float weight = 1, score = .62f * r.fit + .22f * r.flow + .16f * r.hook;
    if (mode & bass) {
      score += .48f * r.low;
      weight += .48f;
    }
    if (mode & voice) {
      score += .44f * r.vocal;
      weight += .44f;
    }
    if (mode & hook) {
      score += .5f * r.hook;
      weight += .5f;
    }
    return unit(score / weight);
  }
  // Best minor and major triad support over all possible roots.
  static float minorColour(const std::array<float, 12> &notes) {
    float maj = 0, minr = 0;
    for (int k = 0; k < 12; k++) {
      float common = notes[k] + notes[(k + 7) % 12] * .8f;
      maj = jmax(maj, common + notes[(k + 4) % 12]);
      minr = jmax(minr, common + notes[(k + 3) % 12]);
    }
    return unit(.5f + 2.5f * (minr - maj) / (minr + maj + .00001f));
  }
};
