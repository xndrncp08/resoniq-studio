#include "studio/analysis/GuitarPassport.h"

namespace resoniq {

namespace {

constexpr double kSilenceSeconds = 3.0, kPlayingSeconds = 5.0, kSettleSeconds = 1.0;
constexpr int kReadingsPerString = 6;

juce::String text(double v) { return juce::String(v, 1); }

double noteHz(int note) { return 440.0 * std::exp2((note - 69) / 12.0); }

float medianOf(std::vector<float> v) {
  const auto middle = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), middle, v.end());
  return *middle;
}

float rmsDb(const std::vector<float>& x) { return std::max(-120.0f, powerToDb(acPower(x.data(), x.size()))); }

float peakDb(const std::vector<float>& x) {
  float peak = 0.0f;
  for (const float v : x) peak = std::max(peak, std::abs(v));
  return std::max(-120.0f, gainToDb(peak));
}

// Average spectrum of a stretch; `size` samples at a time, half overlapped.
std::vector<float> averageSpectrum(PowerSpectrum& spectrum, const std::vector<float>& x) {
  std::vector<float> power(static_cast<std::size_t>(spectrum.bins())), sum(power.size());
  int count = 0;
  for (std::size_t i = 0; i + static_cast<std::size_t>(spectrum.size()) <= x.size(); i += static_cast<std::size_t>(spectrum.size() / 2), ++count) {
    spectrum.compute(x.data() + i, power.data());
    for (std::size_t k = 0; k < sum.size(); ++k) sum[k] += power[k];
  }
  for (auto& p : sum) p /= static_cast<float>(std::max(1, count));
  return sum;
}

// The stretch B and the true pitch from the partials: (f(n) / n)^2 is a
// straight line over n^2. Empty when the line does not fit well.
struct Stretch { double b, firstHz; };
std::optional<Stretch> stretchOf(const Harmonics& h) {
  double n = 0.0, sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
  std::vector<std::pair<double, double>> points;
  for (int i = 0; i < std::min(h.count, 12); ++i) {
    if (h.db[static_cast<std::size_t>(i)] < -45.0f) continue;
    const double order = i + 1, x = order * order, ratio = h.hz[static_cast<std::size_t>(i)] / order / h.fundamentalHz, y = ratio * ratio;
    points.push_back({x, y});
    n += 1.0; sx += x; sy += y; sxx += x * x; sxy += x * y;
  }
  if (n < 6.0) return {};
  const double spread = sxx - sx * sx / n, slope = (sxy - sx * sy / n) / spread, base = (sy - slope * sx) / n;
  double miss = 0.0;
  for (const auto& [x, y] : points) miss += std::pow(y - base - slope * x, 2.0);
  const double error = std::sqrt(miss / (n - 2.0) / spread);  // standard error of the slope
  if (base <= 0.0 || error > 0.2 * std::abs(slope) + 2e-6) return {};
  return Stretch{std::max(0.0, slope / base), h.fundamentalHz * std::sqrt(std::max(0.0, base + slope))};
}

}  // namespace

PassportSettings apply(const Instrument& i, float targetPeakDb) {
  PassportSettings s;
  s.inputGainDb = std::clamp(targetPeakDb - i.hardPeakDb, -24.0f, 24.0f);
  s.peakDb = i.hardPeakDb + s.inputGainDb;
  if (std::abs(s.peakDb - targetPeakDb) > 0.1f)
    s.warnings.add("Hard playing peaks at " + text(i.hardPeakDb) + " dBFS, too far from " + text(targetPeakDb) +
                   " for the input gain alone. Change the gain on the interface and calibrate again");
  // Measured before the gain, used after it.
  const float open = i.noisePeakDb + 6.0f, ceiling = i.softRmsDb - 6.0f;
  if (open > ceiling)
    s.warnings.add("The noise at rest peaks at " + text(i.noisePeakDb) + " dBFS, only " + text(i.softRmsDb - i.noisePeakDb) +
                   " dB under soft playing. A gate will either let noise through or cut quiet notes");
  s.gateThresholdDb = std::clamp((open > ceiling ? 0.5f * (i.noisePeakDb + i.softRmsDb) : open) + s.inputGainDb, -100.0f, 0.0f);
  if (i.humHz > 0 && i.humDb > i.noiseDb - 3.0f && i.humDb > -75.0f)
    s.warnings.add("Most of the noise is " + juce::String(i.humHz) + " Hz mains hum at " + text(i.humDb) +
                   " dBFS. Turning away from power supplies and screens may lower it");
  return s;
}

