// Match: the reference and the player over each other, what lies between them,
// and the moves that would close the gap.
#include "Benches.h"
#include "WaveStrip.h"

#include "core/AsyncScope.h"
#include "core/Fonts.h"
#include "core/Paint.h"
#include "core/TextFlow.h"
#include "services/AudioClip.h"
#include "services/ToneMatching.h"

namespace t3k::ui::lab {

namespace {

using resoniq::kNumThirds;
using Voice = ToneMatching::Voice;

constexpr float kTopDb = 0.0f, kSpanDb = 60.0f;  // of the two spectra
constexpr float kGapDb = 15.0f;                  // of what lies between them
constexpr float kFoot = 0.34f;                   // of the glass that shows it

class MatchGlass : public Glass {
public:
  explicit MatchGlass(const ToneMatching& match, const PhraseCapture& capture) : match_(match), capture_(capture) {
    setTitle("Reference against you");
    scale();
  }
  // The legends keep a line of their own over the traces, whatever the size.
  void placed() override {
    const float head = juce::jlimit(0.03f, 0.2f, 30.0f / static_cast<float>(std::max(1, glass().getHeight())));
    if (std::abs(head - head_) < 0.004f) return;
    head_ = head;
    scale();
  }

private:
  void scale() {
    // What is being recorded runs along a scale of its own: time.
    if (recording_) return setScales(captureMarks(), {});
    std::vector<Mark> up;
    for (int db = -50; db <= 0; db += 10) up.push_back({upper(static_cast<float>(db)), db % 20 == 0 ? juce::String(db) : juce::String(), false});
    for (int db = -10; db <= 10; db += 5) up.push_back({lower(static_cast<float>(db)), db % 10 == 0 ? (db > 0 ? "+" : "") + juce::String(db) : juce::String(), db == 0});
    std::sort(up.begin(), up.end(), [](const Mark& a, const Mark& b) { return a.at < b.at; });
    setScales(FrequencyScale::marks(), std::move(up));
  }

public:
  void setRecording(bool on) {
    if (on == recording_) return;
    recording_ = on;
    scale();
  }
  void light(std::optional<resoniq::EqBand> band) {
    lit_ = band;
    repaintPicture();
  }
  void setDrop(bool over) {
    if (drop_ == over) return;
    drop_ = over;
    repaintPicture();
  }

private:
  float upper(float db) const { return kFoot + 0.02f + (1.0f - kFoot - 0.02f - head_) * juce::jlimit(0.0f, 1.0f, 1.0f + (db - kTopDb) / kSpanDb); }
  static float lower(float db) { return kFoot * (0.5f + 0.46f * juce::jlimit(-1.0f, 1.0f, db / kGapDb)); }

  static float edge(int band) { return FrequencyScale::at(resoniq::thirdHz(band) * std::exp2(-1.0 / 6.0)); }

  // A third of an octave is what was measured, so that is what is drawn: a
  // step for each, and no line that suggests anything in between.
  juce::Path steps(juce::Rectangle<float> area, const resoniq::Thirds& db) const {
    juce::Path p;
    for (int i = 0; i < kNumThirds; ++i) {
      const float y = area.getBottom() - upper(db[static_cast<size_t>(i)]) * area.getHeight();
      const float x0 = area.getX() + std::max(0.0f, edge(i)) * area.getWidth(), x1 = area.getX() + std::min(1.0f, edge(i + 1)) * area.getWidth();
      if (i == 0) p.startNewSubPath(x0, y);
      else p.lineTo(x0, y);
      p.lineTo(x1, y);
    }
    return p;
  }

  void paintGround(juce::Graphics& g, juce::Rectangle<float> area) override {
    if (recording_) return;
    g.setColour(theme::kWhite.withAlpha(0.13f));
    g.fillRect(juce::Rectangle<float>(area.getX(), area.getBottom() - (kFoot + 0.01f) * area.getHeight(), area.getWidth(), 1.0f));
  }

