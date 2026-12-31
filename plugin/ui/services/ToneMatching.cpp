#include "ToneMatching.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <numeric>

#include "Services.h"
#include "core/EqMath.h"
#include "core/KnobScale.h"

namespace t3k::ui {

namespace {

using Target = resoniq::ToneSuggestion::Target;
constexpr double kGuess = 0.3;      // a suggestion under this is not switched on by itself
constexpr double kPartSeconds = 30.0;
constexpr int kPeaks = 900;
constexpr const char* kSoundParams[] = {"inputLevel", "outputLevel", "toneEqEnabled", "toneBass", "toneMid", "toneTreble", "gateEnabled", "gateThreshold",
                                        "gateRelease", "gateHold", "gateRange", "spreadEnabled", "alignEnabled", "pitchEnabled", "pitchSemitones",
                                        "calibrateInput", "inputCalibrationLevel", "targetLoudness", "chainSoloLeft", "chainSoloRight"};

juce::String signedText(double v) {
  const auto text = juce::String(std::abs(v), 1);
  return (v < 0 ? juce::String::fromUTF8("\xe2\x88\x92") : "+") + text;
}
juce::String hertz(double hz) { return hz < 1000.0 ? juce::String(juce::roundToInt(hz)) + " Hz" : juce::String(hz / 1000.0, 1) + " kHz"; }

std::optional<float> distance(const resoniq::ToneMatchResult& r) {
  if (!r.enoughSignal) return {};
  double sum = 0, weight = 0;
  for (size_t i = 0; i < r.differenceDb.size(); ++i) {
    sum += r.bandConfidence[i] * r.differenceDb[i] * r.differenceDb[i];
    weight += r.bandConfidence[i];
  }
  return weight > 0.5 ? std::optional<float>(static_cast<float>(std::sqrt(sum / weight))) : std::nullopt;
}

std::unique_ptr<juce::AudioFormatReader> readerFor(const juce::File& file) {
  juce::AudioFormatManager formats;
  formats.registerBasicFormats();
  return std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(file));
}

const EqBand* bandOf(const ChainItem* block, size_t i) { return block != nullptr && i < block->params.eq.bands.size() ? &block->params.eq.bands[i] : nullptr; }

}  // namespace

resoniq::EqBand toStudio(const EqBand& b) {
  return {static_cast<resoniq::EqBand::Type>(b.type), static_cast<float>(b.freqHz), static_cast<float>(b.gainDb), static_cast<float>(b.q)};
}
EqBand toUi(const resoniq::EqBand& b) { return {static_cast<EqBandType>(b.type), b.hz, b.gainDb, b.q}; }
static_assert(static_cast<int>(resoniq::EqBand::Type::highCut) == static_cast<int>(EqBandType::highcut));

ToneMatching::ToneMatching(Services& services) : services_(services) {}
ToneMatching::~ToneMatching() { play({}); }

// --- Watching the rig --------------------------------------------------------

juce::String ToneMatching::rigNow() const {
  const auto& chain = services_.chain.state();
  juce::String s;
  s << (chain.stereoEnabled ? "2" : "1") << (chain.branch ? "b" : "") << (chain.merge ? (chain.merge->mono ? "m" : "s") : "") << static_cast<int>(chain.inputMode);
  for (const auto* b : chain.toneBlocks()) {
    const auto& p = b->params;
    s << '|' << juce::String(b->blockId) << ' ' << b->tone.id << ' ' << b->activeModelId << ' ' << (b->loaded ? 1 : 0) << (p.enabled ? 1 : 0) << (p.normalize ? 1 : 0)
      << ' ' << juce::String(p.inputGain, 4) << ' ' << juce::String(p.outputGain, 4) << ' ' << juce::String(p.mix, 4) << ' ' << juce::String(p.slimSize, 1) << (p.eq.enabled ? 1 : 0)
      << (p.eq.pre ? 1 : 0);
    for (const auto& band : p.eq.bands) s << ' ' << static_cast<int>(band.type) << ',' << juce::String(band.freqHz, 1) << ',' << juce::String(band.gainDb, 2) << ',' << juce::String(band.q, 2);
    if (b->fx)
      for (const float v : b->fx->values) s << ' ' << juce::String(v, 3);
  }
  for (const auto* id : kSoundParams)
    if (const auto* p = services_.backend.parameter(id)) s << ';' << juce::String(p->getValue(), 4);
  return s;
}

