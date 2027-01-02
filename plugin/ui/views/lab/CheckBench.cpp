// Check: is the rig well? The glass is a timing machine. Its scale is one
// audio buffer; on it lies every block with the time it takes, and below the
// paper runs, with a dot for the whole rig a few times a second. Beside it
// what was found, and what to do about it.
#include "Benches.h"

#include "core/Fonts.h"
#include "core/Paint.h"
#include "core/KnobScale.h"
#include "core/TextFlow.h"
#include "services/RigHealth.h"

namespace t3k::ui::lab {

namespace {

constexpr int kPaperDots = 150;  // half a minute at five a second

juce::String percent(double v) { return (v < 9.95 ? juce::String(v, 1) : juce::String(juce::roundToInt(v))) + " %"; }
juce::String milliseconds(double us) { return juce::String(us / 1000.0, us < 9995.0 ? 2 : 1) + " ms"; }

class TimingGlass : public Glass {
public:
  TimingGlass() {
    setTitle("Load");
    std::vector<Mark> across;
    for (int p = 0; p <= 100; p += 5) across.push_back({static_cast<float>(p) / 100.0f, p % 25 == 0 ? juce::String(p) + (p == 100 ? " %" : "") : juce::String(), p % 25 == 0});
    setScales(std::move(across), {});
  }

  void show(const RigLoad& load, const ChainState& chain) {
    load_ = load;
    // Blocks run one after another, but two chains may share the time.
    const bool sideBySide = chain.stereoEnabled && chain.multiCore;
    starts_.clear();
    double head = 0.0, left = 0.0, end = 0.0;
    std::optional<ChainSide> before;
    for (const auto& b : load.blocks) {
      if (b.side != before) {
        if (sideBySide && b.side == ChainSide::right) end = head;
        if (b.side == ChainSide::tail) end = std::max(end, left);
        before = b.side;
      }
      starts_.push_back(end);
      if (b.on) end += b.us;
      if (b.side == ChainSide::head) head = end;
      if (b.side == ChainSide::left) left = end;
    }
    repaintPicture();
  }
  void dot(double percentNow) {
    paper_.insert(paper_.begin(), static_cast<float>(percentNow));
    if (paper_.size() > kPaperDots) paper_.resize(kPaperDots);
  }
  void clear() {
    paper_.clear();
    repaintPicture();
  }

private:
  void paintPicture(juce::Graphics& g, juce::Rectangle<float> area) override {
    if (load_.callbacks == 0 || load_.budgetUs <= 0) return atRest(g, area, "Not running", "Start the audio device");
    const auto count = static_cast<float>(std::max<size_t>(1, load_.blocks.size()));
    const auto heading = Fonts::panel(8.5f);
    auto top = area.removeFromTop(26.0f).reduced(12.0f, 0.0f);
    paint::text(g, "ONE BUFFER", top.toNearestInt(), heading, theme::kMuted);
    paint::text(g, juce::String(load_.bufferSize) + "  /  " + milliseconds(load_.budgetUs), top.toNearestInt(), Fonts::mono(10.0f), theme::kMuted, juce::Justification::centredRight);
    const float row = juce::jlimit(15.0f, 34.0f, area.getHeight() * 0.62f / count);
    const auto at = [&](double us) { return area.getX() + static_cast<float>(juce::jlimit(0.0, 1.0, us / load_.budgetUs)) * area.getWidth(); };
    const auto rows = area.removeFromTop(std::min(row * count, area.getHeight() - 34.0f));
    {
      juce::Graphics::ScopedSaveState clip(g);
      g.reduceClipRegion(rows.toNearestInt());
      for (size_t i = 0; i < load_.blocks.size(); ++i) {
        const auto& b = load_.blocks[i];
        const juce::Rectangle<float> line(area.getX(), rows.getY() + static_cast<float>(i) * row, area.getWidth(), row);
        const float x = at(starts_[i]), w = std::max(2.0f, at(starts_[i] + b.us) - x), mid = line.getCentreY();
        const float high = std::min(14.0f, row - 5.0f);
        const juce::Rectangle<float> bar(x, mid - high / 2, w, high);
        if (b.on && b.us > 0) {
          // The longest it ever took, as a whisker.
          const float worst = std::max(bar.getRight(), at(starts_[i] + b.peakUs));
          g.setColour(theme::kTitanium.withAlpha(0.55f));
          g.fillRect(juce::Rectangle<float>(bar.getRight(), mid - 0.5f, worst - bar.getRight(), 1.0f));
          g.fillRect(juce::Rectangle<float>(worst - 1.0f, mid - 3.5f, 1.0f, 7.0f));
          g.setColour(theme::kAmber.withAlpha(0.18f));
          g.fillRoundedRectangle(bar.expanded(2.0f), 3.5f);
          g.setGradientFill(juce::ColourGradient::vertical(theme::kAmber, bar.getY(), theme::kAmber.withMultipliedBrightness(0.82f), bar.getBottom()));
          g.fillRoundedRectangle(bar, 2.0f);
          x_ = worst;
        } else {
          x_ = x;
        }
        // The name goes to the right of its bar, or to the left when the bar
        // ends too far over.
        const auto font = Fonts::sans(row < 20.0f ? 11.0f : 12.0f), figures = Fonts::mono(10.0f);
        const auto figure = !b.on ? juce::String("off") : b.us > 0 ? percent(100.0 * b.us / load_.budgetUs) : juce::String::fromUTF8("\xe2\x80\x93");
        const float nameWide = std::min(200.0f, Fonts::width(font, b.name) + 2.0f), wide = nameWide + 10.0f + Fonts::width(figures, figure) + 2.0f;
        const bool left = x_ + 12.0f + wide > area.getRight() && x - 10.0f - wide > area.getX();
        const float from = left ? x - 10.0f - wide : x_ + 10.0f;
        paint::text(g, b.name, juce::Rectangle<float>(from, line.getY(), nameWide, row).toNearestInt(), font, b.on ? theme::kWhite : theme::kGray);
        paint::text(g, figure, juce::Rectangle<float>(from + nameWide + 10.0f, line.getY(), 60.0f, row).toNearestInt(), figures, b.on ? theme::kMuted : theme::kGray);
      }
    }
    paintPaper(g, area.withTrimmedTop(8.0f));
  }

