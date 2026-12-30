// The drums: a pattern, its steps on a grid with every drum's pad beside its
// row, or a song made of patterns.
#include <algorithm>
#include <array>

#include "Bay.h"
#include "widgets/Accessible.h"
#include "widgets/DragScroller.h"
#include "widgets/SecondaryPress.h"

namespace t3k::ui::practice {

namespace {

using resoniq::DrumPattern;
using resoniq::DrumProject;
using resoniq::DrumVoice;

struct Row {
  DrumVoice voice;
  const char* name;
};
// As a score has them: cymbals on top, the kick at the foot.
constexpr std::array<Row, resoniq::kDrumVoices> kRows{{{DrumVoice::crash, "Crash"},
                                                       {DrumVoice::ride, "Ride"},
                                                       {DrumVoice::openHat, "Open hat"},
                                                       {DrumVoice::closedHat, "Hat"},
                                                       {DrumVoice::highTom, "High tom"},
                                                       {DrumVoice::lowTom, "Low tom"},
                                                       {DrumVoice::clap, "Clap"},
                                                       {DrumVoice::rim, "Rim"},
                                                       {DrumVoice::snare, "Snare"},
                                                       {DrumVoice::kick, "Kick"}}};
constexpr int kRowHeight = 12, kRuler = 10, kPadWidth = 56;
constexpr int kLeastCell = 14, kMostCell = 40;
constexpr int kStruck = 100, kAccented = 127;

juce::String metreOf(const DrumPattern& p) { return juce::String(p.beatsPerBar) + "/" + juce::String(p.beatUnit); }
// Steps that belong together: a beat, or three eighths of a compound metre.
int groupOf(const DrumPattern& p) {
  const int beats = p.beatUnit == 8 && p.beatsPerBar % 3 == 0 ? p.beatsPerBar / 3 : p.beatsPerBar;
  return p.stepsPerBar % beats == 0 ? p.stepsPerBar / beats : p.stepsPerBar;
}

// A drum: struck where the pointer comes down, harder towards the right.
class Pad : public Clickable {
public:
  Pad(Practice& practice, Studio& studio, Row row) : practice_(practice), studio_(studio), row_(row) {
    setTitle(row.name);
    setHelpText(help::text(help::Key::drumsPad));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTriggeredOnMouseDown(true);
    onClick = [this] {
      const float place = isMouseOver() ? static_cast<float>(getMouseXYRelative().x) / static_cast<float>(getWidth()) : 0.75f;
      studio_.workstation().drums.hit(row_.voice, juce::roundToInt(juce::jmap(juce::jlimit(0.0f, 1.0f, place), 45.0f, 127.0f)));
    };
  }
  std::function<void()> onMenu;
  void mouseDown(const juce::MouseEvent& e) override {
    if (isSecondaryPress(e)) onMenu();
    else Clickable::mouseDown(e);
  }
  bool keyPressed(const juce::KeyPress& key) override {
    if (!a11y::isContextMenuKey(key)) return Clickable::keyPressed(key);
    onMenu();
    return true;
  }
  void setSounding(bool sounding) {
    if (sounding == sounding_) return;
    sounding_ = sounding;
    repaint();
  }
  // Shown instead of the name while a step of this drum is being dragged.
  void setReadout(const juce::String& readout) {
    if (readout == readout_) return;
    readout_ = readout;
    repaint();
  }
  void paintButton(juce::Graphics& g, bool over, bool down) override {
    const auto box = getLocalBounds().toFloat().withTrimmedBottom(1.0f);
    const bool lit = sounding_ || down;
    if (over || hasKeyboardFocus(false)) paint::fill(g, box, 2.0f, theme::kHighlight);
    const auto light = juce::Rectangle<float>(3.0f, 6.0f).withCentre({4.0f, box.getCentreY()});
    g.setColour(lit ? theme::kAmber : theme::kTitanium.withAlpha(0.28f));
    g.fillRoundedRectangle(light, 1.0f);
    if (readout_.isNotEmpty()) paint::text(g, readout_, getLocalBounds().withTrimmedLeft(10).withTrimmedBottom(1), Fonts::mono(9.5f), theme::kWhite);
    else paint::text(g, row_.name, getLocalBounds().withTrimmedLeft(10).withTrimmedBottom(1), Fonts::sans(10.5f), lit ? theme::kAmber : over ? theme::kWhite : theme::kMuted);
  }

private:
  Practice& practice_;
  Studio& studio_;
  const Row row_;
  bool sounding_ = false;
  juce::String readout_;
};

// How one drum of the kit sounds.
class PadPanel : public Popover {
public:
  PadPanel(Practice& practice, Row row) : practice_(practice), name_(row.name), voice_(static_cast<size_t>(row.voice)) {
    static const KnobScale pan = [] {
      auto s = scales::linear(-100, 100, {}, 0);
      s.format = [](double n) {
        const int side = juce::roundToInt(n * 200.0 - 100.0);
        return side == 0 ? juce::String("Centre") : juce::String(std::abs(side)) + (side < 0 ? " L" : " R");
      };
      return s;
    }();
    static const KnobScale tune = scales::linear(-12, 12, "st", 1), decay = scales::linear(25, 300, "%", 0);
    const auto& mix = practice_.drums().kit[voice_];
    add("Level", help::Key::padLevel, loudness(), travelOf(1.0f), Knob::Variant::full, travelOf(mix.level),
        [](DrumProject::Mix& m, float v) { m.level = gainAt(v); });
    add("Pan", help::Key::padPan, pan, 0.5f, Knob::Variant::bipolar, (mix.pan + 1.0f) / 2.0f,
        [](DrumProject::Mix& m, float v) { m.pan = v * 2.0f - 1.0f; });
    add("Tune", help::Key::padTune, tune, 0.5f, Knob::Variant::bipolar, (mix.tune + 12.0f) / 24.0f,
        [](DrumProject::Mix& m, float v) { m.tune = v * 24.0f - 12.0f; });
    add("Decay", help::Key::padDecay, decay, 0.75f / 2.75f, Knob::Variant::full, (mix.decay - 0.25f) / 2.75f,
        [](DrumProject::Mix& m, float v) { m.decay = 0.25f + v * 2.75f; });
    setSize(2 * (kBorder + 12) + 4 * 58, 2 * kBorder + 34 + Knob::heightFor(theme::kKnobSizeSecondary) + 10);
  }
  void paint(juce::Graphics& g) override {
    const auto box = getLocalBounds().toFloat();
    paint::fill(g, box, theme::kPanelCorner, theme::kPanelBg);
    paint::border(g, box, theme::kPanelCorner, theme::kBorder);
    paint::panelHeading(g, {0, 10, getWidth(), kHeadingHeight}, name_, juce::Justification::centred);
  }
  void resized() override {
    auto area = contentBounds().reduced(12, 0).withTrimmedTop(34);
    for (auto& k : knobs_) k->setTopLeftPosition(area.removeFromLeft(58).getX() + 1, area.getY());
  }

private:
  void add(const char* label, help::Key hint, const KnobScale& scale, float def, Knob::Variant variant, float value,
           void (*set)(DrumProject::Mix&, float)) {
    auto k = knob(label, hint, scale, def, variant);
    k->setValue(value);
    k->onDragStateChange = [this](bool) { gesture_ = juce::Uuid().toString(); };
    k->onChange = [this, set](float v) {
      practice_.editDrums([&](DrumProject& d) { set(d.kit[voice_], v); }, gesture_);
    };
    addAndMakeVisible(*k);
    knobs_.push_back(std::move(k));
  }
  Practice& practice_;
  const juce::String name_;
  const size_t voice_;
  juce::String gesture_;
  std::vector<std::unique_ptr<Knob>> knobs_;
};

// The steps. Loudness is the height of a step's light; one that plays only now
// and then is drawn hollow.
class Grid : public juce::Component {
public:
  explicit Grid(Practice& practice) : practice_(practice) {
    setTitle("Steps");
    setHelpText(help::text(help::Key::drumsSteps));
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
  }

