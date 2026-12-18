// Shared by the batch template and the individual take editor.
struct Composer final : Component {
  using Q = BarSequence;
  Q q;
  int n = 0, locks = 0, start = -1, over = -1;
  bool full = false, en = false, edge = false;
  std::function<void(Q, int)> edit;
  std::function<void()> undo, redo, reset, more;
  std::function<void(Q)> preview;
  std::function<void()> endPreview;
  bool previewing = false;
  std::function<void(int)> fx;
  int active = -1;
  bool canUndo = false, canRedo = false;
  std::array<Q, 4> picks;
  int total = 0;
  Random randGen;
  String tr(const char *es, const char *english) const {
    return String::fromUTF8(en ? english : es);
  }
  int longer() const {
    return q.count > n ? q.count : n == 1 ? 2 : n < 4 ? 4 : n < 8 ? 8 : 16;
  }
  std::weak_ptr<Buf> analysedSource;
  int analysedBars = 0;
  float joins[8][8]{};
  // This matrix belongs to the source, so changing an order never triggers an
  // FFT.
  void analyseJoins(const Ptr &source, int count) {
    if (analysedSource.lock() == source && analysedBars == count)
      return;
    analysedSource = source;
    analysedBars = count;
    if (!source || count < 1 || count > 8)
      return;
    dsp::FFT fft(12);
    Chroma heads[8]{}, tails[8]{};
    float startEnergy[8]{}, endEnergy[8]{};
    for (int k = 0; k < count; k++) {
      int a = int64(source->getNumSamples()) * k / count,
          z = int64(source->getNumSamples()) * (k + 1) / count,
          w = jmin(4096, (z - a) / 3);
      if (!w)
        return;
      heads[k] = localNotes(*source, a, 44100, fft);
      tails[k] = localNotes(*source, z - w, 44100, fft);
      startEnergy[k] = source->getRMSLevel(0, a, w);
      endEnergy[k] = source->getRMSLevel(0, z - w, w);
    }
    for (int i = 0; i < count; i++)
      for (int j = 0; j < count; j++) {
        float continuity = 1.f - std::abs(startEnergy[j] - endEnergy[i]) /
                                     (startEnergy[j] + endEnergy[i] + 1.e-6f);
        joins[i][j] =
            .55f * resolve(tails[i], heads[j]) + .3f * continuity +
            .15f * cadence(inferHarmony(tails[i]), inferHarmony(heads[j]));
      }
    if (full && n == count)
      roll();
  }
  float musicalScore(const Q &a) const {
    int letters[16]{}, count = 0, run = 0;
    float score = 0;
    for (int j = 0; j < a.count; j++) {
      if (a.bar[j] == 8) {
        if (++run > 2)
          score -= .3f;
        continue;
      }
      run = 0;
      letters[count++] = a.bar[j];
    }
    for (int j = 0; j < count; j++) {
      int from = letters[j], to = letters[(j + 1) % count];
      if (full && analysedBars == n)
        score += joins[from][to];
      if (from == to)
        score -= .15f;
      if (from + 1 == to)
        score += .16f;
    }
    if (letters[0] == q.bar[0])
      score += .32f;
    if (letters[count - 1] == q.bar[head(q.count - 1)])
      score += .2f;
    return score / count;
  }
  void roll() {
    auto prev = picks;
    int old = total;
    total = 0;
    std::vector<std::pair<float, Q>> candidates;
    for (int pass = 0; pass < 2 && total < 4; pass++)
      for (int t = 0; t < 120 && candidates.size() < 32; t++) {
        Q a = q;
        int i = randGen.nextInt(q.count), j = randGen.nextInt(q.count);
        if (t % 3 == 0)
          std::swap(a.bar[i], a.bar[j]);
        else if (t % 3 == 1 && i)
          a.bar[i] = a.bar[i] == Q::hold ? a.bar[i - 1] : Q::hold;
        else {
          a.bar[i] = randGen.nextInt(n);
          if (i + 1 < a.count && j + 1 < a.count && t % 2) {
            a.bar[i] = q.bar[j];
            a.bar[i + 1] = q.bar[j + 1];
          }
        }
        // Prefer suggestions that retain the first attack and ending.
        if (!pass && n > 3 && t < 80 &&
            (a.bar[0] != q.bar[0] || a.bar[q.count - 1] != q.bar[q.count - 1]))
          continue;
        if (!allowed(a) || a.pack() == q.pack())
          continue;
        bool seen = false;
        for (auto &item : candidates)
          seen |= item.second.pack() == a.pack();
        if (!pass)
          for (int k = 0; k < old; k++)
            seen |= prev[k].pack() == a.pack();
        if (!seen)
          candidates.emplace_back(
              musicalScore(a) + .045f * randGen.nextFloat() - pass * 3.f, a);
      }
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](auto &a, auto &b) { return a.first > b.first; });
    for (auto &candidate : candidates) {
      picks[total++] = candidate.second;
      if (total == 4)
        break;
    }
    repaint();
  }
  bool allowed(const Q &a) const {
    if (!a.valid(n))
      return false;
    for (int i = 0; i < q.count; i++)
      if (locks & (1 << i)) {
        if (i >= a.count || q.bar[i] != a.bar[i])
          return false;
        if ((i + 1 < q.count && q.bar[i + 1] == 8) !=
            (i + 1 < a.count && a.bar[i + 1] == 8))
          return false;
      }
    return true;
  }
  int head(int k) const {
    while (k > 0 && q.bar[k] == 8)
      --k;
    return k;
  }
  int end(int k) const {
    while (k + 1 < q.count && q.bar[k + 1] == 8)
      ++k;
    return k;
  }
  void sync(int source, Q a, int mask, bool large, bool english) {
    if (!a.valid(source))
      return;
    if (n != source || q.pack() != a.pack() || locks != mask || large != full ||
        english != en) {
      start = over = -1;
      n = source;
      q = a;
      locks = mask;
      full = large;
      en = english;
      total = 0;
      roll();
    }
  }
  std::vector<std::pair<Rectangle<int>, int>> hits;
  void paint(Graphics &g) override {
    if (!n)
      return;
    hits.clear();
    int w = getWidth() - 40;
    Colour lime(0xffcefa69), violet(0xffafa1ff), white(0xfff6f5fa),
        muted(0xffbabccc), bg(0xff1d1d2b), button(0xff373749);
    g.setColour(bg);
    g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(1), 15);
    auto box = [&](int x, int y, int width, int h, String s, int id, Colour ink,
                   Colour fill, int size = 14) {
      Rectangle<int> r(x, y, width, h);
      if (id)
        hits.emplace_back(r, id);
      if (!fill.isTransparent()) {
        g.setColour(fill);
        g.fillRoundedRectangle(r.toFloat(), 6);
      }
      g.setColour(ink);
      g.setFont(Font(FontOptions("Segoe UI", float(size), Font::bold)));
      g.drawFittedText(s, r.reduced(2, 0),
                       id ? Justification::centred : Justification::centredLeft,
                       1, .65f);
    };
    auto label = [&](int x, int y, int width, String s, Colour c, int sz = 14) {
      box(x, y, width, 28, s, 0, c, Colours::transparentBlack, sz);
    };
    auto btn = [&](int x, int y, int width, String s, int id,
                   bool active = false, bool enable = true) {
      box(x, y, width, 28, s, enable ? id : -99,
          active   ? bg
          : enable ? white
                   : muted.withAlpha(.55f),
          active ? violet : button);
    };
    if (!full)
      label(20, 10, 220,
            (full ? String() : "02    ") + tr("Composición", "Composition"),
            violet, 18);
    label(20, 48, 93, tr("Salida", "Output"), white);
    int x = 108;
    for (int d : {n, 2, 4, 8, 16}) {
      if (x > 108 && d <= n)
        continue;
      btn(x, 48, 51, String(d), d, d == q.count,
          d == q.count || allowed(Q::recipe(n, d)));
      x += 56;
    }
    int mx = full ? 420 : 20, my = full ? 48 : 82, mw = full ? 138 : 124;
    for (int i = 0; i < 3; i++) {
      auto a = Q::recipe(n, longer(), i == 0);
      bool active = i == 2 ? q.pack() == Q::recipe(n, n).pack()
                           : q.count > n && q.pack() == a.pack();
      btn(mx + (mw + 5) * i, my, mw,
          i == 0   ? tr("Estirar", "Stretch")
          : i == 1 ? tr("Repetir", "Repeat")
                   : tr("Mantener", "Keep") + " " + String(n),
          20 + i, active, i == 2 ? allowed(Q::recipe(n, n)) : allowed(a));
    }
    int y = full ? 86 : 121;
    for (int i = 0; i < q.count; i++) {
      int left = 20 + w * i / q.count, right = 20 + w * (i + 1) / q.count,
          k = q.bar[head(i)];
      Colour c =
          Colour::fromHSV(std::fmod(.60f + .137f * k, 1.f), .48f, .98f, 1.f);
      box(left, y, right - left - 3, 36,
          q.bar[i] == 8 ? String::fromUTF8("—") : String::charToString('A' + k),
          100 + i, i == this->active ? bg : c,
          c.interpolatedWith(bg, i == this->active ? .33f
                                 : i == over       ? .50f
                                                   : .83f),
          16);
      if (q.bar[i] == 8) {
        g.setColour(c.interpolatedWith(bg, .83f));
        g.fillRect(left - 7, y + 6, 12, 24);
      }
      if (q.bar[i] != 8 && end(i) > i && right - left >= 40) {
        g.setColour(c);
        g.setFont(11.f);
        g.drawText(String::fromUTF8("×") + String(end(i) - i + 1), left + 1,
                   y + 20, right - left - 3, 14, Justification::centred);
      }
      g.setColour(c);
      if (locks & (1 << i)) {
        g.fillRoundedRectangle(float(left + 3), float(y + 6), 7, 6, 1);
        g.drawRoundedRectangle(float(left + 4), float(y + 2), 5, 7, 2, 1);
      } else if (right - left > 32)
        g.fillRect(right - 9, y + 12, 2, 12);
    }
    if (full) {
      label(20, 7, 380,
            tr("Composición", "Composition") + "    /    " + String(n) +
                tr(" de origen", " source bars"),
            violet, 18);
      label(410, 7, 440,
            tr("Mayús + propuesta para escuchar · Clic para aplicar",
               "Shift + suggestion to preview · Click to apply"),
            muted);
      for (int i = 0; i < 4; i++)
        btn(20 + 188 * i, 132, 182,
            i < total ? picks[i].label() : String::fromUTF8("—"), 30 + i, false,
            i < total);
      label(20, 176, 350,
            tr("Arrastra para mover · Clic derecho para fijar",
               "Drag to swap · Right-click to lock"),
            muted);
    } else
      label(20, 161, w,
            tr("Clic para editar · Arrastra el borde para estirar",
               "Click to edit · Drag the edge to stretch"),
            muted, 13);
    int by = full ? 176 : 188, bx = full ? 480 : 20;
    if (full) {
      btn(bx - 102, by, 100, tr("Deshacer", "Undo"), 40, false, canUndo);
      btn(bx + 4, by, 108, tr("Rehacer", "Redo"), 44, false, canRedo);
    } else
      btn(bx, by, 112, tr("Deshacer", "Undo"), 40, false, canUndo);
    btn(bx + 118, by, 112, "Original", 41);
    if (!full)
      btn(bx + 236, by, 146, tr("Variaciones", "Variations"), 42, false,
          total > 0 || n == 3);
    else {
      box(772, 132, 72, 28, "", 42, white, violet);
      g.setColour(bg);
      g.drawRoundedRectangle(798, 136, 20, 20, 4, 1.8f);
      for (int t : {0, 2, 4, 6, 8})
        g.fillEllipse(801.f + 5 * (t % 3), 139.f + 5 * (t / 3), 3.5f, 3.5f);
      btn(716, by, 128, tr("Liberar todo", "Unlock all"), 43, false,
          locks != 0);
    }
  }
  int hit(Point<int> v) const {
    for (auto h : hits)
      if (h.first.contains(v))
        return h.second;
    return 0;
  }
  void apply(Q a) {
    if (allowed(a) && a.pack() != q.pack())
      edit(a, locks);
  }
  void pin(int i) {
    int m = 0;
    for (int j = head(i); j <= end(i); j++)
      m |= 1 << j;
    edit(q, locks ^ m);
  }
  void menu(int i) {
    PopupMenu m;
    if (i < 0) {
      for (int j = 0; j < total; j++)
        m.addItem(30 + j, picks[j].label());
      m.addItem(42, tr("Otras variaciones", "Shuffle"));
      if (n == 3)
        m.addItem(43, tr("54 órdenes", "54 patterns"));
    } else {
      for (int j = 0; j < n; j++) {
        auto a = q;
        a.bar[i] = j;
        m.addItem(j + 1, String::charToString('A' + j), allowed(a),
                  q.bar[i] == j);
      }
      auto a = q;
      a.bar[i] = 8;
      m.addItem(9, tr("Estirar anterior", "Stretch previous"), allowed(a),
                q.bar[i] == 8);
      if (full)
        m.addItem(11, tr("Editar en una copia…", "Edit as copy…"),
                  !(locks & (1 << i)));
      m.addItem(10, tr("Fijar bloque", "Lock block"), true,
                (locks & (1 << i)) != 0);
    }
    m.showMenuAsync(
        PopupMenu::Options().withTargetComponent(this),
        [s = SafePointer<Composer>(this), i, code = q.pack()](int id) {
          if (!s || !id || !s->isShowing() || !s->isEnabled() ||
              s->q.pack() != code)
            return;
          if (id == 11) {
            s->fx(i);
            return;
          }
          if (id == 43) {
            s->more();
            return;
          }
          if (id == 42) {
            s->roll();
            s->menu(-1);
          } else if (id >= 30)
            s->apply(s->picks[id - 30]);
          else if (id == 10)
            s->pin(i);
          else {
            auto a = s->q;
            a.bar[i] = id - 1;
            s->apply(a);
          }
        });
  }
  void mouseDown(const MouseEvent &e) override {
    start = -1;
    int id = hit(e.getPosition());
    if (id < 1)
      return;
    if (id >= 30 && id <= 33 && e.mods.isShiftDown() && preview) {
      previewing = true;
      preview(picks[id - 30]);
      return;
    }
    if (id >= 100) {
      int k = id - 100;
      if (e.mods.isPopupMenu()) {
        pin(k);
        return;
      }
      start = k;
      edge = e.x >= 20 + (getWidth() - 40) * (k + 1) / q.count -
                        (full || q.count <= 8 ? 11 : 6);
      return;
    }
    if (id <= 16) {
      if (id != q.count)
        apply(Q::recipe(n, id));
    } else if (id == 22)
      apply(Q::recipe(n, n));
    else if (id == 41)
      reset();
    else if (id == 20 || id == 21)
      apply(Q::recipe(n, longer(), id == 20));
    else if (id == 44)
      redo();
    else if (id == 40)
      undo();
    else if (id == 43)
      edit(q, 0);
    else if (id == 42) {
      if (full)
        roll();
      else
        menu(-1);
    } else if (id >= 30 && id < 34)
      apply(picks[id - 30]);
  }
  void mouseDrag(const MouseEvent &e) override {
    if (start >= 0) {
      over = jlimit(0, q.count - 1, (e.x - 20) * q.count / (getWidth() - 40));
      repaint();
    }
  }
  void mouseUp(const MouseEvent &e) override {
    if (previewing) {
      previewing = false;
      endPreview();
      return;
    }
    int i = start, j = over;
    start = over = -1;
    repaint();
    if (i < 0 || i >= q.count)
      return;
    if (!e.mouseWasDraggedSinceMouseDown()) {
      menu(i);
      return;
    }
    if (j < 0 || j >= q.count || i == j)
      return;
    Q a = q;
    if (edge) {
      if (j > i)
        for (int k = i + 1; k <= j; k++)
          a.bar[k] = 8;
      else
        for (int k = j + 1; k <= i; k++)
          if (a.bar[k] == 8)
            a.bar[k] = k % n;
    } else
      std::swap(a.bar[i], a.bar[j]);
    apply(a);
  }
};
