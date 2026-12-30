// The metronome: an arm that swings from lamp to lamp and lights the one it
// reaches on the beat, over the bar's beats and how each of them sounds.
#include <array>
#include <cmath>

#include "Bay.h"
#include "widgets/Accessible.h"

namespace t3k::ui::practice {

namespace {

constexpr float kSwing = 0.60f;  // radians from the middle to a lamp, at the most
constexpr double kFlash = 0.22;  // seconds a lamp takes to go out

double now() { return juce::Time::getMillisecondCounterHiRes() / 1000.0; }

// Where in the beat the metronome is, between the moments the engine tells of
// one: it runs at the tempo and leans towards every beat it hears about, so the
// arm moves evenly although the news comes in blocks.
class BeatClock {
public:
  void stop() { running_ = false; }
  bool running() const { return running_; }
  // The engine shows another beat than before.
  void beat(double at, double seconds) {
    length_ = seconds;
    const double phase = running_ ? this->phase(at) : 0.0, error = std::round(phase) - phase;
    // Half the way at once; all of it when it is far off.
    base_ = !running_ ? 0.0 : std::abs(error) > 0.2 ? std::round(phase) : phase + error * 0.5;
    at_ = at;
    running_ = true;
  }
  // Beats since it began. It waits just short of the next one until that is heard.
  double phase(double at) const { return base_ + std::min((at - at_) / length_, 1.15); }

private:
  bool running_ = false;
  double at_ = 0.0, base_ = 0.0, length_ = 0.5;
};

}  // namespace

// The arm in its window.
class Pendulum : public Clickable, private UiClock::Listener {
public:
  explicit Pendulum(Services& services) : services_(services), practice_(services.practice) {
    setTitle("Pendulum");
    setHelpText(help::text(help::Key::clickPendulum));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setToggleable(true);
    onClick = [this] { practice_.clickSounds() ? practice_.stopClick() : practice_.startClick(); };
    services_.clock.addListener(this);
  }
  ~Pendulum() override { services_.clock.removeListener(this); }

  // Which beat of the bar sounds, for the row beneath; -1 for none.
  std::function<void(int beat)> onBeat;

  void paintButton(juce::Graphics& g, bool over, bool) override {
    const auto box = getLocalBounds().toFloat();
    paint::well(g, box, theme::kPanelCorner);
    if (hasKeyboardFocus(false)) paint::border(g, box, theme::kPanelCorner, theme::kAmber.withAlpha(0.65f));
    juce::Graphics::ScopedSaveState clip(g);
    juce::Path window;
    window.addRoundedRectangle(box.reduced(1.0f), theme::kPanelCorner - 1.0f);
    g.reduceClipRegion(window);

    // As wide a swing as the window has room for, hung below it, and further below the wider it is.
    const float reach = std::max(20.0f, box.getWidth() / 2.0f - 13.0f), length = std::max(reach / std::sin(kSwing), box.getHeight());
    const float swing = std::asin(reach / length);
    const juce::Point<float> pivot(box.getCentreX(), 13.0f + length);
    const auto at = [&](float angle, float radius) { return pivot.translated(std::sin(angle) * radius, -std::cos(angle) * radius); };
    const double time = now();
    const bool runs = clock_.running();
    const double phase = clock_.phase(time);
    // At a lamp on each beat, at rest in the middle.
    const float angle = runs ? swing * static_cast<float>(-std::cos(juce::MathConstants<double>::pi * phase)) : 0.0f;

    // The scale: a mark for every click between two beats.
    const int clicks = practice_.click().subdivision;
    for (int i = 0; i <= 24; ++i) {
      const float a = swing * (static_cast<float>(i) / 12.0f - 1.0f);
      g.setColour(theme::kTitanium.withAlpha(i % 12 == 0 ? 0.45f : 0.16f));
      g.drawLine({at(a, length - 9.0f), at(a, length - (i % 12 == 0 ? 15.0f : 13.0f))}, 1.0f);
    }
    for (int i = 1; i < clicks; ++i) {
      const float a = -swing * std::cos(juce::MathConstants<float>::pi * static_cast<float>(i) / static_cast<float>(clicks));
      g.setColour(theme::kTitanium.withAlpha(0.85f));
      g.fillEllipse(juce::Rectangle<float>(3.0f, 3.0f).withCentre(at(a, length - 4.0f)));
    }

    // The light the arm leaves behind it.
    if (runs) {
      constexpr int kTrail = 9;
      for (int i = kTrail; i > 0; --i) {
        const auto earlier = swing * static_cast<float>(-std::cos(juce::MathConstants<double>::pi * std::max(0.0, phase - i * 0.022)));
        g.setColour(theme::kAmber.withAlpha(0.10f * static_cast<float>(kTrail - i + 1) / kTrail));
        g.drawLine({at(earlier, length * 0.30f), at(earlier, length - 10.0f)}, 2.4f);
      }
    }

    // The lamps it swings between. An even beat is on the left.
    for (const int side : {0, 1}) {
      const auto centre = at(side == 0 ? -swing : swing, length + 2.0f);
      const double since = time - lit_[static_cast<size_t>(side)].at;
      const float glow = static_cast<float>(juce::jlimit(0.0, 1.0, 1.0 - since / kFlash)) * lit_[static_cast<size_t>(side)].strength;
      g.setColour(juce::Colour(0xff2a1507));
      g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre(centre));
      paint::border(g, juce::Rectangle<float>(8.0f, 8.0f).withCentre(centre), 4.0f, theme::kTitanium.withAlpha(0.4f));
      if (glow <= 0.0f) continue;
      g.setGradientFill(juce::ColourGradient(theme::kAmber.withAlpha(0.6f * glow), centre, theme::kAmber.withAlpha(0.0f), centre.translated(26.0f, 0.0f), true));
      g.fillEllipse(juce::Rectangle<float>(52.0f, 52.0f).withCentre(centre));
      g.setColour(theme::kAmber.interpolatedWith(theme::kInTune, 0.5f * glow).withAlpha(glow));
      g.fillEllipse(juce::Rectangle<float>(6.5f, 6.5f).withCentre(centre));
    }