  std::function<void(int row, const juce::String&)> onReadout;

  void sync() {
    const auto& p = practice_.shownPattern();
    if (practice_.pattern() != shown_) {
      shown_ = practice_.pattern();
      first_ = 0;
    }
    first_ = juce::jlimit(0, p.bars - visibleBars(), first_);
    cursor_ = juce::jlimit(0, p.bars * p.stepsPerBar - 1, cursor_);
    repaint();
  }
  // Counted from the pattern's first bar, -1 for none.
  void setPlaying(int step) {
    if (step == playing_) return;
    repaintStep(playing_);
    playing_ = step;
    repaintStep(playing_);
    repaint(0, 0, getWidth(), kRuler);
  }

  void resized() override { sync(); }

  void paint(juce::Graphics& g) override {
    const auto& p = practice_.shownPattern();
    const int bars = visibleBars(), steps = bars * p.stepsPerBar, group = groupOf(p);
    const float cell = cellWidth(), width = cell * static_cast<float>(steps);
    const auto well = juce::Rectangle<float>(0.0f, kRuler, width, kRowHeight * static_cast<float>(kRows.size()));

    // The ruler: the whole pattern, and which of its bars are below.
    const float bar = width / static_cast<float>(p.bars);
    for (int b = 0; b < p.bars; ++b) {
      const bool seen = b >= first_ && b < first_ + bars, plays = playing_ >= 0 && playing_ / p.stepsPerBar == b;
      const auto part = juce::Rectangle<float>(bar * static_cast<float>(b), 0.0f, bar, kRuler - 3.0f).reduced(1.0f, 0.0f);
      g.setColour(plays ? theme::kAmber.withAlpha(0.9f) : theme::kTitanium.withAlpha(seen ? 0.6f : 0.2f));
      g.fillRect(part.withHeight(2.0f).withY(4.0f));
    }

    g.setColour(juce::Colour(0xff0a0908));
    g.fillRoundedRectangle(well, 3.0f);
    const auto clip = g.getClipBounds();
    for (int s = 0; s < steps; ++s) {
      const auto column = columnAt(s);
      if (!clip.intersects(column)) continue;
      const int bar0 = first_ + s / p.stepsPerBar, inBar = s % p.stepsPerBar;
      const bool strong = inBar / group % 2 == 0, plays = playing_ == first_ * p.stepsPerBar + s;
      for (size_t r = 0; r < kRows.size(); ++r) {
        const auto slot = juce::Rectangle<float>(cell * static_cast<float>(s), kRuler + kRowHeight * static_cast<float>(r), cell, kRowHeight).reduced(0.75f);
        g.setColour(plays ? theme::kAmber.withAlpha(0.20f) : theme::kWhite.withAlpha(strong ? 0.085f : 0.045f));
        g.fillRoundedRectangle(slot, 1.5f);
        const auto& step = p.at(kRows[r].voice, bar0, inBar);
        if (step.velocity > 0) {
          const float loud = static_cast<float>(step.velocity) / 127.0f;
          const auto light = slot.withTop(slot.getBottom() - std::max(2.0f, slot.getHeight() * loud));
          const auto ink = plays ? theme::kAmber : theme::kTitanium.interpolatedWith(theme::kWhite, loud);
          g.setColour(ink.withMultipliedAlpha(step.chance < 100 ? 0.30f : 0.45f + 0.5f * loud));
          g.fillRoundedRectangle(light, 1.5f);
          if (step.chance < 100) paint::border(g, slot, 1.5f, ink.withMultipliedAlpha(0.8f));
        }
        if (hasKeyboardFocus(false) && static_cast<int>(r) == row_ && first_ * p.stepsPerBar + s == cursor_) paint::border(g, slot.expanded(0.75f), 2.0f, theme::kAmber);
      }
    }
    // Where the bars meet.
    g.setColour(theme::kTitanium.withAlpha(0.5f));
    for (int b = 1; b < bars; ++b) g.fillRect(cell * static_cast<float>(b * p.stepsPerBar) - 0.5f, well.getY(), 1.0f, well.getHeight());
  }