void ToneMatching::attend(std::function<void()> onChange) {
  onChange_ = std::move(onChange);
  seen_ = rigNow();
  startTimer(300);
  if (!phrase_.empty() && reference_ && (measured_ != seen_ || !result_) && !work_.busy() && problem_.isEmpty()) measure();
}

void ToneMatching::leave() {
  stopTimer();
  onChange_ = nullptr;
  play({});
  if (work_.busy()) measured_ = {};  // again next time
  work_.cancel();
  waiting_ = false;
}

void ToneMatching::timerCallback() {
  if (voice_ && !services_.studio.workstation().comparison.isPlaying()) {
    voice_.reset();
    changed();
  }
  const auto now = rigNow();
  // Someone turned something else: with and without no longer mean anything.
  if (applied_ && now != (after_ ? afterMoves_ : beforeMoves_) && now == seen_) {
    applied_ = false;
    before_.reset();
    measured_ = {};
    changed();
  }
  // Measured once it has been left alone for a moment.
  if (now != seen_) {
    seen_ = now;
    if (!waiting_ && reference_ && !phrase_.empty()) {
      waiting_ = true;
      changed();
    }
    return;
  }
  if (waiting_ || (now != measured_ && !work_.busy() && !reading_.busy() && reference_ && !phrase_.empty() && problem_.isEmpty())) {
    waiting_ = false;
    if (now != measured_) measure();
    else changed();
  }
}

// --- The reference -----------------------------------------------------------

void ToneMatching::openReference(const juce::File& file) {
  problem_.clear();
  play({});
  Reference opened;
  opened.file = file;
  opened.name = file.getFileNameWithoutExtension();
  reading_.run([this, opened](Background::Job& job) mutable -> Background::Finish {
    const auto refused = [this, name = opened.file.getFileName()](const char* why) -> Background::Finish {
      return [this, text = name + why] {
        problem_ = text;
        changed();
      };
    };
    const auto reader = readerFor(opened.file);
    if (reader == nullptr || reader->sampleRate <= 0) return refused(" could not be read as audio.");
    opened.seconds = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
    if (opened.seconds < Phrase::kLeastSeconds) return refused(" is too short to compare with.");
    // The picture of the whole file, and with it the loudest half minute.
    opened.peaks.assign(kPeaks, 0.0f);
    std::vector<double> energy(kPeaks, 0.0);
    juce::AudioBuffer<float> block(2, 1 << 15);
    for (juce::int64 at = 0; at < reader->lengthInSamples; at += block.getNumSamples()) {
      if (job.stop) return {};
      job.progress = static_cast<float>(at) / static_cast<float>(reader->lengthInSamples);
      block.clear();
      const int n = static_cast<int>(std::min<juce::int64>(block.getNumSamples(), reader->lengthInSamples - at));
      reader->read(&block, 0, n, at, true, true);
      for (int i = 0; i < n; ++i) {
        const auto k = static_cast<size_t>((at + i) * kPeaks / reader->lengthInSamples);
        const float v = std::max(std::abs(block.getSample(0, i)), std::abs(block.getSample(1, i)));
        opened.peaks[k] = std::max(opened.peaks[k], v);
        energy[k] += v * v;
      }
    }
    opened.part = {0.0, opened.seconds};
    if (opened.seconds > kMostSeconds) {
      const auto wide = static_cast<size_t>(std::max(1.0, kPeaks * kPartSeconds / opened.seconds));
      size_t best = 0;
      double sum = std::accumulate(energy.begin(), energy.begin() + static_cast<std::ptrdiff_t>(wide), 0.0), most = sum;
      for (size_t i = wide; i < energy.size(); ++i) {
        sum += energy[i] - energy[i - wide];
        if (sum > most) {
          most = sum;
          best = i - wide + 1;
        }
      }
      const double from = opened.seconds * static_cast<double>(best) / kPeaks;
      opened.part = {from, std::min(opened.seconds, from + kPartSeconds)};
    }
    return [this, opened] {
      reference_ = opened;
      result_.reset();
      profile_.reset();
      applied_ = false;
      before_.reset();
      apart_.reset();
      moves_.clear();
      readPart();
    };
  });
  changed();
}