  void paintPaper(juce::Graphics& g, juce::Rectangle<float> area) const {
    g.setColour(theme::kWhite.withAlpha(0.10f));
    g.fillRect(area.withHeight(1.0f));
    const auto head = area.removeFromTop(24.0f).reduced(12.0f, 0.0f).toNearestInt();
    paint::text(g, "THE WHOLE RIG", head, Fonts::panel(8.5f), theme::kMuted);
    paint::text(g, "LAST 30 SECONDS", head, Fonts::panel(8.5f), theme::kSubtle, juce::Justification::centredRight);
    area = area.withTrimmedBottom(6.0f);
    if (area.getHeight() < 6.0f) return;
    const auto at = [&](double p) { return area.getX() + static_cast<float>(juce::jlimit(0.0, 1.0, p / 100.0)) * area.getWidth(); };
    // The worst single buffer since the count began.
    const float worst = at(load_.peakPercent);
    g.setColour(load_.peakPercent >= 100.0 ? theme::kAlert : theme::kTitanium.withAlpha(0.7f));
    for (float y = area.getY(); y < area.getBottom(); y += 6.0f) g.fillRect(juce::Rectangle<float>(worst - 0.5f, y, 1.0f, 3.0f));
    const auto text = "worst " + percent(load_.peakPercent);
    const auto font = Fonts::mono(9.5f);
    const float wide = Fonts::width(font, text) + 4.0f;
    paint::text(g, text, juce::Rectangle<float>(worst + 7.0f + wide > area.getRight() ? worst - 7.0f - wide : worst + 7.0f, area.getY(), wide, 12.0f).toNearestInt(), font, theme::kMuted);
    const float step = area.getHeight() / static_cast<float>(kPaperDots);
    for (size_t i = 0; i < paper_.size(); ++i) {
      const float age = static_cast<float>(i) / kPaperDots, x = at(paper_[i]), y = area.getY() + 2.0f + static_cast<float>(i) * step;
      if (i == 0) {
        g.setColour(theme::kAmber.withAlpha(0.25f));
        g.fillEllipse(x - 5.0f, y - 5.0f, 10.0f, 10.0f);
      }
      const float r = i == 0 ? 2.4f : 1.3f;
      g.setColour(theme::kAmber.withAlpha(1.0f - 0.75f * age));
      g.fillEllipse(x - r, y - r, 2 * r, 2 * r);
    }
  }