  void mouseMove(const juce::MouseEvent& e) override {
    const bool ruler = e.y < kRuler && practice_.shownPattern().bars > 1;
    setHelpText(help::text(ruler ? help::Key::drumsBars : help::Key::drumsSteps));
  }

  void mouseDown(const juce::MouseEvent& e) override {
    const auto& p = practice_.shownPattern();
    pressed_.reset();
    if (e.y < kRuler) {
      const int bar = static_cast<int>(static_cast<float>(e.x) / (cellWidth() * static_cast<float>(visibleBars() * p.stepsPerBar)) * static_cast<float>(p.bars));
      first_ = juce::jlimit(0, p.bars - visibleBars(), bar);
      repaint();
      return;
    }
    const auto cell = cellAt(e.getPosition());
    if (!cell) return;
    if (isSecondaryPress(e)) {
      chooseChance(*cell, e.getPosition());
      return;
    }
    pressed_ = cell;
    was_ = velocity(*cell);
    way_ = Way::none;
    gesture_ = juce::Uuid().toString();
    if (was_ == 0) set(*cell, *cell, e.mods.isShiftDown() ? kAccented : kStruck);
  }
  void mouseDrag(const juce::MouseEvent& e) override {
    if (!pressed_) return;
    if (way_ == Way::none) {
      if (e.getDistanceFromDragStart() < 4) return;
      way_ = std::abs(e.getDistanceFromDragStartY()) >= std::abs(e.getDistanceFromDragStartX()) ? Way::loudness : Way::along;
    }
    if (way_ == Way::loudness) {
      const int from = was_ > 0 ? was_ : kStruck;
      const int v = juce::jlimit(1, 127, juce::roundToInt(static_cast<float>(from) - static_cast<float>(e.getDistanceFromDragStartY()) * 1.3f));
      set(*pressed_, *pressed_, v);
      if (onReadout) onReadout(pressed_->x, juce::String(v));
    } else if (const auto over = cellAt({juce::jlimit(0, juce::roundToInt(cellWidth() * static_cast<float>(visibleSteps())) - 1, e.x), kRuler + pressed_->x * kRowHeight + 1})) {
      set(*pressed_, *over, was_ > 0 ? 0 : kStruck);
    }
  }
  void mouseUp(const juce::MouseEvent&) override {
    if (pressed_ && way_ == Way::none && was_ > 0) set(*pressed_, *pressed_, 0);
    if (pressed_ && onReadout) onReadout(pressed_->x, {});
    pressed_.reset();
  }

