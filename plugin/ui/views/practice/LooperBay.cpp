// The looper: one switch to stand on, with the loop running round it, and the
// eight loops it can work on.
#include <array>
#include <cmath>

#include "Bay.h"
#include "core/Equipment.h"
#include "core/MidiCatalog.h"
#include "widgets/Accessible.h"

namespace t3k::ui::practice {

namespace {

using State = Practice::LoopState;
constexpr int kTracks = resoniq::Looper::kTracks;

const char* wordFor(State state) {
  switch (state) {
    case State::empty: return "Ready";
    case State::waiting: return "Waiting";
    case State::recording: return "Recording";
    case State::playing: return "Playing";
    case State::overdubbing: return "Overdub";
    case State::stopped: return "Stopped";
  }
  return "";
}
bool writes(State s) { return s == State::recording || s == State::overdubbing || s == State::waiting; }
bool runs(State s) { return s == State::playing || s == State::overdubbing; }

// The switch, and the loop round it.
class Switch : public Clickable {
public:
  Switch(Practice& practice, Studio& studio) : practice_(practice), studio_(studio) {
    setHelpText(help::text(help::Key::loopSwitch));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    // A loop is as exact as the press.
    setTriggeredOnMouseDown(true);
    onClick = [this] { practice_.stomp(); };
    sync();
  }

  void setSmall(bool small) {
    small_ = small;
    repaint();
  }

  void sync() {
    const int track = practice_.loop();
    const auto state = practice_.loopState(track);
    const auto& looper = studio_.workstation().looper;
    const double rate = studio_.workstation().sampleRate();
    const auto length = looper.length(track), position = looper.position(track);
    float turn = 0.0f;
    juce::String time;
    int bars = 0;
    if (state != State::empty && state != State::waiting && length > 0) {
      const auto tempo = studio_.tempo();
      const double bar = tempo.samplesPerBeat(rate) * tempo.beatsPerBar, whole = static_cast<double>(length) / bar;
      if (state == State::recording) {
        // Against the loops that are there already, which it will be a multiple of.
        std::int64_t cycle = 0;
        for (int i = 0; i < kTracks; ++i)
          if (i != track && practice_.hasLoop(i) && (cycle == 0 || looper.length(i) < cycle)) cycle = looper.length(i);
        turn = cycle > 0 ? static_cast<float>(static_cast<double>(length % cycle) / static_cast<double>(cycle)) : 1.0f;
      } else {
        turn = static_cast<float>(static_cast<double>(position) / static_cast<double>(length));
        if (whole > 0.9 && whole < 32.1 && std::abs(whole - std::round(whole)) < 0.01) bars = static_cast<int>(std::lround(whole));
      }
      const double seconds = static_cast<double>(length) / rate;
      time = bars > 0 ? juce::String(bars) + (bars == 1 ? " bar" : " bars") : juce::String(seconds, 1) + " s";
    }
    if (state == state_ && track == track_ && std::abs(turn - turn_) < 0.001f && time == time_ && bars == bars_) return;
    const bool news = state != state_ || track != track_;
    state_ = state;
    track_ = track;
    turn_ = turn;
    time_ = time;
    bars_ = bars;
    if (news) setTitle("Looper switch, loop " + juce::String(track + 1) + ", " + juce::String(wordFor(state)).toLowerCase());
    repaint();
  }

  // Waiting for the bar shows as a slow blink.
  void blink() {
    if (state_ != State::waiting) return;
    blink_ = (blink_ + 1) % 16;
    if (blink_ % 8 == 0) repaint();
  }

  void paintButton(juce::Graphics& g, bool over, bool down) override {
    auto box = getLocalBounds().toFloat();
    const auto foot = box.removeFromBottom(small_ ? 34.0f : 36.0f);
    const float size = std::min(box.getWidth(), box.getHeight());
    const auto ring = juce::Rectangle<float>(size, size).withCentre(box.getCentre()).reduced(small_ ? 3.0f : 5.0f);
    const float thick = small_ ? 4.0f : 6.0f, radius = ring.getWidth() / 2.0f - thick / 2.0f;
    const auto centre = ring.getCentre();
    const auto light = state_ == State::recording || state_ == State::waiting ? theme::kAlert : runs(state_) ? theme::kAmber : theme::kTitanium;
    const auto arc = [&](float from, float to) {
      juce::Path p;
      p.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, from * juce::MathConstants<float>::twoPi, to * juce::MathConstants<float>::twoPi, true);
      return p;
    };

