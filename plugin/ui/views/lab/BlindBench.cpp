// Blind: a row of identical caps, one for each sound. Which is which stays
// under the glass until the choice is made.
#include "Benches.h"
#include "WaveStrip.h"

#include "core/AlphaTween.h"
#include "core/Fonts.h"
#include "core/Paint.h"
#include "core/TextFlow.h"
#include "services/BlindTest.h"

namespace t3k::ui::lab {

namespace {

using Kind = BlindTest::Kind;
using Stage = BlindTest::Stage;

// One line of the outcome: how often it won, and how loud it really is.
class ResultRow : public Clickable {
public:
  static constexpr int kMost = 58, kLeast = 26;
  ResultRow(const BlindTest::Score& score, int rounds)
      : Clickable(score.name + ", chosen " + juce::String(score.votes) + " of " + juce::String(rounds)), score_(score), rounds_(rounds) {
    setHelpText(help::text(help::Key::blindResult));
    setToggleable(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
  }
  void setHeard(bool heard) {
    if (heard == getToggleState()) return;
    setToggleState(heard, juce::dontSendNotification);
    repaint();
  }
  static float nameWidth(float room) { return std::min(room * 0.45f, 260.0f); }
  void paintButton(juce::Graphics& g, bool over, bool) override {
    auto area = getLocalBounds().toFloat();
    if (over) paint::fill(g, area, 4.0f, theme::kWhite.withAlpha(0.04f));
    g.setColour(theme::kWhite.withAlpha(0.06f));
    g.fillRect(area.removeFromBottom(1.0f));
    area = area.reduced(4.0f, 0.0f);
    const bool tall = getHeight() > 40;
    const auto figure = area.removeFromRight(tall ? 74.0f : 56.0f);
    paint::text(g, score_.louderDb < 0.05f ? juce::String("quietest") : "+" + juce::String(score_.louderDb, 1) + " dB", figure.toNearestInt(), Fonts::mono(tall ? 11.0f : 9.5f), theme::kMuted, juce::Justification::centredRight);
    const auto name = area.removeFromLeft(nameWidth(area.getWidth()));
    paint::text(g, score_.name, name.toNearestInt(), Fonts::sans(tall ? 16.0f : 12.5f), getToggleState() ? theme::kAmber : score_.votes > 0 ? theme::kWhite : theme::kMuted);
    // A lamp for every round it won.
    const float step = std::min(16.0f, (area.getWidth() - 12.0f) / static_cast<float>(std::max(1, rounds_)));
    for (int i = 0; i < rounds_; ++i) {
      const juce::Rectangle<float> lamp(area.getX() + 8.0f + static_cast<float>(i) * step, area.getCentreY() - 4.0f, std::max(2.0f, step - 6.0f), 8.0f);
      g.setColour(i < score_.votes ? theme::kWhite : theme::kWhite.withAlpha(0.10f));
      g.fillRoundedRectangle(lamp, 1.5f);
    }
  }

private:
  const BlindTest::Score score_;
  const int rounds_;
};

class BlindGlass : public Glass {
public:
  std::function<void(int)> onSelect;

  BlindGlass(const BlindTest& test, const PhraseCapture& capture) : test_(test), capture_(capture) {
    setTitle("The sounds");
    addAndMakeVisible(floor_);
    floor_.setInterceptsMouseClicks(false, true);
  }

  void refresh() {
    const bool recording = capture_.state() != PhraseCapture::State::idle;
    if (recording != recording_) {
      recording_ = recording;
      setScales(recording ? captureMarks() : std::vector<Mark>(), {});
    }
    const auto stage = test_.stage();
    const int count = recording ? 0 : stage == Stage::revealed ? 0 : stage == Stage::listening ? test_.slots() : std::max(2, test_.chosen());
    bool moved = false;
    if (count != static_cast<int>(caps_.size())) {
      retire(caps_);
      for (int i = 0; i < count; ++i) {
        caps_.push_back(std::make_unique<Cap>(juce::String(i + 1), "Sound " + juce::String(i + 1), help::Key::blindSlot));
        caps_.back()->onClick = [this, i] { if (onSelect) onSelect(i); };
        floor_.addAndMakeVisible(*caps_.back());
      }
      moved = true;
    }
    for (size_t i = 0; i < caps_.size(); ++i) {
      caps_[i]->setEnabled(stage == Stage::listening);
      caps_[i]->setHeard(stage == Stage::listening && test_.selected() == static_cast<int>(i), test_.isPlaying());
    }
    if ((stage == Stage::revealed) != !rows_.empty()) {
      retire(rows_);
      if (stage == Stage::revealed) {
        for (size_t i = 0; i < test_.scores().size(); ++i) {
          rows_.push_back(std::make_unique<ResultRow>(test_.scores()[i], votes()));
          rows_.back()->onClick = [this, i] { if (onSelect) onSelect(static_cast<int>(i)); };
          floor_.addAndMakeVisible(*rows_.back());
        }
      }
      moved = true;
    }
    for (size_t i = 0; i < rows_.size(); ++i) rows_[i]->setHeard(test_.selected() == static_cast<int>(i));
    // A new deal and a new page both come up, they do not jump.
    if (moved || stage != stage_ || test_.rounds() != rounds_) {
      fade_.snap(0.0f);
      fade_.animateTo(1.0f, 180);
    }
    stage_ = stage;
    rounds_ = test_.rounds();
    if (moved) placed();
    repaintPicture();
  }

