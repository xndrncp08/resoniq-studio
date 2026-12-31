// Scope: the sound as it is right now. Its spectrum, what the rig does to each
// frequency, or how it differs from one frozen earlier; beside that its level,
// dynamics, harmonics and image.
#include "Benches.h"

#include "core/Fonts.h"
#include "core/Paint.h"
#include "core/Pitch.h"
#include "services/Lab.h"

namespace t3k::ui::lab {

namespace {

using resoniq::Microscope;
using Numbers = Microscope::Reading;
enum class Look { spectrum, change, compare };

constexpr float kFloorDb = -100.0f, kSpanDb = 24.0f;

juce::String figure(float value, int decimals = 1) {
  const auto text = juce::String(value, decimals);
  return text.startsWithChar('-') ? juce::String::fromUTF8("\xe2\x88\x92") + text.substring(1) : text;
}
juce::String signedFigure(float value) { return (value > 0.05f ? "+" : "") + figure(value); }

class ScopeGlass : public Glass {
public:
  explicit ScopeGlass(const Numbers& now, const std::unique_ptr<Numbers>& frozen) : now_(now), frozen_(frozen) {
    setTitle("Spectrum");
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    setLook(Look::spectrum);
  }

  void setLook(Look look) {
    look_ = look;
    std::vector<Mark> up;
    if (look == Look::spectrum)
      for (int db = -90; db <= 0; db += 10) up.push_back({1.0f - static_cast<float>(db) / kFloorDb, db % 20 == 0 ? juce::String(db) : juce::String(), db == 0});
    else
      for (int db = -24; db <= 24; db += 6) up.push_back({(static_cast<float>(db) + kSpanDb) / (2 * kSpanDb), db % 12 == 0 ? (db > 0 ? "+" : "") + juce::String(db) : juce::String(), db == 0});
    setScales(FrequencyScale::marks(), std::move(up));
    repaintPicture();
  }

  void mouseMove(const juce::MouseEvent& e) override { point(e.getPosition()); }
  void mouseDrag(const juce::MouseEvent& e) override { point(e.getPosition()); }
  void mouseExit(const juce::MouseEvent&) override { point({-1, -1}); }

private:
  void point(juce::Point<int> p) {
    const auto at = glass().contains(p) ? std::optional<float>(static_cast<float>(p.x - glass().getX()) / static_cast<float>(glass().getWidth())) : std::nullopt;
    if (at == cursor_) return;
    cursor_ = at;
    repaintPicture();
  }

  // What the glass shows for one bin, on its own scale; empty where there is
  // nothing to show.
  std::optional<float> valueAt(int bin) const {
    const auto b = static_cast<size_t>(bin);
    switch (look_) {
      case Look::spectrum: return now_.hasSignal ? std::optional<float>(now_.spectrumDb[b]) : std::nullopt;
      case Look::change: return now_.hasSignal ? now_.transferDb[b] : std::nullopt;
      case Look::compare:
        // Under the floor of either there is no difference to speak of.
        if (!now_.hasSignal || frozen_ == nullptr || std::max(now_.spectrumDb[b], frozen_->spectrumDb[b]) < -90.0f) return {};
        return now_.spectrumDb[b] - frozen_->spectrumDb[b];
    }
    return {};
  }
  float heightOf(float value) const {
    return look_ == Look::spectrum ? 1.0f - value / kFloorDb : (value + kSpanDb) / (2 * kSpanDb);
  }

  template <typename Fn>
  juce::Path line(juce::Rectangle<float> area, Fn&& value) const {
    juce::Path path;
    bool open = false;
    for (int i = 0; i < Microscope::kBins; ++i) {
      const std::optional<float> v = value(i);
      if (!v) {
        open = false;
        continue;
      }
      const juce::Point<float> p(area.getX() + static_cast<float>(i) / (Microscope::kBins - 1) * area.getWidth(),
                                 area.getBottom() - juce::jlimit(-0.02f, 1.02f, heightOf(*v)) * area.getHeight());
      if (open) path.lineTo(p);
      else path.startNewSubPath(p);
      open = true;
    }
    return path;
  }