void GuitarPassport::start(double sampleRate, const juce::String& name, const std::vector<int>& tuning) {
  rate = sampleRate;
  instrument = {};
  instrument.name = name;
  instrument.tuning = tuning;
  blockLength = static_cast<int>(std::lround(rate / 10.0));
  spectrum = std::make_unique<PowerSpectrum>(PowerSpectrum::orderFor(rate));
  power.assign(static_cast<std::size_t>(spectrum->bins()), 0.0f);
  scratch.assign(static_cast<std::size_t>(spectrum->size() / 4 + 1), 0.0f);
  heard.assign(tuning.size(), {});
  complaint.clear();
  enter(Stage::silence);
}

void GuitarPassport::enter(Stage stage) {
  now = stage;
  block.clear();
  take.clear();
  levels.clear();
  peaks.clear();
  history.clear();
  steady = 0;
  ringingNow = -1;
  lastHz = 0.0f;
  // The player is still finishing what the last stage asked for.
  settling = static_cast<int>(std::lround(kSettleSeconds * 10.0));
}

void GuitarPassport::fail(const juce::String& why) {
  enter(now);
  complaint = why;
}

void GuitarPassport::repeatStage() {
  if (now == Stage::idle || now == Stage::done) return;
  if (now == Stage::strings) heard.assign(instrument.tuning.size(), {});
  complaint.clear();
  enter(now);
}

float GuitarPassport::progress() const noexcept {
  const auto share = [this](double seconds) { return static_cast<float>(std::min(1.0, static_cast<double>(levels.size()) / (10.0 * seconds))); };
  switch (now) {
    case Stage::idle: return 0.0f;
    case Stage::silence: return share(kSilenceSeconds);
    case Stage::soft:
    case Stage::hard: return share(kPlayingSeconds);
    case Stage::strings: {
      std::size_t readings = 0;
      for (const auto& h : heard) readings += std::min<std::size_t>(h.hz.size(), kReadingsPerString);
      return heard.empty() ? 1.0f : static_cast<float>(readings) / static_cast<float>(heard.size() * kReadingsPerString);
    }
    case Stage::done: break;
  }
  return 1.0f;
}

float GuitarPassport::heardOf(std::size_t string) const noexcept {
  return string < heard.size() ? std::min(1.0f, static_cast<float>(heard[string].hz.size()) / kReadingsPerString) : 0.0f;
}

juce::StringArray GuitarPassport::remainingStrings() const {
  juce::StringArray out;
  for (std::size_t i = 0; i < heard.size(); ++i)
    if (heard[i].hz.size() < kReadingsPerString) out.add(juce::MidiMessage::getMidiNoteName(instrument.tuning[i], true, true, 4));
  return out;
}

void GuitarPassport::process(const float* input, int numSamples) {
  for (int i = 0; i < numSamples && now != Stage::idle && now != Stage::done && complaint.isEmpty(); ++i) {
    block.push_back(std::isfinite(input[i]) ? input[i] : 0.0f);
    if (static_cast<int>(block.size()) == blockLength) endBlock();
  }
}

void GuitarPassport::endBlock() {
  const auto x = std::exchange(block, {});
  block.reserve(static_cast<std::size_t>(blockLength));
  if (settling > 0) {
    --settling;
    return;
  }
  const float level = rmsDb(x), peak = peakDb(x);
  if (now == Stage::silence) {
    take.insert(take.end(), x.begin(), x.end());
    levels.push_back(level);
    if (static_cast<double>(levels.size()) >= 10.0 * kSilenceSeconds) finishSilence();
    return;
  }
  // From here on only what stands clear of the noise is playing.
  if (level < std::max(instrument.noiseDb + 12.0f, -70.0f)) {
    ringingNow = -1;
    return;
  }
  if (now == Stage::strings) {
    history.insert(history.end(), x.begin(), x.end());
    const auto size = static_cast<std::size_t>(spectrum->size());
    if (history.size() > size) history.erase(history.begin(), history.end() - static_cast<std::ptrdiff_t>(size));
    if (history.size() == size) hearString();
    return;
  }
  take.insert(take.end(), x.begin(), x.end());
  levels.push_back(level);
  peaks.push_back(peak);
  if (static_cast<double>(levels.size()) >= 10.0 * kPlayingSeconds) finishPlaying();
}