  void placed() override {
    floor_.setBounds(glass().reduced(1));
    auto area = floor_.getLocalBounds().reduced(16, 0);
    area.removeFromTop(head());
    area.removeFromBottom(kStrip + 8);
    if (!caps_.empty()) {
      const int n = static_cast<int>(caps_.size()), gap = area.getWidth() < 420 ? 8 : 16;
      const int size = juce::jlimit(20, 190, std::min(area.getHeight() < 200 ? area.getHeight() : area.getHeight() * 2 / 5, (area.getWidth() - gap * (n - 1)) / n));
      auto row = area.withSizeKeepingCentre(n * size + (n - 1) * gap, size);
      for (auto& c : caps_) {
        c->setBounds(row.removeFromLeft(size));
        row.removeFromLeft(gap);
      }
    }
    captions_ = {};
    if (!rows_.empty()) {
      if (head() > 60) captions_ = area.removeFromTop(18).withTrimmedTop(2);
      const int n = static_cast<int>(rows_.size()), each = juce::jlimit(18, ResultRow::kMost, area.getHeight() / n);
      for (auto& r : rows_) r->setBounds(area.removeFromTop(each));
    }
  }

private:
  static constexpr int kStrip = 36;  // the phrase, along the foot
  int head() const { return glass().getHeight() < 260 ? 46 : 74; }
  int votes() const {
    int n = 0;
    for (const auto& s : test_.scores()) n += s.votes;
    return n;
  }

  // A cap may be in its own click.
  template <typename T>
  void retire(std::vector<std::unique_ptr<T>>& parts) {
    auto old = std::make_shared<std::vector<std::unique_ptr<T>>>(std::move(parts));
    for (auto& p : *old) floor_.removeChildComponent(p.get());
    juce::MessageManager::callAsync([old] {});
    parts.clear();
  }

  std::pair<juce::String, juce::String> words() const {
    if (test_.problem().isNotEmpty()) return {"Not yet", test_.problem()};
    switch (test_.stage()) {
      case Stage::choosing:
        return test_.chosen() < 2 ? std::pair<juce::String, juce::String>{"Which is best?", "Switch on two or more in the list."}
             : test_.needsPhrase() && test_.phrase().empty() ? std::pair<juce::String, juce::String>{"Which is best?", "Record a phrase. Each of them will play it for you."}
                                                              : std::pair<juce::String, juce::String>{"Which is best?", "Press Start and trust your ears."};
      case Stage::preparing: return {"One moment", test_.needsPhrase() ? "Each of them plays your phrase." : "They are made equally loud."};
      case Stage::listening:
        return {"Round " + juce::String(test_.rounds() + 1), test_.rounds() == 0 ? "All are equally loud. Press them in turn, then choose the one you like best." : "They are shuffled again. Choose once more, or reveal."};
      case Stage::revealed: return {(tied() ? test_.scores()[0].name + " or " + test_.scores()[1].name : "It was " + test_.scores()[0].name), outcome()};
    }
    return {};
  }

  bool tied() const { return test_.scores().size() > 1 && test_.scores()[0].votes == test_.scores()[1].votes; }

  // No more than the count allows: one round says little, a tie says so.
  juce::String outcome() const {
    const auto& s = test_.scores();
    const int all = votes();
    if (tied()) return "Chosen equally often. There is little between them.";
    juce::String t = all == 1 ? juce::String("After one round. A few more would say more.") : "Chosen " + juce::String(s[0].votes) + " times out of " + juce::String(all) + ".";
    if (s[0].louderDb >= 1.0f) t << " In the rig it is also " << juce::String(s[0].louderDb, 1) << " dB louder.";
    return t;
  }