void ToneMatching::setPart(juce::Range<double> part) {
  if (!reference_) return;
  const double length = juce::jlimit(Phrase::kLeastSeconds, std::min(kMostSeconds, reference_->seconds), part.getLength());
  const double from = juce::jlimit(0.0, reference_->seconds - length, part.getStart());
  part = {from, from + length};
  if (part == reference_->part && referenceAudio_ != nullptr) return;
  reference_->part = part;
  play({});
  readPart();
}

void ToneMatching::readPart() {
  work_.cancel();
  referenceAudio_.reset();
  referenceHeard_.reset();
  result_.reset();
  moves_.clear();
  problem_.clear();
  const auto part = reference_->part;
  const double heardRate = services_.studio.workstation().sampleRate();
  reading_.run([this, file = reference_->file, part, heardRate](Background::Job& job) -> Background::Finish {
    const auto reader = readerFor(file);
    if (reader == nullptr)
      return [this, name = file.getFileName()] {
        problem_ = name + " is gone. Choose it again.";
        changed();
      };
    const auto n = static_cast<int>(part.getLength() * reader->sampleRate);
    auto audio = std::make_shared<juce::AudioBuffer<float>>(reader->numChannels > 1 ? 2 : 1, n);
    reader->read(audio.get(), 0, n, static_cast<juce::int64>(part.getStart() * reader->sampleRate), true, true);
    if (job.stop) return {};
    const Audio heard = atRate(*audio, reader->sampleRate, heardRate);
    if (job.stop) return {};
    auto profile = resoniq::profileTone(*audio, reader->sampleRate);
    return [this, audio = Audio(audio), heard, rate = reader->sampleRate, heardRate, profile = std::move(profile)] {
      referenceAudio_ = audio;
      referenceRate_ = rate;
      referenceHeard_ = heard;
      heardRate_ = heardRate;
      profile_ = profile;
      if (phrase_.empty()) changed();
      else measure();
    };
  });
  changed();
}

void ToneMatching::clearReference() {
  play({});
  cancel();
  reference_.reset();
  referenceAudio_ = referenceHeard_ = nullptr;
  result_.reset();
  profile_.reset();
  moves_.clear();
  apart_.reset();
  before_.reset();
  applied_ = false;
  changed();
}

// --- The phrase --------------------------------------------------------------

void ToneMatching::setPhrase(Phrase phrase) {
  play({});
  phrase_ = std::move(phrase);
  problem_.clear();
  applied_ = false;
  before_.reset();
  youHeard_ = nullptr;
  measure();
}

void ToneMatching::takeFrom(const DryTake& take) {
  auto* session = services_.studio.workstation().session();
  if (session == nullptr) return;
  problem_.clear();
  reading_.run([this, take, folder = session->folder().getChildFile("Audio"), rate = session->data()->sampleRate](Background::Job&) -> Background::Finish {
    juce::String why;
    auto read = readTake(take, folder, rate, why);
    return [this, read, why] {
      if (!read.empty()) return setPhrase(read);
      problem_ = why;
      changed();
    };
  });
  changed();
}

void ToneMatching::clearPhrase() {
  play({});
  work_.cancel();
  phrase_ = {};
  youHeard_ = nullptr;
  result_.reset();
  moves_.clear();
  apart_.reset();
  before_.reset();
  applied_ = false;
  problem_.clear();
  changed();
}

void ToneMatching::cancel() {
  work_.cancel();
  reading_.cancel();
  waiting_ = false;
  // Left as it is until something is changed.
  measured_ = rigNow();
  changed();
}

// --- Comparing ---------------------------------------------------------------