  void paintPicture(juce::Graphics& g, juce::Rectangle<float> area) override {
    const auto live = line(area, [this](int i) { return valueAt(i); });
    if (look_ == Look::spectrum) {
      if (frozen_ != nullptr) trace(g, line(area, [this](int i) { return std::optional<float>(frozen_->spectrumDb[static_cast<size_t>(i)]); }), theme::kWhite.withAlpha(0.75f), 1.2f, 0.0f);
      if (now_.hasSignal) {
        auto fill = live;
        fill.lineTo(area.getBottomRight());
        fill.lineTo(area.getBottomLeft());
        fill.closeSubPath();
        g.setGradientFill(juce::ColourGradient::vertical(theme::kAmber.withAlpha(0.20f), area.getY(), theme::kAmber.withAlpha(0.02f), area.getBottom()));
        g.fillPath(fill);
        g.setColour(theme::kTitanium.withAlpha(0.45f));
        g.strokePath(line(area, [this](int i) { return std::optional<float>(now_.peakHoldDb[static_cast<size_t>(i)]); }), juce::PathStrokeType(1.0f));
      }
    }
    if (!live.isEmpty()) trace(g, live, theme::kAmber);
    if (look_ == Look::spectrum && now_.hasSignal && now_.harmonics && now_.harmonics->count > 0) paintHarmonics(g, area);

    std::vector<Legend> names;
    if (now_.hasSignal) names.push_back({theme::kAmber, look_ == Look::spectrum ? "Now" : look_ == Look::change ? "Out against in" : "Now against frozen"});
    if (look_ == Look::spectrum && now_.hasSignal) names.push_back({theme::kTitanium.withAlpha(0.6f), "Held"});
    if (look_ == Look::spectrum && frozen_ != nullptr) names.push_back({theme::kWhite.withAlpha(0.8f), "Frozen"});
    legends(g, area, names);
    if (live.isEmpty() && !(look_ == Look::spectrum && frozen_ != nullptr)) atRest(g, area, "No signal", "Play something");
    paintCursor(g, area);
  }

  // The partials' numbers, over their peaks in the trace.
  void paintHarmonics(juce::Graphics& g, juce::Rectangle<float> area) const {
    const auto& h = *now_.harmonics;
    const auto font = Fonts::mono(8.5f);
    float last = -100.0f;
    for (int n = 0; n < h.count; ++n) {
      const auto k = static_cast<size_t>(n);
      if (h.hz[k] > 20000.0f || h.db[k] < -60.0f) continue;
      const int bin = juce::roundToInt(FrequencyScale::at(h.hz[k]) * (Microscope::kBins - 1));
      float level = kFloorDb;
      for (int i = std::max(0, bin - 1); i <= std::min(Microscope::kBins - 1, bin + 1); ++i) level = std::max(level, now_.spectrumDb[static_cast<size_t>(i)]);
      const float x = area.getX() + FrequencyScale::at(h.hz[k]) * area.getWidth();
      const float y = area.getBottom() - juce::jlimit(0.0f, 1.0f, heightOf(level)) * area.getHeight();
      if (level < kFloorDb + 10.0f || x - last < 13.0f || y < area.getY() + 16.0f) continue;
      last = x;
      paint::text(g, juce::String(n + 1), juce::Rectangle<float>(x - 10.0f, y - 16.0f, 20.0f, 12.0f).toNearestInt(), font, theme::kWhite, juce::Justification::centred);
    }
  }

  void paintCursor(juce::Graphics& g, juce::Rectangle<float> area) const {
    if (!cursor_) return;
    const float x = area.getX() + *cursor_ * area.getWidth();
    g.setColour(theme::kWhite.withAlpha(0.28f));
    g.fillRect(juce::Rectangle<float>(x - 0.5f, area.getY(), 1.0f, area.getHeight()));
    const double hz = FrequencyScale::hz(*cursor_);
    const auto note = pitch::fromFrequency(static_cast<float>(hz));
    auto text = FrequencyScale::text(hz) + "  " + note.name + juce::String(note.octave);
    if (const auto v = valueAt(juce::jlimit(0, Microscope::kBins - 1, juce::roundToInt(*cursor_ * (Microscope::kBins - 1)))))
      text += "  " + (look_ == Look::spectrum ? figure(*v) : signedFigure(*v)) + " dB";
    const auto font = Fonts::mono(10.5f);
    const float w = Fonts::width(font, text) + 16.0f;
    const auto box = juce::Rectangle<float>(w, 20.0f).withPosition(x + 8.0f + w > area.getRight() ? x - 8.0f - w : x + 8.0f, area.getY() + 28.0f);
    paint::fill(g, box, 4.0f, theme::kBlack.withAlpha(0.8f));
    paint::text(g, text, box.toNearestInt(), font, theme::kWhite, juce::Justification::centred);
  }