    // The count sits behind the arm, as large as the window.
    if (const int left = services_.studio.workstation().metronome.countInBeatsLeft(); left > 0) {
      g.setColour(theme::kAmber.withAlpha(0.9f));
      g.setFont(Fonts::mono(34.0f, true));
      g.drawText(juce::String(left), box.withTrimmedTop(18.0f), juce::Justification::centred, false);
    }

    // The arm, and its weight: the slower, the higher.
    const auto tip = at(angle, length - 10.0f);
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.drawLine(juce::Line<float>(pivot, tip).withShortenedStart(0.0f).withLengthenedStart(0.0f), 4.0f);
    g.setColour(runs ? theme::kWhite : theme::kTitanium.withAlpha(over ? 1.0f : 0.8f));
    g.drawLine({pivot, tip}, 1.8f);
    const double bpm = juce::jlimit(40.0, 240.0, services_.studio.tempo().bpm);
    // On the part of the arm that is in the window even at a lamp.
    const float high = length - 26.0f, low = std::min(high, (pivot.y - box.getHeight()) / std::cos(swing) + 11.0f);
    const float place = juce::jmap(static_cast<float>(std::log(bpm / 40.0) / std::log(6.0)), high, low);
    juce::Path weight;
    weight.startNewSubPath(-9.0f, -6.5f);
    weight.lineTo(9.0f, -6.5f);
    weight.lineTo(6.5f, 6.5f);
    weight.lineTo(-6.5f, 6.5f);
    weight.closeSubPath();
    weight = weight.createPathWithRoundedCorners(2.0f);
    const auto where = at(angle, place);
    weight.applyTransform(juce::AffineTransform::rotation(angle).translated(where.x, where.y));
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillPath(weight, juce::AffineTransform::translation(0.0f, 1.5f));
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xffd8d0c0), where.y - 8.0f, juce::Colour(0xff7d766a), where.y + 8.0f));
    g.fillPath(weight);
  }