  void paintPicture(juce::Graphics& g, juce::Rectangle<float> area) override {
    if (capture_.state() != PhraseCapture::State::idle) return paintCapture(g, area, capture_);
    const auto& result = match_.result();
    const auto& alone = match_.profile();
    const auto foot = area.withTop(area.getBottom() - kFoot * area.getHeight());
    if (lit_) paintLit(g, area);
    const auto* there = result && result->enoughSignal ? &result->reference : alone ? &*alone : nullptr;
    if (there != nullptr) trace(g, steps(area, there->bandDb), theme::kWhite.withAlpha(0.9f), 1.6f, 0.06f);
    std::vector<Legend> names;
    if (there != nullptr) names.push_back({theme::kWhite, "Reference"});
    if (result && result->enoughSignal) {
      const float dim = match_.busy() ? 0.45f : 1.0f;
      const auto you = steps(area, result->player.bandDb);
      auto fill = you;
      fill.lineTo(area.getRight(), area.getBottom() - (kFoot + 0.02f) * area.getHeight());
      fill.lineTo(area.getX(), area.getBottom() - (kFoot + 0.02f) * area.getHeight());
      fill.closeSubPath();
      g.setGradientFill(juce::ColourGradient::vertical(theme::kAmber.withAlpha(0.16f * dim), area.getY(), theme::kAmber.withAlpha(0.02f), foot.getY()));
      g.fillPath(fill);
      trace(g, you, theme::kAmber.withAlpha(dim), 1.8f);
      names.push_back({theme::kAmber, "You"});
      paintGap(g, area, dim);
    }
    if (there != nullptr) legends(g, area, names);
    if (there == nullptr) {
      if (match_.busy()) atRest(g, area.withBottom(foot.getY()), "Reading", match_.reference() ? match_.reference()->name : juce::String());
      else atRest(g, area.withBottom(foot.getY()), "Whose tone?", "Drop a recording here. A guitar on its own works best");
    } else if (!result && match_.phrase().empty()) {
      atRest(g, foot, "Now you", "Record something like it, ten seconds or more");
    }
    if (drop_) {
      g.setColour(theme::kAmber.withAlpha(0.08f));
      g.fillRect(area);
      paint::border(g, area.reduced(4.0f), 4.0f, theme::kAmber, 1.5f);
    }
  }

  void paintGap(juce::Graphics& g, juce::Rectangle<float> area, float dim) const {
    const auto& r = *match_.result();
    const float zero = area.getBottom() - lower(0.0f) * area.getHeight();
    for (int i = 0; i < kNumThirds; ++i) {
      const auto k = static_cast<size_t>(i);
      const float x0 = area.getX() + std::max(0.0f, edge(i)) * area.getWidth() + 1.0f, x1 = area.getX() + std::min(1.0f, edge(i + 1)) * area.getWidth() - 1.0f;
      const float y = area.getBottom() - lower(r.differenceDb[k]) * area.getHeight();
      // As plain as it is certain: where one of them hardly plays, it fades.
      g.setColour(theme::kTitanium.withAlpha((0.06f + 0.54f * r.bandConfidence[k]) * dim));
      g.fillRect(juce::Rectangle<float>(x0, std::min(y, zero), x1 - x0, std::max(1.0f, std::abs(y - zero))));
    }
    const bool chosen = std::any_of(match_.moves().begin(), match_.moves().end(), [](const auto& m) { return m.on && m.what.target == resoniq::ToneSuggestion::Target::eqBand; });
    std::vector<Legend> names{{theme::kTitanium, "Difference"}};
    if (chosen && !match_.applied()) {
      std::vector<double> hz;
      for (int i = 0; i <= 160; ++i) hz.push_back(FrequencyScale::hz(static_cast<float>(i) / 160.0f));
      const auto change = match_.change(hz);
      juce::Path curve;
      for (size_t i = 0; i < hz.size(); ++i) {
        const juce::Point<float> p(area.getX() + static_cast<float>(i) / 160.0f * area.getWidth(), area.getBottom() - lower(static_cast<float>(change[i])) * area.getHeight());
        if (i == 0) curve.startNewSubPath(p);
        else curve.lineTo(p);
      }
      const float dashes[] = {5.0f, 4.0f};
      juce::Path dashed;
      juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::butt).createDashedStroke(dashed, curve, dashes, 2);
      g.setColour(theme::kWhite.withAlpha(dim));
      g.fillPath(dashed);
      names.push_back({theme::kWhite, "The moves", true});
    }
    if (kFoot * area.getHeight() > 100.0f) legends(g, area.withTop(area.getBottom() - kFoot * area.getHeight()), names);
  }