  void paintPicture(juce::Graphics& g, juce::Rectangle<float> area) override {
    if (recording_) return paintCapture(g, area, capture_);
    const auto [what, how] = words();
    const auto top = area.reduced(16.0f, 10.0f).toNearestInt();
    paint::text(g, what, top.withHeight(22), Fonts::sans(17.0f), theme::kWhite);
    if (head() < 60) paint::text(g, how, top.withTrimmedTop(20).withHeight(16), Fonts::sans(11.5f), theme::kMuted);
    else TextFlow(Fonts::sans(12.5f), 16.0f, how, static_cast<float>(top.getWidth())).draw(g, top.getTopLeft().toFloat().translated(0.0f, 24.0f), theme::kMuted, 2, true);
    if (test_.stage() != Stage::listening && test_.stage() != Stage::revealed) return;
    if (!captions_.isEmpty()) {
      auto row = captions_.toFloat().reduced(4.0f, 0.0f);
      const auto right = row.removeFromRight(74.0f);
      paint::text(g, "In the rig", right.toNearestInt(), Fonts::sans(11.0f), theme::kSubtle, juce::Justification::centredRight);
      paint::text(g, "Chosen", row.withTrimmedLeft(ResultRow::nameWidth(row.getWidth()) + 8.0f).toNearestInt(), Fonts::sans(11.0f), theme::kSubtle);
    }
    // The phrase is the same whichever is heard, so it gives nothing away.
    const auto strip = area.reduced(16.0f, 0.0f).removeFromBottom(static_cast<float>(kStrip)).withTrimmedBottom(8.0f);
    const float to = static_cast<float>(test_.playedTo());
    const auto& peaks = test_.phrase().peaks;
    if (test_.needsPhrase() && !peaks.empty()) {
      const int bars = static_cast<int>(strip.getWidth() / 3.0f);
      const float loudest = std::max(0.05f, *std::max_element(peaks.begin(), peaks.end()));
      for (int i = 0; i < bars; ++i) {
        const auto from = peaks.size() * static_cast<size_t>(i) / static_cast<size_t>(bars), end = std::max(from + 1, peaks.size() * static_cast<size_t>(i + 1) / static_cast<size_t>(bars));
        float v = 0.0f;
        for (size_t k = from; k < std::min(end, peaks.size()); ++k) v = std::max(v, peaks[k]);
        const float h = std::max(1.0f, v / loudest * strip.getHeight());
        g.setColour(static_cast<float>(i) / static_cast<float>(bars) <= to && test_.isPlaying() ? theme::kAmber : theme::kWhite.withAlpha(0.26f));
        g.fillRect(juce::Rectangle<float>(strip.getX() + 3.0f * static_cast<float>(i), strip.getCentreY() - h / 2, 1.8f, h));
      }
    } else {
      g.setColour(theme::kWhite.withAlpha(0.18f));
      g.fillRect(strip.withSizeKeepingCentre(strip.getWidth(), 2.0f));
      g.setColour(theme::kAmber.withAlpha(test_.isPlaying() ? 1.0f : 0.5f));
      g.fillRect(strip.withSizeKeepingCentre(strip.getWidth(), 2.0f).withWidth(strip.getWidth() * to));
    }
  }

  const BlindTest& test_;
  const PhraseCapture& capture_;
  juce::Component floor_;
  std::vector<std::unique_ptr<Cap>> caps_;
  std::vector<std::unique_ptr<ResultRow>> rows_;
  juce::Rectangle<int> captions_;  // over the rows, where there is room
  AlphaTween fade_{floor_};
  Stage stage_ = Stage::choosing;
  int rounds_ = 0;
  bool recording_ = false;
};

// What takes part.
class BetweenModule : public Module {
public:
  Key snapshots{"Snapshots", help::Key::blindSnapshots}, presets{"Presets", help::Key::blindPresets}, takes{"Takes", help::Key::blindTakes};
  std::function<void(size_t, bool)> onChoose;