void GuitarPassport::finishSilence() {
  const float usual = medianOf(levels), loudest = *std::max_element(levels.begin(), levels.end());
  if (usual > -35.0f) return fail("The input was at " + text(usual) + " dBFS, which is too loud to be silence. Mute the strings and try again");
  if (loudest > std::max(usual, -90.0f) + 12.0f)
    return fail("Something sounded " + text(loudest - usual) + " dB above the rest. Mute the strings and keep still");
  instrument.noiseDb = usual;

  const auto spectrumAtRest = averageSpectrum(*spectrum, take);
  const double binHz = rate / spectrum->size();
  const int bins = spectrum->bins();
  for (const int mains : {50, 60}) {
    // Hum is a comb: count harmonics that stand 10 dB above what is beside
    // them. One alone may be anything.
    double hum = 0.0;
    int clear = 0;
    for (int h = 1; h <= 8; ++h) {
      const double hz = mains * h, here = bandPower(spectrumAtRest.data(), bins, binHz, hz - 1.5 * binHz, hz + 1.5 * binHz);
      const double beside = bandPower(spectrumAtRest.data(), bins, binHz, hz - 4.0 * binHz, hz - 2.5 * binHz) +
                            bandPower(spectrumAtRest.data(), bins, binHz, hz + 2.5 * binHz, hz + 4.0 * binHz);
      if (here > 10.0 * beside && here > 1e-12) {
        ++clear;
        hum += here;
      }
    }
    if (clear >= 2 && powerToDb(hum) > instrument.humDb) {
      instrument.humHz = mains;
      instrument.humDb = powerToDb(hum);
    }
  }

  // What the rig's gate would hear, through the same two filters as its
  // detector (NoiseGate.h): 12 dB/oct below 80 Hz, 6 dB/oct above 5 kHz.
  juce::AudioBuffer<float> gate(1, static_cast<int>(take.size()));
  gate.copyFrom(0, 0, take.data(), gate.getNumSamples());
  EqBands range{};
  range[0] = {EqBand::Type::lowCut, 80.0f, 0.0f, 0.7071f};
  applyEq(range, gate, rate);
  const float step = 1.0f - std::exp(-juce::MathConstants<float>::twoPi * static_cast<float>(5000.0 / rate));
  float low = 0.0f, highest = 0.0f;
  for (int i = 0; i < gate.getNumSamples(); ++i) {
    low += step * (gate.getSample(0, i) - low);
    if (i >= blockLength) highest = std::max(highest, std::abs(low));  // once the filters have settled
  }
  instrument.noisePeakDb = std::max(-120.0f, gainToDb(highest));
  enter(Stage::soft);
}

void GuitarPassport::finishPlaying() {
  const float level = medianOf(levels), peak = *std::max_element(peaks.begin(), peaks.end());
  if (peak > -0.1f) return fail("The interface clipped at " + text(peak) + " dBFS. Turn its input gain down and play this part again");
  if (now == Stage::soft) {
    instrument.softRmsDb = level;
    instrument.softPeakDb = peak;
    return enter(Stage::hard);
  }
  if (level < instrument.softRmsDb + 3.0f)
    return fail("That was only " + text(level - instrument.softRmsDb) + " dB louder than your soft playing. Dig in as hard as you would on stage");
  instrument.hardRmsDb = level;
  instrument.hardPeakDb = peak;
  instrument.dynamicRangeDb = level - instrument.softRmsDb;
  const auto thirds = thirdPowers(averageSpectrum(*spectrum, take).data(), spectrum->bins(), rate / spectrum->size());
  double weight = 0.0, octaves = 0.0;
  for (int b = thirdAt(60.0); b <= thirdAt(12000.0); ++b) {
    weight += thirds[static_cast<std::size_t>(b)];
    octaves += thirds[static_cast<std::size_t>(b)] * std::log2(thirdHz(b));
  }
  instrument.brightnessHz = weight > 0.0 ? static_cast<float>(std::exp2(octaves / weight)) : 0.0f;
  enter(instrument.tuning.empty() ? Stage::done : Stage::strings);
}

void GuitarPassport::hearString() {
  spectrum->compute(history.data(), power.data());
  const auto h = findHarmonics(*spectrum, power.data(), rate, scratch.data());
  if (h.fundamentalHz <= 0.0f || h.clarity < 0.93f) {
    steady = 0;
    ringingNow = -1;
    return;
  }
  const auto stretch = stretchOf(h);
  const auto hz = static_cast<float>(stretch ? stretch->firstHz : static_cast<double>(h.fundamentalHz));
  // The window may still hold the end of the last string, or a bend.
  steady = lastHz > 0.0f && std::abs(1200.0f * std::log2(hz / lastHz)) < 8.0f ? steady + 1 : 0;
  lastHz = hz;
  if (steady < 2) return;

  std::size_t nearest = 0;
  double away = 1e9;
  for (std::size_t i = 0; i < heard.size(); ++i)
    if (const double cents = std::abs(1200.0 * std::log2(hz / noteHz(instrument.tuning[i]))); cents < away) {
      away = cents;
      nearest = i;
    }
  ringingNow = away > 150.0 ? -1 : static_cast<int>(nearest);
  if (ringingNow < 0) return;  // a fretted note, or not this tuning
  auto& string = heard[nearest];
  if (string.hz.size() < kReadingsPerString) {
    string.hz.push_back(hz);
    if (stretch) string.stretch.push_back(static_cast<float>(stretch->b));
  }
  if (std::all_of(heard.begin(), heard.end(), [](const Heard& s) { return s.hz.size() >= kReadingsPerString; })) finishStrings();
}