private:
  void tick() override {
    const auto& metronome = services_.studio.workstation().metronome;
    const int left = metronome.countInBeatsLeft();
    // While it counts in, every beat is known by how many are to come.
    const int beat = left > 0 ? -1 - left : metronome.currentBeat();
    if (beat != heard_) {
      heard_ = beat;
      const auto tempo = services_.studio.tempo();
      if (beat == -1) {
        clock_.stop();
        frames_.reset();
      } else {
        const double time = now();
        clock_.beat(time, 60.0 / tempo.bpm * 4.0 / tempo.beatUnit);
        const auto accent = beat >= 0 ? metronome.accent(beat) : left % tempo.beatsPerBar == 0 ? Practice::Accent::accent : Practice::Accent::beat;
        const auto side = static_cast<size_t>(std::llround(clock_.phase(time)) % 2);
        lit_[side] = {time, accent == Practice::Accent::accent ? 1.0f : accent == Practice::Accent::beat ? 0.6f : 0.0f};
        // The display's own rhythm, and only while there is something to see.
        if (!frames_) frames_.emplace(this, [this] { repaint(); });
      }
      setToggleState(beat != -1, juce::dontSendNotification);
      if (onBeat) onBeat(beat >= 0 ? beat : left > 0 ? (tempo.beatsPerBar - left % tempo.beatsPerBar) % tempo.beatsPerBar : -1);
      repaint();
    }
  }

  struct Lit {
    double at = -1.0;
    float strength = 0.0f;
  };
  Services& services_;
  Practice& practice_;
  BeatClock clock_;
  std::array<Lit, 2> lit_;
  std::optional<juce::VBlankAttachment> frames_;
  int heard_ = -1;
};