  void paintLit(juce::Graphics& g, juce::Rectangle<float> area) const {
    const float at = FrequencyScale::at(lit_->hz);
    // As wide as the band reaches: a bell to its half, a shelf to its end.
    const float wide = 0.5f * static_cast<float>(FrequencyScale::at(1000.0 * std::exp2(1.0 / std::max(0.3f, lit_->q))) - FrequencyScale::at(1000.0));
    using T = resoniq::EqBand::Type;
    const float from = lit_->type == T::lowCut || lit_->type == T::lowShelf ? 0.0f : at - wide;
    const float to = lit_->type == T::highCut || lit_->type == T::highShelf ? 1.0f : at + wide;
    g.setColour(theme::kWhite.withAlpha(0.06f));
    g.fillRect(area.withX(area.getX() + std::max(0.0f, from) * area.getWidth()).withRight(area.getX() + std::min(1.0f, to) * area.getWidth()));
    g.setColour(theme::kWhite.withAlpha(0.35f));
    g.fillRect(juce::Rectangle<float>(area.getX() + at * area.getWidth() - 0.5f, area.getY(), 1.0f, area.getHeight()));
  }

  const ToneMatching& match_;
  const PhraseCapture& capture_;
  std::optional<resoniq::EqBand> lit_;
  bool drop_ = false, recording_ = false;
  float head_ = 0.06f;
};

class ApartModule : public Module {
public:
  explicit ApartModule(const ToneMatching& match) : Module("Apart"), match_(match) {}
  int bodyHeight(int width) override {
    words_ = std::make_unique<TextFlow>(Fonts::sans(12.0f), 16.0f, text(), static_cast<float>(width));
    return Reading::kHeight + juce::roundToInt(words_->height()) + 2;
  }
  void refresh() {
    if (onHeight) onHeight();
    repaint();
  }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    const auto area = body();
    const auto now = match_.apart(), other = match_.otherwise();
    auto figure = now ? juce::String(*now, 1) + " dB" : juce::String();
    if (now && other) figure = juce::String(*other, 1) + juce::String::fromUTF8(" \xe2\x86\x92 ") + figure;
    paintReading(g, area.withHeight(Reading::kHeight), {verdict(), now, 0.0f, 12.0f, figure, {}, other, false});
    if (words_ != nullptr) words_->draw(g, {0.0f, static_cast<float>(area.getY() + Reading::kHeight)}, theme::kMuted);
  }

private:
  juce::String verdict() const {
    const auto now = match_.apart();
    return !now ? "On average" : *now < 1.5f ? "Very close" : *now < 3.0f ? "Close" : *now < 6.0f ? "Some way off" : "Far apart";
  }
  // What it is not, said once and with this match's own caveats.
  juce::String text() const {
    if (match_.problem().isNotEmpty()) return match_.problem();
    const auto& r = match_.result();
    if (!r) return {};
    juce::String s;
    for (const auto& w : r->warnings) s << w << ". ";
    return s << "It compares the balance of the sound. Your touch, the pickups and the amp's own voice stay as they are.";
  }

  const ToneMatching& match_;
  std::unique_ptr<TextFlow> words_;
};

// One move: a lamp that is on when it will be made.
class MoveRow : public Clickable {
public:
  static constexpr int kHeight = 27;
  MoveRow(const ToneMatching::Move& move, bool fixed) : Clickable(move.name + ", " + move.figure), move_(move), fixed_(fixed) {
    setHelpText(move.name + ": " + move.why);
    setToggleable(true);
    setToggleState(move.on, juce::dontSendNotification);
    setEnabled(move.possible && !fixed);
    if (isEnabled()) setMouseCursor(juce::MouseCursor::PointingHandCursor);
  }
  std::function<void(bool)> onPoint;

