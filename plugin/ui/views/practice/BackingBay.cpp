// The backing track: a song from disk to play along with, slower, lower, and
// round the part that is hard.
#include <algorithm>
#include <cmath>

#include "Bay.h"
#include "widgets/Accessible.h"

namespace t3k::ui::practice {

namespace {

constexpr float kEdge = 5.0f;           // how near a loop's edge counts as on it
constexpr double kLeastSpan = 2.0;      // seconds the closest look shows
constexpr double kLeastLoop = 0.1;
constexpr int kWide = 560;

void playGlyph(juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink, bool playing) {
  const auto b = box.withSizeKeepingCentre(11.0f, 11.0f);
  g.setColour(ink);
  if (playing) {
    g.fillRoundedRectangle(b.reduced(1.0f), 1.0f);
    return;
  }
  juce::Path p;
  p.addTriangle(b.getX() + 1.5f, b.getY(), b.getX() + 1.5f, b.getBottom(), b.getRight() + 0.5f, b.getCentreY());
  g.fillPath(p);
}

void loopGlyph(juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
  const auto r = box.withSizeKeepingCentre(13.0f, 9.0f);
  juce::Path p;
  p.addRoundedRectangle(r, r.getHeight() / 2);
  g.setColour(ink);
  g.strokePath(p, juce::PathStrokeType(1.5f));
  juce::Path tip;
  tip.addTriangle(r.getCentreX() - 1.5f, r.getY() - 2.8f, r.getCentreX() - 1.5f, r.getY() + 2.8f, r.getCentreX() + 2.8f, r.getY());
  g.fillPath(tip);
}

// The song as a picture of its loudness, with the play head and the loop on it.
class Wave : public juce::Component {
public:
  Wave(Practice& practice, Studio& studio) : practice_(practice), studio_(studio) {
    setTitle("Song position");
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
  }

  std::function<void()> onChoose;  // pressed with no song in it

  void setInvited(bool invited) {
    if (invited == invited_) return;
    invited_ = invited;
    repaint();
  }

  // Another song, another loop.
  void sync() {
    const double length = studio_.workstation().backing.lengthSeconds();
    if (length != length_) {
      length_ = length;
      from_ = 0.0;
      span_ = length;
      peaks_.clear();
      progress_ = 0.0f;
    }
    setHelpText(help::text(length_ > 0.0 ? help::Key::songWave : help::Key::songFile));
    repaint();
  }

  void tick() {
    if (length_ <= 0.0) return;
    const auto& backing = studio_.workstation().backing;
    if (const float done = backing.peaksProgress(); done != progress_ && (done >= 1.0f || done - progress_ > 0.04f)) {
      progress_ = done;
      peaks_ = backing.peaks();
      repaint();
    }
    const double at = practice_.songPosition();
    const bool plays = practice_.songPlays();
    if (at == head_ && plays == plays_) return;
    // Followed a page at a time when only a part of the song is in view.
    if (plays && !pressed_ && span_ < length_ && (at < from_ || at > from_ + span_)) show(at - span_ * 0.1, span_);
    repaintHead();
    head_ = at;
    plays_ = plays;
    repaintHead();
  }