namespace {

// One beat of the bar: silent, a beat, or an accent.
class Beat : public Clickable {
public:
  Beat(Practice& practice, Studio& studio, int index) : practice_(practice), studio_(studio), index_(index) {
    setHelpText(help::text(help::Key::clickBeat));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    onClick = [this] {
      const int next = (static_cast<int>(accent()) + 1) % 3;
      practice_.setAccent(index_, static_cast<Practice::Accent>(next));
      a11y::valueChanged(*this);
    };
    sync();
  }
  Practice::Accent accent() const { return studio_.workstation().metronome.accent(index_); }
  void sync() {
    const auto now = accent();
    setTitle("Beat " + juce::String(index_ + 1) + (now == Practice::Accent::off ? ", silent" : now == Practice::Accent::accent ? ", accent" : ""));
    if (now == shown_) return;
    shown_ = now;
    repaint();
  }
  void setSounding(bool sounding) {
    if (sounding == sounding_) return;
    sounding_ = sounding;
    repaint();
  }
  void paintButton(juce::Graphics& g, bool over, bool down) override {
    // A column in a slot: as high as the beat is loud.
    const auto slot = getLocalBounds().toFloat().reduced(1.5f, 0.0f);
    paint::well(g, slot, 3.0f);
    if (hasKeyboardFocus(false)) paint::border(g, slot, 3.0f, theme::kAmber.withAlpha(0.65f));
    const auto inside = slot.reduced(2.5f);
    const auto now = shown_;
    const float full = now == Practice::Accent::accent ? 1.0f : now == Practice::Accent::beat ? 0.55f : 0.0f;
    const float height = std::max(2.0f, inside.getHeight() * full - (down ? 2.0f : 0.0f));
    const auto column = inside.withTop(inside.getBottom() - height);
    const auto ink = sounding_ ? theme::kAmber : over ? theme::kWhite : theme::kTitanium;
    if (sounding_) {
      g.setColour(theme::kAmber.withAlpha(0.16f));
      g.fillRoundedRectangle(slot.reduced(1.0f), 2.5f);
    }
    g.setGradientFill(juce::ColourGradient::vertical(ink.withMultipliedAlpha(full > 0.0f ? 0.95f : 0.35f), column.getY(),
                                                     ink.withMultipliedAlpha(full > 0.0f ? 0.55f : 0.35f), column.getBottom()));
    g.fillRoundedRectangle(column, 1.5f);
  }

private:
  Practice& practice_;
  Studio& studio_;
  const int index_;
  Practice::Accent shown_{Practice::Accent::beat};
  bool sounding_ = false;
};

// The notes of one beat, drawn: a quarter, two eighths, three, four sixteenths.
Key::Face notes(int count) {
  return [count](juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
    const float head = 4.4f, stem = 10.0f, step = count == 1 ? 0.0f : count == 2 ? 6.5f : count == 3 ? 5.2f : 4.6f;
    const auto centre = box.getCentre();
    const float left = centre.x - step * static_cast<float>(count - 1) / 2.0f - 1.5f, foot = centre.y + 5.5f;
    g.setColour(ink);
    for (int i = 0; i < count; ++i) {
      const float x = left + step * static_cast<float>(i);
      juce::Path note;
      note.addEllipse(-head / 2, -head * 0.38f, head, head * 0.76f);
      g.fillPath(note, juce::AffineTransform::rotation(-0.35f).translated(x, foot));
      g.fillRect(x + head / 2 - 1.1f, foot - stem, 1.1f, stem);
    }
    if (count == 1) return;
    const float from = left + head / 2 - 1.1f, width = step * static_cast<float>(count - 1) + 1.1f;
    g.fillRect(from, foot - stem, width, 2.0f);
    if (count == 4) g.fillRect(from, foot - stem + 3.2f, width, 1.6f);
    if (count == 3) {
      g.setFont(Fonts::mono(6.0f, true));
      g.drawText("3", juce::Rectangle<float>(from - 4.0f, foot - stem - 7.0f, width + 8.0f, 6.0f), juce::Justification::centred, false);
    }
  };
}

// Four lamps, one a bar, and the start they lead to.
Key::Face countIn(int bars) {
  return [bars](juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
    const auto centre = box.getCentre();
    for (int i = 0; i < 4; ++i) {
      const auto dot = juce::Rectangle<float>(4.0f, 4.0f).withCentre({centre.x - 13.5f + static_cast<float>(i) * 6.2f, centre.y});
      g.setColour(ink.withMultipliedAlpha(4 - i <= bars ? 1.0f : 0.25f));
      g.fillEllipse(dot);
    }
    juce::Path go;
    go.addTriangle(centre.x + 9.5f, centre.y - 4.5f, centre.x + 9.5f, centre.y + 4.5f, centre.x + 16.0f, centre.y);
    g.setColour(ink.withMultipliedAlpha(bars > 0 ? 1.0f : 0.5f));
    g.fillPath(go);
  };
}

class MetronomeBay : public Bay, private Practice::Listener, private Studio::Listener {
public:
  explicit MetronomeBay(Services& services)
      : Bay(services, "Metronome"),
        pendulum_(services),
        metre_("Metre", help::Key::clickMetre, {}),
        countIn_("Count-in", help::Key::clickCountIn, {}),
        tap_("Tap tempo", help::Key::clickTap, Key::lettering("Tap")),
        level_(knob("Click", help::Key::clickLevel, loudness(), travelOf(0.7f))) {
    for (int i = 0; i < 4; ++i) {
      static constexpr const char* kNames[]{"Quarters", "Eighths", "Triplets", "Sixteenths"};
      auto& key = subdivisions_[static_cast<size_t>(i)];
      key = std::make_unique<Key>(kNames[i], help::Key::clickSubdivision, notes(i + 1));
      key->onClick = [this, i] {
        auto click = practice_.click();
        click.subdivision = i + 1;
        practice_.setClick(click);
      };
      addAndMakeVisible(*key);
    }
    for (juce::Component* c : std::initializer_list<juce::Component*>{&pendulum_, &metre_, &countIn_, &tap_, level_.get()}) addAndMakeVisible(c);
    pendulum_.onBeat = [this](int beat) {
      for (size_t i = 0; i < beats_.size(); ++i) beats_[i]->setSounding(static_cast<int>(i) == beat);
    };
    metre_.onClick = [this] { chooseMetre(); };
    countIn_.onClick = [this] {
      auto click = practice_.click();
      click.countIn = (click.countIn + 1) % 5;
      practice_.setClick(click);
    };
    // On the way down, as a foot would.
    tap_.setTriggeredOnMouseDown(true);
    tap_.onClick = [this] { practice_.tap(juce::Time::getMillisecondCounterHiRes() / 1000.0); };
    level_->onChange = [this](float travel) {
      auto click = practice_.click();
      click.level = gainAt(travel);
      practice_.setClick(click);
    };
    practice_.addListener(this);
    services_.studio.addListener(this);
    practiceChanged();
    studioChanged();
  }
  ~MetronomeBay() override {
    practice_.removeListener(this);
    services_.studio.removeListener(this);
  }

  Room room() const override { return {232, 0.7f, 380}; }

private:
  void practiceChanged() override {
    const auto& click = practice_.click();
    for (size_t i = 0; i < subdivisions_.size(); ++i) subdivisions_[i]->setLit(static_cast<int>(i) + 1 == click.subdivision);
    level_->setValue(travelOf(click.level));
    if (std::exchange(shownCountIn_, click.countIn) != click.countIn) {
      countIn_.setFace(countIn(click.countIn));
      countIn_.setTitle("Count-in, " + (click.countIn == 0 ? juce::String("off") : juce::String(click.countIn) + (click.countIn == 1 ? " bar" : " bars")));
    }
    for (auto& beat : beats_) beat->sync();
    pendulum_.repaint();
  }