  void mouseEnter(const juce::MouseEvent& e) override {
    Clickable::mouseEnter(e);
    if (onPoint) onPoint(true);
  }
  void mouseExit(const juce::MouseEvent& e) override {
    Clickable::mouseExit(e);
    if (onPoint) onPoint(false);
  }
  void focusGained(FocusChangeType c) override {
    Clickable::focusGained(c);
    if (onPoint) onPoint(true);
  }
  void focusLost(FocusChangeType c) override {
    Clickable::focusLost(c);
    if (onPoint) onPoint(false);
  }

  void paintButton(juce::Graphics& g, bool over, bool) override {
    auto area = getLocalBounds();
    if (over && isEnabled()) paint::fill(g, area.toFloat(), 4.0f, theme::kWhite.withAlpha(0.05f));
    const bool on = move_.on;
    const auto lamp = area.removeFromLeft(24);
    if (move_.possible) paintLamp(g, lamp, on);
    else paint::fill(g, lamp.toFloat().withSizeKeepingCentre(7.0f, 1.0f), 0.0f, theme::kSubtle);
    const auto ink = !move_.possible ? theme::kSubtle : on ? theme::kWhite : theme::kMuted;
    area.removeFromRight(4);
    paint::text(g, move_.figure, area, Fonts::mono(11.5f), ink, juce::Justification::centredRight);
    paint::text(g, move_.name, area.withTrimmedRight(76), Fonts::sans(12.5f), ink);
  }

private:
  const ToneMatching::Move move_;
  const bool fixed_;
};

class MovesModule : public Module {
public:
  std::function<void(size_t, bool)> onChoose;
  std::function<void(std::optional<resoniq::EqBand>)> onPoint;

  MovesModule() : Module("Moves") {}
  int bodyHeight(int) override { return static_cast<int>(rows_.size()) * MoveRow::kHeight; }
  void resized() override {
    auto area = body();
    for (auto& r : rows_) r->setBounds(area.removeFromTop(MoveRow::kHeight));
  }
  void show(const std::vector<ToneMatching::Move>& moves, bool fixed, const juce::String& where) {
    setNote(where.length() > 26 ? where.substring(0, 25).trimEnd() + juce::String::fromUTF8("\xe2\x80\xa6") : where);
    juce::String now(fixed ? "fixed" : "");
    for (const auto& m : moves) now << m.name << m.figure << (m.on ? 1 : 0) << (m.possible ? 1 : 0) << '\n';
    if (now == key_) return;
    key_ = now;
    // A row may be in its own click. Its place in the list stays, so focus and
    // pointer find the same move again.
    std::optional<size_t> focused;
    for (size_t i = 0; i < rows_.size(); ++i)
      if (rows_[i]->hasKeyboardFocus(false)) focused = i;
    auto old = std::make_shared<std::vector<std::unique_ptr<MoveRow>>>(std::move(rows_));
    for (auto& r : *old) removeChildComponent(r.get());
    juce::MessageManager::callAsync([old] {});
    rows_.clear();
    for (size_t i = 0; i < moves.size(); ++i) {
      rows_.push_back(std::make_unique<MoveRow>(moves[i], fixed));
      auto& row = *rows_.back();
      row.onClick = [this, i, on = moves[i].on] {
        if (onChoose) onChoose(i, !on);
      };
      row.onPoint = [this, what = moves[i].what](bool over) {
        if (onPoint) onPoint(over && what.target == resoniq::ToneSuggestion::Target::eqBand ? std::optional<resoniq::EqBand>(what.suggestedBand) : std::nullopt);
      };
      addAndMakeVisible(row);
    }
    if (onHeight) onHeight();
    resized();
    if (focused && *focused < rows_.size()) rows_[*focused]->grabKeyboardFocus();
  }

private:
  std::vector<std::unique_ptr<MoveRow>> rows_;
  juce::String key_;
};