  BetweenModule() : Module("Between") {
    for (auto* k : {&snapshots, &presets, &takes}) {
      k->setToggleable(true);
      addAndMakeVisible(k);
    }
  }
  int bodyHeight(int) override { return Key::kHeight + 8 + std::max(1, static_cast<int>(rows_.size())) * LampRow::kHeight; }
  void show(const BlindTest& test) {
    const bool open = test.stage() == Stage::choosing;
    snapshots.setLit(test.kind() == Kind::snapshots);
    presets.setLit(test.kind() == Kind::presets);
    takes.setLit(test.kind() == Kind::takes);
    for (auto* k : {&snapshots, &presets, &takes}) k->setEnabled(open);
    setNote(juce::String(test.chosen() - static_cast<int>(test.leftOut().size())) + " in");
    empty_ = test.candidates().empty();
    juce::String names;
    for (const auto& c : test.candidates()) names << c.id << ' ' << c.name << '\n';
    if (names != names_) {
      names_ = names;
      rows_.clear();
      for (size_t i = 0; i < test.candidates().size(); ++i) {
        rows_.push_back(std::make_unique<LampRow>(test.candidates()[i].name, juce::String(), help::Key::blindCandidate));
        rows_.back()->onClick = [this, i] { if (onChoose) onChoose(i, !rows_[i]->getToggleState()); };
        addAndMakeVisible(*rows_.back());
      }
      heightChanged();
      resized();
    }
    for (size_t i = 0; i < rows_.size(); ++i) {
      const bool out = std::find(test.leftOut().begin(), test.leftOut().end(), i) != test.leftOut().end();
      rows_[i]->setLit(test.candidates()[i].on && !out);
      rows_[i]->setFigure(out ? "the same" : "");
      rows_[i]->setEnabled(open);
    }
    repaint();
  }
  void resized() override {
    auto area = body();
    auto head = area.removeFromTop(Key::kHeight);
    const int spare = std::max(0, head.getWidth() - snapshots.idealWidth() - presets.idealWidth() - takes.idealWidth() - 6) / 3;
    for (auto* k : {&snapshots, &presets}) {
      k->setBounds(head.removeFromLeft(k->idealWidth() + spare));
      head.removeFromLeft(3);
    }
    takes.setBounds(head);
    area.removeFromTop(8);
    for (auto& r : rows_) r->setBounds(area.removeFromTop(LampRow::kHeight));
  }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    if (empty_) paint::text(g, "This session has no takes yet", body().withTrimmedTop(Key::kHeight + 8), Fonts::sans(12.0f), theme::kMuted, juce::Justification::topLeft);
  }

private:
  std::vector<std::unique_ptr<LampRow>> rows_;
  juce::String names_;
  bool empty_ = false;
};

class SameModule : public Module {
public:
  explicit SameModule(const BlindTest& test) : Module("Left out"), test_(test) {}
  int bodyHeight(int width) override {
    words_ = std::make_unique<TextFlow>(Fonts::sans(12.0f), 16.0f, test_.same().joinIntoString(". ") + ".", static_cast<float>(width));
    return juce::roundToInt(words_->height());
  }
  void refresh() { heightChanged(); }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    if (words_ != nullptr) words_->draw(g, {0.0f, static_cast<float>(body().getY())}, theme::kMuted);
  }

private:
  const BlindTest& test_;
  std::unique_ptr<TextFlow> words_;
};

class BlindFoot : public juce::Component {
public:
  MainKey main{"Start", help::Key::blindStart};
  Key side{"Reveal", help::Key::blindReveal};
  BlindFoot() {
    addAndMakeVisible(main);
    addChildComponent(side);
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

class BlindBench : public Bench, private UiClock::Listener {
public:
  explicit BlindBench(Services& services)
      : Bench(services),
        test_(model(services)),
        capture_(services.studio.workstation()),
        glass_(test_, capture_),
        phrase_("Phrase", "The phrase they all play", "Record", help::Key::blindRecord, Key::Glyph::capture, "Takes", help::Key::matchTakes, Key::Glyph::menu, help::Key::blindListen),
        same_(test_) {
    setGlass(glass_);
    addModule(phrase_);
    addModule(between_);
    addModule(same_);
    setFooter(foot_, 50);
    phrase_.play.setVisible(false);
    between_.snapshots.onClick = [this] { test_.setKind(Kind::snapshots); };
    between_.presets.onClick = [this] { test_.setKind(Kind::presets); };
    between_.takes.onClick = [this] { test_.setKind(Kind::takes); };
    between_.onChoose = [this](size_t i, bool on) { test_.choose(i, on); };
    phrase_.first.onClick = [this] {
      if (capture_.state() != PhraseCapture::State::idle) capture_.stop();
      else capture_.start();
    };
    phrase_.second.onClick = [this] { openTakes(menu_, phrase_.second, services_, [this](const DryTake& take) { test_.takeFrom(take); }); };
    glass_.onSelect = [this](int slot) {
      // Pressing the one that plays stops it.
      if (slot == test_.selected() && test_.isPlaying()) test_.setPlaying(false);
      else test_.select(slot);
    };
    foot_.main.onClick = [this] {
      switch (test_.stage()) {
        case Stage::choosing: return test_.start();
        case Stage::preparing: return test_.stop();
        case Stage::listening: return test_.vote();
        case Stage::revealed: return test_.canUse() ? test_.use() : test_.stop();
      }
    };
    foot_.side.onClick = [this] {
      if (test_.stage() == Stage::listening) test_.reveal();
      else test_.stop();
    };
    capture_.onChange = [this] { refresh(); };
    capture_.onDone = [this](Phrase phrase) { test_.setPhrase(std::move(phrase)); };
    capture_.onProblem = [this](const juce::String& why) { services_.toast.show(why); };
    if (test_.phrase().empty() && services.lab.match != nullptr && !services.lab.match->phrase().empty()) test_.setPhrase(services.lab.match->phrase());
    test_.attend([this] { refresh(); });
    services_.clock.addListener(this);
    refresh();
  }
  ~BlindBench() override {
    services_.clock.removeListener(this);
    capture_.onChange = nullptr;
    test_.leave();
  }

  bool keyPressed(const juce::KeyPress& key) override {
    const int n = static_cast<int>(key.getTextCharacter()) - '1';
    if (key.getModifiers().isAnyModifierKeyDown() || n < 0 || n >= test_.slots()) return false;
    test_.select(n);
    return true;
  }

private:
  static BlindTest& model(Services& services) {
    if (services.lab.blind == nullptr) services.lab.blind = std::make_unique<BlindTest>(services);
    return *services.lab.blind;
  }

  void tick() override {
    if (test_.isPlaying()) glass_.repaintPicture();
    if (test_.stage() == Stage::preparing) foot_.main.setProgress(test_.progress());
  }

  void refresh() {
    const auto stage = test_.stage();
    const auto state = capture_.state();
    const bool recording = state != PhraseCapture::State::idle, open = stage == Stage::choosing;
    showModule(phrase_, test_.needsPhrase());
    phrase_.first.setLabel(recording ? "Stop" : "Record");
    phrase_.first.setHot(recording);
    phrase_.first.setEnabled(open);
    phrase_.second.setEnabled(open && !recording);
    phrase_.wave.setLive(recording);
    const auto& phrase = test_.phrase();
    if (recording) phrase_.wave.setWave(capture_.peaks(), std::max(capture_.seconds(), 0.1));
    else phrase_.wave.setWave(phrase.peaks, phrase.seconds());
    phrase_.setNote(recording ? clock(capture_.seconds()) : phrase.empty() ? juce::String() : phrase.name + "  " + clock(phrase.seconds()));
    phrase_.resized();
    between_.show(test_);
    showModule(same_, !test_.same().isEmpty() && stage != Stage::choosing);
    if (same_.isVisible()) same_.refresh();
    glass_.refresh();

    using K = help::Key;
    const auto keys = [&](const char* main, K hint, bool on, const char* side, K sideHint, bool sideOn) {
      foot_.main.setLabel(main);
      foot_.main.setHelpText(help::text(hint));
      foot_.main.setEnabled(on);
      foot_.side.setVisible(side != nullptr);
      if (side != nullptr) {
        foot_.side.setLabel(side);
        foot_.side.setHelpText(help::text(sideHint));
        foot_.side.setEnabled(sideOn);
      }
      foot_.resized();
    };
    foot_.main.setProgress(stage == Stage::preparing ? std::optional<float>(test_.progress()) : std::nullopt);
    switch (stage) {
      case Stage::choosing: keys("Start", K::blindStart, test_.canStart() && !recording, nullptr, K::blindStart, false); break;
      case Stage::preparing: keys("Stop", K::blindStart, true, nullptr, K::blindStart, false); break;
      case Stage::listening: keys("This one", K::blindVote, true, "Reveal", K::blindReveal, test_.rounds() > 0); break;
      case Stage::revealed:
        if (test_.canUse()) keys("Use it", K::blindUse, true, "Again", K::blindAgain, true);
        else keys("Again", K::blindAgain, true, nullptr, K::blindAgain, false);
        break;
    }
  }

  BlindTest& test_;
  PhraseCapture capture_;
  BlindGlass glass_;
  SoundModule phrase_;
  BetweenModule between_;
  SameModule same_;
  BlindFoot foot_;
  MenuHolder menu_;
};

}  // namespace

std::unique_ptr<Bench> makeBlindBench(Services& services) { return std::make_unique<BlindBench>(services); }

}  // namespace t3k::ui::lab