  void studioChanged() override {
    // Switched off in the strip, it does not go on by itself the next time.
    auto& metronome = services_.studio.workstation().metronome;
    if (!metronome.isOn()) metronome.setFreeRun(false);
    const auto tempo = services_.studio.tempo();
    const auto text = juce::String(tempo.beatsPerBar) + "/" + juce::String(tempo.beatUnit);
    pendulum_.repaint();  // its weight goes by the tempo
    if (text == shownMetre_) return;
    shownMetre_ = text;
    metre_.setTitle("Metre, " + text);
    metre_.setFace([text](juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
      paint::capText(g, text, box, Fonts::mono(12.0f), 12.0f, ink);
    });
    while (static_cast<int>(beats_.size()) > tempo.beatsPerBar) beats_.pop_back();
    while (static_cast<int>(beats_.size()) < tempo.beatsPerBar) {
      beats_.push_back(std::make_unique<Beat>(practice_, services_.studio, static_cast<int>(beats_.size())));
      addAndMakeVisible(*beats_.back());
    }
    resized();
  }

  void chooseMetre() {
    static constexpr std::array<std::pair<int, int>, 12> kMetres{{{2, 4}, {3, 4}, {4, 4}, {5, 4}, {6, 4}, {7, 4}, {3, 8}, {5, 8}, {6, 8}, {7, 8}, {9, 8}, {12, 8}}};
    std::vector<KeyGrid::Item> items;
    const auto tempo = services_.studio.tempo();
    for (const auto& [beats, unit] : kMetres)
      items.push_back({juce::String(beats) + "/" + juce::String(unit), {}, help::Key::clickMetre,
                       [this, beats = beats, unit = unit] { practice_.setMetre(beats, unit); }, tempo.beatsPerBar == beats && tempo.beatUnit == unit});
    menu_ = std::make_unique<KeyGrid>(std::move(items), 2, 58, 6);
    menu_->open(metre_, Popover::Align::left, 6, 0, Popover::Placement::above);
  }

  void layOut(juce::Rectangle<int> area) override {
    showAll();
    auto right = area.removeFromRight(56);
    area.removeFromRight(8);
    tap_.setBounds(right.removeFromTop(40).reduced(2, 0));
    level_->setTopLeftPosition(right.getX(), area.getBottom() - level_->getHeight() + 6);
    right.removeFromTop(8);
    countIn_.setBounds(right.removeFromTop(kKeyHeight).reduced(2, 0));

    auto keys = area.removeFromBottom(kKeyHeight);
    metre_.setBounds(keys.removeFromLeft(42));
    keys.removeFromLeft(8);
    for (int i = 0; i < 4; ++i) {
      const auto each = keys.toFloat().withWidth(static_cast<float>(keys.getWidth()) / 4.0f).translated(static_cast<float>(keys.getWidth() * i) / 4.0f, 0.0f);
      subdivisions_[static_cast<size_t>(i)]->setBounds(each.getSmallestIntegerContainer().withTrimmedRight(i < 3 ? 2 : 0));
    }
    area.removeFromBottom(10);
    auto row = area.removeFromBottom(28).expanded(1, 0);
    const auto count = static_cast<int>(beats_.size());
    for (int i = 0; i < count; ++i) {
      const int from = row.getWidth() * i / count, to = row.getWidth() * (i + 1) / count;
      beats_[static_cast<size_t>(i)]->setBounds(row.getX() + from, row.getY(), to - from, row.getHeight());
    }
    area.removeFromBottom(8);
    pendulum_.setBounds(area);
  }

  void layOutFolded(juce::Rectangle<int> area) override {
    showOnly({&pendulum_, &tap_});
    tap_.setBounds(area.removeFromBottom(34).reduced(8, 0));
    area.removeFromBottom(8);
    pendulum_.setBounds(area.reduced(2, 0));
  }

  Pendulum pendulum_;
  std::vector<std::unique_ptr<Beat>> beats_;
  Key metre_, countIn_, tap_;
  std::array<std::unique_ptr<Key>, 4> subdivisions_;
  std::unique_ptr<Knob> level_;
  std::unique_ptr<KeyGrid> menu_;
  juce::String shownMetre_;
  int shownCountIn_ = -1;
};

}  // namespace

std::unique_ptr<Bay> makeMetronomeBay(Services& services) { return std::make_unique<MetronomeBay>(services); }

}  // namespace t3k::ui::practice