  bool keyPressed(const juce::KeyPress& key) override {
    const auto& p = practice_.shownPattern();
    const int steps = p.bars * p.stepsPerBar;
    const auto step = [&](int by) {
      cursor_ = juce::jlimit(0, steps - 1, cursor_ + by);
      const int bar = cursor_ / p.stepsPerBar;
      first_ = juce::jlimit(std::max(0, bar - visibleBars() + 1), bar, first_);
    };
    const juce::Point<int> at{row_, cursor_};
    const bool shift = key.getModifiers().isShiftDown();
    gesture_.clear();
    if (key.isKeyCode(juce::KeyPress::leftKey)) step(-1);
    else if (key.isKeyCode(juce::KeyPress::rightKey)) step(1);
    else if (key.isKeyCode(juce::KeyPress::upKey) && shift) set(at, at, juce::jlimit(1, 127, velocity(at) + 9));
    else if (key.isKeyCode(juce::KeyPress::downKey) && shift) set(at, at, juce::jlimit(1, 127, velocity(at) - 9));
    else if (key.isKeyCode(juce::KeyPress::upKey)) row_ = std::max(0, row_ - 1);
    else if (key.isKeyCode(juce::KeyPress::downKey)) row_ = std::min(static_cast<int>(kRows.size()) - 1, row_ + 1);
    else if (key.isKeyCode(juce::KeyPress::returnKey)) set(at, at, velocity(at) > 0 ? 0 : kStruck);
    else if (key.isKeyCode(juce::KeyPress::deleteKey) || key.isKeyCode(juce::KeyPress::backspaceKey)) set(at, at, 0);
    else if (a11y::isContextMenuKey(key)) chooseChance(at, columnAt(cursor_ - first_ * p.stepsPerBar).getCentre());
    else return false;
    repaint();
    a11y::valueChanged(*this);
    return true;
  }
  void focusGained(FocusChangeType) override { repaint(); }
  void focusLost(FocusChangeType) override { repaint(); }
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
    a11y::Spec spec;
    spec.role = juce::AccessibilityRole::slider;
    spec.value = [this] {
      const int v = velocity({row_, cursor_});
      return juce::String(kRows[static_cast<size_t>(row_)].name) + ", step " + juce::String(cursor_ + 1) + ", " + (v > 0 ? "loudness " + juce::String(v) : juce::String("off"));
    };
    spec.help = a11y::fixed("The arrows go from step to step. Enter sets or clears one, Shift with up and down changes how loud it is.");
    return a11y::handler(*this, std::move(spec));
  }

private:
  enum class Way { none, loudness, along };

  int visibleBars() const {
    const auto& p = practice_.shownPattern();
    return juce::jlimit(1, p.bars, getWidth() / (p.stepsPerBar * kLeastCell));
  }
  int visibleSteps() const { return visibleBars() * practice_.shownPattern().stepsPerBar; }
  float cellWidth() const { return std::min(static_cast<float>(kMostCell), static_cast<float>(getWidth()) / static_cast<float>(visibleSteps())); }
  juce::Rectangle<int> columnAt(int shownStep) const {
    return juce::Rectangle<float>(cellWidth() * static_cast<float>(shownStep), kRuler, cellWidth(), kRowHeight * static_cast<float>(kRows.size())).getSmallestIntegerContainer();
  }
  void repaintStep(int step) {
    const int shown = step - first_ * practice_.shownPattern().stepsPerBar;
    if (step >= 0 && shown >= 0 && shown < visibleSteps()) repaint(columnAt(shown));
  }
  // {row, step of the pattern}
  std::optional<juce::Point<int>> cellAt(juce::Point<int> at) const {
    const int row = (at.y - kRuler) / kRowHeight, step = static_cast<int>(static_cast<float>(at.x) / cellWidth());
    if (at.y < kRuler || at.x < 0 || row >= static_cast<int>(kRows.size()) || step >= visibleSteps()) return {};
    return juce::Point<int>(row, first_ * practice_.shownPattern().stepsPerBar + step);
  }
  static DrumPattern::Step& stepOf(DrumPattern& p, juce::Point<int> at) {
    return p.at(kRows[static_cast<size_t>(at.x)].voice, at.y / p.stepsPerBar, at.y % p.stepsPerBar);
  }
  int velocity(juce::Point<int> at) const { return stepOf(const_cast<DrumPattern&>(practice_.shownPattern()), at).velocity; }
  void set(juce::Point<int> from, juce::Point<int> to, int v) {
    const auto [low, high] = std::minmax(from.y, to.y);
    bool same = true;
    for (int s = low; s <= high; ++s) same = same && velocity({from.x, s}) == v;
    if (same) return;
    practice_.editDrums([&](DrumProject& d) {
      auto& p = d.patterns[static_cast<size_t>(practice_.pattern())];
      for (int s = low; s <= high; ++s) stepOf(p, {from.x, s}).velocity = static_cast<std::uint8_t>(v);
    }, gesture_);
  }
  void chooseChance(juce::Point<int> cell, juce::Point<int> where) {
    if (velocity(cell) == 0) return;
    const int now = stepOf(const_cast<DrumPattern&>(practice_.shownPattern()), cell).chance;
    std::vector<KeyGrid::Item> items;
    for (const int chance : {100, 75, 50, 25})
      items.push_back({juce::String(chance) + "%", {}, help::Key::drumsSteps, [this, cell, chance] {
                         practice_.editDrums([&](DrumProject& d) {
                           stepOf(d.patterns[static_cast<size_t>(practice_.pattern())], cell).chance = static_cast<std::uint8_t>(chance);
                         });
                       }, now == chance});
    menu_ = std::make_unique<KeyGrid>(std::move(items), 1, 70, 4);
    menu_->openAt(*this, where);
  }