  RigLoad load_;
  std::vector<double> starts_;
  std::vector<float> paper_;
  float x_ = 0;
};

// The verdict, in one line with a lamp.
class VerdictModule : public Module {
public:
  VerdictModule() : Module("Verdict") { setAccessible(true); }
  int bodyHeight(int) override { return 40; }
  void show(const juce::String& words, const juce::String& basis, juce::Colour lamp, bool lit) {
    if (words == words_ && basis == basis_ && lamp == lamp_ && lit == lit_) return;
    if (words != words_) help::announce(words);
    words_ = words;
    basis_ = basis;
    lamp_ = lamp;
    lit_ = lit;
    setDescription(words + ". " + basis);
    repaint();
  }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    auto area = body();
    const auto spot = area.removeFromLeft(27).toFloat().withSizeKeepingCentre(11.0f, 11.0f).withX(5.0f);
    if (lit_) {
      g.setColour(lamp_.withAlpha(0.20f));
      g.fillEllipse(spot.expanded(5.0f));
      g.setColour(lamp_);
      g.fillEllipse(spot);
    } else {
      g.setColour(theme::kSubtle);
      g.drawEllipse(spot.reduced(0.75f), 1.5f);
    }
    paint::text(g, words_, area.removeFromTop(22), Fonts::sans(17.0f), theme::kWhite);
    paint::text(g, basis_, area, Fonts::sans(11.5f), theme::kMuted);
  }

private:
  juce::String words_, basis_;
  juce::Colour lamp_ = theme::kAmber;
  bool lit_ = false;
};

class FindingRow : public juce::Component {
public:
  explicit FindingRow(RigFinding f) : finding(std::move(f)), key_(finding.label, help::Key::checkRemedy) {
    setTitle(finding.title);
    setDescription(finding.evidence + ". " + finding.fix);
    setInterceptsMouseClicks(false, true);
    if (finding.act != RigFinding::Act::none) addAndMakeVisible(key_);
    key_.setTitle(finding.label + ": " + finding.title);
    key_.onClick = [this] {
      if (onRemedy) onRemedy(finding);
    };
  }
  int layOut(int width) {
    const auto w = static_cast<float>(width - kIndent);
    title_ = std::make_unique<TextFlow>(Fonts::sans(13.5f), 18.0f, finding.title, w);
    evidence_ = std::make_unique<TextFlow>(Fonts::sans(12.0f), 16.0f, finding.evidence, w);
    fix_ = std::make_unique<TextFlow>(Fonts::sans(12.0f), 16.0f, finding.fix, w);
    int height = juce::roundToInt(title_->height() + evidence_->height() + fix_->height()) + 7;
    if (key_.isVisible()) {
      key_.setBounds(kIndent, height + 6, std::min(width - kIndent, key_.idealWidth() + 6), Key::kHeight);
      height += Key::kHeight + 8;
    }
    setSize(width, height + 14);
    return getHeight();
  }
  void paint(juce::Graphics& g) override {
    using S = RigFinding::Severity;
    const juce::Rectangle<float> spot(6.0f, 5.0f, 8.0f, 8.0f);
    if (finding.severity == S::problem) {
      g.setColour(theme::kAlert.withAlpha(0.22f));
      g.fillEllipse(spot.expanded(3.0f));
      g.setColour(theme::kAlert);
      g.fillEllipse(spot);
    } else {
      g.setColour(finding.severity == S::warning ? theme::kWhite : theme::kSubtle);
      g.drawEllipse(spot.reduced(0.75f), 1.5f);
    }
    float y = 0;
    title_->draw(g, {static_cast<float>(kIndent), y}, theme::kWhite);
    y += title_->height() + 2.0f;
    evidence_->draw(g, {static_cast<float>(kIndent), y}, theme::kMuted);
    y += evidence_->height() + 5.0f;
    fix_->draw(g, {static_cast<float>(kIndent), y}, theme::kTitanium);
  }