ToneMatching::Hosts ToneMatching::hosts() const {
  const auto& chain = services_.chain.state();
  Hosts h;
  // The EQ that comes last in the sound decides what is heard. On two chains
  // that never meet it takes one on each, and they have to agree.
  const auto lastOf = [&](const std::vector<const ChainItem*>& path) -> const ChainItem* {
    const ChainItem* pedal = nullptr;
    for (auto it = path.rbegin(); it != path.rend(); ++it) {
      const auto& b = **it;
      if (!b.params.enabled || !b.loaded) continue;
      const bool after = !b.params.eq.pre || !b.tone.isNam() || b.params.eq.isFlat();
      if (!after) continue;
      if (!b.fx) return &b;
      if (pedal == nullptr) pedal = &b;
    }
    return pedal;
  };
  const auto ampOf = [&](const std::vector<const ChainItem*>& path) -> const ChainItem* {
    for (const auto* b : path)
      if (b->params.enabled && b->tone.isNam() && !b->fx && b->tone.gear != "pedal") return b;
    return nullptr;
  };
  const auto left = chain.pathBlocks(ChainSide::left);
  const auto* end = lastOf(left);
  if (end != nullptr) {
    h.eq.push_back(end->blockId);
    h.eqName = end->tone.title;
  } else {
    h.whyNoEq = "Put a tone in the rig first";
  }
  if (const auto* amp = ampOf(left)) h.amp.push_back(amp->blockId);
  if (chain.stereoEnabled) {
    const auto right = chain.pathBlocks(ChainSide::right);
    const auto* other = lastOf(right);
    if (other != nullptr && end != nullptr && other->blockId != end->blockId) {
      bool same = other->params.eq.enabled == end->params.eq.enabled || (other->params.eq.isFlat() && end->params.eq.isFlat());
      for (size_t i = 0; same && i < kEqNumBands; ++i)
        if (const auto *a = bandOf(end, i), *b = bandOf(other, i); a != nullptr && b != nullptr)
          same = a->type == b->type && std::abs(a->gainDb - b->gainDb) < 0.05 && std::abs(a->freqHz - b->freqHz) < 0.5;
      if (same) {
        h.eq.push_back(other->blockId);
        h.eqName << " and " << other->tone.title;
      } else {
        h.eq.clear();
        h.whyNoEq = "The two chains have different EQs, so one set of moves cannot serve both";
      }
    }
    if (const auto* amp = ampOf(right); amp != nullptr && (h.amp.empty() || amp->blockId != h.amp.front())) h.amp.push_back(amp->blockId);
  }
  for (const auto* b : chain.toneBlocks())
    if (b->fx && b->params.enabled && b->fx->spec != nullptr && b->fx->spec->indexOf("decay") >= 0) h.room = b->blockId;
  return h;
}

void ToneMatching::measure() {
  waiting_ = false;
  if (referenceAudio_ == nullptr || phrase_.empty()) {
    changed();
    return;
  }
  problem_.clear();
  measured_ = seen_ = rigNow();
  const auto host = hosts();
  base_ = resoniq::defaultEq();
  if (const auto* block = host.eq.empty() ? nullptr : services_.chain.state().findBlock(host.eq.front()); block != nullptr && block->params.eq.enabled)
    for (size_t i = 0; i < base_.size(); ++i)
      if (const auto* band = bandOf(block, i)) base_[i] = toStudio(*band);
  juce::String error;
  const auto rig = services_.backend.captureRig(error);
  if (rig.isVoid()) {
    problem_ = error.isNotEmpty() ? error : juce::String("The rig could not be read.");
    changed();
    return;
  }
  const double heardRate = services_.studio.workstation().sampleRate();
  work_.run([this, rig, renderer = std::shared_ptr<resoniq::RigRenderer>(services_.backend.makeRigRenderer()), phrase = phrase_, reference = referenceAudio_,
             referenceRate = referenceRate_, base = base_, heardRate](Background::Job& job) mutable -> Background::Finish {
    juce::String why;
    const auto you = playThrough(job, *renderer, rig, phrase, [&job](double done) {
      job.progress = static_cast<float>(0.8 * done);
      return !job.stop.load();
    }, why);
    renderer = nullptr;
    if (you == nullptr)
      return [this, why] {
        problem_ = why;
        changed();
      };
    auto result = resoniq::matchTone(*reference, referenceRate, *you, phrase.sampleRate, base);
    if (job.stop) return {};
    const auto heard = atRate(*you, phrase.sampleRate, heardRate);
    return [this, result = std::move(result), heard, heardRate]() mutable {
      youHeard_ = heard;
      heardRate_ = heardRate;
      adopt(std::move(result));
    };
  });
  changed();
}

