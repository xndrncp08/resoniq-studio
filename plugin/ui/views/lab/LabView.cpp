// The Lab: one instrument on the bench at a time, and a row of tabs to change
// it. What an instrument found is kept in services_.lab, so it is still there
// after a look at the rig.
#include "Benches.h"
#include "core/AlphaTween.h"
#include "core/Paint.h"
#include "views/Page.h"
#include "widgets/LampTabs.h"

namespace t3k::ui {

namespace {

constexpr const char* kPref = "studio.labInstrument";
constexpr int kHead = 40, kPad = 6;

enum class Instrument { match, scope, check, passport, blind, atlas, breed };
struct Entry {
  Instrument id;
  const char* pref;
  std::unique_ptr<lab::Bench> (*make)(Services&);
};
constexpr Entry kInstruments[] = {
    {Instrument::match, "match", lab::makeMatchBench},       {Instrument::scope, "scope", lab::makeScopeBench},
    {Instrument::check, "check", lab::makeCheckBench},       {Instrument::passport, "passport", lab::makePassportBench},
    {Instrument::blind, "blind", lab::makeBlindBench},       {Instrument::atlas, "atlas", lab::makeAtlasBench},
    {Instrument::breed, "breed", lab::makeBreedBench},
};

class LabView : public Page {
public:
  explicit LabView(Services& services)
      : services_(services),
        tabs_("Instruments", {{Instrument::match, "Match", help::Key::labMatch},
                              {Instrument::scope, "Scope", help::Key::labScope},
                              {Instrument::check, "Check", help::Key::labCheck},
                              {Instrument::passport, "Passport", help::Key::labPassport},
                              {Instrument::blind, "Blind", help::Key::labBlind},
                              {Instrument::atlas, "Atlas", help::Key::labAtlas},
                              {Instrument::breed, "Breed", help::Key::labBreed}}) {
    setTitle("Lab");
    setOpaque(true);
    tabs_.onSelect = [this](Instrument id) { show(id); };
    addAndMakeVisible(tabs_);
    page_.setViewedComponent(&floor_, false);
    addAndMakeVisible(page_);
    const auto last = services_.prefs.get(kPref);
    show(Instrument::match);
    for (const auto& i : kInstruments)
      if (last == i.pref) show(i.id);
  }

  DragScroller* scroller() override { return bench_ != nullptr ? bench_->scroller() : nullptr; }

  void paint(juce::Graphics& g) override {
    g.fillAll(theme::kPanelBg);
    paint::hairlineH(g, 0, static_cast<float>(getWidth()), kHead - 1.0f, theme::kBorder);
  }

  void resized() override {
    auto area = getLocalBounds();
    const auto head = area.removeFromTop(kHead);
    auto* side = bench_ != nullptr ? bench_->accessory() : nullptr;
    const int beside = side != nullptr ? side->getWidth() + 24 : 0;
    tabs_.setTight(kPad + tabs_.widthFor(false) + beside > head.getWidth());
    tabs_.setTopLeftPosition(kPad, head.getCentreY() - tabs_.getHeight() / 2);
    if (side != nullptr) side->setTopLeftPosition(head.getRight() - side->getWidth() - 12, head.getCentreY() - side->getHeight() / 2);
    page_.setBounds(area);
    if (bench_ == nullptr) return;
    floor_.setSize(area.getWidth(), std::max(area.getHeight(), lab::Bench::kLeastHeight));
    bench_->setBounds(floor_.getLocalBounds());
  }

private:
  void show(Instrument id) {
    tabs_.show(id);
    if (bench_ != nullptr && id == shown_) return;
    shown_ = id;
    bench_.reset();  // before the next: they share the microscope and the tap
    for (const auto& i : kInstruments)
      if (i.id == id) {
        services_.prefs.set(kPref, i.pref);
        bench_ = i.make(services_);
      }
    floor_.addAndMakeVisible(*bench_);
    if (auto* side = bench_->accessory()) addAndMakeVisible(side);
    resized();
    fade_.snap(0.0f);
    fade_.animateTo(1.0f, 140);
  }

  Services& services_;
  LampTabs<Instrument> tabs_;
  juce::Component floor_;
  DragScroller page_{DragScroller::Axis::vertical};
  std::unique_ptr<lab::Bench> bench_;
  Instrument shown_ = Instrument::match;
  AlphaTween fade_{page_};
};

}  // namespace

std::unique_ptr<Page> makeLabView(Services& services) { return std::make_unique<LabView>(services); }

}  // namespace t3k::ui
