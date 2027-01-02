// Passport: the six strings on the glass. They move with what is played while
// the guitar is measured, and show how it was tuned afterwards; the column
// says how loud it is and how the rig should be set for it.
#include "Benches.h"

#include "core/Fonts.h"
#include "core/Paint.h"
#include "core/TextFlow.h"
#include "services/Passports.h"
#include "widgets/TextField.h"

namespace t3k::ui::lab {

namespace {

using Stage = Passports::Stage;

constexpr float kCents = 30.0f;    // either side of in tune, on the glass
constexpr float kHeadBand = 74.0f;  // over the strings, for what to do
constexpr int kLow = 260;            // a glass under this height is short of room

juce::String signedText(double v, int decimals) { return (v > 0.0 ? "+" : "") + juce::String(v, decimals); }

// What to do now, in a word and a sentence.
struct Words {
  juce::String what, how;
};
Words wordsFor(const Passports& p) {
  if (!p.measuring()) {
    if (p.problem().isNotEmpty()) return {"Not now", p.problem()};
    return {"Which guitar?", "Give it a name and press Start. The glass tells you what to play, for about a minute."};
  }
  const auto& passport = p.passport();
  if (passport.problem().isNotEmpty()) return {"Once more", passport.problem() + "."};
  switch (passport.stage()) {
    case Stage::silence: return {"Quiet", "Mute the strings with your hand and keep still."};
    case Stage::soft: return {"Softly", "Play as softly as you ever do."};
    case Stage::hard: return {"Hard", "Now dig in, as hard as on stage."};
    case Stage::strings: return {"Open strings", "Ring them one after the other. Each one stays lit when it is done."};
    default: return {};
  }
}

class PassportGlass : public Glass {
public:
  explicit PassportGlass(const Passports& p) : p_(p) {
    setTitle("The strings");
    scale();
  }

  void refresh() {
    scale();
    const auto words = wordsFor(p_);
    if (words.what != words_.what || words.how != words_.how) {
      words_ = words;
      flow_ = nullptr;
      if (p_.measuring()) help::announce(words.what + ". " + words.how);
    }
    swing_ = std::max(swing_ * 0.86f, juce::jlimit(0.0f, 1.0f, (p_.level() + 60.0f) / 55.0f));
    if (!p_.measuring()) swing_ = 0.0f;
    repaintPicture();
  }

  void placed() override {
    flow_ = nullptr;
    scale();
  }

private:
  static constexpr Stage kStages[] = {Stage::silence, Stage::soft, Stage::hard, Stage::strings};

  const resoniq::Instrument* shown() const { return p_.measuring() ? nullptr : p_.inHand(); }
  const std::vector<int>& notes() const { return shown() != nullptr ? shown()->tuning : p_.tuning(); }

  // From the foot, 0 to 1. The lowest string lies lowest, as on paper.
  float stringAt(size_t i) const {
    const float height = static_cast<float>(std::max(1, glass().getHeight()));
    const float band = shown() != nullptr && glass().getHeight() < kLow ? 38.0f : kHeadBand;
    const float room = std::max(0.3f, 1.0f - band / height);
    return room * (static_cast<float>(i) + 0.6f) / (static_cast<float>(notes().size()) + 0.1f);
  }

  void scale() {
    std::vector<Mark> across, up;
    juce::String key;
    if (p_.measuring()) {
      int at = 0;
      for (const char* name : {"Quiet", "Soft", "Hard", "Strings"}) {
        if (at > 0) across.push_back({static_cast<float>(at) * 0.25f, {}, true});
        across.push_back({(static_cast<float>(at++) + 0.5f) * 0.25f, name, false});
      }
      key = "measuring";
    } else if (shown() != nullptr) {
      for (int c = -30; c <= 30; c += 5) across.push_back({at(static_cast<float>(c)), c % 10 == 0 ? (c > 0 ? "+" : "") + juce::String(c) + (c == 30 ? juce::String::fromUTF8(" \xc2\xa2") : juce::String()) : juce::String(), c == 0});
      key = "cents";
    }
    for (size_t i = 0; i < notes().size(); ++i) {
      up.push_back({stringAt(i), juce::MidiMessage::getMidiNoteName(notes()[i], true, false, 4), false});
      key << ' ' << notes()[i];
    }
    key << ' ' << glass().getHeight();
    if (key == key_) return;
    key_ = key;
    setScales(std::move(across), std::move(up));
  }
  static float at(float cents) { return 0.5f + 0.46f * juce::jlimit(-1.0f, 1.0f, cents / kCents); }