class MatchFoot : public juce::Component {
public:
  MainKey main{"Apply", help::Key::matchApply};
  Key before{"Before", help::Key::matchBefore}, after{"After", help::Key::matchAfter}, keep{"Keep", help::Key::matchKeep};
  MatchFoot() {
    addAndMakeVisible(main);
    for (auto* k : {&before, &after, &keep}) addChildComponent(k);
    before.setToggleable(true);
    after.setToggleable(true);
  }
  void compare(bool on, bool hearingAfter) {
    main.setVisible(!on);
    for (auto* k : {&before, &after, &keep}) k->setVisible(on);
    before.setLit(!hearingAfter);
    after.setLit(hearingAfter);
  }
  void resized() override {
    auto row = getLocalBounds().withSizeKeepingCentre(getWidth(), MainKey::kHeight);
    main.setBounds(row);
    const int each = (row.getWidth() - 14) / 3;
    before.setBounds(row.removeFromLeft(each));
    row.removeFromLeft(3);
    after.setBounds(row.removeFromLeft(each));
    keep.setBounds(row.withTrimmedLeft(11));
  }
};

class MatchBench : public Bench, public juce::FileDragAndDropTarget, private UiClock::Listener {
public:
  explicit MatchBench(Services& services)
      : Bench(services),
        match_(model(services)),
        capture_(services.studio.workstation()),
        glass_(match_, capture_),
        there_("Reference", "Part of the recording", "Choose", help::Key::matchChoose, Key::Glyph::none, "", help::Key::matchClear, Key::Glyph::clear, help::Key::matchListen),
        you_("You", "What you played", "Record", help::Key::matchRecord, Key::Glyph::capture, "Takes", help::Key::matchTakes, Key::Glyph::menu, help::Key::matchListen),
        apart_(match_) {
    setGlass(glass_);
    addModule(there_);
    addModule(you_);
    addModule(apart_);
    addModule(moves_);
    setFooter(foot_, 50);
    there_.second.setTitle("Remove the reference");
    there_.play.setTitle("Listen to the reference");
    you_.play.setTitle("Listen to yourself through the rig");
    there_.wave.setHelpText(help::text(help::Key::matchPart));
    there_.wave.onPart = [this](juce::Range<double> part, bool done) {
      there_.setNote(clock(part.getStart()) + juce::String::fromUTF8(" \xe2\x80\x93 ") + clock(part.getEnd()));
      if (done) match_.setPart(part);
    };
    there_.first.onClick = [this] { browse(); };
    there_.second.onClick = [this] { match_.clearReference(); };
    there_.play.onClick = [this] { listen(Voice::reference); };
    you_.first.onClick = [this] { record(); };
    you_.second.onClick = [this] { takes(); };
    you_.play.onClick = [this] { listen(Voice::you); };
    moves_.onChoose = [this](size_t i, bool on) { match_.choose(i, on); };
    moves_.onPoint = [this](auto band) { glass_.light(band); };
    foot_.main.onClick = [this] {
      if (match_.busy()) match_.cancel();
      else match_.apply();
    };
    foot_.before.onClick = [this] { match_.hear(false); };
    foot_.after.onClick = [this] { match_.hear(true); };
    foot_.keep.onClick = [this] { match_.keep(); };
    capture_.onChange = [this] { showCapture(); };
    capture_.onDone = [this](Phrase phrase) { match_.setPhrase(std::move(phrase)); };
    capture_.onProblem = [this](const juce::String& why) { services_.toast.show(why); };
    match_.attend([this] { refresh(); });
    services_.clock.addListener(this);
    refresh();
  }
  ~MatchBench() override {
    services_.clock.removeListener(this);
    capture_.onChange = nullptr;
    match_.leave();
  }

  bool isInterestedInFileDrag(const juce::StringArray& files) override {
    const juce::File file(files[0]);
    return files.size() == 1 && file.hasFileExtension(AudioClip::wildcard().removeCharacters("*"));
  }
  void fileDragEnter(const juce::StringArray&, int, int) override { glass_.setDrop(true); }
  void fileDragExit(const juce::StringArray&) override { glass_.setDrop(false); }
  void filesDropped(const juce::StringArray& files, int, int) override {
    glass_.setDrop(false);
    match_.openReference(juce::File(files[0]));
  }

private:
  static ToneMatching& model(Services& services) {
    if (services.lab.match == nullptr) services.lab.match = std::make_unique<ToneMatching>(services);
    return *services.lab.match;
  }