    // The groove the loop runs in.
    g.setColour(juce::Colour(0xff0a0908));
    g.drawEllipse(ring.reduced(thick / 2.0f), thick);
    g.setColour(theme::kWhite.withAlpha(0.10f));
    g.drawEllipse(ring.expanded(0.5f), 1.0f);
    if (state_ == State::waiting ? blink_ < 8 : state_ == State::recording && turn_ >= 1.0f) {
      g.setColour(light.withAlpha(0.22f));
      g.drawEllipse(ring.reduced(thick / 2.0f), thick + 5.0f);
      g.setColour(light);
      g.drawEllipse(ring.reduced(thick / 2.0f), thick - 2.0f);
    } else if (turn_ > 0.0f && state_ != State::empty) {
      const auto done = arc(0.0f, turn_);
      const juce::PathStrokeType stroke(thick - 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
      g.setColour(light.withAlpha(0.20f));
      g.strokePath(done, juce::PathStrokeType(thick + 5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
      g.setColour(light.withMultipliedAlpha(state_ == State::stopped ? 0.55f : 1.0f));
      g.strokePath(done, stroke);
    }
    for (int i = 0; i < bars_ && bars_ > 1; ++i) {
      const float a = juce::MathConstants<float>::twoPi * static_cast<float>(i) / static_cast<float>(bars_);
      const juce::Point<float> way(std::sin(a), -std::cos(a));
      g.setColour(theme::kBlack.withAlpha(0.8f));
      g.drawLine({centre + way * (radius - thick / 2.0f), centre + way * (radius + thick / 2.0f)}, 1.5f);
    }

    const auto button = ring.reduced(thick + (small_ ? 0.0f : 1.0f));
    equipment::draw(g, down ? "stomp-down" : "stomp-up", button, over || down ? 1.0f : 0.94f);
    // Recording onto it: the light spills over the metal.
    if (writes(state_) && state_ != State::waiting) {
      g.setGradientFill(juce::ColourGradient(theme::kAlert.withAlpha(0.0f), centre, theme::kAlert.withAlpha(0.30f), centre.translated(button.getWidth() / 2.0f, 0.0f), true));
      g.fillEllipse(button.reduced(3.0f));
    }
    if (hasKeyboardFocus(false)) {
      g.setColour(theme::kAmber);
      g.drawEllipse(button.reduced(8.0f), 1.5f);
    }

    const auto word = foot.toNearestInt().removeFromTop(small_ ? 18 : 20);
    paint::text(g, wordFor(state_), word, Fonts::sans(small_ ? 11.5f : 14.0f, true),
                writes(state_) ? theme::kAlert.brighter(0.15f) : runs(state_) ? theme::kAmber : theme::kTitanium, juce::Justification::centred);
    paint::text(g, time_, foot.toNearestInt().withTop(word.getBottom()), Fonts::mono(small_ ? 9.0f : 10.0f), theme::kMuted, juce::Justification::centredTop);
  }

private:
  Practice& practice_;
  Studio& studio_;
  State state_{State::stopped};
  int track_ = -1, bars_ = 0, blink_ = 0;
  float turn_ = -1.0f;
  juce::String time_;
  bool small_ = false;
};

// One of the eight.
class LoopKey : public Clickable {
public:
  LoopKey(Practice& practice, Studio& studio, int track) : practice_(practice), studio_(studio), track_(track) {
    setHelpText(help::text(help::Key::loopTrack));
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setToggleable(true);
    onClick = [this] { practice_.selectLoop(track_); };
  }
  void sync() {
    const auto state = practice_.loopState(track_);
    const auto& looper = studio_.workstation().looper;
    const auto length = looper.length(track_);
    const float turn = practice_.hasLoop(track_) && length > 0 ? static_cast<float>(static_cast<double>(looper.position(track_)) / static_cast<double>(length)) : 0.0f;
    const bool chosen = practice_.loop() == track_;
    if (state == state_ && chosen == getToggleState() && juce::roundToInt(turn * 60.0f) == juce::roundToInt(turn_ * 60.0f)) return;
    if (state != state_ || getTitle().isEmpty()) setTitle("Loop " + juce::String(track_ + 1) + ", " + juce::String(wordFor(state)).toLowerCase());
    state_ = state;
    turn_ = turn;
    setToggleState(chosen, juce::dontSendNotification);
    repaint();
  }
  void paintButton(juce::Graphics& g, bool over, bool down) override {
    const auto box = getLocalBounds().toFloat();
    const bool chosen = getToggleState();
    paint::key(g, box, {over, down, false});
    if (chosen || hasKeyboardFocus(false)) paint::border(g, box.reduced(0.5f), theme::kKeyCorner, hasKeyboardFocus(false) ? theme::kAmber.withAlpha(0.8f) : theme::kWhite.withAlpha(0.55f), 1.2f);
    const auto light = writes(state_) ? theme::kAlert : runs(state_) ? theme::kAmber : theme::kTitanium;
    const auto ink = state_ == State::empty ? (chosen || over ? theme::kWhite : theme::kSubtle) : runs(state_) || writes(state_) ? light : theme::kWhite;
    auto inside = box.translated(0.0f, down ? 0.5f : -0.5f);
    paint::capText(g, juce::String(track_ + 1), inside.withTrimmedBottom(4.0f), Fonts::mono(11.0f), 11.0f, ink);
    // How far round it is.
    const auto track = juce::Rectangle<float>(box.getWidth() - 14.0f, 2.0f).withCentre({box.getCentreX(), box.getBottom() - 6.0f});
    g.setColour(theme::kBlack.withAlpha(0.7f));
    g.fillRect(track);
    if (state_ == State::empty) return;
    g.setColour(light.withMultipliedAlpha(state_ == State::stopped ? 0.6f : 1.0f));
    g.fillRect(state_ == State::recording || state_ == State::waiting || state_ == State::stopped ? track : track.withWidth(std::max(2.0f, track.getWidth() * turn_)));
  }

private:
  Practice& practice_;
  Studio& studio_;
  const int track_;
  State state_{State::empty};
  float turn_ = 0.0f;
};

Key::Face stopGlyph(bool all) {
  return [all](juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
    const auto square = juce::Rectangle<float>(8.0f, 8.0f).withCentre(box.getCentre());
    g.setColour(ink);
    if (!all) {
      g.fillRoundedRectangle(square, 1.0f);
      return;
    }
    g.fillRoundedRectangle(square.translated(2.0f, 2.0f), 1.0f);
    juce::Path behind;
    behind.startNewSubPath(square.getX() - 3.0f, square.getBottom() - 1.5f);
    behind.lineTo(square.getX() - 3.0f, square.getY() - 3.0f);
    behind.lineTo(square.getRight() - 1.5f, square.getY() - 3.0f);
    g.strokePath(behind, juce::PathStrokeType(1.6f));
  };
}

void reverseGlyph(juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
  const auto c = box.getCentre();
  juce::Path p;
  p.addTriangle(c.x - 6.5f, c.y, c.x, c.y - 4.8f, c.x, c.y + 4.8f);
  p.addTriangle(c.x, c.y, c.x + 6.5f, c.y - 4.8f, c.x + 6.5f, c.y + 4.8f);
  g.setColour(ink);
  g.fillPath(p);
}

void halfGlyph(juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
  paint::capText(g, juce::String::fromUTF8("\xc2\xbd"), box, Fonts::sans(15.0f), 13.0f, ink);
}

// Two bar lines and a note's length between them.
void barGlyph(juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
  const auto c = box.getCentre();
  g.setColour(ink);
  g.fillRect(juce::Rectangle<float>(1.5f, 11.0f).withCentre({c.x - 6.5f, c.y}));
  g.fillRect(juce::Rectangle<float>(1.5f, 11.0f).withCentre({c.x + 6.5f, c.y}));
  g.fillRect(juce::Rectangle<float>(8.0f, 3.0f).withCentre(c));
}

// A pedal seen from the side.
void footGlyph(juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
  const auto c = box.getCentre();
  juce::Path p;
  p.addRoundedRectangle(c.x - 7.0f, c.y + 2.0f, 14.0f, 4.0f, 1.0f);
  g.setColour(ink);
  g.fillPath(p);
  g.fillRect(juce::Rectangle<float>(6.0f, 1.8f).withCentre({c.x, c.y - 3.6f}));
  g.fillRect(juce::Rectangle<float>(1.8f, 4.5f).withCentre({c.x, c.y - 0.5f}));
}

class LooperBay : public Bay, private Practice::Listener, private Studio::Listener, private UiClock::Listener, private MidiMapStore::Listener {
public:
  explicit LooperBay(Services& services)
      : Bay(services, "Looper"),
        switch_(practice_, services.studio),
        stop_("Stop loop", help::Key::loopStop, Key::labelled(stopGlyph(false), "Stop", "Reverse")),
        all_("All loops", help::Key::loopStopAll, Key::labelled(stopGlyph(true), "All", "Reverse")),
        undo_("Undo layer", help::Key::loopUndo, Key::labelled(Key::icon(Icon::Undo2), "Undo", "Reverse")),
        redo_("Redo layer", help::Key::loopRedo, Key::labelled(Key::icon(Icon::Redo2), "Redo", "Reverse")),
        reverse_("Reverse", help::Key::loopReverse, Key::labelled(reverseGlyph, "Reverse", "Reverse")),
        half_("Half speed", help::Key::loopHalf, Key::labelled(halfGlyph, "Speed", "Reverse")),
        bar_("Bars", help::Key::loopBar, Key::labelled(barGlyph, "Bars", "Reverse")),
        foot_("Foot control", help::Key::loopFoot, Key::labelled(footGlyph, "Foot", "Reverse")),
        clear_("Clear", help::Key::loopClear, Key::words("Clear")),
        keep_("Keep", help::Key::loopKeep, Key::words("Keep")),
        pan_(knob("Pan", help::Key::loopPan, panScale(), 0.5f, Knob::Variant::bipolar)),
        level_(knob("Level", help::Key::loopLevel, loudness(), travelOf(1.0f))) {
    for (int i = 0; i < kTracks; ++i) {
      tracks_[static_cast<size_t>(i)] = std::make_unique<LoopKey>(practice_, services_.studio, i);
      addAndMakeVisible(*tracks_[static_cast<size_t>(i)]);
    }
    stop_.onClick = [this] { practice_.stopLoop(); };
    all_.onClick = [this] { practice_.stopAllLoops(); };
    undo_.onClick = [this] { practice_.undoLoop(); };
    redo_.onClick = [this] { practice_.redoLoop(); };
    reverse_.onClick = [this] { change([](Practice::Loop& l) { l.reverse = !l.reverse; }); };
    half_.onClick = [this] { change([](Practice::Loop& l) { l.half = !l.half; }); };
    bar_.onClick = [this] { practice_.setBarQuantise(!practice_.barQuantise()); };
    foot_.onClick = [this] { chooseFoot(); };
    clear_.onClick = [this] { practice_.canRestoreLoop(practice_.loop()) ? practice_.restoreLoop() : practice_.clearLoop(); };
    keep_.onClick = [this] { chooseKeep(); };
    pan_->onChange = [this](float v) { change([v](Practice::Loop& l) { l.pan = v * 2.0f - 1.0f; }); };
    level_->onChange = [this](float v) { change([v](Practice::Loop& l) { l.level = gainAt(v); }); };
    for (juce::Component* c : std::initializer_list<juce::Component*>{&switch_, &stop_, &all_, &undo_, &redo_, &reverse_, &half_, &bar_, &foot_,
                                                                     &clear_, &keep_, pan_.get(), level_.get()})
      addAndMakeVisible(c);
    practice_.addListener(this);
    services_.studio.addListener(this);
    services_.clock.addListener(this);
    services_.midiMap.addListener(this);
    midiMapChanged();
    sync();
  }
  ~LooperBay() override {
    services_.midiMap.removeListener(this);
    services_.clock.removeListener(this);
    services_.studio.removeListener(this);
    practice_.removeListener(this);
  }

  Room room() const override { return {352, 0.8f, 560}; }

private:
  static const KnobScale& panScale() {
    static const KnobScale scale = [] {
      auto s = scales::linear(-100, 100, {}, 0);
      s.format = [](double n) {
        const int side = juce::roundToInt(n * 200.0 - 100.0);
        return side == 0 ? juce::String("Centre") : juce::String(std::abs(side)) + (side < 0 ? " L" : " R");
      };
      return s;
    }();
    return scale;
  }

  void change(const std::function<void(Practice::Loop&)>& edit) {
    auto loop = practice_.loopSettings(practice_.loop());
    edit(loop);
    practice_.setLoopSettings(practice_.loop(), loop);
  }

  void practiceChanged() override { sync(); }
  void studioChanged() override { sync(); }
  void tick() override {
    sync();
    switch_.blink();
    const bool full = services_.studio.workstation().looper.ranOutOfSpace();
    if (full && !std::exchange(full_, full)) services_.toast.show("The looper's memory is full.");
    full_ = full;
  }

  void sync() {
    const int track = practice_.loop();
    const auto state = practice_.loopState(track);
    const auto& looper = services_.studio.workstation().looper;
    const auto& loop = practice_.loopSettings(track);
    switch_.sync();
    for (auto& key : tracks_) key->sync();
    const bool has = practice_.hasLoop(track), restores = practice_.canRestoreLoop(track);
    bool any = false;
    for (int i = 0; i < kTracks; ++i) any = any || practice_.hasLoop(i);
    enable(stop_, state != State::empty && state != State::stopped);
    enable(all_, any);
    enable(undo_, has && looper.canUndo(track));
    enable(redo_, has && looper.canRedo(track));
    enable(clear_, restores || (state != State::empty && state != State::waiting));
    enable(keep_, any);
    reverse_.setLit(loop.reverse);
    half_.setLit(loop.half);
    bar_.setLit(practice_.barQuantise());
    pan_->setValue((loop.pan + 1.0f) / 2.0f);
    level_->setValue(travelOf(loop.level));
    if (restores == restores_) return;
    restores_ = restores;
    clear_.setTitle(restores ? "Restore" : "Clear");
    clear_.setHelpText(help::text(restores ? help::Key::loopRestore : help::Key::loopClear));
    clear_.setFace(Key::words(restores ? "Restore" : "Clear"));
  }
  static void enable(Key& key, bool on) {
    if (key.isEnabled() != on) key.setEnabled(on);
  }

  // Which of the looper's and transport's presses a pedal can stand in for.
  static constexpr std::array<std::pair<const char*, const char*>, 5> kFeet{{{"looperSwitch", "Looper switch"},
                                                                             {"looperStop", "Stop loops"},
                                                                             {"looperUndo", "Undo layer"},
                                                                             {"looperClear", "Clear loop"},
                                                                             {"transportPlay", "Play"}}};
  void midiMapChanged() override {
    const auto& map = services_.midiMap.state();
    const auto learning = map ? map->learnTargetId : juce::String();
    if (learning.isEmpty() && learning_.isNotEmpty() && map->mappingFor(learning_) != nullptr)
      services_.toast.show(juce::String(nameOf(learning_)) + ": " + midi::sourceLabel(*map->mappingFor(learning_)));
    learning_ = nameOf(learning) != nullptr ? learning : juce::String();
    foot_.setLit(learning_.isNotEmpty());
  }
  static const char* nameOf(const juce::String& id) {
    for (const auto& [target, name] : kFeet)
      if (id == target) return name;
    return nullptr;
  }
  void chooseFoot() {
    if (learning_.isNotEmpty()) {
      services_.midiMap.cancelLearn();
      return;
    }
    static constexpr std::array<help::Key, kFeet.size()> kHints{help::Key::footSwitch, help::Key::footStop, help::Key::footUndo, help::Key::footClear, help::Key::footPlay};
    std::vector<KeyGrid::Item> items;
    for (size_t i = 0; i < kFeet.size(); ++i) {
      const juce::String id = kFeet[i].first;
      const auto& map = services_.midiMap.state();
      const auto* mapping = map ? map->mappingFor(id) : nullptr;
      items.push_back({kFeet[i].second, mapping != nullptr ? midi::sourceLabel(*mapping) : juce::String(), kHints[i], [this, id] {
                         services_.midiMap.startLearn(id);
                         services_.toast.show("Press the pedal or key for it now.");
                       }});
    }
    menu_ = std::make_unique<KeyGrid>(std::move(items), 1, 190, 5);
    menu_->open(foot_, Popover::Align::right, 6, 0, Popover::Placement::above);
  }

  void chooseKeep() {
    const bool has = practice_.hasLoop(practice_.loop());
    std::vector<KeyGrid::Item> items{
        {"To a track", {}, help::Key::loopToTrack, [this] { practice_.loopToTrack(); }, false, false, has},
        {"Save loop...", {}, help::Key::loopSave, [this] { save(false); }, false, false, has},
        {"Save all...", {}, help::Key::loopSaveMix, [this] { save(true); }},
    };
    menu_ = std::make_unique<KeyGrid>(std::move(items), 1, 130, 3);
    menu_->open(keep_, Popover::Align::right, 6, 0, Popover::Placement::above);
  }
  void save(bool all) {
    const auto name = all ? juce::String("Loops") : "Loop " + juce::String(practice_.loop() + 1);
    chooser_ = std::make_unique<juce::FileChooser>(all ? "Save all loops" : "Save loop",
                                                   juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile(name + ".wav"), "*.wav");
    using Flags = juce::FileBrowserComponent;
    chooser_->launchAsync(Flags::saveMode | Flags::canSelectFiles | Flags::warnAboutOverwriting,
                          [self = juce::Component::SafePointer<LooperBay>(this), all](const juce::FileChooser& chosen) {
                            if (self != nullptr && chosen.getResult() != juce::File()) self->practice_.saveLoop(chosen.getResult().withFileExtension("wav"), all);
                          });
  }

  void layOut(juce::Rectangle<int> area) override {
    showAll();
    switch_.setSmall(false);
    switch_.setBounds(area.removeFromLeft(124));
    area.removeFromLeft(14);
    auto right = area.removeFromRight(56).translated(4, 0);
    pan_->setTopLeftPosition(right.getX(), right.getY());
    level_->setTopLeftPosition(right.getX(), right.getBottom() - level_->getHeight() + 6);
    area.removeFromRight(8);

    const auto row = [](juce::Rectangle<int> from, std::initializer_list<juce::Component*> keys, int gap) {
      const auto count = static_cast<int>(keys.size());
      const int room = from.getWidth() + gap;
      int i = 0;
      for (auto* key : keys) {
        const int left = room * i / count, end = room * (i + 1) / count - gap;
        key->setBounds(from.getX() + left, from.getY(), end - left, from.getHeight());
        ++i;
      }
    };
    auto& t = tracks_;
    auto loops = area.removeFromTop(56);
    if (loops.getWidth() >= 8 * 34) {
      row(loops, {t[0].get(), t[1].get(), t[2].get(), t[3].get(), t[4].get(), t[5].get(), t[6].get(), t[7].get()}, kGap);
    } else {
      row(loops.removeFromTop(kKeyHeight), {t[0].get(), t[1].get(), t[2].get(), t[3].get()}, kGap);
      row(loops.removeFromBottom(kKeyHeight), {t[4].get(), t[5].get(), t[6].get(), t[7].get()}, kGap);
    }
    area.removeFromTop(9);
    row(area.removeFromTop(kKeyHeight), {&stop_, &all_, &undo_, &redo_}, kGap);
    area.removeFromTop(kGap);
    row(area.removeFromTop(kKeyHeight), {&reverse_, &half_, &bar_, &foot_}, kGap);
    row(area.removeFromBottom(kKeyHeight), {&clear_, &keep_}, kGap);
  }

  void layOutFolded(juce::Rectangle<int> area) override {
    showOnly({&switch_});
    switch_.setSmall(true);
    switch_.setBounds(area.withSizeKeepingCentre(area.getWidth(), area.getWidth() + 34));
  }

  Switch switch_;
  std::array<std::unique_ptr<LoopKey>, kTracks> tracks_;
  Key stop_, all_, undo_, redo_, reverse_, half_, bar_, foot_, clear_, keep_;
  std::unique_ptr<Knob> pan_, level_;
  std::unique_ptr<KeyGrid> menu_;
  std::unique_ptr<juce::FileChooser> chooser_;
  juce::String learning_;
  bool restores_ = false, full_ = false;
};

}  // namespace

std::unique_ptr<Bay> makeLooperBay(Services& services) { return std::make_unique<LooperBay>(services); }

}  // namespace t3k::ui::practice
