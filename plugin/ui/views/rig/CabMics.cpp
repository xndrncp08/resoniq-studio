#include "CabMics.h"

#include <array>
#include <cmath>
#include <regex>

#include "../../../include/CabBlend.h"
#include "studio/analysis/PhaseAlign.h"

namespace t3k::ui::cab {

namespace {

constexpr double kRate = 48000.0;
// Long enough for 20 Hz and a room's first answer; the tail of a longer one
// changes nothing that can be seen.
constexpr int kMeasured = 16384;

juce::String plain(const juce::String& words) {
  return " " + words.toLowerCase().replaceCharacters("_-/()[],", "        ") + " ";
}
bool says(const juce::String& plainWords, std::initializer_list<const char*> any) {
  return std::any_of(any.begin(), any.end(), [&](const char* w) { return plainWords.contains(w); });
}

}  // namespace

const std::vector<Named>& namedPlaces() {
  static const std::vector<Named> places{{"Cap", 0.0f}, {"Cap edge", 0.27f}, {"Cone", 0.55f}, {"Cone edge", 0.85f}};
  return places;
}

std::optional<Place> placeFrom(const juce::String& words) {
  const auto text = plain(words);
  Place place;
  // The longest name first: "cap edge" is not the cap.
  if (says(text, {"cap edge", "capedge", "edge of cap", "edge of the cap", "dust cap edge"})) place.across = 0.27f;
  else if (says(text, {"cone edge", "coneedge", "edge of cone", "edge of the cone", "surround", "outer"})) place.across = 0.85f;
  else if (says(text, {" cap ", "dustcap", " centre ", " center ", " on axis ", " bullseye "})) place.across = 0.0f;
  else if (says(text, {" cone ", " mid cone ", " halfway "})) place.across = 0.55f;
  else if (says(text, {" edge "})) place.across = 0.85f;
  else return std::nullopt;

  // A distance needs its unit, and an inch figure of a mic's size: 12" is the speaker.
  static const std::regex figure(R"((\d+(?:\.\d+)?)\s*(cm|mm|inches|inch|in|"|''))");
  std::smatch match;
  const auto source = text.toStdString();
  if (std::regex_search(source, match, figure)) {
    const float value = static_cast<float>(std::stod(match[1].str()));
    const auto unit = match[2].str();
    const float cm = unit == "cm" ? value : unit == "mm" ? value / 10.0f : value * 2.54f;
    if (unit == "cm" || unit == "mm" || value <= 8.0f) place.cm = juce::jlimit(0.0f, 100.0f, cm);
  }
  return place;
}

const ToneModelRef* recordingOf(const CabMicState& mic, int ownModel) {
  for (const auto& m : mic.tone.models)
    if (m.id == ownModel) return &m;
  return mic.tone.models.empty() ? nullptr : &mic.tone.models.front();
}

std::optional<Place> placeOf(const CabMicState& mic, int ownModel) {
  if (mic.position.isNotEmpty()) return placeFrom(mic.position);
  const auto* recording = recordingOf(mic, ownModel);
  if (const auto place = recording != nullptr ? placeFrom(recording->name) : std::nullopt) return place;
  return placeFrom(mic.tone.title);
}

juce::String wordsFor(const Place& place) {
  const auto& all = namedPlaces();
  const auto nearest = std::min_element(all.begin(), all.end(), [&](const Named& a, const Named& b) {
    return std::abs(a.across - place.across) < std::abs(b.across - place.across);
  });
  return nearest->name + (place.cm ? " " + juce::String(juce::roundToInt(*place.cm)) + " cm" : juce::String());
}

juce::String shotFor(const CabMicState& mic, int ownModel) {
  const auto* recording = recordingOf(mic, ownModel);
  const auto text = plain(mic.name + " " + (recording != nullptr ? recording->name : juce::String()) + " " + mic.tone.title);
  if (says(text, {"ribbon", "r121", "r 121", " 121 ", "r10 ", " 160 ", "m160", "4038"})) return "mic-ribbon";
  if (says(text, {"condenser", " 414", "c414", "u87", " 87 ", "u47", "u67", " 67 ", "km184", "km84", "4050", "4047", "tube mic"}))
    return "mic-condenser";
  return "mic-dynamic";
}

juce::String nameOf(const CabMicState& mic, int ownModel) {
  if (mic.name.isNotEmpty()) return mic.name;
  const auto* recording = recordingOf(mic, ownModel);
  if (recording != nullptr && recording->name.isNotEmpty()) return recording->name;
  return mic.tone.title;
}

// Measuring
struct Recordings {
  std::vector<std::optional<cab_blend::Ir>> irs;
};