  Practice& practice_;
  int shown_ = -1, first_ = 0, playing_ = -1;
  int row_ = static_cast<int>(kRows.size()) - 1, cursor_ = 0;  // the keyboard's place
  std::optional<juce::Point<int>> pressed_;
  int was_ = 0;
  Way way_ = Way::none;
  juce::String gesture_;
  std::unique_ptr<KeyGrid> menu_;
};

// A song: its parts one after the other, in rows.
class Song : public juce::Component {
public:
  explicit Song(Practice& practice) : practice_(practice), scroller_(DragScroller::Axis::vertical), more_("Add part", help::Key::songAddPart, Key::icon(Icon::Plus)) {
    more_.onClick = [this] {
      practice_.editDrums([this](DrumProject& d) { d.song.push_back({practice_.pattern(), 4}); });
      scroller_.setViewPosition(0, content_.getHeight());
    };
    content_.addAndMakeVisible(more_);
    scroller_.setViewedComponent(&content_, false);
    addAndMakeVisible(scroller_);
  }
  void sync() {
    const auto& song = practice_.drums().song;
    while (parts_.size() > song.size()) parts_.pop_back();
    while (parts_.size() < song.size()) {
      parts_.push_back(std::make_unique<Part>(*this, static_cast<int>(parts_.size())));
      content_.addAndMakeVisible(*parts_.back());
    }
    for (auto& part : parts_) part->sync();
    resized();
  }
  void setPlaying(int part) {
    for (size_t i = 0; i < parts_.size(); ++i) parts_[i]->setLit(static_cast<int>(i) == part);
  }
  void resized() override {
    scroller_.setBounds(getLocalBounds());
    if (getWidth() <= 0) return;
    const int columns = std::max(1, getWidth() / 138), each = getWidth() / columns;
    const int count = static_cast<int>(parts_.size());
    const auto cell = [&](int i) { return juce::Rectangle<int>(i % columns * each, i / columns * 34, each - 6, 28); };
    for (int i = 0; i < count; ++i) parts_[static_cast<size_t>(i)]->setBounds(cell(i));
    more_.setBounds(cell(count).withWidth(30));
    content_.setSize(getWidth(), cell(count).getBottom());
  }

private:
  class Part : public Clickable {
  public:
    Part(Song& owner, int index) : owner_(owner), index_(index) {
      setHelpText(help::text(help::Key::songPart));
      setMouseCursor(juce::MouseCursor::PointingHandCursor);
      setViewportIgnoreDragFlag(true);
      onClick = [this] {
        if (!dragged_) owner_.edit(index_, *this);
      };
    }
    void sync() {
      const auto& part = this->part();
      name_ = owner_.practice_.drums().patterns[static_cast<size_t>(part.pattern)].name;
      const auto title = name_ + ", " + juce::String(part.repeats) + (part.repeats == 1 ? " time" : " times");
      if (title == getTitle()) return;
      setTitle(title);
      repaint();
    }
    void setLit(bool lit) {
      if (lit == lit_) return;
      lit_ = lit;
      repaint();
    }
    void mouseDown(const juce::MouseEvent& e) override {
      dragged_ = false;
      from_ = part().repeats;
      gesture_ = juce::Uuid().toString();
      Clickable::mouseDown(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
      dragged_ = dragged_ || std::abs(e.getDistanceFromDragStartY()) > 5;
      if (dragged_) repeat(from_ - e.getDistanceFromDragStartY() / 8);
    }
    bool keyPressed(const juce::KeyPress& key) override {
      gesture_.clear();
      if (key.isKeyCode(juce::KeyPress::upKey)) repeat(part().repeats + 1);
      else if (key.isKeyCode(juce::KeyPress::downKey)) repeat(part().repeats - 1);
      else return Clickable::keyPressed(key);
      return true;
    }
    void paintButton(juce::Graphics& g, bool over, bool down) override {
      paint::key(g, getLocalBounds().toFloat(), {over, down, lit_});
      if (hasKeyboardFocus(false)) paint::border(g, getLocalBounds().toFloat(), theme::kKeyCorner, theme::kAmber.withAlpha(0.65f));
      auto area = getLocalBounds().reduced(9, 0).translated(0, down ? 0 : -1);
      paint::text(g, juce::String::fromUTF8("\xc3\x97") + juce::String(part().repeats), area.removeFromRight(26), Fonts::mono(10.0f),
                  lit_ ? theme::kAmber : theme::kMuted, juce::Justification::centredRight);
      paint::text(g, name_, area, Fonts::sans(12.0f), lit_ ? theme::kAmber : over ? theme::kWhite : theme::kTitanium);
    }

  private:
    DrumProject::Part part() const { return owner_.practice_.drums().song[static_cast<size_t>(index_)]; }
    void repeat(int times) {
      times = juce::jlimit(1, 99, times);
      if (times == part().repeats) return;
      owner_.practice_.editDrums([&](DrumProject& d) { d.song[static_cast<size_t>(index_)].repeats = times; }, gesture_);
    }
    Song& owner_;
    const int index_;
    juce::String name_, gesture_;
    int from_ = 1;
    bool lit_ = false, dragged_ = false;
  };