  void paint(juce::Graphics& g) override {
    const auto box = getLocalBounds().toFloat();
    paint::well(g, box, theme::kPanelCorner);
    if (invited_ || hasKeyboardFocus(false)) paint::border(g, box, theme::kPanelCorner, theme::kAmber.withAlpha(0.8f), invited_ ? 1.6f : 1.0f);
    if (length_ <= 0.0) {
      paintEmpty(g);
      return;
    }
    juce::Graphics::ScopedSaveState state(g);
    juce::Path window;
    window.addRoundedRectangle(box.reduced(1.0f), theme::kPanelCorner - 1.0f);
    g.reduceClipRegion(window);
    const auto clip = g.getClipBounds();
    const auto& song = practice_.song();
    const bool marked = song.loopEnd > song.loopStart, loops = marked && song.loopOn;
    const float left = xAt(song.loopStart), right = xAt(song.loopEnd), middle = box.getCentreY(), tall = box.getHeight() / 2.0f - 7.0f;

    if (marked) {
      g.setColour((loops ? theme::kAmber : theme::kTitanium).withAlpha(loops ? 0.13f : 0.10f));
      g.fillRect(juce::Rectangle<float>::leftTopRightBottom(left, 1.0f, right, box.getBottom() - 1.0f));
    }
    // Only the columns being drawn are looked up, so the play head costs next to nothing.
    const double each = span_ / static_cast<double>(getWidth()) * resoniq::BackingPlayer::kPeaksPerSecond;
    const double first = from_ * resoniq::BackingPlayer::kPeaksPerSecond;
    for (int x = clip.getX(); x < clip.getRight(); ++x) {
      const auto a = static_cast<size_t>(std::max(0.0, first + each * x));
      const auto b = std::max(a + 1, static_cast<size_t>(std::max(0.0, first + each * (x + 1))));
      float low = 0.0f, high = 0.0f;
      for (size_t i = a; i < std::min(b, peaks_.size()); ++i) {
        low = std::min(low, peaks_[i].low);
        high = std::max(high, peaks_[i].high);
      }
      const auto at = static_cast<float>(x);
      const bool out = loops && (at < left || at > right);
      const bool known = a < peaks_.size();
      g.setColour(theme::kTitanium.withAlpha(!known ? 0.18f : out ? 0.28f : 0.78f));
      const float top = middle - std::min(1.0f, high) * tall, foot = middle - std::max(-1.0f, low) * tall;
      g.fillRect(at, std::min(top, middle - 0.5f), 1.0f, std::max(1.0f, foot - top));
    }
    if (marked) {
      g.setColour(loops ? theme::kAmber : theme::kTitanium);
      for (const float x : {left, right}) {
        g.fillRect(x - 0.5f, 1.0f, 1.0f, box.getHeight() - 2.0f);
        // A tab to hold it by, turned into the loop.
        const float turn = x == left ? 1.0f : -1.0f;
        juce::Path tab;
        tab.addTriangle(x, 1.0f, x + turn * 7.0f, 1.0f, x, 8.0f);
        g.fillPath(tab);
      }
    }
    const float x = xAt(head_);
    g.setColour(plays_ ? theme::kAmber : theme::kWhite);
    g.fillRect(x - 0.75f, 2.0f, 1.5f, box.getHeight() - 4.0f);
  }

  void mouseMove(const juce::MouseEvent& e) override { setMouseCursor(length_ <= 0.0 ? juce::MouseCursor::PointingHandCursor : edgeAt(e.position.x) != 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor); }

  void mouseDown(const juce::MouseEvent& e) override {
    if (length_ <= 0.0) return;
    pressed_ = true;
    drags_ = false;
    edge_ = edgeAt(e.position.x);
    pinned_ = edge_ < 0 ? practice_.song().loopEnd : edge_ > 0 ? practice_.song().loopStart : timeAt(e.position.x);
  }
  void mouseDrag(const juce::MouseEvent& e) override {
    if (length_ <= 0.0 || (!drags_ && std::abs(e.getDistanceFromDragStartX()) < 4)) return;
    drags_ = true;
    const double at = timeAt(juce::jlimit(0.0f, static_cast<float>(getWidth()), e.position.x));
    setLoop(std::min(pinned_, at), std::max(pinned_, at));
  }
  void mouseUp(const juce::MouseEvent& e) override {
    pressed_ = false;
    if (length_ <= 0.0) {
      if (onChoose && contains(e.getPosition())) onChoose();
    } else if (!drags_) {
      practice_.seekSong(timeAt(e.position.x));
    }
  }
  void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
    if (length_ <= 0.0) return;
    if (std::abs(wheel.deltaX) > std::abs(wheel.deltaY)) show(from_ - static_cast<double>(wheel.deltaX) * span_, span_);
    else zoom(std::exp(-static_cast<double>(wheel.deltaY) * 2.0), timeAt(e.position.x));
  }
  void mouseMagnify(const juce::MouseEvent& e, float scale) override {
    if (length_ > 0.0 && scale > 0.0f) zoom(1.0 / static_cast<double>(scale), timeAt(e.position.x));
  }