void ToneMatching::adopt(resoniq::ToneMatchResult result) {
  if (!result.enoughSignal) {
    problem_ = result.problem;
    if (problem_.isNotEmpty() && !problem_.endsWithChar('.')) problem_ << '.';
  }
  apart_ = distance(result);
  result_ = std::move(result);
  if (!applied_) {
    const auto host = hosts();
    const auto& chain = services_.chain.state();
    eqName_ = host.eqName;
    moves_.clear();
    for (const auto& s : result_->suggestions) {
      Move m{s, {}, {}, s.reason + ".", true, s.confidence >= kGuess};
      switch (s.target) {
        case Target::eqBand: {
          const auto& b = s.suggestedBand;
          using T = resoniq::EqBand::Type;
          m.name = b.type == T::lowCut ? "Cut below " + hertz(b.hz) : b.type == T::highCut ? "Cut above " + hertz(b.hz)
                 : b.type == T::lowShelf ? "Below " + hertz(b.hz) : b.type == T::highShelf ? "Above " + hertz(b.hz) : "Around " + hertz(b.hz);
          m.figure = b.isCut() ? "on" : signedText(b.gainDb) + " dB";
          m.possible = !host.eq.empty();
          if (!m.possible) m.why = host.whyNoEq + ".";
          break;
        }
        case Target::inputGain:
          m.name = "Into the amp";
          m.figure = signedText(s.suggested - s.current) + " dB";
          m.possible = !host.amp.empty();
          if (!m.possible) m.why << " There is no amp in the rig to drive.";
          break;
        case Target::outputLevel:
          m.name = "Level";
          m.figure = signedText(s.suggested - s.current) + " dB";
          m.possible = !host.eq.empty();
          m.on = false;  // loudness is not tone, and a recording's level is its mix's
          break;
        case Target::roomDecay:
          m.name = "Room";
          m.figure = s.suggested < 0.2f ? juce::String("off") : juce::String(s.suggested, 1) + " s";
          m.possible = host.room.empty() ? s.suggested >= 0.2f && (!chain.stereoEnabled || chain.merge.has_value()) : true;
          if (host.room.empty()) {
            m.on = false;
            m.why << (m.possible ? " Adds a reverb at the end of the rig." : " There is no reverb in the rig.");
          }
          break;
        case Target::stereoWidth:
          m.name = "Width";
          m.figure = juce::String(juce::roundToInt(100.0f * s.suggested)) + " %";
          m.possible = false;
          m.why << " Spread or a second chain changes that; no single setting does.";
          break;
      }
      m.on = m.on && m.possible;
      moves_.push_back(std::move(m));
    }
  }
  changed();
}

std::vector<double> ToneMatching::change(const std::vector<double>& hz) const {
  std::vector<double> total(hz.size(), 0.0);
  std::vector<EqBand> was, will;
  for (const auto& b : base_) was.push_back(toUi(b));
  will = was;
  for (const auto& m : moves_)
    if (m.what.target == Target::eqBand && m.on) will[static_cast<size_t>(m.what.band)] = toUi(m.what.suggestedBand);
  const auto a = eq::responseDb(was, 48000.0, hz), b = eq::responseDb(will, 48000.0, hz);
  for (size_t i = 0; i < total.size(); ++i) total[i] = b[i] - a[i];
  return total;
}

// --- Applying ----------------------------------------------------------------

void ToneMatching::choose(size_t move, bool on) {
  if (applied_ || move >= moves_.size() || !moves_[move].possible) return;
  moves_[move].on = on;
  changed();
}

bool ToneMatching::canApply() const {
  return problem_.isEmpty() && !applied_ && !busy() && std::any_of(moves_.begin(), moves_.end(), [](const Move& m) { return m.on; });
}