  void edit(int index, juce::Component& anchor) {
    const auto i = static_cast<size_t>(index);
    const auto& d = practice_.drums();
    std::vector<KeyGrid::Item> items;
    for (int p = 0; p < static_cast<int>(d.patterns.size()); ++p) {
      const auto& pattern = d.patterns[static_cast<size_t>(p)];
      items.push_back({pattern.name, metreOf(pattern), help::Key::songPart,
                       [this, i, p] { practice_.editDrums([&](DrumProject& e) { e.song[i].pattern = p; }); }, d.song[i].pattern == p});
    }
    const auto swap = [this](size_t a, size_t b) { practice_.editDrums([&](DrumProject& e) { std::swap(e.song[a], e.song[b]); }); };
    std::vector<KeyGrid::Item> actions{
        {"Earlier", {}, help::Key::songPart, [swap, i] { swap(i, i - 1); }, false, false, i > 0},
        {"Later", {}, help::Key::songPart, [swap, i] { swap(i, i + 1); }, false, false, i + 1 < d.song.size()},
        {"Remove", {}, help::Key::songDropPart, [this, i] { practice_.editDrums([&](DrumProject& e) { e.song.erase(e.song.begin() + static_cast<std::ptrdiff_t>(i)); }); }},
    };
    menu_ = std::make_unique<KeyGrid>(std::move(items), 2, 164, 8, std::move(actions));
    menu_->open(anchor, Popover::Align::left, 6, 0, Popover::Placement::above);
  }

  Practice& practice_;
  juce::Component content_;
  DragScroller scroller_;
  std::vector<std::unique_ptr<Part>> parts_;
  Key more_;
  std::unique_ptr<KeyGrid> menu_;
};

class DrumsBay : public Bay, private Practice::Listener, private Studio::Listener, private UiClock::Listener {
public:
  explicit DrumsBay(Services& services)
      : Bay(services, "Drums"),
        on_("Drums", help::Key::drumsOn, Key::lettering("On")),
        pattern_("Pattern", help::Key::drumsPattern, {}),
        metre_("Match the metre", help::Key::drumsMetre, {}),
        song_("Song", help::Key::drumsSong, Key::lettering("Song")),
        undo_("Undo drums", help::Key::drumsUndo, Key::icon(Icon::Undo2)),
        grid_(practice_),
        parts_(practice_),
        swing_(knob("Swing", help::Key::drumsSwing, scales::percent(), 0.0f)),
        level_(knob("Level", help::Key::drumsLevel, loudness(), travelOf(0.8f))) {
    auto& drums = services_.studio.workstation().drums;
    on_.onClick = [this, &drums] {
      drums.setOn(!drums.isOn());
      studioChanged();
    };
    pattern_.onClick = [this] { choosePattern(); };
    metre_.onClick = [this] { practice_.matchMetre(); };
    song_.onClick = [this] { practice_.setSongMode(!practice_.songMode()); };
    undo_.onClick = [this] { practice_.undoDrums(); };
    swing_->onDragStateChange = [this](bool) { swingGesture_ = juce::Uuid().toString(); };
    swing_->onChange = [this](float v) {
      practice_.editDrums([&](DrumProject& d) { d.patterns[static_cast<size_t>(practice_.pattern())].swing = v; }, swingGesture_);
    };
    level_->onChange = [this](float v) { practice_.setDrumLevel(gainAt(v)); };
    for (size_t i = 0; i < kRows.size(); ++i) {
      pads_[i] = std::make_unique<Pad>(practice_, services_.studio, kRows[i]);
      pads_[i]->onMenu = [this, i] {
        kit_ = std::make_unique<PadPanel>(practice_, kRows[i]);
        kit_->open(*pads_[i], Popover::Align::left, 6, 0, Popover::Placement::above);
      };
      addAndMakeVisible(*pads_[i]);
    }
    grid_.onReadout = [this](int row, const juce::String& text) { pads_[static_cast<size_t>(row)]->setReadout(text); };
    for (juce::Component* c : std::initializer_list<juce::Component*>{&on_, &pattern_, &metre_, &song_, &undo_, &grid_, &parts_, swing_.get(), level_.get()})
      addAndMakeVisible(c);
    practice_.addListener(this);
    services_.studio.addListener(this);
    services_.clock.addListener(this);
    practiceChanged();
    studioChanged();
  }
  ~DrumsBay() override {
    services_.clock.removeListener(this);
    services_.studio.removeListener(this);
    practice_.removeListener(this);
  }

