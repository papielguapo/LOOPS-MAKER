TextButton toolsBtn{"Studio"};
void openTools(int block = -1) {
  ScopedLock l(p.lock);
  if (p.busy)
    return;
  bool ready = !p.loops.empty();
  bool en = skin.lang.english;
  auto t = [&](const char *a, const char *b) {
    return String::fromUTF8(en ? b : a);
  };
  PopupMenu menu, edit, render, listen, save, vinyl, find, style, hist;
  auto item = [&](PopupMenu &m, int id, const char *a, const char *b) {
    m.addItem(id, t(a, b), ready);
  };
  item(edit, 9, "Reversa", "Reverse");
  item(edit, 16, "+7 semitonos", "+7 semitones");
  edit.addItem(21, "-12 st");
  edit.addItem(22, "+12 st");
  edit.addItem(18, "-3 dB");
  edit.addItem(19, "+3 dB");
  item(edit, 23, "Fundido de entrada", "Fade in");
  item(edit, 24, "Fundido de salida", "Fade out");
  item(edit, 20, "Silenciar", "Mute");
  if (block >= 0) {
    menu = edit;
    item(menu, 32, "Sustituir con otra toma", "Replace from another take");
  } else {
    menu.addItem(101, t("Buscar mejores zonas", "Find best regions"),
                 p.cfg.path.isNotEmpty());
    for (int j = 0; j < int(p.zones.size()); j++) {
      auto z = p.zones[j];
      find.addItem(200 + j, String(j + 1) + "   " +
                                clockText(z.a * p.duration) + "   " + z.label);
    }
    for (int j = 0; j < 4; j++)
      find.addItem(210 + j,
                   StringArray{"Auto", "Minimal", "Medium", "Dense"}[j], true,
                   p.density == j - 1);
    menu.addSubMenu(t("Zonas y densidad", "Regions and density"), find);
    item(menu, 76, "Escuchar la más parecida", "Audition closest take");
    listen.addItem(
        102, t("Cambiar al siguiente compás del DAW", "Switch on next DAW bar"),
        true, p.follow);
    item(listen, 103, "A · Fijar referencia", "A · Set reference");
    item(listen, 104, "A/B · Alternar", "A/B · Compare");
    item(listen, 70, "Acordes y correlación estéreo",
         "Chords and stereo correlation");
    item(listen, 75, "Priorizar tomas como esta", "Prefer takes like this");
    listen.addItem(105, t("Borrar preferencia local", "Clear local preference"),
                   p.preferences);
    listen.addItem(
        113, t("Evitar duplicados al generar", "Filter duplicates on generate"),
        true, p.skipCopies);
    double bpm = p.targetTempo();
    listen.addItem(
        114, t("Ajustar lote a ", "Fit batch to ") + String(bpm, 2) + " BPM",
        ready && bpm >= 30 && abs(bpm - p.used.tempo) >= .01);
    listen.addItem(115,
                   t("Ajustar BPM al parar el DAW", "Fit tempo when DAW stops"),
                   p.cfg.sync, p.autoTempo);
    menu.addSubMenu(t("Escucha", "Audition"), listen);
    PopupMenu piano;
    piano.addItem(109, t("Teclado monofónico", "Mono keyboard"), true,
                  p.monoKeys);
    piano.addItem(110, t("Ataque suave", "Soft attack"), true, p.attackMs > 2);
    piano.addItem(111, t("Final suave", "Soft ending"), true, p.releaseMs > 4);
    item(piano, 77, "Ajustar chops a la escala", "Snap chops to scale");
    item(piano, 79, "Generar MIDI de chops", "Generate chop MIDI");
    item(piano, 112, "Arrastrar secuencia MIDI", "Drag MIDI sequence");
    menu.addSubMenu("Piano", piano, ready);
    for (int j = 0; j < 4; j++)
      style.addItem(220 + j,
                    StringArray{"Natural", "Hook", "Bounce", "Progressive"}[j]);
    for (int j = 0; j <= 4; j++)
      style.addItem(230 + j,
                    t("Creatividad ", "Creativity ") + String(j * 25) + " %",
                    true, p.creativity == j * 25);
    item(style, 36, "Crear variación", "Make variation");
    menu.addSubMenu(t("Patrones rápidos", "Quick patterns"), style, ready);
    item(render, 31, "Combinar sin cambiar los bloques fijados",
         "Lock & generate");
    item(render, 30, "Intro · Estribillo · Verso · Puente · Final",
         "Intro · Chorus · Verse · Bridge · Outro");
    render.addItem(35, "Evolution  /  Dark · Bounce · Dream · +7");
    item(render, 33, "Superponer otra toma", "Layer another take");
    item(render, 34, "Copiar la dinámica a otra toma",
         "Copy dynamics to another take");
    item(render, 106, "Combinar con otro archivo…", "Fuse with file…");
    menu.addSubMenu(t("Crear versiones", "Make versions"), render, ready);
    item(edit, 1, "Mono", "Mono");
    item(edit, 2, "Intercambiar canales", "Swap channels");
    item(edit, 3, "Recortar silencios y ajustar", "Trim and fit");
    edit.addItem(4, "Half speed");
    edit.addItem(5, "Double speed");
    edit.addItem(6, "-10 cents");
    edit.addItem(7, "+10 cents");
    edit.addItem(8, "Fade in / out");
    menu.addSubMenu(t("Editar en una copia", "Edit as copy"), edit, ready);
    for (int k = 0; k < 4; k++) {
      PopupMenu values;
      float val = std::array<float, 4>{p.vinyl.wow, p.vinyl.drive,
                                       p.vinyl.noise, p.vinyl.wear}[k];
      for (int j = 0; j <= 4; j++)
        values.addItem(300 + k * 5 + j, String(j * 25) + " %", true,
                       abs(val - j * .25f) < .1f);
      vinyl.addSubMenu(
          StringArray{"Wow & flutter", "Drive", "Noise", "Filter"}[k], values);
    }
    item(vinyl, 10, "Crear versión vinilo", "Render vinyl");
    menu.addSubMenu(t("Vinilo", "Vinyl"), vinyl, ready);
    save.addItem(71, t("Acordes MIDI estimados", "Estimated MIDI chords"),
                 ready);
    save.addItem(72, "WAV 32-bit float", ready);
    item(save, 73, "Extraer sonidos por ataque", "Extract one-shots");
    save.addItem(107, t("Abrir carpeta", "Open folder"));
    menu.addSubMenu(t("Exportar", "Export"), save);
    hist.addItem(108,
                 t("Guardar antes de generar · últimos 5 lotes",
                   "Save before generating · last 5 batches"),
                 true, p.historyOn);
    item(hist, 74, "Guardar lote ahora", "Save batch now");
    auto files = p.labFolder().getChildFile("History").findChildFiles(
        File::findFiles, false, "*.lmkbatch");
    files.sort();
    for (int j = files.size() - 1; j >= 0; j--)
      hist.addItem(400 + j, files[j].getFileNameWithoutExtension());
    menu.addSubMenu(t("Historial", "History"), hist);
  }
  auto saved = p.labFolder().getChildFile("History").findChildFiles(
      File::findFiles, false, "*.lmkbatch");
  saved.sort();
  menu.showMenuAsync(
      PopupMenu::Options().withTargetComponent(&toolsBtn),
      [s = SafePointer<Panel>(this), saved, block, idx = p.selected,
       gen = p.batchID](int id) {
        if (!s || !id)
          return;
        auto &p = s->p;
        ScopedLock l(p.lock);
        if (p.busy || gen != p.batchID || idx != p.selected)
          return;
        if (id < 100) {
          p.studio(id, block);
          return;
        }
        if (id == 114)
          p.fitTempo(p.targetTempo());
        if (id == 115)
          p.autoTempo = !p.autoTempo;
        if (id == 113)
          p.skipCopies = !p.skipCopies;
        if (id == 101)
          p.smartFind();
        if (id == 102) {
          p.follow = !p.follow;
          p.queued = -1;
        }
        if (id == 103)
          p.referenceTake = p.selected;
        if (id == 104 && p.referenceTake >= 0) {
          int i = p.selected;
          p.selectLoop(p.referenceTake, true);
          p.referenceTake = i;
        }
        if (id == 105) {
          p.preferences = false;
          p.avoid.reset();
          p.taste.reset();
        }
        if (id == 106) {
          s->chooser = std::make_unique<FileChooser>(
              "Audio B", File(), "*.wav;*.mp3;*.flac;*.ogg;*.aiff");
          s->chooser->launchAsync(FileBrowserComponent::openMode |
                                      FileBrowserComponent::canSelectFiles,
                                  [s, gen, idx](const FileChooser &c) {
                                    if (s && c.getResult().existsAsFile() &&
                                        s->p.batchID == gen &&
                                        s->p.selected == idx)
                                      s->p.studio(37, -1, c.getResult());
                                  });
        }
        if (id == 107) {
          auto f = p.labFolder();
          f.createDirectory();
          f.revealToUser();
        }
        if (id == 109)
          p.monoKeys = !p.monoKeys;
        if (id == 110)
          p.attackMs = p.attackMs == 2 ? 50 : 2;
        if (id == 111)
          p.releaseMs = p.releaseMs == 4 ? 150 : 4;
        if (id == 112 && !p.loops.empty()) {
          auto dir = p.labFolder();
          dir.createDirectory();
          auto file = dir.getChildFile("Chops_" + Uuid().toString() + ".mid");
          if (p.midiFile(file))
            DragAndDropContainer::performExternalDragDropOfFiles(
                {file.getFullPathName()}, false, s.getComponent());
        }
        if (id == 108)
          p.historyOn = !p.historyOn;
        if (id >= 200 && id < 200 + int(p.zones.size())) {
          auto z = p.zones[id - 200];
          p.cfg.left = z.a;
          p.cfg.right = z.z;
          p.listenSong(z.a);
        }
        if (id >= 210 && id <= 213) {
          p.density = id - 211;
          p.smartFind();
        }
        if (id >= 220 && id <= 223) {
          auto q = p.sequence(idx);
          int n = p.letters(idx);
          if (n > 8)
            return;
          for (int k = 0; k < q.count; k++) {
            if (p.mixState[idx].locks & (1 << k))
              continue;
            int j = k % 4;
            q.bar[k] = (id == 220   ? k
                        : id == 221 ? k % 2
                        : id == 222 ? jmax(0, j - 1)
                                    : j % 3) %
                       n;
          }
          p.tryForm(q.pack());
        }
        if (id >= 230 && id <= 234)
          p.creativity = 25 * (id - 230);
        if (id >= 300 && id < 320) {
          auto &v = p.vinyl;
          *std::array<float *, 4>{&v.wow, &v.drive, &v.noise,
                                  &v.wear}[(id - 300) / 5] = (id % 5) * .25f;
        }
        if (id >= 400 && id - 400 < saved.size()) {
          auto file = saved[id - 400];
          MemoryBlock b;
          if (file.getSize() > 0 && file.getSize() < 1500000000 &&
              file.loadFileAsData(b)) {
            int prior = p.batchID;
            p.setStateInformation(b.getData(), int(b.getSize()));
            if (p.batchID == prior)
              return;
            p.song.reset();
            p.duration = 0;
            p.zones.clear();
            for (int k = 0; k < 8; k++)
              s->knobs[k].setValue(p.cfg.v[k], dontSendNotification);
            s->page(5);
          }
        }
      });
}
bool keyPressed(const KeyPress &key) override {
  if (!hasKeyboardFocus(true) ||
      dynamic_cast<TextEditor *>(Component::getCurrentlyFocusedComponent()))
    return false;
  ScopedLock l(p.lock);
  if (p.busy || p.loops.empty())
    return false;
  int k = key.getKeyCode();
  if (key.getModifiers().isCommandDown() && (k == 'Z' || k == 'Y') &&
      (tabNow == 6 || tabNow == 1)) {
    if (k == 'Y' && tabNow == 6) {
      if (composer.canRedo)
        composer.redo();
    } else if (composer.canUndo)
      composer.undo();
    return true;
  }
  if (key.getModifiers().isAnyModifierKeyDown())
    return false;
  if (k == KeyPress::spaceKey)
    action(3);
  else if (k == KeyPress::leftKey || k == KeyPress::rightKey)
    action(k == KeyPress::leftKey ? 2 : 4);
  else if (k == 'F')
    changeStar();
  else if (k == 'R')
    p.reroll();
  else if (k == KeyPress::deleteKey)
    p.discard(p.selected);
  else if (k >= '1' && k <= '9')
    p.selectLoop(k - '1', true);
  else
    return false;
  return true;
}