std::shared_ptr<const Recordings> measure(std::vector<juce::AudioBuffer<float>> buffers) {
  auto out = std::make_shared<Recordings>();
  for (auto& samples : buffers) {
    if (samples.getNumSamples() == 0) {
      out->irs.emplace_back();
      continue;
    }
    cab_blend::Ir ir;
    ir.unitGain = cab_blend::unitEnergyGain(samples, kRate);
    ir.sampleRate = kRate;
    ir.samples = std::move(samples);
    ir.samples.setSize(ir.samples.getNumChannels(), std::min(kMeasured, ir.samples.getNumSamples()), true, false, false);
    out->irs.push_back(std::move(ir));
  }
  return out;
}

namespace {

cab_blend::Mic settings(const CabMicState& mic) {
  cab_blend::Mic m;
  m.levelDb = static_cast<float>(mic.level);
  m.pan = static_cast<float>(mic.pan);
  m.delayMs = static_cast<float>(mic.delay);
  m.lowCutHz = static_cast<float>(mic.lowCut);
  m.highCutHz = static_cast<float>(mic.highCut);
  m.invert = mic.invert;
  m.on = mic.on;
  m.solo = mic.solo;
  return m;
}

// dB at Response's frequencies, over a sixth of an octave, both sides together.
std::vector<float> curve(const cab_blend::Kernels& kernels) {
  const auto& kernel = kernels.stereo.getNumSamples() > 0 ? kernels.stereo : kernels.mono;
  if (kernel.getNumSamples() == 0 || kernel.getMagnitude(0, kernel.getNumSamples()) < 1.0e-6f) return {};
  const int order = std::max(15, resoniq::orderHolding(kernel.getNumSamples()));
  const double binHz = kRate / static_cast<double>(1 << order);
  std::vector<double> power(static_cast<size_t>(1 << (order - 1)) + 1, 0.0);
  for (int c = 0; c < kernel.getNumChannels(); ++c) {
    const auto bins = resoniq::transform(kernel.getReadPointer(c), kernel.getNumSamples(), order);
    for (size_t i = 0; i < std::min(power.size(), bins.size()); ++i) power[i] += static_cast<double>(std::norm(bins[i])) / kernel.getNumChannels();
  }
  std::vector<float> out(Response::kPoints);
  const double half = std::exp2(1.0 / 12.0);
  for (int p = 0; p < Response::kPoints; ++p) {
    const double hz = Response::kLow * std::pow(Response::kHigh / Response::kLow, p / (Response::kPoints - 1.0));
    const auto from = static_cast<size_t>(std::max(1.0, std::floor(hz / half / binHz)));
    const auto to = std::min(power.size() - 1, static_cast<size_t>(std::ceil(hz * half / binHz)));
    double sum = 0;
    for (size_t i = from; i <= to; ++i) sum += power[i];
    out[static_cast<size_t>(p)] = resoniq::powerToDb(sum / static_cast<double>(to - from + 1));
  }
  return out;
}

}  // namespace

Response respond(const Recordings& recordings, const std::vector<CabMicState>& mics) {
  Response out;
  const size_t count = std::min(mics.size(), recordings.irs.size());
  std::vector<cab_blend::Mic> all;
  std::vector<std::optional<cab_blend::Ir>> irs(recordings.irs.begin(), recordings.irs.begin() + static_cast<std::ptrdiff_t>(count));
  for (size_t i = 0; i < count; ++i) all.push_back(settings(mics[i]));
  out.sum = curve(cab_blend::blend(all, irs));

  const bool soloed = std::any_of(all.begin(), all.end(), [](const auto& m) { return m.solo; });
  for (size_t i = 0; i < count; ++i) {
    // Alone in the blend, it gives its share.
    const bool heard = irs[i].has_value() && all[i].on && (!soloed || all[i].solo);
    out.mics.push_back(heard ? curve(cab_blend::blend({all[i]}, {irs[i]})) : std::vector<float>());
  }
  if (!out.sum.empty()) {
    const float top = *std::max_element(out.sum.begin(), out.sum.end());
    for (auto& v : out.sum) v -= top;
    for (auto& mic : out.mics)
      for (auto& v : mic) v -= top;
  }
  return out;
}