  void paintPicture(juce::Graphics& g, juce::Rectangle<float> area) override {
    const auto* guitar = shown();
    for (size_t i = 0; i < notes().size(); ++i) paintString(g, area, i, guitar);
    const auto head = area.withHeight(kHeadBand).reduced(16.0f, 10.0f);
    if (guitar != nullptr) return paintName(g, head.toNearestInt(), *guitar);
    const auto top = head.toNearestInt();
    paint::text(g, words_.what, top.withHeight(22), Fonts::sans(17.0f), theme::kWhite);
    if (flow_ == nullptr) flow_ = std::make_unique<TextFlow>(Fonts::sans(12.5f), 16.0f, words_.how, head.getWidth());
    flow_->draw(g, {head.getX(), head.getY() + 24.0f}, p_.passport().problem().isNotEmpty() || p_.problem().isNotEmpty() ? theme::kTitanium : theme::kMuted);
    if (p_.measuring()) paintProgress(g, area);
  }

  void paintName(juce::Graphics& g, juce::Rectangle<int> head, const resoniq::Instrument& guitar) const {
    paint::text(g, guitar.name, head.withHeight(22), Fonts::sans(17.0f), theme::kWhite);
    const auto tuned = static_cast<int>(guitar.strings.size()), all = static_cast<int>(guitar.tuning.size());
    auto how = Passports::tuningName(guitar.tuning);
    if (tuned < all) how << ", " << (tuned == 0 ? "no strings" : juce::String(tuned) + " of " + juce::String(all) + " strings") << " measured";
    if (glass().getHeight() < kLow) paint::text(g, how, head.withHeight(22), Fonts::sans(12.5f), theme::kMuted, juce::Justification::centredRight);
    else paint::text(g, how, head.withTrimmedTop(24).withHeight(16), Fonts::sans(12.5f), theme::kMuted);
  }

  void paintProgress(juce::Graphics& g, juce::Rectangle<float> area) const {
    const auto stage = p_.passport().stage();
    size_t at = 0;
    while (at < 3 && kStages[at] != stage) ++at;
    const auto foot = area.withTop(area.getBottom() - 3.0f);
    const float quarter = foot.getWidth() / 4.0f;
    g.setColour(theme::kWhite.withAlpha(0.8f));
    g.fillRect(foot.withWidth(quarter * static_cast<float>(at)));
    g.setColour(p_.passport().problem().isNotEmpty() ? theme::kAlert : theme::kAmber);
    g.fillRect(foot.withX(foot.getX() + quarter * static_cast<float>(at)).withWidth(std::max(3.0f, quarter * p_.passport().progress())));
  }

