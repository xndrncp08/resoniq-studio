#include "Passports.h"

#include "ParamBinding.h"
#include "Services.h"
#include "core/KnobScale.h"

namespace t3k::ui {

namespace {
constexpr const char *kInput = "inputLevel", *kGate = "gateThreshold", *kGateOn = "gateEnabled";
constexpr const char* kPref = "studio.guitar";
constexpr int kStep = 4096;

const KnobScale& scaleOf(const char* parameter) { return parameter == kInput ? scales::gainDb() : scales::gateDb(); }
}  // namespace

const std::vector<Passports::Tuning>& Passports::tunings() {
  static const std::vector<Tuning> all{
      {"Standard", {40, 45, 50, 55, 59, 64}},          {"Half a step down", {39, 44, 49, 54, 58, 63}},
      {"A step down", {38, 43, 48, 53, 57, 62}},       {"Drop D", {38, 45, 50, 55, 59, 64}},
      {"Drop C", {36, 43, 48, 53, 57, 62}},            {"D A D G A D", {38, 45, 50, 55, 57, 62}},
      {"Open G", {38, 43, 50, 55, 59, 62}},            {"Seven strings", {35, 40, 45, 50, 55, 59, 64}},
      {"Eight strings", {30, 35, 40, 45, 50, 55, 59, 64}}, {"Bass", {28, 33, 38, 43}},
  };
  return all;
}

juce::String Passports::tuningName(const std::vector<int>& notes) {
  for (const auto& t : tunings())
    if (t.notes == notes) return t.name;
  juce::StringArray names;
  for (const int n : notes) names.add(juce::MidiMessage::getMidiNoteName(n, true, false, 4));
  return names.joinIntoString(" ");
}

Passports::Passports(Services& services) : services_(services), station_(services.studio.workstation()) {
  const auto file = services_.backend.labFolder().getChildFile("Guitars.json");
  if (file.existsAsFile())
    if (const auto read = book_.load(file); read.failed()) {
      // The file is somebody's guitars: out of the way, never written over.
      file.moveFileTo(file.getNonexistentSibling());
      problem_ = read.getErrorMessage() + ". It was put aside";
    }
  const auto last = services_.prefs.get(kPref);
  for (size_t i = 0; i < guitars().size(); ++i)
    if (guitars()[i].name == last) hand_ = i;
  if (const auto* guitar = inHand()) tuning_ = guitar->tuning;
}

Passports::~Passports() { leave(); }

void Passports::attend(std::function<void()> onChange) { onChange_ = std::move(onChange); }

void Passports::leave() {
  onChange_ = nullptr;
  stop();
}

void Passports::changed() {
  if (onChange_) onChange_();
}

const resoniq::Instrument* Passports::inHand() const { return hand_ && *hand_ < guitars().size() ? &guitars()[*hand_] : nullptr; }

void Passports::take(std::optional<size_t> guitar) {
  stop();
  hand_ = guitar;
  problem_.clear();
  before_.reset();
  if (const auto* now = inHand()) tuning_ = now->tuning;
  services_.prefs.set(kPref, inHand() != nullptr ? inHand()->name : juce::String());
  changed();
}

void Passports::rename(const juce::String& name) {
  if (inHand() == nullptr || name.trim().isEmpty() || inHand()->name == name.trim()) return;
  book_.instruments[*hand_].name = name.trim();
  services_.prefs.set(kPref, name.trim());
  save();
  changed();
}

void Passports::remove() {
  if (inHand() == nullptr) return;
  lost_ = *inHand();
  book_.instruments.erase(book_.instruments.begin() + static_cast<std::ptrdiff_t>(*hand_));
  save();
  take(std::nullopt);
}

void Passports::bringBack() {
  if (!lost_) return;
  auto back = std::move(*lost_);
  lost_.reset();
  keep(std::move(back));
}

void Passports::setTuning(const std::vector<int>& notes) {
  tuning_ = notes;
  changed();
}

// One name, one guitar: measuring it again takes the older one's place.
void Passports::keep(resoniq::Instrument guitar) {
  const auto name = guitar.name;
  size_t at = 0;
  while (at < guitars().size() && !guitars()[at].name.equalsIgnoreCase(name)) ++at;
  if (at < guitars().size()) {
    lost_ = guitars()[at];
    book_.instruments[at] = std::move(guitar);
  } else {
    book_.instruments.push_back(std::move(guitar));
  }
  save();
  take(at);
}

void Passports::save() {
  const auto folder = services_.backend.labFolder();
  auto done = folder.createDirectory();
  if (done.wasOk()) done = book_.save(folder.getChildFile("Guitars.json"));
  if (done.failed()) problem_ = "It could not be saved: " + done.getErrorMessage();
}

// --- Measuring ---------------------------------------------------------------

void Passports::start(const juce::String& name) {
  stop();
  problem_.clear();
  rate_ = station_.sampleRate();
  if (rate_ <= 0) {
    problem_ = "Audio is off. Turn it on in Settings.";
    return changed();
  }
  auto called = name.trim();
  if (called.isEmpty()) {
    const auto taken = [&](const juce::String& n) { return std::any_of(guitars().begin(), guitars().end(), [&](const auto& g) { return g.name.equalsIgnoreCase(n); }); };
    called = "Guitar";
    for (int i = 2; taken(called); ++i) called = "Guitar " + juce::String(i);
  }
  for (auto& c : read_) c.resize(kStep);
  std::array<float*, resoniq::AudioTap::kChannels> into{read_[0].data(), read_[1].data(), read_[2].data(), read_[3].data()};
  while (station_.tap.read(into.data(), kStep) > 0) {}  // from the last time it was on
  lostSamples_ = station_.tap.dropped();
  level_ = -120.0f;
  side_ = 0;
  passport_.start(rate_, called, tuning_);
  station_.tap.setEnabled(true);
  startTimerHz(30);
  changed();
}

void Passports::stop() {
  if (!measuring()) return;
  stopTimer();
  station_.tap.setEnabled(false);
  passport_ = {};
  level_ = -120.0f;
  changed();
}

void Passports::again() {
  passport_.repeatStage();
  changed();
}

void Passports::finish() {
  passport_.finishStrings();
  if (measuring()) timerCallback();
}

void Passports::timerCallback() {
  const auto giveUp = [this](const juce::String& why) {
    stop();
    problem_ = why;
    changed();
  };
  if (std::abs(station_.sampleRate() - rate_) > 0.5) return giveUp("The sample rate changed. Start again.");
  std::array<float*, resoniq::AudioTap::kChannels> into{read_[0].data(), read_[1].data(), read_[2].data(), read_[3].data()};
  float loudest = 0.0f;
  bool any = false;
  for (int n = station_.tap.read(into.data(), kStep); n > 0; n = station_.tap.read(into.data(), kStep)) {
    any = true;
    const auto peakOf = [&](size_t side) {
      const auto range = juce::FloatVectorOperations::findMinAndMax(read_[2 + side].data(), n);
      return std::max(-range.getStart(), range.getEnd());
    };
    // The guitar is on one of the two inputs, or the same on both.
    const float here = peakOf(side_), there = peakOf(1 - side_);
    if (there > 2.0f * here) side_ = 1 - side_;
    loudest = std::max(loudest, std::max(here, there));
    passport_.process(read_[2 + side_].data(), n);
  }
  if (station_.tap.dropped() != lostSamples_) return giveUp("The Mac was too busy to measure that. Start again.");
  if (any) level_ = std::max(-120.0f, juce::Decibels::gainToDecibels(loudest, -120.0f));
  if (passport_.stage() != Stage::done) {
    if (any) changed();
    return;
  }
  auto guitar = passport_.result();
  stopTimer();
  station_.tap.setEnabled(false);
  keep(std::move(guitar));
}

// --- The rig -----------------------------------------------------------------

double Passports::shown(const char* parameter) const {
  const auto* p = services_.backend.parameter(parameter);
  return p != nullptr ? scaleOf(parameter).toDisplay(p->getValue()) : 0.0;
}

void Passports::set(const char* parameter, double value) {
  ParamBinding(services_.backend, parameter).set(static_cast<float>(juce::jlimit(0.0, 1.0, scaleOf(parameter).fromDisplay(value))));
}

std::optional<Passports::Settings> Passports::settings() const {
  const auto* guitar = inHand();
  if (guitar == nullptr) return {};
  Settings s;
  s.wanted = resoniq::apply(*guitar);
  s.inputDb = shown(kInput);
  s.gateDb = shown(kGate);
  if (const auto* on = services_.backend.parameter(kGateOn)) s.gateOn = on->getValue() >= 0.5f;
  s.set = std::abs(s.inputDb - s.wanted.inputGainDb) < 0.05 && std::abs(s.gateDb - s.wanted.gateThresholdDb) < 0.5;
  return s;
}

void Passports::use() {
  const auto now = settings();
  if (!now || now->set) return;
  before_ = Before{now->inputDb, now->gateDb};
  set(kInput, now->wanted.inputGainDb);
  set(kGate, now->wanted.gateThresholdDb);
  changed();
}

void Passports::putBack() {
  if (!before_) return;
  set(kInput, before_->input);
  set(kGate, before_->gate);
  before_.reset();
  changed();
}

}  // namespace t3k::ui