void ToneMatching::apply() {
  if (!canApply()) return;
  const auto host = hosts();
  auto& chain = services_.chain;
  const auto state = chain.state();  // as it was: edits below must not move the ground
  beforeMoves_ = rigNow();
  const auto turn = [&](const std::string& id, const char* param, double byDb) {
    const auto* block = state.findBlock(id);
    if (block == nullptr) return;
    const auto& scale = scales::gainDb();
    const double now = juce::String(param) == "inputGain" ? block->params.inputGain : block->params.outputGain;
    services_.backend.setBlockParam(id, param, juce::jlimit(0.0, 1.0, scale.fromDisplay(scale.toDisplay(now) + byDb)));
  };
  services_.backend.asOneEdit([&] {
    const bool eq = std::any_of(moves_.begin(), moves_.end(), [](const Move& m) { return m.on && m.what.target == Target::eqBand; });
    for (const auto& id : host.eq) {
      if (!eq) break;
      const auto* block = state.findBlock(id);
      if (block == nullptr) continue;
      // Switched off, its old settings were not in the sound: they go, so that
      // only what is chosen here is heard.
      auto bands = base_;
      for (const auto& m : moves_)
        if (m.on && m.what.target == Target::eqBand) bands[static_cast<size_t>(m.what.band)] = m.what.suggestedBand;
      for (size_t i = 0; i < bands.size(); ++i) services_.backend.setBlockEqBand(id, static_cast<int>(i), toUi(bands[i]).toVar());
      if (block->params.eq.pre) services_.backend.setBlockEqPre(id, false);
      services_.backend.setBlockEqEnabled(id, true);
    }
    for (const auto& m : moves_) {
      if (!m.on) continue;
      const double by = m.what.suggested - m.what.current;
      if (m.what.target == Target::inputGain)
        for (const auto& id : host.amp) turn(id, "inputGain", by);
      if (m.what.target == Target::outputLevel)
        for (const auto& id : host.eq) turn(id, "outputGain", by);
      if (m.what.target == Target::roomDecay) {
        auto room = host.room;
        if (room.empty()) {
          const auto side = state.merge ? ChainSide::tail : ChainSide::left;
          room = chain.addPedal("reverb", side, static_cast<int>(state.lane(side).size()));
        }
        if (room.empty()) continue;
        if (m.what.suggested < 0.2f) services_.backend.setBlockParam(room, "enabled", 0.0);
        else chain.setPedalParam(room, "decay", m.what.suggested);
      }
    }
  });
  chain.refresh(true);
  before_ = apart_;
  applied_ = after_ = true;
  afterMoves_ = rigNow();
  measure();
}

void ToneMatching::hear(bool after) {
  if (!applied_ || after == after_) return;
  if (!(after ? services_.chain.redo() : services_.chain.undo())) {
    applied_ = false;
    changed();
    return;
  }
  services_.chain.refresh(true);
  after_ = after;
  (after ? afterMoves_ : beforeMoves_) = rigNow();
  // The figure of the other side stays beside this one's.
  std::swap(before_, apart_);
  measure();
}

void ToneMatching::keep() {
  if (!applied_) return;
  applied_ = false;
  before_.reset();
  measured_ = {};
  measure();
}

// --- Listening ---------------------------------------------------------------

bool ToneMatching::canPlay(Voice v) const {
  const auto& audio = v == Voice::reference ? referenceHeard_ : youHeard_;
  return audio != nullptr && services_.studio.available() && std::abs(services_.studio.workstation().sampleRate() - heardRate_) < 0.5;
}

std::optional<ToneMatching::Voice> ToneMatching::playing() const { return voice_; }
double ToneMatching::playedTo() const { return voice_ ? services_.studio.workstation().comparison.progress() : 0.0; }

void ToneMatching::play(std::optional<Voice> v) {
  if (!services_.studio.available()) return;
  auto& player = services_.studio.workstation().comparison;
  if (!v || !canPlay(*v)) {
    if (voice_) player.setPlaying(false);
    voice_.reset();
    changed();
    return;
  }
  // The reference as loud as the player, neither over full scale.
  const auto& audio = *v == Voice::reference ? referenceHeard_ : youHeard_;
  const auto own = loudnessOf(*audio, heardRate_);
  const auto other = youHeard_ != nullptr ? loudnessOf(*youHeard_, heardRate_) : std::nullopt;
  const float peak = std::max(1.0e-4f, audio->getMagnitude(0, audio->getNumSamples()));
  float gain = own ? juce::Decibels::decibelsToGain(static_cast<float>(other.value_or(-20.0) - *own)) : 1.0f;
  gain = std::min(gain, 0.98f / peak);
  player.setVoices({{audio, gain}});
  player.select(0);
  player.setPlaying(true);
  voice_ = v;
  changed();
}

}  // namespace t3k::ui