  void paintString(juce::Graphics& g, juce::Rectangle<float> area, size_t i, const resoniq::Instrument* guitar) {
    const float y = area.getBottom() - stringAt(i) * area.getHeight();
    const float low = 1.0f - static_cast<float>(i) / static_cast<float>(std::max<size_t>(1, notes().size() - 1));  // 1 for the thickest
    const float gauge = 1.2f + 2.6f * low;
    const auto& passport = p_.passport();
    const bool strings = p_.measuring() && passport.stage() == Stage::strings;
    const resoniq::Instrument::String* heard = nullptr;
    if (guitar != nullptr)
      for (const auto& s : guitar->strings)
        if (s.note == guitar->tuning[i]) heard = &s;

    // A chord moves them all; one open string moves alone.
    const bool playing = p_.measuring() && (passport.stage() == Stage::soft || passport.stage() == Stage::hard);
    const bool rings = strings && passport.ringing() == static_cast<int>(i);
    const float room = area.getHeight() * (stringAt(1) - stringAt(0));
    const float swing = playing || rings ? swing_ * std::min(0.42f * room, 16.0f) * (0.6f + 0.4f * low) : 0.0f;
    if (swing > 0.5f) {
      juce::Path blur;
      constexpr int kSteps = 48;
      for (const float side : {-1.0f, 1.0f})
        for (int k = 0; k <= kSteps; ++k) {
          const float t = side < 0 ? static_cast<float>(k) / kSteps : 1.0f - static_cast<float>(k) / kSteps;
          const juce::Point<float> p(area.getX() + t * area.getWidth(), y + side * swing * std::sin(t * juce::MathConstants<float>::pi));
          if (side < 0 && k == 0) blur.startNewSubPath(p);
          else blur.lineTo(p);
        }
      blur.closeSubPath();
      g.setColour(theme::kAmber.withAlpha(0.20f));
      g.fillPath(blur);
      g.setColour(theme::kAmber.withAlpha(0.75f));
      g.strokePath(blur, juce::PathStrokeType(1.0f));
    }

    const bool dim = guitar != nullptr ? heard == nullptr : strings ? passport.heardOf(i) <= 0.0f && !rings : false;
    const auto steel = juce::Rectangle<float>(area.getX(), y - gauge / 2, area.getWidth(), gauge);
    const auto metal = [&](juce::Rectangle<float> r, juce::Colour tone) {
      juce::ColourGradient round(tone.withMultipliedBrightness(0.55f), 0, r.getY(), tone.withMultipliedBrightness(0.38f), 0, r.getBottom(), false);
      round.addColour(0.35, tone);
      g.setGradientFill(round);
      g.fillRect(r);
      // The thick ones are wound.
      if (gauge < 2.3f) return;
      g.setColour(juce::Colours::black.withAlpha(0.28f));
      for (float x = r.getX(); x < r.getRight(); x += 2.5f) g.fillRect(x, r.getY(), 0.8f, r.getHeight());
    };
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.fillRect(steel.translated(0.0f, gauge * 0.5f + 1.5f));
    metal(steel, theme::kTitanium.withMultipliedAlpha(dim ? 0.38f : 0.9f));
    if (strings && passport.heardOf(i) > 0.0f) metal(steel.withWidth(steel.getWidth() * passport.heardOf(i)), theme::kAmber);

    if (heard == nullptr) return;
    const float x = area.getX() + at(heard->cents) * area.getWidth();
    const bool off = std::abs(heard->cents) > kCents;
    const float half = std::min(9.0f, 0.38f * room);
    const auto flag = juce::Rectangle<float>(x - 1.5f, y - half, 3.0f, 2.0f * half);
    g.setColour(theme::kBlack.withAlpha(0.7f));
    g.fillRoundedRectangle(flag.expanded(1.5f), 3.0f);
    g.setColour(theme::kWhite);
    g.fillRoundedRectangle(flag, 1.5f);
    const auto figure = (off ? juce::String(heard->cents > 0 ? "> " : "< ") : juce::String()) + signedText(juce::roundToInt(heard->cents), 0);
    // Over the string, or on a patch of its own where the next one is too near.
    const auto font = Fonts::mono(11.0f);
    const float wide = Fonts::width(font, figure) + 2.0f;
    const auto text = juce::Rectangle<float>(heard->cents > kCents * 0.8f ? x - 8.0f - wide : x + 8.0f, room < 32.0f ? y - 7.0f : y - 17.0f, wide, 14.0f);
    if (room < 32.0f) paint::fill(g, text.expanded(3.0f, 0.0f), 2.0f, juce::Colour(0xff0d0b09));
    paint::text(g, figure, text.toNearestInt(), font, theme::kWhite);
  }