  const Numbers& now_;
  const std::unique_ptr<Numbers>& frozen_;
  Look look_ = Look::spectrum;
  std::optional<float> cursor_;
};

// Rows of readings.
class ReadingsModule : public Module {
public:
  using Rows = std::function<std::vector<Reading>()>;
  ReadingsModule(const juce::String& name, int count, Rows rows) : Module(name), count_(count), rows_(std::move(rows)) {}
  int bodyHeight(int) override { return count_ * Reading::kHeight; }
  void refresh() { repaint(body()); }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    auto area = body();
    for (const auto& row : rows_()) paintReading(g, area.removeFromTop(Reading::kHeight), row);
  }

private:
  const int count_;
  Rows rows_;
};

// Partials 2 to 12 against the fundamental, as a row of columns.
class HarmonicsModule : public Module {
public:
  HarmonicsModule(const Numbers& now, const std::unique_ptr<Numbers>& frozen) : Module("Harmonics"), now_(now), frozen_(frozen) {}
  int bodyHeight(int) override { return 96; }
  void refresh() {
    const auto& h = now_.harmonics;
    juce::String note;
    if (now_.hasSignal && h && h->fundamentalHz > 0.0f) {
      const auto n = pitch::fromFrequency(h->fundamentalHz);
      note = n.name + juce::String(n.octave) + "  " + juce::String(h->fundamentalHz, 1) + " Hz";
    }
    setNote(note);
    repaint(body());
  }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    auto area = body().toFloat();
    const auto names = area.removeFromBottom(16.0f);
    constexpr int kFirst = 2, kLast = 12;
    constexpr float kRange = 60.0f;
    const float step = area.getWidth() / (kLast - kFirst + 1);
    for (int n = kFirst; n <= kLast; ++n) {
      const auto k = static_cast<size_t>(n - 1);
      const float x = area.getX() + (static_cast<float>(n - kFirst) + 0.5f) * step;
      const juce::Rectangle<float> slot(x - 4.0f, area.getY(), 8.0f, area.getHeight());
      paint::fill(g, slot, 2.0f, juce::Colour(0xff0a0908));
      const auto level = [&](const Numbers& r) -> std::optional<float> {
        if (!r.hasSignal || !r.harmonics || n > r.harmonics->count) return {};
        return juce::jlimit(0.0f, 1.0f, 1.0f + r.harmonics->db[k] / kRange);
      };
      if (const auto now = level(now_); now && *now > 0.0f) {
        g.setColour(theme::kAmber);
        g.fillRoundedRectangle(slot.withTop(slot.getBottom() - std::max(2.0f, *now * slot.getHeight())), 2.0f);
      }
      if (frozen_ != nullptr)
        if (const auto was = level(*frozen_)) {
          g.setColour(theme::kWhite);
          g.fillRect(juce::Rectangle<float>(slot.getX() - 2.0f, slot.getBottom() - *was * slot.getHeight() - 0.75f, 12.0f, 1.5f));
        }
      paint::text(g, juce::String(n), names.withX(x - step / 2).withWidth(step).toNearestInt(), Fonts::mono(9.0f), theme::kSubtle, juce::Justification::centred);
    }
  }

private:
  const Numbers& now_;
  const std::unique_ptr<Numbers>& frozen_;
};