  Room room() const override {
    const auto& p = practice_.shownPattern();
    const int most = practice_.songMode() ? 1000 : p.bars * p.stepsPerBar * kMostCell + kPadWidth + 4 + kKnobs + 2 * kPad;
    return {428, 2.2f, std::max(428, most)};
  }

  void paint(juce::Graphics& g) override {
    Bay::paint(g);
    if (!isFolded()) return;
    g.setColour(theme::kMuted);
    g.setFont(Fonts::sans(11.5f));
    g.drawFittedText(practice_.songMode() ? juce::String("Song") : practice_.shownPattern().name, {8, 96, getWidth() - 16, 44}, juce::Justification::centredTop, 3);
  }

private:
  static constexpr int kKnobs = 62;

  void practiceChanged() override {
    const auto& p = practice_.shownPattern();
    pattern_.setTitle("Pattern, " + p.name);
    pattern_.setFace([name = p.name, metre = metreOf(p), edited = practice_.isEdited(practice_.pattern())](juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
      auto area = box.toNearestInt().withTrimmedLeft(10).withTrimmedRight(8);
      Icons::draw(g, Icon::ChevronDown, area.removeFromRight(12).toFloat().withSizeKeepingCentre(11.0f, 11.0f), ink.withMultipliedAlpha(0.6f));
      paint::text(g, metre, area.removeFromRight(34), Fonts::mono(9.5f), theme::kSubtle, juce::Justification::centred);
      const auto font = Fonts::sans(12.5f);
      paint::text(g, name, area, font, ink);
      if (edited) {
        g.setColour(ink.withMultipliedAlpha(0.7f));
        g.fillEllipse(juce::Rectangle<float>(3.5f, 3.5f).withCentre({static_cast<float>(area.getX()) + Fonts::width(font, name) + 7.0f, box.getCentreY()}));
      }
    });
    undo_.setEnabled(practice_.canUndoDrums());
    song_.setLit(practice_.songMode());
    swing_->setValue(p.swing);
    level_->setValue(travelOf(practice_.drumLevel()));
    grid_.sync();
    parts_.sync();
    const bool songs = practice_.songMode();
    const int width = room().most;
    if (songs != shownSong_ || width != shownMost_) {
      shownSong_ = songs;
      shownMost_ = width;
      if (onRoomChange) onRoomChange();
      resized();
    }
    syncMetre();
    if (isFolded()) repaint();
  }

  void studioChanged() override {
    on_.setLit(services_.studio.workstation().drums.isOn());
    syncMetre();
  }

  void syncMetre() {
    // A song brings its own metres one after the other.
    const bool shows = !practice_.metreAgrees() && !practice_.songMode();
    const auto metre = metreOf(practice_.shownPattern());
    if (shows == shownMetre_.isNotEmpty() && (!shows || metre == shownMetre_)) return;
    shownMetre_ = shows ? metre : juce::String();
    metre_.setFace([metre](juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
      auto area = box.reduced(6.0f, 0.0f);
      Icons::draw(g, Icon::ArrowRight, area.removeFromLeft(11.0f).withSizeKeepingCentre(10.0f, 10.0f), ink);
      paint::capText(g, metre, area, Fonts::mono(10.5f), 10.5f, ink);
    });
    resized();
  }

  void tick() override {
    const auto& drums = services_.studio.workstation().drums;
    const int step = drums.currentStep(), pattern = drums.currentPattern();
    if (step == heardStep_ && pattern == heardPattern_) return;
    heardStep_ = step;
    heardPattern_ = pattern;
    const auto& p = practice_.shownPattern();
    const bool shown = step >= 0 && pattern == practice_.pattern() && step < p.bars * p.stepsPerBar;
    grid_.setPlaying(shown ? step : -1);
    parts_.setPlaying(drums.currentPart());
    for (size_t i = 0; i < kRows.size(); ++i)
      pads_[i]->setSounding(shown && p.at(kRows[i].voice, step / p.stepsPerBar, step % p.stepsPerBar).velocity > 0);
  }