  RigFinding finding;
  std::function<void(const RigFinding&)> onRemedy;

private:
  static constexpr int kIndent = 27;
  Key key_;
  std::unique_ptr<TextFlow> title_, evidence_, fix_;
};

class FindingsModule : public Module {
public:
  FindingsModule() : Module("Found") {}
  std::function<void(const RigFinding&)> onRemedy;
  int bodyHeight(int width) override {
    int y = 0;
    for (auto& r : rows_) y += r->layOut(width);
    return y;
  }
  void resized() override {
    int y = body().getY();
    for (auto& r : rows_) {
      r->setTopLeftPosition(0, y);
      y += r->getHeight();
    }
  }
  // Rebuilt only when something else is found: a row under the pointer must
  // not change as its figures move.
  void show(std::vector<RigFinding> found) {
    juce::String now;
    for (const auto& f : found) now << f.title << '|' << f.label << '|' << f.block << '\n';
    if (now == key_) return;
    key_ = now;
    rows_.clear();
    for (auto& f : found) {
      rows_.push_back(std::make_unique<FindingRow>(std::move(f)));
      rows_.back()->onRemedy = [this](const RigFinding& chosen) {
        if (onRemedy) onRemedy(chosen);
      };
      addAndMakeVisible(*rows_.back());
    }
    if (onHeight) onHeight();
    resized();
  }

private:
  std::vector<std::unique_ptr<FindingRow>> rows_;
  juce::String key_;
};

class FactsModule : public Module {
public:
  explicit FactsModule(std::function<std::vector<Reading>()> rows) : Module("Measured"), rows_(std::move(rows)) {}
  int bodyHeight(int) override { return 5 * Reading::kHeight; }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    auto area = body();
    for (const auto& r : rows_()) paintReading(g, area.removeFromTop(Reading::kHeight), r);
  }

private:
  std::function<std::vector<Reading>()> rows_;
};

class CheckBench : public Bench, private UiClock::Listener, private juce::Timer {
public:
  explicit CheckBench(Services& services) : Bench(services), facts_([this] { return rows(); }) {
    setGlass(glass_);
    addModule(verdict_);
    addModule(found_);
    addModule(facts_);
    found_.setVisible(false);
    found_.onRemedy = [this](const RigFinding& f) {
      // The finding goes with the row that asked, so not while its key is
      // still in the click.
      juce::MessageManager::callAsync([self = juce::Component::SafePointer<CheckBench>(this), f] {
        if (self == nullptr) return;
        if (!remedy(f, self->services_)) self->services_.toast.show("That could not be done.");
        else if (f.act != RigFinding::Act::settings) self->again();
      });
    };
    again_.onClick = [this] { again(); };
    foot_.addAndMakeVisible(again_);
    setFooter(foot_, 50);
    services_.clock.addListener(this);
    startTimerHz(5);
    read();
  }
  ~CheckBench() override { services_.clock.removeListener(this); }

private:
  // The levels are caught at the meters' own pace, the rest five times a second.
  void tick() override {
    const auto& meters = services_.meters;
    const auto catchPeak = [](std::optional<float>& peak, float level) {
      if (level > MeterStore::kFloorDb && level > peak.value_or(-200.0f)) peak = level;
    };
    auto in = meters.level(MeterStore::mainId(true));
    if (in > MeterStore::kFloorDb)
      if (const auto* knob = services_.backend.parameter("inputLevel")) in -= static_cast<float>(scales::gainDb().toDisplay(knob->getValue()));
    catchPeak(peaks_.input, in);
    catchPeak(peaks_.output, meters.level(MeterStore::mainId(false)));
    for (const auto* block : services_.chain.state().toneBlocks()) {
      const float level = meters.level(MeterStore::blockInId(block->blockId));
      auto& into = peaks_.into.try_emplace(block->blockId, -200.0f).first->second;
      if (level > MeterStore::kFloorDb) into = std::max(into, level);
    }
  }
  void timerCallback() override { read(); }

