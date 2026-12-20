// Included inside Plugin. No file access or analysis on the audio thread.
bool monoKeys = false;
int attackMs = 2, releaseMs = 4;
Ptr patternPreview;
float previewGain = .75f;
double beforePreview = 0;
bool wasPlaying = false;
std::weak_ptr<Buf> analysed;
StringArray chordNames;
File testStudio;
uint64 previewToken = 0;
void previewPattern(BarSequence q) {
  ScopedLock l(lock);
  cancelPreview();
  auto token = ++previewToken;
  if (busy || loops.empty() || !q.valid(letters(selected)) ||
      q.count != takeBars(selected))
    return;
  auto &m = mixState[selected];
  auto input = m.original && m.form != -1 ? m.original
               : untuned[selected].audio  ? untuned[selected].audio
                                          : loops[selected];
  int n = int(round(44100. * 240 * q.count / used.tempo));
  int source = letters(selected);
  auto original = loops[selected];
  pool.addJob([this, token, q, input, n, source, original, plan = m.phrasing,
               shift = untuned[selected].delta,
               mode = untuned[selected].modeKey] {
    auto rendered =
        renderPattern(input, source, n, q.pack(), plan, shift, mode);
    ScopedLock guard(lock);
    if (token != previewToken || loops.empty() || original != loops[selected] ||
        busy)
      return;
    silence();
    wasPlaying = playing;
    beforePreview = cursor;
    previewGain = rendered.gain;
    patternPreview = rendered.audio;
    playing = true;
    listening = false;
    cursor = 0;
  });
}
void cancelPreview() {
  ScopedLock l(lock);
  ++previewToken;
  if (patternPreview) {
    playing = wasPlaying;
    cursor = beforePreview;
  }
  patternPreview.reset();
}
lab::Vinyl vinyl;
std::vector<lab::Region> zones;
int density = -1, creativity = 25, referenceTake = -1, queued = -1;
bool follow = false, rolling = false, historyOn = false, preferences = false;
std::optional<Profile> taste, avoid;
void learn(Ptr audio, bool like) {
  if (!preferences || !audio)
    return;
  pool.addJob([this, audio, like] {
    auto f = describe(*audio);
    ScopedLock l(lock);
    if (!preferences)
      return;
    auto &dest = like ? taste : avoid;
    if (dest)
      for (int k = 0; k < 28; k++)
        f.fingerprint[k] =
            .75f * dest->fingerprint[k] + .25f * f.fingerprint[k];
    dest = f;
  });
}
bool skipCopies = false;