  bool keyPressed(const juce::KeyPress& key) override {
    if (length_ <= 0.0) {
      if (!key.isKeyCode(juce::KeyPress::returnKey) || !onChoose) return false;
      onChoose();
      return true;
    }
    const double at = practice_.songPosition(), step = key.getModifiers().isShiftDown() ? 0.25 : 2.0;
    const auto& song = practice_.song();
    const auto typed = key.getTextCharacter();
    if (key.isKeyCode(juce::KeyPress::leftKey)) practice_.seekSong(at - step);
    else if (key.isKeyCode(juce::KeyPress::rightKey)) practice_.seekSong(at + step);
    else if (key.isKeyCode(juce::KeyPress::homeKey)) practice_.seekSong(0.0);
    else if (typed == '[') setLoop(at, song.loopEnd > at + kLeastLoop ? song.loopEnd : length_);
    else if (typed == ']') setLoop(song.loopStart < at - kLeastLoop ? song.loopStart : 0.0, at);
    else if (typed == '+' || typed == '=') zoom(0.5, at);
    else if (typed == '-') zoom(2.0, at);
    else return false;
    a11y::valueChanged(*this);
    return true;
  }
  void focusGained(FocusChangeType) override { repaint(); }
  void focusLost(FocusChangeType) override { repaint(); }
  std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
    a11y::Spec spec;
    spec.role = juce::AccessibilityRole::slider;
    spec.value = [this] { return length_ > 0.0 ? clockTime(practice_.songPosition()) + " of " + clockTime(length_) : juce::String("No song"); };
    spec.help = a11y::fixed("Left and right move through the song, Shift for small steps. The square brackets set where the loop starts and ends, plus and minus zoom.");
    return a11y::handler(*this, std::move(spec));
  }

private:
  float xAt(double seconds) const { return static_cast<float>((seconds - from_) / span_ * getWidth()); }
  double timeAt(float x) const { return juce::jlimit(0.0, length_, from_ + static_cast<double>(x) / getWidth() * span_); }
  int edgeAt(float x) const {
    const auto& song = practice_.song();
    if (length_ <= 0.0 || song.loopEnd <= song.loopStart) return 0;
    const float a = std::abs(x - xAt(song.loopStart)), b = std::abs(x - xAt(song.loopEnd));
    return std::min(a, b) > kEdge ? 0 : a < b ? -1 : 1;
  }
  void repaintHead() { repaint(static_cast<int>(xAt(head_)) - 2, 0, 5, getHeight()); }
  void show(double from, double span) {
    span_ = juce::jlimit(std::min(kLeastSpan, length_), length_, span);
    from_ = juce::jlimit(0.0, length_ - span_, from);
    repaint();
  }
  void zoom(double by, double about) {
    const double place = (about - from_) / span_, span = juce::jlimit(std::min(kLeastSpan, length_), length_, span_ * by);
    show(about - place * span, span);
  }
  void setLoop(double start, double end) {
    auto song = practice_.song();
    song.loopStart = start;
    song.loopEnd = std::min(length_, std::max(end, start + kLeastLoop));
    song.loopOn = true;
    practice_.setSong(song);
  }
  void paintEmpty(juce::Graphics& g) {
    auto area = getLocalBounds().reduced(12, 8);
    const auto& wrong = practice_.songError();
    if (wrong.isNotEmpty() && !invited_) {
      g.setFont(Fonts::sans(12.0f));
      g.setColour(theme::kAlert.brighter(0.2f));
      g.drawFittedText(wrong, area, juce::Justification::centred, 3, 1.0f);
      return;
    }
    // A flat line: a tape with nothing on it yet.
    const auto middle = static_cast<float>(area.getCentreY());
    const auto words = invited_ ? juce::String("Let go to load") : juce::String("Drop a song here");
    const auto font = Fonts::sans(13.0f);
    const float half = Fonts::width(font, words) / 2.0f + 14.0f, centre = static_cast<float>(area.getCentreX());
    g.setColour(theme::kTitanium.withAlpha(0.25f));
    g.fillRect(juce::Rectangle<float>::leftTopRightBottom(static_cast<float>(area.getX()), middle - 0.5f, centre - half, middle + 0.5f));
    g.fillRect(juce::Rectangle<float>::leftTopRightBottom(centre + half, middle - 0.5f, static_cast<float>(area.getRight()), middle + 0.5f));
    paint::text(g, words, area, font, isMouseOver() || invited_ ? theme::kWhite : theme::kMuted, juce::Justification::centred);
  }
  void mouseEnter(const juce::MouseEvent&) override { if (length_ <= 0.0) repaint(); }
  void mouseExit(const juce::MouseEvent&) override { if (length_ <= 0.0) repaint(); }

