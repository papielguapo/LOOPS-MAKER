// Up to sixteen base-9 digits. A..H select a bar, 8 continues the previous
// bar using pitch-preserving stretch. The output count belongs to the take.
struct BarSequence {
  static constexpr int tag = 1 << 27, longForm = 1 << 26, hold = 8;
  std::array<int, 16> bar{0, 1, 2, 3, 4, 5, 6, 7};
  int count = 6;
  int encode() const {
    int x = 0;
    for (int i = 0; i < 8; i++)
      x = x * 9 + (i < count ? bar[i] : 0);
    return tag + (count == 8 ? longForm : 0) + x;
  }
  static constexpr int64 wide = int64(1) << 60;
  int64 pack() const {
    int64 x = 0;
    for (int k = 0; k < count; k++)
      x = x * 9 + bar[k];
    return wide | (int64(count) << 52) | x;
  }
  static BarSequence recipe(int n, int dest, bool stretch = true) {
    BarSequence q;
    q.count = dest;
    for (int i = 0; i < dest; i++) {
      int a = i * n / dest;
      q.bar[i] = stretch && i && a == (i - 1) * n / dest ? hold : a;
    }
    return q;
  }
  static BarSequence decode(int64 code) {
    if (code >= wide) {
      BarSequence q;
      q.count = int((code >> 52) & 255);
      if (q.count < 1 || q.count > 16) {
        q.count = 0;
        return q;
      }
      int64 x = code & ((int64(1) << 52) - 1);
      for (int i = q.count - 1; i >= 0; i--) {
        q.bar[i] = int(x % 9);
        x /= 9;
      }
      if (q.pack() != code)
        q.count = 0;
      return q;
    }
    BarSequence q;
    q.count = (code & longForm) ? 8 : 6;
    int x = code & (longForm - 1);
    for (int j = 7; j >= 0; j--) {
      q.bar[j] = x % 9;
      x /= 9;
    }
    return q;
  }
  bool valid(int source) const {
    if (bar[0] == hold || source < 1 || source > 8 || count > 16 ||
        count < source)
      return false;
    for (int k = 0; k < count; k++)
      if (bar[k] != hold && (bar[k] < 0 || bar[k] >= source))
        return false;
    return true;
  }
  String label() const {
    String t;
    for (int i = 0; i < count; i++)
      t += bar[i] == hold ? String::fromUTF8("—")
                          : String::charToString('A' + bar[i]);
    return t;
  }
  static BarSequence expand(bool stretch) {
    BarSequence q;
    q.count = 8;
    q.bar = {0, stretch ? hold : 0, 1, 2, 3, stretch ? hold : 3, 4, 5};
    return q;
  }
  BarSequence resized(int n) const {
    if (n == count)
      return *this;
    BarSequence out;
    out.count = n;
    int k = 0;
    if (n == 8) {
      for (int i = 0; i < 6; i++) {
        out.bar[k++] = bar[i];
        if (i == 0 || i == 3)
          out.bar[k++] = hold;
      }
    } else {
      for (int i = 0; i < 8; i++) {
        bool redundant = bar[i] == hold || (i > 0 && bar[i] == bar[i - 1]);
        if (redundant && k + 8 - i > 6)
          continue;
        if (k < 6)
          out.bar[k++] = bar[i];
      }
    }
    return out;
  }
};
Ptr assembleBars(const Buf &source, int sourceCount, BarSequence q,
                 int length) {
  auto result = std::make_shared<Buf>(2, length);
  int n = source.getNumSamples(), last = -2;
  for (int i = 0; i < q.count;) {
    int j = i + 1;
    while (j < q.count && q.bar[j] == BarSequence::hold)
      j++;
    int letter = q.bar[i], a = int64(n) * letter / sourceCount,
        z = int64(n) * (letter + 1) / sourceCount;
    int start = int64(length) * i / q.count, end = int64(length) * j / q.count,
        num = end - start;
    if (std::abs(num - (z - a)) > 1) {
      Buf part(2, z - a);
      for (int c = 0; c < 2; c++)
        part.copyFrom(c, 0, source, c, a, z - a);
      stretchPhrase(part, num, 0);
      for (int c = 0; c < 2; c++)
        result->copyFrom(c, start, part, c, 0, num);
    } else
      for (int c = 0; c < 2; c++) {
        result->copyFrom(c, start, source, c, a, jmin(z - a, num));
        for (int v = z - a; v < num; v++)
          result->setSample(c, start + v, source.getSample(c, z - 1));
      }
    if (start && (j > i + 1 || last + 1 != letter))
      blendCut(*result, start);
    last = j > i + 1 ? -2 : letter;
    i = j;
  }
  edgeFade(*result, 128);
  float peak = result->getMagnitude(0, length);
  if (peak > .98f)
    result->applyGain(.98f / peak);
  return result;
}