double lastPpq = -1;
File labFolder() const {
  if (testStudio != File())
    return testStudio;
  return File::getSpecialLocation(File::userMusicDirectory)
      .getChildFile("LOOPS MAKER/Studio");
}
void smartFind() {
  ScopedLock l(lock);
  if (busy || cfg.path.isEmpty())
    return;
  auto stem = matches() ? melody(2) : File();
  auto s = cfg;
  busy = true;
  cancel = false;
  msg = "Smart Find...";
  pool.addJob([this, stem, s, d = density,
               bpm = detectedBpm > 0 ? detectedBpm : manualTempo] {
    AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> rd(
        fm.createReaderFor(File(s.path).createInputStream()));
    MusicMap m;
    m.producer = s.producer;
    std::vector<lab::Region> results;
    if (rd && m.build(*rd, s.left, s.right, cancel) && !cancel)
      results = lab::find(m, rd->lengthInSamples, s.left, s.right,
                          int(rd->sampleRate * 240 * s.v[1] / bpm), d);
    if (stem.existsAsFile()) {
      std::unique_ptr<AudioFormatReader> voice(fm.createReaderFor(stem));
      if (voice)
        for (auto &z : results) {
          int64 at = int64(voice->lengthInSamples * (z.a - s.left) /
                           (s.right - s.left));
          Buf probe(2, 44100);
          if (voice->read(&probe, 0, 44100, at, true, true) &&
              probe.getRMSLevel(0, 0, 44100) > .015f)
            z.label += " + Vox";
        }
    }
    ScopedLock guard(lock);
    if (!cancel && cfg.path == s.path) {
      zones = results;
      busy = false;
      if (!zones.empty()) {
        cfg.left = zones.front().a;
        cfg.right = zones.front().z;
        listenSong(cfg.left);
      }
    }
    busy = false;
    msg = String(int(zones.size())) + "   /   Smart Find";
  });
}
bool checkpoint() {
  MemoryBlock data;
  getStateInformation(data);
  auto dir = labFolder().getChildFile("History");
  if (dir.createDirectory().failed() ||
      dir.getBytesFreeOnVolume() < int64(data.getSize()) + 268435456)
    return false;
  auto f =
      dir.getChildFile(Time::getCurrentTime().formatted("%Y%m%d-%H%M%S") + "-" +
                       Uuid().toString().substring(0, 8) + ".lmkbatch");
  if (!f.replaceWithData(data.getData(), data.getSize()) ||
      f.getSize() != int64(data.getSize()))
    return false;
  FileInputStream stream(f);
  std::array<char, 32768> buffer;
  for (size_t offset = 0; offset < data.getSize();) {
    int n = int(jmin(buffer.size(), data.getSize() - offset));
    if (stream.read(buffer.data(), n) != n ||
        std::memcmp(buffer.data(),
                    static_cast<const char *>(data.getData()) + offset, n))
      return false;
    offset += n;
  }
  auto all = dir.findChildFiles(File::findFiles, false, "*.lmkbatch");
  std::sort(all.begin(), all.end(), [](auto &a, auto &b) {
    return a.getLastModificationTime() < b.getLastModificationTime();
  });
  for (int j = 0; j < all.size() - 5; j++)
    if (all[j] != f)
      all[j].deleteFile();
  return true;
}
void studio(int id, int block = -1, File other = {}) {
  ScopedLock l(lock);
  if (busy || loops.empty())
    return;
  auto i = selected;
  auto input = loops[i];
  auto bars = takeBars(i);
  int src = used.v[1];
  auto q = sequence(i);
  auto mask = mixState[i].locks;
  bool exportOnly = id >= 70;
  if (!exportOnly && (loops.size() >= 32 || src > 8)) {
    msg = "Banco completo / 32";
    return;
  }
  std::vector<Ptr> donors;
  for (int k = 0; k < int(loops.size()); k++)
    if (k != i && !dropped[k] && takeBars(k) == bars)
      donors.push_back(loops[k]);
  if ((id == 31 || id == 32 || id == 33 || id == 34) && donors.empty()) {
    msg = "Falta otra toma de igual longitud";
    return;
  }
  if (id == 37 && block >= 0 && (mask & (1 << block))) {
    msg = "Bloque fijado";
    return;
  }
  if (id == 37 && block < 0 && bars == 1)
    id = 33;
  if (id == 31 && (!mask || mask == ((1 << bars) - 1))) {
    msg = "Fija una parte y deja otra libre";
    return;
  }
  auto cuts = chops[i];
  auto tempo = used.tempo;
  auto baseKey = keys[i];
  auto gen = batchID;
  busy = true;
  cancel = false;
  msg = "Studio...";
  pool.addJob([=, this, v = vinyl, amount = creativity]() mutable {
    int n = input->getNumSamples();
    String result;
    auto dir = labFolder();
    auto title = String(tempo, 2) + "bpm_" + String(bars) + "bars_" +
                 File::createLegalFileName(baseKey) + "_" +
                 Uuid().toString().substring(0, 6);
    int initial = -1, added = 0;
    if ((id == 31 || id == 32 || id == 33 || id == 34) && other == File()) {
      auto current = describe(*input);
      std::vector<std::pair<float, Ptr>> sorted;
      for (auto &d : donors) {
        if (cancel)
          break;
        auto profile = describe(*d);
        int delta = tuneOffset(loopKey(*d), keyID(baseKey));
        float score = lab::similarity(current, profile) * .45f +
                      profile.quality * .004f - .035f * std::abs(delta);
        sorted.emplace_back(score, d);
      }
      std::stable_sort(sorted.begin(), sorted.end(),
                       [](auto &a, auto &b) { return a.first > b.first; });
      for (int j = 0; j < int(sorted.size()); j++)
        donors[j] = sorted[j].second;
    }
    if (exportOnly) {
      bool ok = dir.createDirectory().wasOk();
      if (id == 77) {
        dsp::FFT fft(12);
        int target = keyID(baseKey);
        for (int k = 0; k < cuts.count; k++) {
          auto c = localNotes(*input, cuts.at[k], 44100, fft);
          int pc = int(std::max_element(c.begin(), c.end()) - c.begin());
          int delta = 0;
          if (target > 0) {
            int rel = (pc - (target - 1) % 12 + 12) % 12;
            int scale = target > 12 ? 0x5ad : 0xab5;
            if (!(scale & (1 << rel)))
              delta = 1;
          }
          cuts.settings[k].pitch = delta;
          cuts.settings[k].note = 60 + k;
        }
        ScopedLock guard(lock);
        if (gen == batchID) {
          chops[i] = cuts;
          result = "Piano / Scale";
        }
      }
      if (id == 79) {
        MidiMessageSequence seq;
        Random rng(777 + gen);
        for (int bar = 0; bar < bars; bar++)
          for (int beat = 0; beat < 4; beat++) {
            int k = beat == 0 ? bar % cuts.count : rng.nextInt(cuts.count);
            if (cuts.muted[k])
              continue;
            int note = cuts.settings[k].note;
            int tick = bar * 3840 + beat * 960 + (beat ? rng.nextInt(35) : 0);
            seq.addEvent(MidiMessage::noteOn(1, note, (uint8)(beat ? 90 : 112)),
                         tick);
            seq.addEvent(MidiMessage::noteOff(1, note), tick + 840);
          }
        seq.addEvent(MidiMessage::endOfTrack(), bars * 3840);
        MidiFile f;
        f.setTicksPerQuarterNote(960);
        f.addTrack(seq);
        auto out = dir.getChildFile(title + "_chops.mid").createOutputStream();
        ok = out && f.writeTo(*out, 0);
      }
      if (id == 70)
        result = lab::harmony(*input, bars) + "   /   r " +
                 String(lab::phase(*input), 2);
      if (id == 70) {
        ScopedLock g(lock);
        analysed = input;
        chordNames = StringArray::fromTokens(
            result.upToFirstOccurrenceOf("   /", false, false), " ", "");
        chordNames.removeEmptyStrings();
      }
      if (id == 71)
        result = lab::harmony(*input, bars, dir.getChildFile(title + ".mid"));
      if (id == 72)
        ok = writeLoop(dir.getChildFile(title + ".wav"), input, 32);
      if (id == 73) {
        cuts.detect(*input);
        auto folder = dir.getChildFile(title);
        ok = folder.createDirectory().wasOk();
        dsp::FFT fft(12);
        for (int j = 0; j < cuts.count && ok; j++) {
          auto b = lab::part(*input, cuts.at[j], cuts.at[j + 1]);
          lab::finish(*b);
          auto chord = lab::analyse(*b, 0, b->getNumSamples(), fft);
          ok = writeLoop(folder.getChildFile(
                             String(j + 1) + "_" +
                             (chord.root < 0 ? "Chop" : chord.name()) + ".wav"),
                         b);
        }
      }
      if (id == 74)
        result = checkpoint()
                     ? "Historial guardado"
                     : String::fromUTF8("Error al guardar el historial");
      if (id == 75) {
        auto f = describe(*input);
        ScopedLock g(lock);
        taste = f;
        preferences = true;
        result = "Perfil local activo";
      }
      if (id == 76) {
        auto f = describe(*input);
        float best = -1;
        Ptr target;
        for (auto &d : donors) {
          float score = lab::similarity(f, describe(*d));
          if (score > best) {
            best = score;
            target = d;
          }
        }
        ScopedLock g(lock);
        for (int k = 0; k < int(loops.size()); k++)
          if (target == loops[k])
            selectLoop(k, true);
        result = target ? "Similar" : "Sin otra toma";
      }
      if (result.isEmpty())
        result = ok ? "LOOPS MAKER / Studio" : "Error WAV";
    } else {
      Ptr external;
      if (other != File()) {
        AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> rd(
            fm.createReaderFor(other.createInputStream()));
        if (rd && rd->lengthInSamples > 512 && rd->sampleRate > 0) {
          int wanted = block >= 0 ? n / bars : n;
          double bpm = 0;
          if (rd->lengthInSamples > rd->sampleRate * 4)
            analyse(*rd, bpm, cancel);
          double seconds = bpm >= 40 && bpm <= 240
                               ? 240. * (block >= 0 ? 1 : bars) / bpm
                               : wanted / 44100.;
          int len = int(jmin<int64>(
              rd->lengthInSamples,
              jmin<int64>(int64(n) * 3, int64(seconds * rd->sampleRate))));
          if (len < 512)
            len = 512;
          external = std::make_shared<Buf>(2, len);
          if (!rd->read(external.get(), 0, len, 0, true, true))
            external.reset();
          if (external) {
            if (rd->numChannels == 1)
              external->copyFrom(1, 0, *external, 0, 0, len);
            int delta = tuneOffset(loopKey(*external), keyID(baseKey));
            if (rd->sampleRate != 44100) {
              int samples =
                  jlimit(512, n * 3, int(round(len * 44100. / rd->sampleRate)));
              auto res = std::make_shared<Buf>(2, samples);
              for (int c = 0; c < 2; c++)
                for (int k = 0; k < samples; k++) {
                  double pos = (len - 1.) * k / samples;
                  int j = int(pos);
                  res->setSample(c, k,
                                 external->getSample(c, j) * (1 - (pos - j)) +
                                     external->getSample(c, j + 1) * (pos - j));
                }
              external = res;
              delta = tuneOffset(loopKey(*external), keyID(baseKey));
            }
            stretchPhrase(*external, block >= 0 ? (n + bars - 1) / bars : n,
                          delta);
          }
        }
        if (!external)
          result = "Error Audio B";
      }
      int variants = id == 30   ? 5
                     : id == 31 ? jmin(20, int(donors.size()))
                     : id == 35 ? 4
                                : 1;
      Random rng(143 + gen + i);
      for (int pass = 0; pass < variants && !cancel && result.isEmpty();
           pass++) {
        auto b = lab::part(*input, 0, n);
        int op = id == 30   ? std::array<int, 5>{11, 14, 13, 16, 12}[pass]
                 : id == 35 ? std::array<int, 4>{17, 14, 15, 16}[pass]
                            : id;
        if (op == 31 || op == 32 || op == 33 || op == 34 || external) {
          auto donor = external ? external : donors[pass % donors.size()];
          if (!external) {
            int delta = tuneOffset(loopKey(*donor), keyID(baseKey));
            if (delta || donor->getNumSamples() != n) {
              donor = lab::part(*donor, 0, donor->getNumSamples());
              stretchPhrase(*donor, n, delta);
            }
          }
          if (op == 33) {
            for (int c = 0; c < 2; c++)
              b->addFrom(c, 0, *donor, c, 0, n, .55f);
          } else if (op == 34) {
            for (int t = 0; t < n; t += 512) {
              int len = jmin(512, n - t);
              float gain = jlimit(.02f, 3.f,
                                  input->getRMSLevel(0, t, len) /
                                      (.005f + donor->getRMSLevel(0, t, len)));
              for (int c = 0; c < 2; c++)
                b->copyFrom(c, t, donor->getReadPointer(c, t), len, gain);
            }
          } else
            for (int j = 0; j < bars; j++) {
              if (mask & (1 << j))
                continue;
              if (block >= 0 ? j != block : external && j % 2 == 0)
                continue;
              int a = int64(n) * j / bars, z = int64(n) * (j + 1) / bars;
              for (int c = 0; c < 2; c++) {
                b->copyFrom(c, a, *donor, c, external && block >= 0 ? 0 : a,
                            z - a);
                int w = jmin(128, (z - a) / 2);
                for (int t = 0; t < w; t++)
                  for (int k : {a + t, z - 1 - t}) {
                    float x = float(t) / w;
                    b->setSample(c, k,
                                 x * b->getSample(c, k) +
                                     (1 - x) * input->getSample(c, k));
                  }
              }
            }
        } else if (op == 36) {
          for (int j = 1; j < bars; j++)
            if (!(mask & (1 << j)) && rng.nextInt(100) < amount) {
              int a = int64(n) * j / bars, z = int64(n) * (j + 1) / bars;
              int from = int64(n) * rng.nextInt(j) / bars;
              for (int c = 0; c < 2; c++)
                b->copyFrom(c, a, *input, c, from, z - a);
              blendCut(*b, a);
            }
        } else if (block >= 0 && block < bars) {
          int a = int64(n) * block / bars, z = int64(n) * (block + 1) / bars;
          auto piece = lab::part(*input, a, z);
          lab::edit(*piece, op, v);
          for (int c = 0; c < 2; c++)
            b->copyFrom(c, a, *piece, c, 0, z - a);
        } else
          lab::edit(*b, op, v);
        if (op != 31 && block < 0)
          lab::finish(*b);
        if (block >= 0 || op == 31 || op == 36 || op == 37)
          for (int j = 0; j < bars; j++)
            if (mask & (1 << j)) {
              int a = int64(n) * j / bars, z = int64(n) * (j + 1) / bars;
              for (int ch = 0; ch < 2; ch++)
                b->copyFrom(ch, a, *input, ch, a, z - a);
            }

        auto key = loopKey(*b);
        float gain = auditionGain(*b);
        auto quality = describe(*b).quality;
        ScopedLock guard(lock);
        if (cancel || batchID != gen || loops.size() >= 32)
          break;
        int k = int(loops.size());
        if (initial < 0)
          initial = k;
        loops.push_back(b);
        keys[k] = key;
        sources[k] = sources[i];
        chops[k] = cuts;
        undo[k] = false;
        mixState[k] = {};
        auto &m = mixState[k];
        m.quality = int(round(quality));
        m.gain = gain;
        m.baseNote = key;
        m.locks = mask;
        bake(k, bars);
        added++;
      }
      if (result.isEmpty())
        result = "Studio   +" + String(added);
    }
    ScopedLock g(lock);
    if (initial >= 0 && batchID == gen && !cancel)
      selectLoop(initial, true);
    msg = cancel ? "Cancelado" : result;
    busy = false;
  });
}
// Tempo changes are rendered off the audio thread, then committed as a single
// batch.
bool autoTempo = false;
double observedTempo = 0;
int stableTicks = 0;
double targetTempo() const { return cfg.sync ? host.load() : manualTempo; }
void checkTempo() {
  double bpm = targetTempo();
  if (!autoTempo || !cfg.sync || loops.empty() || busy || rolling || playing ||
      originalOn || listening || bpm < 30 || bpm > 400 ||
      std::abs(used.tempo - bpm) < .01) {
    stableTicks = 0;
    return;
  }
  if (std::abs(observedTempo - bpm) > .005) {
    observedTempo = bpm;
    stableTicks = 0;
  }
  if (++stableTicks >= 36) {
    stableTicks = 0;
    fitTempo(bpm);
  }
}
void fitTempo(double bpm) {
  ScopedLock l(lock);
  if (busy || loops.empty() || !(bpm >= 30 && bpm <= 400) ||
      std::abs(used.tempo - bpm) < .01)
    return;
  struct Job {
    Ptr audio, raw, plain;
    int bars, base;
    float gain;
  };
  std::vector<Job> jobs;
  for (int k = 0; k < int(loops.size()); k++) {
    auto &m = mixState[k];
    jobs.push_back({loops[k], m.form == -1 ? Ptr{} : m.original,
                    untuned[k].audio, takeBars(k), nativeBars(k), 0});
  }
  cancelPreview();
  busy = true;
  cancel = false;
  msg = "BPM...";
  pool.addJob([this, jobs = std::move(jobs), bpm, gen = batchID,
               backup = historyOn]() mutable {
    if (backup && !checkpoint()) {
      ScopedLock g(lock);
      autoTempo = false;
      busy = false;
      msg = String::fromUTF8("No se guardó el historial. Lote intacto.");
      return;
    }
    auto fit = [&](Ptr &a, int count) {
      if (!a || cancel)
        return;
      int n = int(round(44100. * 240 * count / bpm));
      if (a->getNumSamples() == n)
        return;
      auto x = lab::part(*a, 0, a->getNumSamples());
      stretchPhrase(*x, n, 0);
      lab::finish(*x);
      a = x;
    };
    for (int i = 0; i < int(jobs.size()) && !cancel; i++) {
      auto &j = jobs[i];
      fit(j.audio, j.bars);
      fit(j.raw, j.base);
      fit(j.plain, j.bars);
      j.gain = auditionGain(*j.audio);
      ScopedLock guard(lock);
      msg = String(bpm, 2) + " BPM   " + String(i + 1) + " / " +
            String(int(jobs.size()));
    }
    ScopedLock guard(lock);
    if (cancel || batchID != gen || loops.size() != jobs.size()) {
      autoTempo = false;
      msg = "Cancelado";
      busy = false;
      return;
    }
    silence();
    queued = -1;
    listening = false;
    for (int i = 0; i < int(jobs.size()); i++) {
      auto &j = jobs[i];
      auto &m = mixState[i];
      auto &cuts = chops[i];
      double ratio =
          double(j.audio->getNumSamples()) / loops[i]->getNumSamples();
      if (i == selected)
        cursor *= ratio;
      for (int k = 1; k < cuts.count; k++)
        cuts.at[k] = int(round(cuts.at[k] * ratio));
      cuts.at[cuts.count] = j.audio->getNumSamples();
      m.original = j.raw;
      m.gain = j.gain;
      m.wet.reset();
      m.dry.reset();
      untuned[i].audio = j.plain;
      loops[i] = j.audio;
      undo[i] = false;
    }
    used.tempo = bpm;
    msg = String(bpm, 2) + " BPM";
    busy = false;
  });
}