// Left against right on a glass of its own: a line for mono, a cloud for wide.
class ImageModule : public Module {
public:
  explicit ImageModule(const Numbers& now) : Module("Image"), now_(now) {}
  int bodyHeight(int width) override { return std::min(190, width * 11 / 20) + 3 * Reading::kHeight + 10; }
  bool grows() const override { return true; }
  void refresh() { repaint(body()); }
  void paint(juce::Graphics& g) override {
    Module::paint(g);
    auto area = body();
    auto rows = area.removeFromBottom(3 * Reading::kHeight);
    area.removeFromBottom(10);
    const auto box = area.toFloat();
    paintGlass(g, box);
    {
      juce::Graphics::ScopedSaveState clip(g);
      g.reduceClipRegion(box.reduced(1.0f).toNearestInt());
      const auto c = box.getCentre();
      const float r = 0.46f * std::min(box.getWidth(), box.getHeight());
      g.setColour(theme::kWhite.withAlpha(0.08f));
      g.drawLine(c.x - r, c.y - r, c.x + r, c.y + r);
      g.drawLine(c.x - r, c.y + r, c.x + r, c.y - r);
      g.drawLine(c.x, c.y - r, c.x, c.y + r);
      const auto font = Fonts::mono(8.5f);
      paint::text(g, "L", juce::Rectangle<float>(c.x - r - 12.0f, c.y - r - 2.0f, 10.0f, 12.0f).toNearestInt(), font, theme::kSubtle, juce::Justification::centred);
      paint::text(g, "R", juce::Rectangle<float>(c.x + r + 2.0f, c.y - r - 2.0f, 10.0f, 12.0f).toNearestInt(), font, theme::kSubtle, juce::Justification::centred);
      if (now_.hasSignal && now_.correlation) {
        float most = 0.05f;  // quiet playing still fills the glass, silence does not
        for (const auto& p : now_.trace) most = std::max({most, std::abs(p.side), std::abs(p.mid)});
        juce::Path cloud;
        for (size_t i = 0; i < now_.trace.size(); ++i) {
          const juce::Point<float> p(c.x + now_.trace[i].side / most * r, c.y - now_.trace[i].mid / most * r);
          if (i == 0) cloud.startNewSubPath(p);
          else cloud.lineTo(p);
        }
        trace(g, cloud, theme::kAmber.withAlpha(0.85f), 1.0f, 0.10f);
      }
    }
    const auto percent = [](float v) { return juce::String(juce::roundToInt(v * 100.0f)) + " %"; };
    paintReading(g, rows.removeFromTop(Reading::kHeight),
                 {"Correlation", now_.correlation, -1.0f, 1.0f, now_.correlation ? figure(*now_.correlation, 2) : juce::String(), {}, {}, now_.correlation && *now_.correlation < -0.2f});
    paintReading(g, rows.removeFromTop(Reading::kHeight), {"Width", now_.width, 0.0f, 0.6f, now_.width ? percent(*now_.width) : juce::String(), {}, {}, false});
    paintReading(g, rows.removeFromTop(Reading::kHeight), {"Balance", now_.balanceDb, -12.0f, 12.0f, now_.balanceDb ? signedFigure(*now_.balanceDb) + " dB" : juce::String(), {}, {}, false});
  }

private:
  const Numbers& now_;
};

// Output or input, and the frozen one.
struct ScopeKeys : juce::Component {
  Key output{"Output", help::Key::scopeOutput}, input{"Input", help::Key::scopeInput}, freeze{"Freeze", help::Key::scopeFreeze};
  ScopeKeys() {
    for (auto* k : {&output, &input, &freeze}) {
      k->setToggleable(true);
      addAndMakeVisible(k);
    }
    freeze.setSize(freeze.idealWidth() + 6, Key::kHeight);
    setSize(output.getWidth() + input.getWidth() + freeze.getWidth() + 3 + 10, Key::kHeight);
  }
  void resized() override {
    output.setTopLeftPosition(0, 0);
    input.setTopLeftPosition(output.getRight() + 3, 0);
    freeze.setTopLeftPosition(input.getRight() + 10, 0);
  }
};

class LookModule : public Module {
public:
  Key spectrum{"Spectrum", help::Key::scopeSpectrum}, change{"Change", help::Key::scopeChange}, compare{"Compare", help::Key::scopeCompare};
  LookModule() : Module("View") {
    for (auto* k : {&spectrum, &change, &compare}) {
      k->setToggleable(true);
      addAndMakeVisible(k);
    }
  }
  int bodyHeight(int) override { return Key::kHeight; }
  void resized() override {
    auto row = body();
    const int each = (row.getWidth() - 8) / 3;
    spectrum.setBounds(row.removeFromLeft(each));
    row.removeFromLeft(4);
    change.setBounds(row.removeFromLeft(each));
    row.removeFromLeft(4);
    compare.setBounds(row);
  }
};

class ScopeBench : public Bench, private UiClock::Listener {
public:
  explicit ScopeBench(Services& services)
      : Bench(services),
        station_(services.studio.workstation()),
        now_(station_.microscope.reading()),
        frozen_(services.lab.frozen),
        glass_(now_, frozen_),
        level_("Level", 4, [this] { return levelRows(); }),
        dynamics_("Dynamics", 2, [this] { return dynamicsRows(); }),
        harmonics_(now_, frozen_),
        image_(now_) {
    setGlass(glass_);
    for (Module* m : std::initializer_list<Module*>{&look_, &level_, &dynamics_, &harmonics_, &image_}) addModule(*m);
    keys_.output.onClick = [this] { watch(false); };
    keys_.input.onClick = [this] { watch(true); };
    keys_.freeze.onClick = [this] { freeze(); };
    look_.spectrum.onClick = [this] { setLook(Look::spectrum); };
    look_.change.onClick = [this] { setLook(Look::change); };
    look_.compare.onClick = [this] { setLook(Look::compare); };
    resetKey_.setTitle("Reset held peaks");
    resetKey_.onClick = [this] { station_.microscope.resetHolds(); };
    level_.addAndMakeVisible(resetKey_);
    resetKey_.setSize(resetKey_.idealWidth(), 20);
    setLook(Look::spectrum);
    station_.microscope.setEnabled(true);
    watch(false);
    services_.clock.addListener(this);
  }
  ~ScopeBench() override {
    services_.clock.removeListener(this);
    station_.microscope.setEnabled(false);
  }