  void read() {
    const auto& chain = services_.chain.state();
    auto load = RigLoad::parse(services_.backend.getPerformanceMetrics(), chain);
    const bool ran = load.callbacks != load_.callbacks || !read_;
    read_ = true;
    load_ = std::move(load);
    if (ran) {
      if (load_.callbacks > 0) glass_.dot(load_.percent);
      glass_.show(load_, chain);
    }
    auto peaks = peaks_;
    std::erase_if(peaks.into, [](const auto& p) { return p.second < -199.0f; });
    auto found = findingsFor(load_, chain, peaks);
    const auto problems = std::count_if(found.begin(), found.end(), [](const auto& f) { return f.severity == RigFinding::Severity::problem; });
    const bool played = peaks_.input && *peaks_.input > -45.0f;
    const auto seconds = load_.seconds();
    const auto basis = load_.callbacks == 0 ? juce::String("No audio is running")
                       : !played            ? juce::String("Play loud and quiet to check the levels")
                                            : "Measured over " + (seconds < 90.0 ? juce::String(juce::roundToInt(seconds)) + " s" : juce::String(juce::roundToInt(seconds / 60.0)) + " min");
    if (load_.callbacks == 0) verdict_.show("Not running", basis, theme::kSubtle, false);
    else if (!found.empty())
      verdict_.show(found.size() == 1 ? "One thing found" : juce::String(found.size()) + " things found", basis, problems > 0 ? theme::kAlert : theme::kWhite, true);
    else verdict_.show(played ? "All well" : "Well so far", basis, theme::kAmber, played);
    showModule(found_, !found.empty());
    found_.show(std::move(found));
    facts_.repaint();
  }

  void again() {
    services_.backend.resetPerformanceMetrics();
    peaks_ = {};
    glass_.clear();
    load_ = {};
    read_ = false;
    read();
  }

  std::vector<Reading> rows() const {
    const bool on = load_.callbacks > 0;
    const auto db = [](const std::optional<float>& v) { return v ? juce::String(*v, 1) + " dB" : juce::String(); };
    const auto value = [on](double v) { return on ? std::optional<float>(static_cast<float>(v)) : std::nullopt; };
    const double delay = load_.sampleRate > 0 ? 2000.0 * load_.bufferSize / load_.sampleRate + load_.latencyMs : 0.0;
    return {{"Load", value(load_.percent), 0, 100, percent(load_.percent), value(load_.peakPercent), {}, load_.percent > 90.0},
            {"Late buffers", value(static_cast<double>(load_.overBudget)), 0, 100, juce::String(load_.overBudget), {}, {}, load_.overBudget > 0},
            {"Delay, at least", value(delay), 0, 40, juce::String(delay, 1) + " ms", {}, {}, false},
            {"Highest input", peaks_.input, -60, 0, db(peaks_.input), {}, {}, peaks_.input && *peaks_.input > -0.05f},
            {"Highest output", peaks_.output, -60, 0, db(peaks_.output), {}, {}, peaks_.output && *peaks_.output > 0.0f}};
  }

  struct Foot : juce::Component {
    void resized() override {
      if (auto* c = getChildComponent(0)) c->setBounds(getLocalBounds().withSizeKeepingCentre(getWidth(), MainKey::kHeight));
    }
  };

  TimingGlass glass_;
  VerdictModule verdict_;
  FindingsModule found_;
  FactsModule facts_;
  Foot foot_;
  MainKey again_{"Check again", help::Key::checkAgain};
  RigLoad load_;
  RigPeaks peaks_;
  bool read_ = false;
};

}  // namespace

std::unique_ptr<Bench> makeCheckBench(Services& services) { return std::make_unique<CheckBench>(services); }

}  // namespace t3k::ui::lab