  Practice& practice_;
  Studio& studio_;
  std::vector<resoniq::BackingPlayer::Peak> peaks_;
  double length_ = 0.0, from_ = 0.0, span_ = 1.0, head_ = 0.0, pinned_ = 0.0;
  float progress_ = 0.0f;
  int edge_ = 0;
  bool plays_ = false, pressed_ = false, drags_ = false, invited_ = false;
};

class BackingBay : public Bay,
                   public juce::FileDragAndDropTarget,
                   private Practice::Listener,
                   private Studio::Listener,
                   private UiClock::Listener {
public:
  explicit BackingBay(Services& services)
      : Bay(services, "Backing"),
        play_("Play backing track", help::Key::songPlay, playFace(false)),
        name_("Choose a song", help::Key::songFile, {}),
        follow_("Tie to Play", help::Key::songFollow, Key::icon(Icon::Link, 13.0f)),
        close_("Close song", help::Key::songClose, Key::icon(Icon::X, 13.0f)),
        loop_("Loop part", help::Key::songLoop, loopGlyph),
        wave_(practice_, services.studio),
        speed_(knob("Speed", help::Key::songSpeed, speedScale(), 0.5f, Knob::Variant::bipolar)),
        pitch_(knob("Pitch", help::Key::songPitch, pitchScale(), 0.5f, Knob::Variant::bipolar)),
        level_(knob("Level", help::Key::songLevel, loudness(), travelOf(0.8f))) {
    play_.onClick = [this] { practice_.playSong(); };
    name_.onClick = [this] { choose(); };
    wave_.onChoose = [this] { choose(); };
    follow_.onClick = [this] { practice_.setSongFollows(!practice_.songFollows()); };
    close_.onClick = [this] { practice_.closeSong(); };
    loop_.onClick = [this] {
      auto song = practice_.song();
      song.loopOn = !song.loopOn;
      // Nothing marked yet: the whole of it.
      if (song.loopEnd <= song.loopStart) song.loopEnd = services_.studio.workstation().backing.lengthSeconds();
      practice_.setSong(song);
    };
    pitch_->setSteps(25);
    speed_->onChange = [this](float v) { change([v](Practice::Song& s) { s.speed = std::round((0.5 + static_cast<double>(v)) * 100.0) / 100.0; }); };
    pitch_->onChange = [this](float v) { change([v](Practice::Song& s) { s.semitones = std::round(static_cast<double>(v) * 24.0 - 12.0); }); };
    level_->onChange = [this](float v) { change([v](Practice::Song& s) { s.level = gainAt(v); }); };
    for (juce::Component* c : std::initializer_list<juce::Component*>{&play_, &name_, &follow_, &close_, &loop_, &wave_, speed_.get(), pitch_.get(), level_.get()})
      addAndMakeVisible(c);
    practice_.reopenSong();
    practice_.addListener(this);
    services_.studio.addListener(this);
    services_.clock.addListener(this);
    practiceChanged();
  }
  ~BackingBay() override {
    services_.clock.removeListener(this);
    services_.studio.removeListener(this);
    practice_.removeListener(this);
  }

  Room room() const override { return {268, 2.4f}; }

  void paint(juce::Graphics& g) override {
    Bay::paint(g);
    if (isFolded()) {
      g.setColour(theme::kMuted);
      g.setFont(Fonts::sans(11.0f));
      g.drawFittedText(practice_.hasSong() ? practice_.song().file.getFileNameWithoutExtension() : juce::String("No song"), {10, 112, getWidth() - 20, 58},
                       juce::Justification::centredTop, 4);
      return;
    }
    if (!practice_.hasSong()) return;
    paint::text(g, clockTime(practice_.songPosition()), timeBox_, Fonts::mono(17.0f), shownPlays_ ? theme::kAmber : theme::kWhite);
    paint::text(g, clockTime(services_.studio.workstation().backing.lengthSeconds()), timeBox_.translated(0, 1), Fonts::mono(9.5f), theme::kSubtle, juce::Justification::centredRight);
  }

  bool isInterestedInFileDrag(const juce::StringArray& files) override { return files.size() == 1; }
  void fileDragEnter(const juce::StringArray&, int, int) override { wave_.setInvited(true); }
  void fileDragExit(const juce::StringArray&) override { wave_.setInvited(false); }
  void filesDropped(const juce::StringArray& files, int, int) override {
    wave_.setInvited(false);
    load(juce::File(files[0]));
  }

private:
  static const KnobScale& speedScale() {
    static const KnobScale scale = scales::linear(50, 150, "%", 0);
    return scale;
  }
  static const KnobScale& pitchScale() {
    static const KnobScale scale = [] {
      auto s = scales::linear(-12, 12, "st", 0);
      s.format = [](double n) {
        const int steps = juce::roundToInt(n * 24.0 - 12.0);
        return (steps > 0 ? "+" : "") + juce::String(steps) + " st";
      };
      return s;
    }();
    return scale;
  }
  static Key::Face playFace(bool playing) {
    return [playing](juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) { playGlyph(g, box, ink, playing); };
  }

  void change(const std::function<void(Practice::Song&)>& edit) {
    auto song = practice_.song();
    edit(song);
    practice_.setSong(song);
  }

  void load(const juce::File& file) {
    // An unreadable file says so where the song would be.
    practice_.openSong(file);
  }
  void choose() {
    const auto last = practice_.song().file;
    chooser_ = std::make_unique<juce::FileChooser>("Choose a song", last.existsAsFile() ? last : juce::File::getSpecialLocation(juce::File::userMusicDirectory),
                                                   "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.aac;*.caf");
    using Flags = juce::FileBrowserComponent;
    chooser_->launchAsync(Flags::openMode | Flags::canSelectFiles, [self = juce::Component::SafePointer<BackingBay>(this)](const juce::FileChooser& chosen) {
      if (self != nullptr && chosen.getResult() != juce::File()) self->load(chosen.getResult());
    });
  }

  void practiceChanged() override {
    const auto& song = practice_.song();
    const bool has = practice_.hasSong();
    const auto text = has ? song.file.getFileNameWithoutExtension() : juce::String("Choose");
    name_.setTitle(has ? "Song, " + text : juce::String("Choose a song"));
    name_.setFace([text, has](juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink) {
      auto area = box.toNearestInt().reduced(9, 0);
      Icons::draw(g, Icon::FolderClosed, area.removeFromLeft(13).toFloat().withSizeKeepingCentre(13.0f, 13.0f), ink.withMultipliedAlpha(0.8f));
      area.removeFromLeft(7);
      paint::text(g, text, area, Fonts::sans(12.5f), ink);
      juce::ignoreUnused(has);
    });
    for (Key* key : {&play_, &loop_, &follow_}) key->setEnabled(has);
    follow_.setLit(practice_.songFollows());
    loop_.setLit(song.loopOn && song.loopEnd > song.loopStart);
    speed_->setValue(static_cast<float>(song.speed - 0.5));
    pitch_->setValue(static_cast<float>((song.semitones + 12.0) / 24.0));
    level_->setValue(travelOf(song.level));
    wave_.sync();
    if (has != close_.isVisible()) resized();
    repaint();
  }
  void studioChanged() override { tick(); }

  void tick() override {
    wave_.tick();
    const bool plays = practice_.songPlays();
    const int second = static_cast<int>(practice_.songPosition());
    if (plays != shownPlays_) {
      play_.setFace(playFace(plays));
      play_.setLit(plays);
    }
    if (plays == shownPlays_ && second == shownSecond_) return;
    shownPlays_ = plays;
    shownSecond_ = second;
    repaint(timeBox_.expanded(0, 20));
  }

  void layOut(juce::Rectangle<int> area) override {
    showAll();
    const int knobs = level_->getHeight() - 6;
    // With room to spare the wave has the whole height and the dials stand beside it.
    const bool wide = area.getWidth() >= kWide;
    auto foot = wide ? area.removeFromRight(3 * 56) : juce::Rectangle<int>();
    if (wide) area.removeFromRight(14);
    auto keys = area.removeFromTop(kKeyHeight);
    play_.setBounds(keys.removeFromLeft(40));
    keys.removeFromLeft(kGap);
    close_.setVisible(practice_.hasSong());
    if (close_.isVisible()) {
      close_.setBounds(keys.removeFromRight(28));
      keys.removeFromRight(kGap);
    }
    follow_.setBounds(keys.removeFromRight(30));
    keys.removeFromRight(kGap);
    name_.setBounds(keys.withWidth(std::min(keys.getWidth(), 420)));
    area.removeFromTop(6);
    if (!wide) {
      foot = area.removeFromBottom(knobs);
      area.removeFromBottom(6);
    }
    wave_.setBounds(area);
    auto dials = wide ? foot.removeFromBottom(knobs) : foot.removeFromRight(3 * 56).translated(6, 0);
    for (auto* k : {speed_.get(), pitch_.get(), level_.get()}) k->setTopLeftPosition(dials.removeFromLeft(56).getX(), dials.getY());
    if (wide) {
      foot = foot.reduced(10, 0).withTrimmedTop(kKeyHeight + 6);
      loop_.setBounds(foot.removeFromRight(44).removeFromTop(kKeyHeight));
      timeBox_ = foot.withWidth(80).withHeight(kKeyHeight);
    } else {
      timeBox_ = foot.removeFromTop(22).withWidth(76);
      loop_.setBounds(foot.removeFromBottom(kKeyHeight).withWidth(44));
    }
  }

  void layOutFolded(juce::Rectangle<int> area) override {
    showOnly({&play_});
    play_.setBounds(area.withTrimmedTop(28).removeFromTop(44).withSizeKeepingCentre(56, 40));
    timeBox_ = {};
  }

  Key play_, name_, follow_, close_, loop_;
  Wave wave_;
  std::unique_ptr<Knob> speed_, pitch_, level_;
  std::unique_ptr<juce::FileChooser> chooser_;
  juce::Rectangle<int> timeBox_;
  bool shownPlays_ = false;
  int shownSecond_ = -1;
};

}  // namespace

std::unique_ptr<Bay> makeBackingBay(Services& services) { return std::make_unique<BackingBay>(services); }

}  // namespace t3k::ui::practice