  juce::Component* accessory() override { return &keys_; }
  void resized() override {
    Bench::resized();
    resetKey_.setTopRightPosition(level_.getWidth(), 6 + (Module::kHead - 6 - resetKey_.getHeight()) / 2);
  }

private:
  void tick() override {
    const bool had = now_.hasSignal;
    // Silence after silence looks the same.
    if (!station_.microscope.update() || (!had && !now_.hasSignal && drawn_)) return;
    drawn_ = true;
    refresh();
  }
  void refresh() {
    glass_.repaintPicture();
    level_.refresh();
    dynamics_.refresh();
    harmonics_.refresh();
    image_.refresh();
  }
  void watch(bool input) {
    station_.watchInput(input);
    keys_.output.setLit(!input);
    keys_.input.setLit(input);
    if (input && look_shown_ == Look::change) setLook(Look::spectrum);
    look_.change.setEnabled(!input);  // the input has nothing before it to compare with
    drawn_ = false;
  }
  void setLook(Look look) {
    look_shown_ = look;
    glass_.setLook(look);
    look_.spectrum.setLit(look == Look::spectrum);
    look_.change.setLit(look == Look::change);
    look_.compare.setLit(look == Look::compare);
    look_.compare.setEnabled(frozen_ != nullptr);
    keys_.freeze.setLit(frozen_ != nullptr);
  }
  void freeze() {
    if (frozen_ != nullptr) frozen_.reset();
    else if (now_.hasSignal) frozen_ = std::make_unique<Numbers>(now_);
    else services_.toast.show("Play something to freeze.");
    setLook(frozen_ == nullptr && look_shown_ == Look::compare ? Look::spectrum : look_shown_);
    refresh();
  }

  std::vector<Reading> levelRows() const {
    const auto db = [](const std::optional<float>& v, const char* unit) { return v ? figure(*v) + " " + unit : juce::String(); };
    const auto was = [this](std::optional<float> Numbers::*field) { return frozen_ != nullptr ? (*frozen_).*field : std::optional<float>(); };
    return {{"RMS", now_.rmsDb, -60, 0, db(now_.rmsDb, "dB"), {}, was(&Numbers::rmsDb), false},
            {"True peak", now_.truePeakDb, -60, 3, db(now_.truePeakDb, "dBTP"), now_.maxTruePeakDb, was(&Numbers::truePeakDb), now_.truePeakDb && *now_.truePeakDb > 0.0f},
            {"Loudness", now_.shortTermLufs, -60, 0, db(now_.shortTermLufs, "LUFS"), now_.integratedLufs, was(&Numbers::shortTermLufs), false},
            {"Quietest", now_.noiseFloorDb, -120, 0, db(now_.noiseFloorDb, "dB"), {}, was(&Numbers::noiseFloorDb), false}};
  }
  std::vector<Reading> dynamicsRows() const {
    const auto db = [](const std::optional<float>& v) { return v ? figure(*v) + " dB" : juce::String(); };
    return {{"Peak over RMS", now_.crestDb, 0, 24, db(now_.crestDb), {}, frozen_ != nullptr ? frozen_->crestDb : std::nullopt, false},
            {"Loud over quiet", now_.dynamicRangeDb, 0, 40, db(now_.dynamicRangeDb), {}, frozen_ != nullptr ? frozen_->dynamicRangeDb : std::nullopt, false}};
  }

  resoniq::Workstation& station_;
  const Numbers& now_;
  std::unique_ptr<Numbers>& frozen_;
  ScopeGlass glass_;
  LookModule look_;
  ReadingsModule level_, dynamics_;
  HarmonicsModule harmonics_;
  ImageModule image_;
  ScopeKeys keys_;
  Key resetKey_{"Reset", help::Key::scopeReset};
  Look look_shown_ = Look::spectrum;
  bool drawn_ = false;
};

}  // namespace

std::unique_ptr<Bench> makeScopeBench(Services& services) { return std::make_unique<ScopeBench>(services); }

}  // namespace t3k::ui::lab