  void choosePattern() {
    const auto& d = practice_.drums();
    std::vector<KeyGrid::Item> items;
    for (int i = 0; i < static_cast<int>(d.patterns.size()); ++i) {
      const auto& p = d.patterns[static_cast<size_t>(i)];
      items.push_back({p.name, metreOf(p), help::Key::drumsChoose, [this, i] { practice_.choosePattern(i); }, i == practice_.pattern(), practice_.isEdited(i)});
    }
    const auto& shown = practice_.shownPattern();
    const auto index = static_cast<size_t>(practice_.pattern());
    const auto change = [this, index](auto edit) { practice_.editDrums([&](DrumProject& e) { edit(e.patterns[index]); }); };
    std::vector<KeyGrid::Item> actions{
        {"Copy", {}, help::Key::drumsCopy, [this] { practice_.copyPattern(); }},
        {"Reset", {}, help::Key::drumsReset, [this] { practice_.resetPattern(); }, false, false, practice_.isEdited(practice_.pattern())},
        {"Empty", {}, help::Key::drumsEmpty, [change] { change([](DrumPattern& p) { p.steps = {}; }); }},
        {"Add bar", {}, help::Key::drumsAddBar, [change] {
           change([](DrumPattern& p) {
             for (auto& voice : p.steps)
               std::copy_n(voice.begin() + (p.bars - 1) * DrumPattern::kMaxSteps, DrumPattern::kMaxSteps, voice.begin() + p.bars * DrumPattern::kMaxSteps);
             ++p.bars;
           });
         }, false, false, shown.bars < DrumPattern::kMaxBars},
        {"Remove bar", {}, help::Key::drumsDropBar, [change] { change([](DrumPattern& p) { --p.bars; }); }, false, false, shown.bars > 1},
        {"Delete", {}, help::Key::drumsDelete, [this] { practice_.deletePattern(); }, false, false, !practice_.isBuiltIn(practice_.pattern())},
    };
    menu_ = std::make_unique<KeyGrid>(std::move(items), 2, 164, 8, std::move(actions));
    menu_->open(pattern_, Popover::Align::left, 6, 0, Popover::Placement::above);
  }

  void layOut(juce::Rectangle<int> area) override {
    showAll();
    auto right = area.removeFromRight(kKnobs).withTrimmedLeft(kKnobs - 56).translated(4, 0);
    swing_->setTopLeftPosition(right.getX(), right.getY());
    level_->setTopLeftPosition(right.getX(), right.getBottom() - level_->getHeight() + 6);

    auto keys = area.removeFromTop(kKeyHeight);
    on_.setBounds(keys.removeFromLeft(38));
    keys.removeFromLeft(kGap);
    song_.setBounds(keys.removeFromRight(46));
    keys.removeFromRight(kGap);
    undo_.setBounds(keys.removeFromRight(28));
    keys.removeFromRight(kGap);
    metre_.setVisible(shownMetre_.isNotEmpty());
    if (metre_.isVisible()) {
      metre_.setBounds(keys.removeFromRight(52));
      keys.removeFromRight(kGap);
    }
    pattern_.setBounds(keys.withWidth(std::min(keys.getWidth(), 260)));

    area.removeFromTop(kGap);
    const bool songs = practice_.songMode();
    parts_.setVisible(songs);
    grid_.setVisible(!songs);
    swing_->setVisible(!songs);
    parts_.setBounds(area.withTrimmedTop(6));
    auto names = area.removeFromLeft(kPadWidth).withTrimmedTop(kRuler);
    for (auto& pad : pads_) {
      pad->setBounds(names.removeFromTop(kRowHeight));
      pad->setVisible(!songs);
    }
    area.removeFromLeft(4);
    grid_.setBounds(area);
  }

  void layOutFolded(juce::Rectangle<int> area) override {
    showOnly({&on_});
    on_.setBounds(area.removeFromTop(48).withSizeKeepingCentre(54, 40));
  }

  Key on_, pattern_, metre_, song_, undo_;
  std::array<std::unique_ptr<Pad>, kRows.size()> pads_;
  Grid grid_;
  Song parts_;
  std::unique_ptr<Knob> swing_, level_;
  std::unique_ptr<KeyGrid> menu_;
  std::unique_ptr<PadPanel> kit_;
  juce::String swingGesture_, shownMetre_;
  bool shownSong_ = false;
  int shownMost_ = 0, heardStep_ = -1, heardPattern_ = -1;
};

}  // namespace

std::unique_ptr<Bay> makeDrumsBay(Services& services) { return std::make_unique<DrumsBay>(services); }

}  // namespace t3k::ui::practice