  const Passports& p_;
  juce::String key_;
  Words words_;
  std::unique_ptr<TextFlow> flow_;
  float swing_ = 0.0f;
};

class GuitarModule : public Module {
public:
  static constexpr int kField = 30;
  TextField name;
  Key tuning{"Standard", help::Key::passportTuning, Key::Glyph::menu}, guitars{"Guitars", help::Key::passportGuitars, Key::Glyph::menu};

  GuitarModule() : Module("Guitar") {
    name.setPlaceholder("Name");
    name.setAccessibleLabel("Name of the guitar");
    name.setHelpText(help::text(help::Key::passportName));
    name.setFontSize(13.0f);
    name.setPadding(6, 10, 10);
    name.setCornerRadius(theme::kKeyCorner);
    addAndMakeVisible(name);
    addAndMakeVisible(tuning);
    addAndMakeVisible(guitars);
  }
  int bodyHeight(int) override { return kField + 8 + Key::kHeight; }
  void resized() override {
    auto area = body();
    name.setBounds(area.removeFromTop(kField));
    area.removeFromTop(8);
    guitars.setBounds(area.removeFromRight(guitars.idealWidth()));
    area.removeFromRight(4);
    tuning.setBounds(area.removeFromLeft(std::min(area.getWidth(), tuning.idealWidth())));
  }
};

// Everything it measured on one scale, so the room between them can be seen.
class MeasuredModule : public Module {
public:
  explicit MeasuredModule(const Passports& p) : Module("Measured"), p_(p) {}
  int bodyHeight(int) override { return 5 * Reading::kHeight - 4; }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    auto area = body();
    const auto* guitar = p_.measuring() ? &p_.passport().result() : p_.inHand();
    const auto stage = p_.measuring() ? p_.passport().stage() : guitar != nullptr ? Stage::done : Stage::idle;
    const auto row = [&](const juce::String& name, bool known, float value, bool still = true) {
      paintReading(g, area.removeFromTop(Reading::kHeight),
                   {name, known ? std::optional<float>(value) : std::nullopt, -100.0f, 0.0f, juce::String(value, 1) + " dB", {}, {}, !still && value > -0.5f, still});
    };
    if (p_.measuring()) row("Now", p_.level() > -119.0f, p_.level(), false);
    const bool rest = stage > Stage::silence, soft = stage > Stage::soft, hard = stage > Stage::hard;
    row("Noise at rest", rest, guitar != nullptr ? guitar->noiseDb : 0.0f);
    row("Soft", soft, guitar != nullptr ? guitar->softPeakDb : 0.0f);
    row("Hard", hard, guitar != nullptr ? guitar->hardPeakDb : 0.0f);
    const float bright = hard && guitar->brightnessHz > 0.0f ? guitar->brightnessHz : 0.0f;
    paintReading(g, area.removeFromTop(Reading::kHeight),
                 {"Brightness", bright > 0.0f ? std::optional<float>(std::log2(bright)) : std::nullopt, std::log2(125.0f), 12.0f,
                  bright > 0.0f ? FrequencyScale::text(bright) : juce::String(), {}, {}, false, true});
    if (!p_.measuring()) {
      const float range = hard ? guitar->dynamicRangeDb : 0.0f;
      paintReading(g, area.removeFromTop(Reading::kHeight), {"Soft to hard", hard ? std::optional<float>(range) : std::nullopt, 0.0f, 40.0f, juce::String(range, 1) + " dB", {}, {}, false, true});
    }
  }

private:
  const Passports& p_;
};

// The two controls it speaks for: as they are and as they should be.
class RigModule : public Module {
public:
  static constexpr int kRow = 24;
  explicit RigModule(const Passports& p) : Module("The rig for it"), p_(p) {}
  int bodyHeight(int width) override {
    words_ = std::make_unique<TextFlow>(Fonts::sans(12.0f), 16.0f, text(), static_cast<float>(width));
    return 2 * kRow + (text().isEmpty() ? 0 : 8 + juce::roundToInt(words_->height()));
  }
  void refresh() {
    heightChanged();
    repaint();
  }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    const auto s = p_.settings();
    if (!s) return;
    auto area = body();
    const auto row = [&](const juce::String& name, double now, double then, int decimals) {
      auto r = area.removeFromTop(kRow);
      paint::text(g, name, r, Fonts::sans(12.5f), theme::kTitanium);
      const auto figure = [&](double v) { return decimals == 0 ? juce::String(juce::roundToInt(v)) : signedText(v, decimals); };
      const bool same = figure(now) == figure(then);
      paint::text(g, (same ? juce::String() : figure(now) + juce::String::fromUTF8(" \xe2\x86\x92 ")) + figure(then) + " dB", r, Fonts::mono(11.5f),
                  theme::kWhite, juce::Justification::centredRight);
    };
    row("Input", s->inputDb, s->wanted.inputGainDb, 1);
    row(s->gateOn ? "Gate" : "Gate (off)", s->gateDb, s->wanted.gateThresholdDb, 0);
    if (words_ != nullptr) words_->draw(g, {0.0f, static_cast<float>(area.getY() + 8)}, theme::kMuted);
  }

private:
  juce::String text() const {
    juce::String t;
    if (const auto s = p_.settings())
      for (const auto& w : s->wanted.warnings) t << (t.isEmpty() ? "" : " ") << w << ".";
    return t;
  }
  const Passports& p_;
  std::unique_ptr<TextFlow> words_;
};

