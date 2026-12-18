#include <map>
#pragma once
struct Symbol : Button {
  bool met;
  Symbol(bool m) : Button(m ? "Metronome" : "Language"), met(m) {}
  void paintButton(Graphics &g, bool over, bool down) override {
    auto on = getToggleState();
    g.setColour(on ? Colour(0xffcefc69)
                   : Colour(over ? 0xff49495f : 0xff343447));
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 7);
    g.setColour(on ? Colour(0xff13141b) : Colour(0xfff4f4f1));
    g.addTransform(
        AffineTransform::translation(getWidth() * .5f, getHeight() * .5f));
    if (met) {
      Path p;
      p.startNewSubPath(-8, 9);
      p.lineTo(-3, -8);
      p.lineTo(3, -8);
      p.lineTo(8, 9);
      p.closeSubPath();
      g.strokePath(p, PathStrokeType(1.7f));
      g.drawLine(0, 6, 9, -9, 2);
      g.fillEllipse(3, -6, 5, 5);
      g.drawLine(-6, 5, 6, 5, 1.6f);
    } else {
      g.drawEllipse(-7, -7, 14, 14, 3);
      g.fillEllipse(-2, -2, 4, 4);
      for (int i = 0; i < 8; i++) {
        g.addTransform(AffineTransform::rotation(MathConstants<float>::pi / 4));
        g.fillRoundedRectangle(-1.6f, -11, 3.2f, 4, 1);
      }
    }
  }
};
struct Language {
  bool english = false;
  String text(String s) const {
    if (!english)
      return s;
    static const std::map<std::string, std::string> dict = {
#include "Words.inc"
    };
    auto it = dict.find(s.toStdString());
    if (it != dict.end())
      return String::fromUTF8(it->second.c_str());
    if (s.startsWith("Guardado en "))
      return "Saved in " + s.substring(12);
    for (auto it = dict.lower_bound("~"); it != dict.end(); ++it) {
      auto &entry = *it;
      if (entry.first.size() > 3 && entry.first[0] == '~')
        s = s.replace(String::fromUTF8(entry.first.c_str() + 1),
                      String::fromUTF8(entry.second.c_str()));
    }
    return s;
  }
};