void GuitarPassport::finishStrings() {
  if (now != Stage::strings) return;
  instrument.strings.clear();
  for (std::size_t i = 0; i < heard.size(); ++i) {
    if (heard[i].hz.size() < kReadingsPerString) continue;
    Instrument::String s;
    s.note = instrument.tuning[i];
    s.hz = medianOf(heard[i].hz);
    s.cents = static_cast<float>(1200.0 * std::log2(s.hz / noteHz(s.note)));
    if (heard[i].stretch.size() * 2 > heard[i].hz.size()) s.inharmonicity = medianOf(heard[i].stretch);
    instrument.strings.push_back(s);
  }
  enter(Stage::done);
}

juce::Result PassportBook::save(const juce::File& file) const {
  auto data = editable(root);
  juce::Array<juce::var> list;
  for (const auto& i : instruments) {
    auto entry = editable(i.saved);
    auto* o = entry.getDynamicObject();
    juce::Array<juce::var> tuning, strings;
    for (const int note : i.tuning) tuning.add(note);
    for (const auto& s : i.strings) {
      auto* string = new juce::DynamicObject();
      string->setProperty("note", s.note);
      string->setProperty("hz", s.hz);
      string->setProperty("cents", s.cents);
      if (s.inharmonicity) string->setProperty("inharmonicity", *s.inharmonicity);
      strings.add(juce::var(string));
    }
    o->setProperty("name", i.name);
    o->setProperty("tuning", tuning);
    o->setProperty("noiseDb", i.noiseDb);
    o->setProperty("noisePeakDb", i.noisePeakDb);
    o->setProperty("humHz", i.humHz);
    o->setProperty("humDb", i.humDb);
    o->setProperty("softRmsDb", i.softRmsDb);
    o->setProperty("softPeakDb", i.softPeakDb);
    o->setProperty("hardRmsDb", i.hardRmsDb);
    o->setProperty("hardPeakDb", i.hardPeakDb);
    o->setProperty("dynamicRangeDb", i.dynamicRangeDb);
    o->setProperty("brightnessHz", i.brightnessHz);
    o->setProperty("strings", strings);
    list.add(entry);
  }
  data.getDynamicObject()->setProperty("version", 1);
  data.getDynamicObject()->setProperty("instruments", list);
  return writeJson(file, data);
}

juce::Result PassportBook::load(const juce::File& file) {
  juce::var data;
  if (const auto result = readJson(file, data); result.failed()) return result;
  const auto* list = data["instruments"].getArray();
  if (list == nullptr) return juce::Result::fail(file.getFileName() + " holds no instruments");
  std::vector<Instrument> read;
  for (const auto& entry : *list) {
    Instrument i;
    i.saved = entry;
    i.name = entry["name"].toString();
    bool whole = entry.isObject();
    const auto number = [&](const juce::var& from, const char* key) {
      const auto v = from[key];
      const auto x = static_cast<float>(static_cast<double>(v));
      whole = whole && (v.isDouble() || v.isInt() || v.isInt64()) && std::isfinite(x);
      return x;
    };
    i.tuning.clear();
    if (const auto* tuning = entry["tuning"].getArray())
      for (const auto& note : *tuning) i.tuning.push_back(static_cast<int>(note));
    i.noiseDb = number(entry, "noiseDb");
    i.noisePeakDb = number(entry, "noisePeakDb");
    i.humHz = juce::roundToInt(number(entry, "humHz"));
    i.humDb = number(entry, "humDb");
    i.softRmsDb = number(entry, "softRmsDb");
    i.softPeakDb = number(entry, "softPeakDb");
    i.hardRmsDb = number(entry, "hardRmsDb");
    i.hardPeakDb = number(entry, "hardPeakDb");
    i.dynamicRangeDb = number(entry, "dynamicRangeDb");
    i.brightnessHz = number(entry, "brightnessHz");
    if (const auto* strings = entry["strings"].getArray())
      for (const auto& s : *strings) {
        Instrument::String string{juce::roundToInt(number(s, "note")), number(s, "hz"), number(s, "cents"), {}};
        if (s.hasProperty("inharmonicity")) string.inharmonicity = number(s, "inharmonicity");
        i.strings.push_back(string);
      }
    // A gain or gate set from a broken number could be loud: refuse it all.
    if (!whole) return juce::Result::fail(file.getFileName() + " is damaged: " + (i.name.isEmpty() ? "an instrument" : i.name) + " is incomplete");
    read.push_back(std::move(i));
  }
  instruments = std::move(read);
  root = data;
  return juce::Result::ok();
}

}  // namespace resoniq