class PassportFoot : public juce::Component {
public:
  MainKey main{"Start", help::Key::passportStart};
  Key side{"Again", help::Key::passportStart};
  PassportFoot() {
    addAndMakeVisible(main);
    addChildComponent(side);
  }
  void show(const juce::String& label, help::Key hint, bool enabled, const juce::String& beside = {}, help::Key besideHint = help::Key::passportStart) {
    main.setLabel(label);
    main.setHelpText(help::text(hint));
    main.setEnabled(enabled);
    side.setLabel(beside.isEmpty() ? side.getButtonText() : beside);
    side.setHelpText(help::text(besideHint));
    side.setVisible(beside.isNotEmpty());
    resized();
  }
  void resized() override {
    auto row = getLocalBounds().withSizeKeepingCentre(getWidth(), MainKey::kHeight);
    if (side.isVisible()) {
      side.setBounds(row.removeFromRight(std::max(76, side.idealWidth())));
      row.removeFromRight(6);
    }
    main.setBounds(row);
  }
};

class PassportBench : public Bench, private juce::AudioProcessorParameter::Listener, private juce::AsyncUpdater {
public:
  explicit PassportBench(Services& services) : Bench(services), p_(model(services)), glass_(p_), measured_(p_), rig_(p_) {
    setGlass(glass_);
    addModule(guitar_);
    addModule(measured_);
    addModule(rig_);
    setFooter(foot_, 50);
    guitar_.name.onEnter = [this] { p_.rename(guitar_.name.text()); };
    guitar_.name.onBlur = guitar_.name.onEnter;
    guitar_.tuning.onClick = [this] {
      std::vector<MenuHolder::Item> items;
      for (const auto& t : Passports::tunings()) items.push_back({t.name, [this, notes = t.notes] { p_.setTuning(notes); }});
      menu_.open(guitar_.tuning, items, help::Key::passportTuning);
    };
    guitar_.guitars.onClick = [this] { guitars(); };
    foot_.main.onClick = [this] { mainAction(); };
    foot_.side.onClick = [this] { sideAction(); };
    for (const char* id : {"inputLevel", "gateThreshold", "gateEnabled"})
      if (auto* p = services_.backend.parameter(id)) p->addListener(this);
    p_.attend([this] { refresh(); });
    refresh();
  }
  ~PassportBench() override {
    for (const char* id : {"inputLevel", "gateThreshold", "gateEnabled"})
      if (auto* p = services_.backend.parameter(id)) p->removeListener(this);
    p_.leave();
  }

private:
  static Passports& model(Services& services) {
    if (services.lab.passports == nullptr) services.lab.passports = std::make_unique<Passports>(services);
    return *services.lab.passports;
  }

