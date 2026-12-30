#include "ExportDeck.h"

#include "Tape.h"
#include "core/Fonts.h"
#include "core/Paint.h"

namespace t3k::ui::track {

namespace {
constexpr int kPad = 14, kKeyHeight = 24, kKeyGap = 4, kLabel = 16, kRow = kLabel + kKeyHeight + 14, kMessage = 34, kGo = 96;
constexpr int kBetween = 26;  // groups, with the slanted seam in it
}  // namespace

int ExportDeck::Group::width() const {
  int w = -kKeyGap;
  for (const auto& k : keys) w += std::max(32, k->bestWidth()) + kKeyGap;
  return std::max(w, juce::roundToInt(Fonts::width(Fonts::panel(8.5f), name)) + 2);
}

ExportDeck::ExportDeck(Services& services)
    : services_(services), close_(Icon::X, "Close", help::Key::exportClose), go_("Export", "Export", help::Key::exportGo), show_("Show", "Show in Finder", help::Key::exportShow) {
  setTitle("Export");
  setOpaque(true);
  using Type = resoniq::ExportSettings::Type;
  addGroup("CONTENT", {{"Mix", "Mix"}, {"Tracks", "Tracks"}, {"Session", "Session"}}, help::Key::exportWhat, [this](int i) { choose(static_cast<What>(i)); },
           [this] { return static_cast<int>(what_); });
  addGroup("RANGE", {{"Song", "Whole song"}, {"Loop", "Loop range"}}, help::Key::exportRange, [this](int i) { loop_ = i == 1; }, [this] { return loop_ ? 1 : 0; });
  addGroup("FILE", {{"WAV", "WAV"}, {"AIFF", "AIFF"}, {"FLAC", "FLAC"}}, help::Key::exportType,
           [this](int i) {
             settings_.type = static_cast<Type>(i);
             if (settings_.type != Type::wav) settings_.bits = std::min(24, settings_.bits);
           },
           [this] { return static_cast<int>(settings_.type); });
  addGroup("BITS", {{"16", "16 bit"}, {"24", "24 bit"}, {"32", "32 bit float"}}, help::Key::exportBits, [this](int i) { settings_.bits = 16 + 8 * i; },
           [this] { return (settings_.bits - 16) / 8; });
  addGroup("LEVEL", {{"As mixed", "As mixed"}, {juce::String::fromUTF8("\xe2\x88\x92" "1 dB"), "Peak at minus 1 dB"}}, help::Key::exportLevel,
           [this](int i) { settings_.normalise = i == 1; }, [this] { return settings_.normalise ? 1 : 0; });
  close_.onClick = [this] {
    if (onClose) onClose();
  };
  go_.onClick = [this] {
    if (task_.isRunning()) task_.cancel();
    else browse();
  };
  show_.onClick = [this] { made_.revealToUser(); };
  addAndMakeVisible(close_);
  addAndMakeVisible(go_);
  addChildComponent(show_);
  services_.clock.addListener(this);
  sync();
}

ExportDeck::~ExportDeck() { services_.clock.removeListener(this); }

void ExportDeck::addGroup(const juce::String& name, std::vector<std::pair<juce::String, juce::String>> words, help::Key help, std::function<void(int)> pick,
                          std::function<int()> lit) {
  auto group = std::make_unique<Group>();
  group->name = name;
  group->lit = std::move(lit);
  for (int i = 0; i < static_cast<int>(words.size()); ++i) {
    const auto& [word, title] = words[static_cast<std::size_t>(i)];
    auto key = std::make_unique<TinyKey>(word, title, help);
    key->onClick = [this, pick, i] {
      if (task_.isRunning()) return;
      pick(i);
      say({});
      light();
    };
    addAndMakeVisible(*key);
    group->keys.push_back(std::move(key));
  }
  groups_.push_back(std::move(group));
}

void ExportDeck::choose(What what) {
  if (task_.isRunning()) return;
  what_ = what;
  sync();
  if (what != What::session) return;
  // Before it is sent, not after.
  if (const auto data = services_.studio.data(); data != nullptr) {
    const auto parcel = parcelOf(*data, services_.backend.rigFiles());
    std::vector<resoniq::CapsuleAsset> stays;
    for (const auto& a : parcel.assets)
      if (!a.redistributable) stays.push_back(a);
    if (!stays.empty()) say(listOf(stays) + " will be left out: no licence to pass on.");
    else if (!parcel.assets.empty()) say(listOf(parcel.assets) + " will go along.");
  }
}

void ExportDeck::sync() {
  const auto loop = services_.studio.workstation().loop();
  const bool canLoop = loop.on && loop.end > loop.start;
  if (!canLoop) loop_ = false;
  groups_[1]->keys[1]->setEnabled(canLoop);
  const auto data = services_.studio.data();
  go_.setEnabled(data != nullptr && data->end() > 0 && !services_.studio.isRecording());
  light();
}

void ExportDeck::light() {
  const bool audio = what_ != What::session;
  for (std::size_t g = 1; g < groups_.size(); ++g)
    for (auto& k : groups_[g]->keys) k->setVisible(audio);
  groups_[3]->keys[2]->setEnabled(settings_.type == resoniq::ExportSettings::Type::wav);
  for (auto& g : groups_)
    for (int i = 0; i < static_cast<int>(g->keys.size()); ++i) g->keys[static_cast<std::size_t>(i)]->setLit(g->lit() == i, theme::kWhite);
  if (onResize) onResize();
  go_.setWord(task_.isRunning() ? "Cancel" : "Export");
  go_.setTitle(task_.isRunning() ? "Cancel" : "Export");
  resized();
  repaint();
}

int ExportDeck::layOut(int width, bool place) {
  int x = kPad, y = kHeading + 10;
  for (auto& g : groups_) {
    if (what_ == What::session && g != groups_.front()) break;  // nothing else to choose
    const int w = g->width();
    if (x > kPad && x + w > width - kPad) {
      x = kPad;
      y += kRow;
    }
    if (place) {
      g->box = {x, y, w, kLabel + kKeyHeight};
      int left = x;
      for (auto& k : g->keys) {
        const int each = std::max(32, k->bestWidth());
        k->setBounds(left, y + kLabel, each, kKeyHeight);
        left += each + kKeyGap;
      }
    }
    x += w + kBetween;
  }
  if (x + kGo > width - kPad) y += kRow;
  if (place) goBox_ = {width - kPad - kGo, y, kGo, kLabel + kKeyHeight};
  return y + kRow + kMessage - 6;
}

int ExportDeck::heightFor(int width) const { return const_cast<ExportDeck*>(this)->layOut(width, false); }

void ExportDeck::resized() {
  layOut(getWidth(), true);
  close_.setBounds(getWidth() - 32, (kHeading - 20) / 2, 22, 20);
  go_.setBounds(goBox_.withTrimmedTop(kLabel));
  const int w = show_.bestWidth();
  show_.setBounds(getWidth() - kPad - w, getHeight() - kMessage + 6, w, 20);
}

void ExportDeck::browse() {
  const auto name = services_.studio.sessionName();
  if (chooser_ != nullptr || name.isEmpty()) return;
  using Type = resoniq::ExportSettings::Type;
  const char* extension = what_ == What::session ? kCapsuleExtension : settings_.type == Type::wav ? ".wav" : settings_.type == Type::aiff ? ".aiff" : ".flac";
  const auto start = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
  int flags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting;
  if (what_ == What::stems) flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories;
  chooser_ = std::make_unique<juce::FileChooser>(what_ == What::stems ? "Choose a Folder for the Tracks" : "Export", what_ == What::stems ? start : start.getChildFile(name + extension),
                                                 juce::String("*") + extension);
  chooser_->launchAsync(flags, [self = juce::Component::SafePointer<ExportDeck>(this), name, extension = juce::String(extension)](const juce::FileChooser& chooser) {
    auto picked = chooser.getResult();
    juce::MessageManager::callAsync([self, picked, name, extension]() mutable {
      if (self == nullptr) return;
      self->chooser_.reset();
      if (picked == juce::File()) return;
      // A folder of its own, so that nothing in the chosen one is replaced.
      if (self->what_ == What::stems) picked = picked.getNonexistentChildFile(name + " tracks", {});
      else if (picked.getFileExtension().isEmpty()) picked = picked.withFileExtension(extension);
      self->exportTo(picked);
    });
  });
}

void ExportDeck::exportTo(const juce::File& target) {
  const auto data = services_.studio.data();
  auto* session = services_.studio.workstation().session();
  if (data == nullptr || session == nullptr) return;
  auto settings = settings_;
  if (loop_) {
    const auto loop = services_.studio.workstation().loop();
    settings.start = loop.start;
    settings.end = loop.end;
  }
  const bool started = task_.start([this, data, settings, target, what = what_, folder = session->audioFolder(), rigs = services_.backend.rigFiles()](const resoniq::Progress& progress) {
    juce::String text;
    auto made = target;
    const auto level = [](float db) { return "peak " + tape::gainText(db) + " dB"; };
    const auto sum = [&](const juce::Result& r, bool cancelled, const juce::String& fine) {
      text = cancelled ? juce::String("Cancelled. Nothing was written.") : r.failed() ? r.getErrorMessage() : fine;
      if (cancelled || r.failed()) made = juce::File();
    };
    if (what == What::session) {
      const auto parcel = parcelOf(*data, rigs);
      resoniq::CapsuleReport report;
      const auto r = resoniq::exportCapsule(parcel.data, folder, parcel.assets, target, report, progress);
      auto fine = target.getFileName() + " is ready.";
      if (!report.leftOut.empty()) fine += " Left out, with no licence to pass on: " + listOf(report.leftOut) + ".";
      if (!report.missingAudio.isEmpty()) fine += " Missing audio: " + report.missingAudio.joinIntoString(", ") + ".";
      sum(r, report.cancelled, fine);
    } else {
      resoniq::ExportReport report;
      auto r = juce::Result::ok();
      if (what == What::stems) {
        r = target.createDirectory();
        if (r.wasOk()) r = resoniq::exportStems(*data, folder, settings, target, report, progress);
        if ((r.failed() || report.cancelled) && target.getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0) target.deleteFile();
      } else {
        r = resoniq::exportMix(*data, folder, settings, target, report, progress);
      }
      float peak = -100.0f;
      for (const auto& f : report.files) peak = std::max(peak, f.peakDb);
      auto fine = what == What::stems ? juce::String(static_cast<int>(report.files.size())) + " files in " + target.getFileName() : target.getFileName() + ", " + level(peak);
      if (peak > 0.0f && settings.bits < 32) fine += ". It is clipped: choose 32 bits, or a level of " + juce::String::fromUTF8("\xe2\x88\x92") + "1 dB";
      if (!report.problems.isEmpty()) fine += ". Silent where audio is missing: " + report.problems.joinIntoString(", ");
      sum(r, report.cancelled, fine);
    }
    return [this, text, made] {
      say(text, made);
      sync();
    };
  });
  if (!started) return;
  progress_ = 0.0f;
  say({});
  light();
}

void ExportDeck::say(const juce::String& text, const juce::File& made) {
  message_ = text;
  made_ = made;
  show_.setVisible(made != juce::File());
  repaint();
}

void ExportDeck::tick() {
  if (!task_.isRunning()) return;
  if (const float now = task_.progress(); std::exchange(progress_, now) != now) repaint(getLocalBounds().removeFromBottom(kMessage));
}

void ExportDeck::paint(juce::Graphics& g) {
  const auto b = getLocalBounds().toFloat();
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff252320), 0.0f, juce::Colour(0xff181614), b.getBottom()));
  g.fillAll();
  const auto top = b.withHeight(static_cast<float>(kHeading));
  g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff2b2823), 0.0f, juce::Colour(0xff201e1a), top.getBottom()));
  g.fillRect(top);
  paint::hairlineH(g, 0.0f, b.getRight(), 0.0f, theme::kWhite.withAlpha(0.16f));
  paint::hairlineH(g, 0.0f, b.getRight(), top.getBottom() - 1.0f, theme::kBlack);
  paint::text(g, "EXPORT", top.toNearestInt().withTrimmedLeft(kPad), Fonts::panel(10.0f), theme::kTitanium);

  const Group* last = nullptr;
  for (const auto& group : groups_) {
    if (!group->keys.front()->isVisible()) continue;
    paint::text(g, group->name, group->box.withHeight(kLabel - 3), Fonts::panel(8.5f), theme::kGray);
    if (last != nullptr && last->box.getY() == group->box.getY()) {
      const auto x = static_cast<float>(group->box.getX()) - kBetween / 2.0f;
      const auto y0 = static_cast<float>(group->box.getY()), y1 = static_cast<float>(group->box.getBottom());
      const float half = tape::kSlant / 2.0f;
      g.setColour(theme::kBlack);
      g.drawLine(x + half, y0, x - half, y1, 1.5f);
      g.setColour(theme::kWhite.withAlpha(0.09f));
      g.drawLine(x + half + 1.5f, y0, x - half + 1.5f, y1, 1.0f);
    }
    last = group.get();
  }

  auto foot = getLocalBounds().removeFromBottom(kMessage).reduced(kPad, 6);
  if (task_.isRunning()) {
    const auto strip = foot.withTrimmedTop(5).withHeight(12).toFloat();
    paint::well(g, strip, 3.0f);
    const auto inner = strip.reduced(2.0f);
    paint::fill(g, inner.withWidth(inner.getWidth() * progress_), 2.0f, tape::kWet);
  } else if (message_.isNotEmpty()) {
    if (show_.isVisible()) foot.removeFromRight(show_.getWidth() + 10);
    paint::text(g, message_, foot, Fonts::sans(12.0f), theme::kTitanium);
  }
}

}  // namespace t3k::ui::track