Alignment align(const Recordings& recordings, const std::vector<CabMicState>& mics) {
  const size_t count = std::min(mics.size(), recordings.irs.size());
  std::vector<std::vector<float>> signals;
  std::vector<size_t> which;
  for (size_t i = 0; i < count; ++i) {
    if (!recordings.irs[i] || !mics[i].on) continue;
    // Through its own cuts, which turn the phase too, but where it was
    // recorded: the rest are there, unheard, for the start they all share.
    std::vector<cab_blend::Mic> alone(recordings.irs.size());
    for (auto& mic : alone) mic.on = false;
    alone[i].on = true;
    alone[i].lowCutHz = static_cast<float>(mics[i].lowCut);
    alone[i].highCutHz = static_cast<float>(mics[i].highCut);
    const auto kernel = cab_blend::blend(alone, recordings.irs).mono;
    if (kernel.getNumSamples() == 0) continue;
    signals.emplace_back(kernel.getReadPointer(0), kernel.getReadPointer(0) + kernel.getNumSamples());
    which.push_back(i);
  }
  if (which.size() < 2) return {{}, "Aligning takes two microphones that are on"};

  const auto found = resoniq::alignPhase(signals, kRate);
  Alignment out;
  for (const auto& mic : mics) out.moves.push_back({mic.delay, mic.invert});
  double earliest = 0;
  for (size_t i = 0; i < found.size(); ++i) {
    if (!found[i].valid) return {{}, found[i].problem};
    earliest = std::min(earliest, found[i].delaySamples);
  }
  for (size_t i = 0; i < found.size(); ++i) {
    const double ms = (found[i].delaySamples - earliest) / kRate * 1000.0;
    out.moves[which[i]] = {std::min(50.0, std::round(ms * 1000.0) / 1000.0), found[i].invert};
    if (found[i].warning.isNotEmpty()) out.problem = found[i].warning;
  }
  return out;
}

// Scales
namespace {
KnobScale make(std::function<double(double)> to, std::function<double(double)> from, std::function<juce::String(double)> format, int decimals) {
  KnobScale s;
  s.toDisplay = to;
  s.fromDisplay = std::move(from);
  s.format = std::move(format);
  s.editText = [to, decimals](double n) { return labels::toFixed(to(n), decimals); };
  return s;
}
juce::String hz(double v) { return v >= 1000.0 ? labels::toFixed(v / 1000.0, 1) + " kHz" : juce::String(juce::roundToInt(v)) + " Hz"; }
}  // namespace

const KnobScale& levelDb() {
  constexpr double kUnity = 0.75, kBend = 1.6;
  static const auto to = [](double n) {
    return n >= kUnity ? (n - kUnity) / (1.0 - kUnity) * 12.0 : -60.0 * std::pow(1.0 - n / kUnity, kBend);
  };
  static const auto from = [](double db) {
    return db >= 0 ? kUnity + std::min(db, 12.0) / 12.0 * (1.0 - kUnity) : kUnity * (1.0 - std::pow(std::min(1.0, db / -60.0), 1.0 / kBend));
  };
  static const auto s = make(to, from, [](double n) { return labels::toFixed(to(n), 1) + " dB"; }, 1);
  return s;
}

const KnobScale& delayMs() {
  static const auto to = [](double n) { return 50.0 * n * n * n; };
  static const auto s = make(to, [](double ms) { return std::cbrt(juce::jlimit(0.0, 1.0, ms / 50.0)); },
                             [](double n) { return labels::toFixed(to(n), 2) + " ms  " + distance(to(n)); }, 2);
  return s;
}

juce::String distance(double ms) {
  const double cm = ms * kCmPerMs;
  return cm >= 100.0 ? labels::toFixed(cm / 100.0, 1) + " m" : labels::toFixed(cm, cm < 10.0 ? 1 : 0) + " cm";
}

const KnobScale& pan() {
  static const auto to = [](double n) { return (n - 0.5) * 200.0; };
  static const auto s = make(to, [](double d) { return 0.5 + d / 200.0; },
                             [](double n) {
                               const int amount = juce::roundToInt(to(n));
                               return amount == 0 ? juce::String("C") : juce::String(std::abs(amount)) + (amount < 0 ? "L" : "R");
                             },
                             0);
  return s;
}

namespace {
// The first (or last) hundredth of the travel is off, which the engine keeps as 0 Hz.
constexpr double kOff = 0.01;
KnobScale cut(double low, double high, bool offAtStart) {
  const auto to = [=](double n) {
    if (offAtStart ? n < kOff : n > 1.0 - kOff) return 0.0;
    const double t = offAtStart ? (n - kOff) / (1.0 - kOff) : n / (1.0 - kOff);
    return low * std::pow(high / low, juce::jlimit(0.0, 1.0, t));
  };
  const auto from = [=](double v) {
    if (v <= 0.0) return offAtStart ? 0.0 : 1.0;
    const double t = std::log(juce::jlimit(low, high, v) / low) / std::log(high / low);
    return offAtStart ? kOff + t * (1.0 - kOff) : t * (1.0 - kOff);
  };
  return make(to, from, [=](double n) { return to(n) <= 0.0 ? juce::String("Off") : hz(to(n)); }, 0);
}
}  // namespace

const KnobScale& lowCutHz() {
  static const auto s = cut(20, 2000, true);
  return s;
}
const KnobScale& highCutHz() {
  static const auto s = cut(500, 20000, false);
  return s;
}

}  // namespace t3k::ui::cab