  void tick() override {
    const auto played = match_.playing();
    there_.wave.setPlayed(played == Voice::reference ? std::optional<double>(match_.playedTo()) : std::nullopt);
    if (capture_.state() == PhraseCapture::State::idle) you_.wave.setPlayed(played == Voice::you ? std::optional<double>(match_.playedTo()) : std::nullopt);
    if (match_.busy()) foot_.main.setProgress(match_.progress());
  }

  void refresh() {
    const auto& ref = match_.reference();
    there_.wave.setWave(ref ? ref->peaks : std::vector<float>(), ref ? ref->seconds : 0.0);
    there_.wave.setPart(ref ? ref->part : juce::Range<double>());
    there_.setNote(ref ? clock(ref->part.getStart()) + juce::String::fromUTF8(" \xe2\x80\x93 ") + clock(ref->part.getEnd()) : juce::String());
    there_.first.setLabel(ref ? (ref->name.length() > 16 ? ref->name.substring(0, 15).trimEnd() + juce::String::fromUTF8("\xe2\x80\xa6") : ref->name) : juce::String("Choose"));
    there_.second.setVisible(ref.has_value());
    const auto voice = [this](Key& key, Voice v) {
      const bool on = match_.playing() == v;
      key.setEnabled(match_.canPlay(v));
      key.setLit(on);
      key.setGlyph(on ? Key::Glyph::stop : Key::Glyph::play);
      key.setLabel(on ? "Stop" : "Listen");
    };
    voice(there_.play, Voice::reference);
    voice(you_.play, Voice::you);
    there_.resized();
    showCapture();
    showModule(apart_, match_.result().has_value() || match_.problem().isNotEmpty());
    apart_.refresh();
    showModule(moves_, !match_.moves().empty());
    moves_.show(match_.moves(), match_.applied(), match_.eqBlockName());
    foot_.compare(match_.applied() && !match_.busy(), match_.hearingAfter());
    const bool busy = match_.busy();
    foot_.main.setProgress(busy ? std::optional<float>(match_.progress()) : std::nullopt);
    foot_.main.setLabel(busy ? "Stop" : "Apply");
    foot_.main.setTitle(busy ? "Stop comparing" : "Apply the moves");
    foot_.main.setEnabled(busy || match_.canApply());
    glass_.repaintPicture();
  }

  void showCapture() {
    const auto state = capture_.state();
    const bool on = state != PhraseCapture::State::idle;
    const auto& phrase = match_.phrase();
    you_.first.setLabel(on ? "Stop" : "Record");
    you_.first.setHot(on);
    you_.second.setEnabled(!on);
    you_.wave.setLive(on);
    if (on) you_.wave.setWave(capture_.peaks(), std::max(capture_.seconds(), 0.1));
    else you_.wave.setWave(phrase.peaks, phrase.seconds());
    you_.setNote(on ? clock(capture_.seconds()) : phrase.empty() ? juce::String() : phrase.name + "  " + clock(phrase.seconds()));
    you_.resized();
    glass_.setRecording(on);
    if (on) glass_.repaintPicture();
  }

  void record() {
    if (capture_.state() != PhraseCapture::State::idle) return capture_.stop();
    match_.play({});
    capture_.start();
  }

  void listen(Voice v) { match_.play(match_.playing() == v ? std::nullopt : std::optional<Voice>(v)); }

  void takes() { openTakes(menu_, you_.second, services_, [this](const DryTake& take) { match_.takeFrom(take); }); }

  void browse() {
    chooser_ = std::make_unique<juce::FileChooser>("Choose a recording", juce::File(), AudioClip::wildcard());
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, scope_.wrap([this](const juce::FileChooser& chosen) {
      if (const auto file = chosen.getResult(); file.existsAsFile()) match_.openReference(file);
    }));
  }

  ToneMatching& match_;
  PhraseCapture capture_;
  MatchGlass glass_;
  SoundModule there_, you_;
  ApartModule apart_;
  MovesModule moves_;
  MatchFoot foot_;
  MenuHolder menu_;
  std::unique_ptr<juce::FileChooser> chooser_;
  AsyncScope scope_;
};

}  // namespace

std::unique_ptr<Bench> makeMatchBench(Services& services) { return std::make_unique<MatchBench>(services); }

}  // namespace t3k::ui::lab