  // Somebody turned the knobs themselves.
  void parameterValueChanged(int, float) override { triggerAsyncUpdate(); }
  void parameterGestureChanged(int, bool) override {}
  void handleAsyncUpdate() override { refresh(); }

  void refresh() {
    const bool measuring = p_.measuring();
    const auto* guitar = p_.inHand();
    if (!guitar_.name.hasFocus()) guitar_.name.setText(measuring ? p_.passport().result().name : guitar != nullptr ? guitar->name : guitar_.name.text());
    guitar_.name.setEnabled(!measuring);
    guitar_.tuning.setLabel(Passports::tuningName(p_.tuning()));
    guitar_.tuning.setEnabled(!measuring);
    guitar_.guitars.setEnabled(!measuring && (!p_.guitars().empty() || p_.lost().isNotEmpty()));
    guitar_.resized();
    const auto settings = measuring ? std::nullopt : p_.settings();
    showModule(rig_, settings.has_value());
    rig_.refresh();
    measured_.repaint();
    glass_.refresh();
    using K = help::Key;
    const bool plain = measuring && p_.passport().problem().isEmpty() && p_.passport().stage() != Stage::strings;
    foot_.main.setProgress(plain ? std::optional<float>(0.25f * (static_cast<float>(p_.passport().stage()) - 1.0f + p_.passport().progress())) : std::nullopt);
    if (measuring) {
      if (p_.passport().problem().isNotEmpty()) foot_.show("Again", K::passportAgain, true, "Stop", K::passportStop);
      else if (p_.passport().stage() == Stage::strings) foot_.show("Finish", K::passportFinish, true, "Stop", K::passportStop);
      else foot_.show("Stop", K::passportStop, true);
    } else if (settings) {
      if (settings->set) foot_.show(p_.canPutBack() ? "Put back" : "In use", K::passportBack, p_.canPutBack(), "Measure", K::passportStart);
      else foot_.show("Use", K::passportUse, true, "Measure", K::passportStart);
    } else {
      foot_.show("Start", K::passportStart, true);
    }
  }

  void mainAction() {
    if (p_.measuring()) {
      if (p_.passport().problem().isNotEmpty()) return p_.again();
      if (p_.passport().stage() == Stage::strings) return p_.finish();
      return p_.stop();
    }
    const auto settings = p_.settings();
    if (!settings) return p_.start(guitar_.name.text());
    if (settings->set) p_.putBack();
    else p_.use();
  }
  void sideAction() {
    if (p_.measuring()) return p_.stop();
    p_.start(guitar_.name.text());
  }

  void guitars() {
    std::vector<MenuHolder::Item> items;
    for (size_t i = 0; i < p_.guitars().size(); ++i) items.push_back({p_.guitars()[i].name, [this, i] { p_.take(i); }});
    items.push_back({"New guitar", [this] {
                       guitar_.name.setText({});
                       p_.take(std::nullopt);
                       guitar_.name.focus();
                     }});
    if (const auto* now = p_.inHand()) items.push_back({"Remove " + now->name, [this] {
                                                           p_.remove();
                                                           guitar_.name.setText({});
                                                         }});
    if (p_.lost().isNotEmpty()) items.push_back({"Bring back the old " + p_.lost(), [this] { p_.bringBack(); }});
    menu_.open(guitar_.guitars, items, help::Key::passportGuitars);
  }

  Passports& p_;
  PassportGlass glass_;
  GuitarModule guitar_;
  MeasuredModule measured_;
  RigModule rig_;
  PassportFoot foot_;
  MenuHolder menu_;
};

}  // namespace

std::unique_ptr<Bench> makePassportBench(Services& services) { return std::make_unique<PassportBench>(services); }

}  // namespace t3k::ui::lab
