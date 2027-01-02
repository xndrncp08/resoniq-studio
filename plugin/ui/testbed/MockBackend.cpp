#include "MockBackend.h"

#include "studio/analysis/EqModel.h"

#include <cmath>

#include "model/ChainState.h"

namespace t3k::ui::testbed {

namespace {

juce::var obj(std::initializer_list<std::pair<const char*, juce::var>> props) {
  auto* o = new juce::DynamicObject();
  for (const auto& [k, v] : props)
    o->setProperty(k, v);
  return juce::var(o);
}

juce::var defaultChain() {
  return obj({{"revision", 1},
              {"canUndo", false},
              {"canRedo", false},
              {"stereoEnabled", false},
              {"activeSide", "left"},
              {"stereoInput", false},
              {"standalone", false},
              {"inputMode", "stereo"},
              {"namFullSize", false},
              {"multiCore", true},
              {"sampleRate", 48000},
              {"chain", juce::Array<juce::var>()}});
}

// The slider parameters and their values where the scenario sets none, all
// normalized 0..1.
struct SliderDefault {
  const char* id;
  float value;
};
constexpr SliderDefault kSliders[] = {
    {"inputLevel", 0.5f},        {"outputLevel", 0.5f},   {"outputBalance", 0.5f},
    {"spreadOffset", 0.62f},     {"spreadWobble", 0.25f}, {"spreadCrossover", 0.5f},
    {"alignOffset", 0.5f},       {"alignWobble", 0.25f},  {"alignCrossover", 0.5f},
    {"chainPanLeft", 0.0f},      {"chainPanRight", 1.0f},
    {"toneBass", 0.5f},          {"toneMid", 0.55f},      {"toneTreble", 0.45f},
    {"gateThreshold", 0.35f},    {"inputCalibrationLevel", 0.5f},
    // The gate deck's real-unit defaults (50 ms / 20 ms / 80 dB) on their
    // normalised maps (KnobScale.h).
    {"gateRelease", 0.5f},       {"gateHold", 0.1f},      {"gateRange", 1.0f},
    // Pitch shift at 0 st (centre) with its deck at the defaults: tonality
    // Off (top), the 30 ms buffer (second of four detents), Mix fully shifted.
    {"pitchSemitones", 0.5f},    {"pitchTonality", 1.0f},  {"pitchWindow", 1.0f / 3.0f},
    {"pitchMix", 1.0f},
    {"macro1", 0.0f}, {"macro2", 0.0f}, {"macro3", 0.0f}, {"macro4", 0.0f},
    {"macro5", 0.0f}, {"macro6", 0.0f}, {"macro7", 0.0f}, {"macro8", 0.0f},
    {"morph", 0.0f},
};
struct ToggleDefault {
  const char* id;
  bool value;
};
constexpr ToggleDefault kToggles[] = {
    {"spreadEnabled", false},          {"spreadWobbleEnabled", true},
    {"spreadCrossoverEnabled", true},  {"spreadDiffuseEnabled", true},
    {"alignEnabled", false},           {"alignWobbleEnabled", false},
    {"alignCrossoverEnabled", false},  {"alignDiffuseEnabled", false},
    {"chainPanLinked", true},
    {"chainSoloLeft", false},          {"chainSoloRight", false},
    {"chainInvertLeft", false},        {"chainInvertRight", false},
    {"gateEnabled", true},             {"toneEqEnabled", true},
    {"pitchEnabled", false},           {"pitchStep", true},
    {"calibrateInput", false},         {"osEnabled", false},
};

}  // namespace

struct MockBackend::Params : juce::AudioProcessor {
  explicit Params(const juce::var& scenario) {
    const auto& sliders = scenario["sliders"];
    for (const auto& s : kSliders) {
      auto* p = new juce::AudioParameterFloat(juce::ParameterID{s.id, 1}, s.id,
                                              juce::NormalisableRange<float>(0.0f, 1.0f), s.value);
      if (sliders.hasProperty(s.id))
        *p = static_cast<float>(static_cast<double>(sliders[s.id]));
      addParameter(p);
    }
    const auto& toggles = scenario["toggles"];
    for (const auto& t : kToggles) {
      auto* p = new juce::AudioParameterBool(juce::ParameterID{t.id, 1}, t.id, t.value);
      if (toggles.hasProperty(t.id))
        *p = static_cast<bool>(toggles[t.id]);
      addParameter(p);
    }
    auto* os = new juce::AudioParameterChoice(juce::ParameterID{"osFactor", 1}, "osFactor",
                                              juce::StringArray{"2x", "4x", "8x"}, 0);
    if (scenario["comboBoxes"].hasProperty("osFactor"))
      *os = static_cast<int>(scenario["comboBoxes"]["osFactor"]);
    addParameter(os);
  }

  juce::RangedAudioParameter* find(const juce::String& id) {
    for (auto* p : getParameters())
      if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p))
        if (ranged->getParameterID() == id)
          return ranged;
    return nullptr;
  }

  // Inert AudioProcessor boilerplate.
  const juce::String getName() const override { return "MockParams"; }
  void prepareToPlay(double, int) override {}
  void releaseResources() override {}
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
  double getTailLengthSeconds() const override { return 0; }
  bool acceptsMidi() const override { return false; }
  bool producesMidi() const override { return false; }
  juce::AudioProcessorEditor* createEditor() override { return nullptr; }
  bool hasEditor() const override { return false; }
  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const juce::String getProgramName(int) override { return {}; }
  void changeProgramName(int, const juce::String&) override {}
  void getStateInformation(juce::MemoryBlock&) override {}
  void setStateInformation(const void*, int) override {}
};

MockBackend::MockBackend(const juce::var& scenario)
    : params_(std::make_unique<Params>(scenario)),
      chain_(scenario["chain"].isObject() ? scenario["chain"] : defaultChain()),
      device_(scenario["device"]),
      midiMap_(scenario["midiMap"].isObject()
                   ? scenario["midiMap"]
                   : obj({{"channel", 0}, {"learnTargetId", ""}, {"mappings", juce::Array<juce::var>()}})),
      presets_(scenario["presets"].isArray() ? scenario["presets"] : juce::var(juce::Array<juce::var>())),
      meters_(scenario["meters"]),
      tuner_(scenario["tuner"].isObject() ? scenario["tuner"]
                                          : obj({{"frequency", 0}, {"confidence", 0}, {"level", -60}})),
      autoMeasure_(obj({{"state", "listening"}})),
      version_(scenario["version"].isVoid() ? "1.4.2" : scenario["version"].toString()) {
  if (!chain_["revision"].isInt() && !chain_["revision"].isDouble())
    chain_.getDynamicObject()->setProperty("revision", 1);
}

MockBackend::~MockBackend() {
  audio_.reset();
  station_.reset();
  if (sessions_ != juce::File()) sessions_.deleteRecursively();
}

void MockBackend::setLive(bool live) {
  signal_ = live ? std::make_unique<MockSignal>() : nullptr;
  audio_ = nullptr;
  if (!live || workstation() == nullptr) return;
  audio_ = std::make_unique<juce::TimedCallback>([this, last = juce::Time::getMillisecondCounterHiRes()]() mutable {
    const double now = juce::Time::getMillisecondCounterHiRes();
    playAudio(std::min(0.25, (now - last) / 1000.0));
    last = now;
  });
  audio_->startTimerHz(50);
}

resoniq::Workstation* MockBackend::workstation() {
  if (station_ == nullptr && static_cast<bool>(chain_["standalone"])) station_ = std::make_unique<resoniq::Workstation>();
  return station_.get();
}

void MockBackend::playAudio(double seconds) {
  constexpr int kBlock = 480;
  constexpr double kRate = 48000.0;
  auto* station = workstation();
  if (station == nullptr) return;
  if (played_ == 0) station->prepare(kRate, kBlock);
  std::array<std::vector<float>, 2> in, out;
  for (auto* side : {&in, &out})
    for (auto& channel : *side) channel.resize(kBlock);
  for (int blocks = std::max(1, juce::roundToInt(seconds * kRate / kBlock)); --blocks >= 0; played_ += kBlock) {
    for (int i = 0; i < kBlock; ++i) {
      // Plucked notes, up a scale; the rig is a little drive.
      const auto t = static_cast<double>((played_ + i) % 24000) / kRate;
      const auto note = static_cast<double>((played_ + i) / 24000 % 8);
      const auto x = static_cast<float>(0.5 * std::exp(-6.0 * t) * std::sin(juce::MathConstants<double>::twoPi * 110.0 * std::pow(2.0, note / 6.0) * t));
      for (size_t c = 0; c < 2; ++c) {
        in[c][static_cast<size_t>(i)] = x;
        out[c][static_cast<size_t>(i)] = 0.4f * std::tanh(6.0f * x);
      }
    }
    const float* const played[]{in[0].data(), in[1].data()};
    float* const heard[]{out[0].data(), out[1].data()};
    station->captureInput(played, 2, kBlock);
    station->process(heard, 2, kBlock);
    station->update();
  }
}

juce::File MockBackend::sessionsFolder() {
  if (sessions_ == juce::File()) {
    sessions_ = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("resoniq-ui-sessions", {});
    sessions_.createDirectory();
  }
  return sessions_;
}

juce::Result MockBackend::recordingSource(resoniq::Workstation::Source& source) {
  juce::String error;
  source.rig = captureRig(error);
  return juce::Result::ok();
}

// As the processor archives a rig, as far as anything here reads it.
juce::var MockBackend::captureRig(juce::String&) {
  juce::Array<juce::var> blocks;
  if (const auto* chain = chain_["chain"].getArray())
    for (const auto& item : *chain) {
      const auto kind = item["fx"]["kind"].toString();
      if (item["kind"].toString() == "insert") continue;
      const auto type = kind.isNotEmpty() ? juce::String("fx") : item["tone"]["format"].toString();
      blocks.add(obj({{"node", "ChainBlock"}, {"id", item["blockId"]}, {"type", type}, {"fx", kind},
                      {"enabled", item["params"].getProperty("enabled", true)}, {"toneJson", juce::JSON::toString(item["tone"], true)}}));
    }
  const auto lane = obj({{"node", "ChainBlocks"}, {"parts", blocks}});
  const auto snapshot = obj({{"node", "ChainSnapshot"}, {"parts", juce::Array<juce::var>{lane}}});
  auto rig = obj({{"node", "TONE3000State"}, {"activePresetId", chain_["preset"]["id"]}, {"activePresetName", chain_["preset"]["name"]},
                  {"scene", snapshots().getProperty("active")}, {"parts", juce::Array<juce::var>{snapshot}}});
  // For the renderer below, which plays the blocks' EQs.
  for (const char* side : {"chainHead", "chain", "chainRight", "chainTail"}) rig.getDynamicObject()->setProperty(side, chain_[side].clone());
  return rig;
}

juce::var MockBackend::capturePresetRig(const juce::String& presetId, juce::String& error) {
  auto rig = captureRig(error);
  if (const auto* all = presets_.getArray())
    for (const auto& p : *all)
      if (p["id"].toString() == presetId) {
        rig.getDynamicObject()->setProperty("activePresetId", p["id"]);
        rig.getDynamicObject()->setProperty("activePresetName", p["name"]);
        return rig;
      }
  error = "It could not be loaded.";
  return {};
}

juce::var MockBackend::captureSnapshotRig(int index, juce::String& error) {
  auto rig = captureRig(error);
  rig.getDynamicObject()->setProperty("scene", index);
  return rig;
}

juce::Result MockBackend::applyRig(const juce::var& rig) {
  appliedRigs_.push_back(rig);
  return juce::Result::ok();
}

// The engine's shape (Processor::getPerformanceMetrics), or a scenario's own.
juce::var MockBackend::getPerformanceMetrics() {
  if (metrics_.isObject()) return metrics_;
  const auto object = [](std::initializer_list<juce::NamedValueSet::NamedValue> values) {
    auto* o = new juce::DynamicObject();
    for (const auto& v : values) o->setProperty(v.name, v.value);
    return juce::var(o);
  };
  juce::Array<juce::var> blocks;
  for (const char* lane : {"chainHead", "chain", "chainRight", "chainTail"})
    for (const auto& block : chain_[lane].isArray() ? *chain_[lane].getArray() : juce::Array<juce::var>())
      if (block["kind"] != "insert")
        blocks.add(object({{"blockId", block["blockId"]}, {"lane", block.getProperty("side", "left")}, {"smoothedUs", 180.0}, {"peakUs", 260.0},
                           {"smoothedPercent", 6.8}, {"peakPercent", 9.8}, {"inputClips", 0}, {"outputClips", 0},
                           {"faults", [&] { const auto at = faults_.find(block["blockId"].toString().toStdString()); return at != faults_.end() ? at->second : 0; }()}}));
  return object({{"sampleRate", 48000.0}, {"bufferSize", 128}, {"budgetUs", 2666.7},
                 {"callback", object({{"smoothedUs", 290.0}, {"peakUs", 420.0}, {"smoothedPercent", 10.9}, {"peakPercent", 15.8}, {"callbacks", 1000}, {"overBudget", 0}})},
                 {"latency", object({{"samples", 0}, {"ms", 0.0}, {"resamplerSamples", 0}, {"pitchShiftSamples", 0}})},
                 {"output", object({{"runaway", runaway_}, {"runawayEvents", 0}, {"nonFiniteEvents", 0}})}, {"blocks", blocks}});
}

// A drive that differs from rig to rig, and the blocks' EQs after it.
std::unique_ptr<resoniq::RigRenderer> MockBackend::makeRigRenderer() {
  struct Drive : resoniq::RigRenderer {
    struct Band {
      resoniq::EqFilter f;
      std::array<double, 2> z1{}, z2{};
    };
    explicit Drive(int ms) : loadMs(ms) {}
    bool prepare(const juce::var& rig, double rate, int, juce::String& error) override {
      for (int waited = 0; waited < loadMs; waited += 5) {
        if (cancelled) {
          error = "Cancelled.";
          return false;
        }
        juce::Thread::sleep(5);
      }
      // Turning a knob is no other drive; another snapshot or preset is.
      gain = 4.0f + 3.0f * static_cast<float>((rig["scene"].toString() + rig["activePresetId"].toString()).hashCode() & 7);
      bands.clear();
      for (const char* lane : {"chainHead", "chain", "chainRight", "chainTail"})
        if (const auto* blocks = rig[lane].getArray())
          for (const auto& block : *blocks) {
            const auto eq = block["params"]["eq"];
            if (!static_cast<bool>(eq["enabled"])) continue;
            if (const auto* list = eq["bands"].getArray())
              for (const auto& b : *list) {
                using T = resoniq::EqBand::Type;
                const auto type = b["type"].toString();
                const resoniq::EqBand band{type == "lowcut" ? T::lowCut : type == "lowshelf" ? T::lowShelf : type == "highshelf" ? T::highShelf : type == "highcut" ? T::highCut : T::bell,
                                           static_cast<float>(b["freqHz"]), static_cast<float>(b["gainDb"]), static_cast<float>(b["q"])};
                if (band.isActive()) bands.push_back({resoniq::EqFilter(band, rate)});
              }
          }
      return true;
    }
    int latencySamples() const override { return 0; }
    double tailSeconds() const override { return 0.1; }
    void process(juce::AudioBuffer<float>& block) override {
      for (int c = 0; c < block.getNumChannels(); ++c)
        for (int i = 0; i < block.getNumSamples(); ++i) {
          double v = 0.4 * std::tanh(static_cast<double>(gain * block.getSample(c, i)));
          for (auto& b : bands) {
            const auto k = static_cast<size_t>(c);
            const double y = b.f.b0 * v + b.z1[k];
            b.z1[k] = b.f.b1 * v - b.f.a1 * y + b.z2[k];
            b.z2[k] = b.f.b2 * v - b.f.a2 * y;
            v = y;
          }
          block.setSample(c, i, static_cast<float>(v));
        }
    }
    void cancel() override { cancelled = true; }
    const int loadMs;
    std::atomic<bool> cancelled{false};
    float gain{1.0f};
    std::vector<Band> bands;
  };
  return std::make_unique<Drive>(rigLoadMs_);
}

juce::RangedAudioParameter* MockBackend::parameter(const juce::String& id) {
  return params_->find(id);
}

juce::var MockBackend::okResult() { return obj({{"ok", true}, {"error", ""}}); }

void MockBackend::bumpChain() {
  auto* o = chain_.getDynamicObject();
  o->setProperty("revision", static_cast<int>(o->getProperty("revision")) + 1);
}

namespace {
// The lanes of a chain payload.
constexpr const char* kLaneKeys[] = {"chainHead", "chain", "chainRight", "chainTail"};
}  // namespace

void MockBackend::notifyMidiMapChanged() {
  listeners.call([](Listener& l) { l.midiMapChanged(); });
}

void MockBackend::setChain(juce::var chain) {
  chain_ = std::move(chain);
  bumpChain();
}

void MockBackend::setDevice(juce::var device) {
  device_ = std::move(device);
  listeners.call([](Listener& l) { l.audioDeviceChanged(); });
}

juce::var MockBackend::getChainState(int knownRevision) {
  if (knownRevision == static_cast<int>(chain_["revision"]))
    return obj({{"revision", chain_["revision"]}, {"unchanged", true}});
  return chain_;
}

juce::uint32 MockBackend::chainRevision() {
  return static_cast<juce::uint32>(static_cast<int>(chain_["revision"]));
}

juce::var MockBackend::loadLocalTonePath(const juce::File&, const std::string&) {
  return obj({{"blockId", "blk-local"}});
}

juce::var MockBackend::loadLocalToneUrls(const juce::Array<juce::URL>&, const std::string&) {
  return obj({{"blockId", "blk-local"}});
}

void MockBackend::setSpreadPre(bool pre) {
  chain_.getDynamicObject()->setProperty("spreadPre", pre);
  bumpChain();
}

void MockBackend::setStereoMode(bool enabled) {
  chain_.getDynamicObject()->setProperty("stereoEnabled", enabled);
  bumpChain();
}

void MockBackend::setInputMode(const juce::String& mode) {
  auto* chain = chain_.getDynamicObject();
  chain->setProperty("inputMode", mode);
  // Mirrors the processor's dualMonoEngaged(): the mode runs only on a mono
  // chain with a stereo source and a stereo rig (stereoOutput defaults on).
  chain->setProperty("dualMonoActive",
                     mode == "dual" && !static_cast<bool>(chain_["stereoEnabled"]) &&
                         static_cast<bool>(chain_["stereoInput"]) &&
                         static_cast<bool>(chain_.getProperty("stereoOutput", true)));
  bumpChain();
}

void MockBackend::setNamSlimSizeDefault(double slimSize) {
  chain_.getDynamicObject()->setProperty("namSlimSizeDefault", slimSize);
  bumpChain();
}

// Pedals and snapshots take effect here as they do in the processor, so the
// views that edit them can be tested without audio.
std::string MockBackend::addFxBlock(const juce::String& kind, const std::string& targetInsertId) {
  auto* lane = chain_["chain"].getArray();
  if (lane == nullptr) return {};
  int at = lane->size();
  for (const auto* key : kLaneKeys)
    if (auto* blocks = chain_[key].getArray())
      for (int i = 0; i < blocks->size(); ++i)
        if ((*blocks)[i]["blockId"].toString().toStdString() == targetInsertId) {
          lane = blocks;
          at = i;
        }
  if (at < lane->size()) lane->remove(at);
  return insertFx(kind, *lane, at);
}

std::string MockBackend::addFxBlock(const juce::String& kind, const juce::String& side, int index) {
  const auto* key = side == "head" ? "chainHead" : side == "right" ? "chainRight" : side == "tail" ? "chainTail" : "chain";
  auto* lane = chain_[key].getArray();
  if (lane == nullptr) return {};
  index = juce::jlimit(0, lane->size(), index);
  if (index < lane->size() && (*lane)[index]["kind"] == "insert") lane->remove(index);
  return insertFx(kind, *lane, index);
}

void MockBackend::switchOff(const std::string& blockId) {
  if (auto* block = findBlock(blockId)) block->setProperty("loaded", false);
  bumpChain();
}

bool MockBackend::retryModelLoad(const std::string& blockId) {
  if (auto* block = findBlock(blockId)) block->setProperty("loaded", true);
  bumpChain();
  return true;
}

std::string MockBackend::insertFx(const juce::String& kind, juce::Array<juce::var>& lane, int index) {
  const auto fxKind = fxKindFromId(kind);
  if (!fxKind) return {};
  const auto& spec = fxSpec(*fxKind);
  const auto id = "blk-" + kind + "-" + juce::String(lane.size());
  auto values = std::make_unique<juce::DynamicObject>();
  for (int i = 0; i < spec.numParams; ++i)
    values->setProperty(spec.params[static_cast<size_t>(i)].id, spec.params[static_cast<size_t>(i)].def);
  lane.insert(index, obj({{"blockId", id},
                        {"kind", "tone"},
                        {"tone", obj({{"id", -1 - static_cast<int>(*fxKind)}, {"title", spec.name}, {"format", "fx"}, {"gear", "pedal"}, {"local", true}})},
                        {"loaded", true},
                        {"fx", obj({{"kind", kind}, {"values", juce::var(values.release())}})},
                        {"params", obj({{"enabled", true}, {"inputGain", 0.5}, {"outputGain", 0.5}, {"mix", spec.defaultMix}})}}));
  // As in the engine, a lane always has a free slot at its end.
  if (lane.getLast()["kind"] != "insert") lane.add(obj({{"blockId", "after-" + id}, {"kind", "insert"}}));
  bumpChain();
  return id.toStdString();
}

bool MockBackend::setBlockFxParam(const std::string& blockId, const juce::String& param, double value) {
  for (const auto* key : kLaneKeys)
    if (auto* blocks = chain_[key].getArray())
      for (auto& block : *blocks)
        if (auto* values = block["fx"]["values"].getDynamicObject();
            values != nullptr && block["blockId"].toString().toStdString() == blockId && values->hasProperty(param)) {
          values->setProperty(param, value);
          bumpChain();
          return true;
        }
  return false;
}

juce::DynamicObject& MockBackend::snapshots() {
  if (!chain_["scenes"].isObject())
    chain_.getDynamicObject()->setProperty("scenes", obj({{"active", 0}, {"names", juce::Array<juce::var>{"", "", "", ""}}}));
  return *chain_["scenes"].getDynamicObject();
}

// One step from one stack to the other. A scenario's own history is a flag with
// nothing behind it, and says yes as it always did.
bool MockBackend::step(std::vector<juce::var>& from, std::vector<juce::var>& to) {
  if (from.empty()) return true;
  to.push_back(chain_.clone());
  const auto revision = chain_["revision"];
  chain_ = from.back();
  from.pop_back();
  chain_.getDynamicObject()->setProperty("revision", revision);
  bumpChain();
  return true;
}

void MockBackend::asOneEdit(const std::function<void()>& edits) {
  undo_.push_back(chain_.clone());
  redo_.clear();
  chain_ = chain_.clone();  // a view may hold the parsed one
  const juce::ScopedValueSetter<bool> storing(grouping_, true);
  edits();
  bumpChain();
}

juce::DynamicObject* MockBackend::paramsOf(const std::string& blockId) {
  for (const auto* key : kLaneKeys)
    if (auto* blocks = chain_[key].getArray())
      for (auto& block : *blocks)
        if (block["blockId"].toString().toStdString() == blockId) return block["params"].getDynamicObject();
  return nullptr;
}

bool MockBackend::setBlockEq(const std::string& blockId, const char* name, const juce::var& value) {
  auto* params = paramsOf(blockId);
  if (!grouping_ || params == nullptr) return true;
  if (!params->getProperty("eq").isObject()) params->setProperty("eq", new juce::DynamicObject());
  params->getProperty("eq").getDynamicObject()->setProperty(name, value);
  return true;
}

bool MockBackend::setBlockEqBand(const std::string& blockId, int band, const juce::var& value) {
  auto* params = paramsOf(blockId);
  if (!grouping_ || params == nullptr) return true;
  auto* bands = params->getProperty("eq")["bands"].getArray();
  if (bands == nullptr) {
    setBlockEq(blockId, "bands", juce::Array<juce::var>());
    bands = params->getProperty("eq")["bands"].getArray();
  }
  while (bands->size() <= band) bands->add(new juce::DynamicObject());
  bands->set(band, value);
  return true;
}

// Settings a little off the parent's, the same for the same seed.
bool MockBackend::beginAudition(const ToneShelf::Contents& contents, const std::string& targetId) {
  const auto tone = juce::JSON::parse(contents.tone);
  if (contents.bytes.empty() || !tone.isObject()) return false;
  const auto target = chain_.hasProperty("auditionBlockId") ? chain_["auditionBlockId"].toString() : juce::String(targetId);
  if (!triedOver_.isObject()) triedOver_ = chain_.clone();
  chain_ = chain_.clone();
  for (const auto* key : kLaneKeys)
    if (auto* blocks = chain_[key].getArray())
      for (auto& block : *blocks)
        if (block["blockId"].toString() == target) {
          auto* o = block.getDynamicObject();
          o->setProperty("kind", "tone");
          o->setProperty("tone", tone);
          o->setProperty("activeModelId", tone["models"][0]["id"]);
          o->setProperty("loaded", true);
          chain_.getDynamicObject()->setProperty("auditionBlockId", target);
          bumpChain();
          return true;
        }
  triedOver_ = juce::var();
  return false;
}

bool MockBackend::commitAudition() {
  if (!triedOver_.isObject()) return false;
  undo_.push_back(triedOver_);
  redo_.clear();
  triedOver_ = juce::var();
  chain_.getDynamicObject()->removeProperty("auditionBlockId");
  bumpChain();
  return true;
}

bool MockBackend::cancelAudition() {
  if (!triedOver_.isObject()) return false;
  const auto revision = chain_["revision"];
  chain_ = std::exchange(triedOver_, juce::var());
  chain_.getDynamicObject()->setProperty("revision", revision);
  bumpChain();
  return true;
}

bool MockBackend::generateVariations(const VariationRequest& request) {
  if (request.count < 1 || request.count > kMaxVariations) return false;
  auditionVariation(-1);
  juce::Array<juce::var> items;
  for (int i = 0; i < request.count; ++i)
    items.add(obj({{"seed", request.seed}, {"index", i}, {"amount", request.amount}, {"parentA", "Live"}, {"parentB", ""}}));
  chain_.getDynamicObject()->setProperty("variations", obj({{"items", items}, {"auditioning", -1}}));
  bumpChain();
  return true;
}

bool MockBackend::auditionVariation(int index) {
  const auto items = chain_["variations"]["items"];
  if (index < -1 || index >= items.size()) return false;
  if (index == static_cast<int>(chain_["variations"]["auditioning"])) return true;
  if (bredFrom_.isObject())
    for (const auto* key : kLaneKeys)
      if (bredFrom_.hasProperty(key)) chain_.getDynamicObject()->setProperty(key, bredFrom_[key]);
  bredFrom_ = index < 0 ? juce::var() : chain_.clone();
  if (index >= 0) {
    juce::Random random(static_cast<int>(items[index]["seed"]) * 31 + index);
    const auto amount = static_cast<double>(items[index]["amount"]);
    const auto nudged = [&](const juce::var& v) { return juce::jlimit(0.0, 1.0, static_cast<double>(v) + 0.5 * amount * (random.nextDouble() - 0.5)); };
    for (const auto* key : kLaneKeys)
      if (auto* blocks = chain_[key].getArray())
        for (auto& block : *blocks)
          if (auto* params = block["params"].getDynamicObject())
            for (const char* name : {"inputGain", "outputGain"}) params->setProperty(name, nudged(params->getProperty(name)));
  }
  if (auto* v = chain_["variations"].getDynamicObject()) v->setProperty("auditioning", index);
  bumpChain();
  return true;
}

bool MockBackend::keepVariation(int index, int snapshot) {
  if (!juce::isPositiveAndBelow(index, chain_["variations"]["items"].size()) || !juce::isPositiveAndBelow(snapshot, kNumSnapshots)) return false;
  juce::Array<juce::var> lineage;
  for (int i = 0; i < kNumSnapshots; ++i) lineage.add(i == snapshot ? chain_["variations"]["items"][index] : chain_["scenes"]["lineage"][i]);
  if (snapshot == static_cast<int>(chain_["scenes"]["active"])) {
    auditionVariation(index);
    bredFrom_ = juce::var();
    chain_["variations"].getDynamicObject()->setProperty("auditioning", -1);
  }
  snapshots().setProperty("lineage", lineage);
  bumpChain();
  return true;
}

void MockBackend::discardVariations() {
  auditionVariation(-1);
  chain_.getDynamicObject()->removeProperty("variations");
  bumpChain();
}

bool MockBackend::setBlockParam(const std::string& blockId, const juce::String& param, double value) {
  if (grouping_ && param != "enabled") {
    if (auto* params = paramsOf(blockId); params != nullptr) params->setProperty(param, value);
    return true;
  }
  const bool continuous = param == "inputGain" || param == "outputGain" || param == "mix";
  if (param != "enabled" && !continuous) return true;
  for (const auto* key : kLaneKeys)
    if (auto* blocks = chain_[key].getArray())
      for (auto& block : *blocks)
        if (block["blockId"].toString().toStdString() == blockId) {
          if (!block["params"].isObject()) block.getDynamicObject()->setProperty("params", new juce::DynamicObject());
          block["params"].getDynamicObject()->setProperty(param, continuous ? juce::var(value) : juce::var(value > 0.5));
          bumpChain();
          return true;
        }
  return false;
}

bool MockBackend::selectSnapshot(int index) {
  if (!juce::isPositiveAndBelow(index, kNumSnapshots)) return false;
  snapshots().setProperty("active", index);
  bumpChain();
  return true;
}

bool MockBackend::renameSnapshot(int index, const juce::String& name) {
  if (!juce::isPositiveAndBelow(index, kNumSnapshots)) return false;
  snapshots().getProperty("names").getArray()->set(index, name.trim().substring(0, 24));
  bumpChain();
  return true;
}

// Written through like the processor does it, so the store's synchronous
// refresh after the call replays into the open block card.
bool MockBackend::setBlockSlimSize(const std::string& blockId, double slimSize) {
  for (const auto* lane : kLaneKeys) {
    if (auto* blocks = chain_[lane].getArray()) {
      for (auto& block : *blocks) {
        auto* params = block["params"].getDynamicObject();
        if (block["blockId"].toString().toStdString() != blockId || params == nullptr) continue;
        params->setProperty("slimSize", slimSize);
        bumpChain();
        return true;
      }
    }
  }
  return false;
}

// The processor's rule for a block that has the choice: the image follows
// the setting, and the chain puts out stereo while any block runs stereo.
bool MockBackend::setBlockIrStereo(const std::string& blockId, bool stereo) {
  bool found = false, anyStereo = false;
  for (const char* lane : kLaneKeys) {
    auto* blocks = chain_[lane].getArray();
    if (blocks == nullptr) continue;
    for (auto& block : *blocks) {
      if (block["blockId"].toString().toStdString() == blockId) {
        block.getDynamicObject()->setProperty("irImage", stereo ? "stereo" : "mono-user");
        found = true;
      }
      anyStereo = anyStereo || block["irImage"].toString() == "stereo";
    }
  }
  if (!found) return false;
  chain_.getDynamicObject()->setProperty("stereoIrActive", anyStereo);
  bumpChain();
  return true;
}

namespace {
const char* laneKey(const juce::String& side) {
  return side == "head" ? "chainHead" : side == "tail" ? "chainTail" : side == "right" ? "chainRight" : "chain";
}
bool isInsert(const juce::var& item) { return item["kind"].toString() != "tone"; }
juce::var makeInsert() {
  static int serial = 0;
  return obj({{"blockId", "ins-mock-" + juce::String(++serial)}, {"kind", "insert"}});
}

// Index of `blockId` in the lane of `side`, -1 when it is not there.
int laneIndexOf(const juce::var& chain, const juce::String& side, const juce::String& blockId) {
  if (const auto* items = chain[laneKey(side)].getArray())
    for (int i = 0; i < items->size(); ++i)
      if ((*items)[i]["blockId"].toString() == blockId) return i;
  return -1;
}

// TONE3000Processor::normalizeLaneInserts: the lane's baseline of empty
// slots, counted against the columns already filled ahead of it.
void normalizeInserts(juce::Array<juce::var>& lane, int slotsBefore = 0) {
  int inserts = 0;
  for (const auto& item : lane) inserts += isInsert(item) ? 1 : 0;
  const int required = std::max(5 - slotsBefore - (lane.size() - inserts), 1);
  for (int i = lane.size() - 1; i >= 0 && inserts > required; --i)
    if (isInsert(lane[i])) {
      lane.remove(i);
      --inserts;
    }
  for (; inserts < required; ++inserts) lane.add(makeInsert());
}

// TONE3000Processor::alignLaneLengths. A shared lane without its routing
// goes back to its home chain (the head to its front, the tail to its end).
// The last lane of the rig carries the baseline of free slots (the tail on a
// merged rig, the chains otherwise); the lanes ahead of it hold what the
// user put in them, one slot at least. The merge bus is mono behind a
// loaded, enabled amp in the tail and on a mono rig.
void shapeLanes(juce::var& chain) {
  auto* state = chain.getDynamicObject();
  if (state == nullptr) return;
  const auto laneOf = [&](const char* key) -> juce::Array<juce::var>* {
    if (!chain[key].isArray()) state->setProperty(key, juce::Array<juce::var>());
    return chain[key].getArray();
  };
  const bool branched = chain["branch"].isObject(), merged = chain["merge"].isObject();
  auto* head = laneOf("chainHead");
  auto* tail = laneOf("chainTail");
  auto* left = laneOf("chain");
  // A mono rig has no right chain: the left one stands in for it below.
  auto* right = chain["chainRight"].isArray() ? chain["chainRight"].getArray() : left;
  if (!branched && !head->isEmpty()) {
    auto* home = laneOf(laneKey(chain.getProperty("branchSide", "left").toString()));
    for (int i = head->size(); --i >= 0;) home->insert(0, (*head)[i]);
    head->clear();
  }
  if (!merged && !tail->isEmpty()) {
    laneOf(laneKey(chain.getProperty("mergeSide", "left").toString()))->addArray(*tail);
    tail->clear();
  }
  const auto keepOneSlot = [](juce::Array<juce::var>& lane) {
    if (lane.isEmpty()) lane.add(makeInsert());
  };
  if (branched) keepOneSlot(*head);
  const int headColumns = head->size();
  if (merged) {
    keepOneSlot(*left);
    keepOneSlot(*right);
    normalizeInserts(*tail, headColumns + std::max(left->size(), right->size()));
    bool mono = !static_cast<bool>(chain.getProperty("stereoOutput", true));
    for (const auto& item : *tail)
      mono = mono || (item["tone"]["format"].toString() == "nam" && item["loaded"] &&
                      static_cast<bool>(item["params"].getProperty("enabled", true)));
    chain["merge"].getDynamicObject()->setProperty("mono", mono);
  } else {
    normalizeInserts(*left, headColumns);
    if (right != left) normalizeInserts(*right, headColumns);
  }
  if (!branched) state->removeProperty("chainHead");
  if (!merged) state->removeProperty("chainTail");
}
}  // namespace

bool MockBackend::reorderChainBlocks(const std::vector<std::string>& order) {
  if (order.empty()) return false;
  for (const auto* key : kLaneKeys) {
    auto* lane = chain_[key].getArray();
    if (lane == nullptr || static_cast<size_t>(lane->size()) != order.size()) continue;
    auto remaining = *lane;
    juce::Array<juce::var> sorted;
    for (const auto& id : order) {
      const auto it = std::find_if(remaining.begin(), remaining.end(), [&](const auto& block) {
        return block["blockId"].toString().toStdString() == id;
      });
      if (it == remaining.end()) break;
      sorted.add(remaining.removeAndReturn(static_cast<int>(it - remaining.begin())));
    }
    if (!remaining.isEmpty()) continue;
    remember();
    lane->swapWith(sorted);
    bumpChain();
    return true;
  }
  return false;
}

// TONE3000Processor::moveBlockToChain: from whichever lane holds the block
// into a live one; an empty slot crosses lanes only on a routed rig.
bool MockBackend::moveBlockToChain(const std::string& blockId, const juce::String& side, int index) {
  chainMoves_.push_back({blockId, side, index});
  const bool routed = chain_["branch"].isObject() || chain_["merge"].isObject();
  auto* to = chain_[laneKey(side)].getArray();
  if (to == nullptr) return false;
  for (const char* key : kLaneKeys) {
    auto* from = chain_[key].getArray();
    if (from == nullptr || from == to) continue;
    for (int i = 0; i < from->size(); ++i) {
      if ((*from)[i]["blockId"].toString().toStdString() != blockId) continue;
      const auto block = (*from)[i];
      if (isInsert(block) && !routed) return false;
      from->remove(i);
      to->insert(juce::jlimit(0, to->size(), index), block);
      shapeLanes(chain_);
      bumpChain();
      return true;
    }
  }
  return false;
}

void MockBackend::setMultiCore(bool enabled) {
  chain_.getDynamicObject()->setProperty("multiCore", enabled);
  bumpChain();
}

juce::var MockBackend::getBlockSpectrum(const std::string& blockId) {
  if (signal_ != nullptr) return signal_->spectrum(blockId);
  // A static guitar-ish spectrum: low-mid hump falling off.
  juce::Array<juce::var> bins;
  for (int i = 0; i < 64; ++i) {
    const double x = i / 63.0;
    const double hump = -18 - 55 * std::pow(x - 0.28, 2) * 4;
    const double wiggle = 4 * std::sin(i * 1.7) * std::exp(-x * 1.5);
    bins.add(juce::jlimit(-100.0, -8.0, hump + wiggle));
  }
  return bins;
}

juce::var MockBackend::getPresetList() { return obj({{"presets", presets_}}); }

juce::var MockBackend::savePreset(const juce::String& name) {
  const juce::String id = "user-" + juce::String(juce::Time::currentTimeMillis());
  auto preset = obj({{"id", id}, {"name", name}, {"factory", false}});
  presets_.append(preset);
  chain_.getDynamicObject()->setProperty("preset", obj({{"id", id}, {"name", name}}));
  bumpChain();
  return obj({{"id", id}, {"name", name}});
}

bool MockBackend::loadPreset(const juce::String& presetId) {
  for (const auto& p : *presets_.getArray()) {
    if (p["id"].toString() == presetId) {
      chain_.getDynamicObject()->setProperty("preset", obj({{"id", p["id"]}, {"name", p["name"]}}));
      bumpChain();
      break;
    }
  }
  return true;
}

bool MockBackend::movePreset(const juce::String& presetId, int delta) {
  presetMoves_.push_back({presetId, delta});
  auto* all = presets_.getArray();
  if (all == nullptr || delta == 0) return false;
  // Same rule as PresetManager::move: shift by `delta` within the preset's
  // own section, clamped to that section's ends, then rewrite the whole
  // list user-first / factory-second the way list() returns it.
  int index = -1;
  for (int i = 0; i < all->size(); ++i)
    if ((*all)[i]["id"].toString() == presetId) index = i;
  if (index < 0) return false;
  const bool factory = (*all)[index]["factory"];
  juce::Array<juce::var> section, others;
  for (const auto& p : *all) (static_cast<bool>(p["factory"]) == factory ? section : others).add(p);
  int from = -1;
  for (int i = 0; i < section.size(); ++i)
    if (section[i]["id"].toString() == presetId) from = i;
  const int to = juce::jlimit(0, section.size() - 1, from + delta);
  if (to == from) return false;
  section.move(from, to);
  juce::Array<juce::var> ordered;
  ordered.addArray(factory ? others : section);
  ordered.addArray(factory ? section : others);
  presets_ = ordered;
  return true;
}

juce::var MockBackend::getAudioInputLevels() {
  if (signal_ != nullptr) {
    const auto* channels = device_["inputChannels"].getArray();
    return signal_->inputLevels(channels != nullptr ? channels->size() : 0);
  }
  juce::Array<juce::var> levels;
  if (const auto* channels = device_["inputChannels"].getArray())
    for (int i = 0; i < channels->size(); ++i)
      levels.add(-24);
  return levels;
}

void MockBackend::setMidiChannelFilter(int channel) {
  midiMap_.getDynamicObject()->setProperty("channel", channel);
  notifyMidiMapChanged();
}

void MockBackend::startMidiLearn(const juce::String& targetId) {
  midiMap_.getDynamicObject()->setProperty("learnTargetId", targetId);
  notifyMidiMapChanged();
}

void MockBackend::cancelMidiLearn() {
  midiMap_.getDynamicObject()->setProperty("learnTargetId", "");
  notifyMidiMapChanged();
}

bool MockBackend::removeMidiMapping(const juce::String& targetId) {
  juce::Array<juce::var> kept;
  for (const auto& m : *midiMap_["mappings"].getArray())
    if (m["targetId"].toString() != targetId)
      kept.add(m);
  midiMap_.getDynamicObject()->setProperty("mappings", kept);
  notifyMidiMapChanged();
  return true;
}

// As MidiMapper::setCcMapping: replace any mapping for the target, and a
// typed number supersedes a learn armed for the same target.
bool MockBackend::setMidiCcMapping(const juce::String& targetId, int cc) {
  if (cc < 0 || cc > 127) return false;
  juce::Array<juce::var> kept;
  for (const auto& m : *midiMap_["mappings"].getArray())
    if (m["targetId"].toString() != targetId)
      kept.add(m);
  auto* mapping = new juce::DynamicObject();
  mapping->setProperty("targetId", targetId);
  mapping->setProperty("source", "cc");
  mapping->setProperty("number", cc);
  kept.add(juce::var(mapping));
  auto* map = midiMap_.getDynamicObject();
  map->setProperty("mappings", kept);
  if (map->getProperty("learnTargetId").toString() == targetId) map->setProperty("learnTargetId", "");
  notifyMidiMapChanged();
  return true;
}

bool MockBackend::setMidiMappingOptions(const juce::String& targetId, const juce::var& options) {
  for (auto& m : *midiMap_["mappings"].getArray())
    if (m["targetId"].toString() == targetId && options.isObject()) {
      for (const auto& option : options.getDynamicObject()->getProperties())
        m.getDynamicObject()->setProperty(option.name, option.value);
      notifyMidiMapChanged();
      return true;
    }
  return false;
}

juce::var MockBackend::getMeterLevels() {
  if (signal_ != nullptr)
    return signal_->meters(chain_);
  if (meters_.isObject() && !runaway_)
    return meters_;
  auto* blocks = new juce::DynamicObject();
  for (const char* lane : kLaneKeys)
    if (const auto* items = chain_[lane].getArray())
      for (const auto& item : *items)
        if (item["kind"].toString() == "tone")
          blocks->setProperty(item["blockId"].toString(), obj({{"in", -22}, {"out", -16}, {"reduction", 4.5}}));
  return obj({{"input", juce::Array<juce::var>{-18, -21}},
              {"output", juce::Array<juce::var>{-12, -14}},
              {"blocks", juce::var(blocks)},
              {"cpu", 0.11},
              {"runaway", runaway_},
              {"correlation", 0.85}});
}

// TONE3000Processor's routing gestures. "Branch here" on a chain makes its
// blocks up to the slot the shared head; "merge here" makes the ones after
// it the shared tail. One of each at most, and neither moves: a second
// request is refused until the first is cleared, which returns the shared
// blocks to the chain they came from.
bool MockBackend::setChainBranch(const juce::String& side, const std::string& after) {
  return setRouting("branch", side, after);
}
bool MockBackend::clearChainBranch() { return clearRouting("branch"); }
bool MockBackend::setChainMerge(const juce::String& side, const std::string& after) {
  return setRouting("merge", side, after);
}
bool MockBackend::clearChainMerge() { return clearRouting("merge"); }

bool MockBackend::setRouting(const juce::String& routing, const juce::String& side, const std::string& after) {
  auto* state = chain_.getDynamicObject();
  if (state == nullptr || !chain_.getProperty("stereoEnabled", false) || (side != "left" && side != "right")) return false;
  auto* lane = chain_[laneKey(side)].getArray();
  const int index = laneIndexOf(chain_, side, juce::String(after));
  if (lane == nullptr || index < 0 || chain_[juce::Identifier(routing)].isObject()) return false;

  const bool branch = routing == "branch";
  const int from = branch ? 0 : index + 1, to = branch ? index + 1 : lane->size();
  juce::Array<juce::var> shared;
  for (int i = from; i < to; ++i) shared.add((*lane)[i]);
  lane->removeRange(from, to - from);
  state->setProperty(branch ? "chainHead" : "chainTail", shared);
  state->setProperty(juce::Identifier(routing + "Side"), side);
  state->setProperty(juce::Identifier(routing), branch ? obj({{"mode", "full"}, {"crossoverHz", 500.0}}) : obj({{"mono", false}}));
  // A branched rig has a mono source: one channel feeds the head.
  if (const auto mode = chain_["inputMode"].toString(); branch && (mode == "stereo" || mode == "dual"))
    state->setProperty("inputMode", "left");
  if (!branch)  // a merged chain ends on its last block
    for (const char* key : {"chain", "chainRight"})
      if (auto* chain = chain_[key].getArray())
        while (chain->size() > 1 && isInsert(chain->getLast())) chain->removeLast();
  shapeLanes(chain_);
  bumpChain();
  return true;
}

bool MockBackend::clearRouting(const juce::String& routing) {
  auto* state = chain_.getDynamicObject();
  if (state == nullptr || !chain_.getProperty("stereoEnabled", false) || !chain_[juce::Identifier(routing)].isObject())
    return false;
  state->removeProperty(juce::Identifier(routing));
  if (chain_["activeSide"].toString() == (routing == "branch" ? "head" : "tail"))
    state->setProperty("activeSide", chain_.getProperty(juce::Identifier(routing + "Side"), "left"));
  shapeLanes(chain_);
  bumpChain();
  return true;
}

bool MockBackend::setBranchMode(const juce::String& mode) {
  auto* branch = chain_["branch"].getDynamicObject();
  if (branch == nullptr || (mode != "full" && mode != "split")) return false;
  remember();
  branch->setProperty("mode", mode);
  bumpChain();
  return true;
}

bool MockBackend::setBranchCrossover(double hz) {
  auto* branch = chain_["branch"].getDynamicObject();
  if (branch == nullptr) return false;
  branch->setProperty("crossoverHz", juce::jlimit(kMinCrossoverHz, kMaxCrossoverHz, hz));
  bumpChain();
  return true;
}

juce::DynamicObject* MockBackend::findBlock(const std::string& blockId) {
  for (const auto* key : kLaneKeys)
    if (auto* blocks = chain_[key].getArray())
      for (auto& block : *blocks)
        if (block["blockId"].toString().toStdString() == blockId) return block.getDynamicObject();
  return nullptr;
}

bool MockBackend::removeChainBlock(const std::string& blockId) {
  remember();
  for (const auto* key : kLaneKeys)
    if (auto* lane = chain_[key].getArray())
      for (int i = 0; i < lane->size(); ++i)
        if ((*lane)[i]["blockId"].toString().toStdString() == blockId) lane->remove(i--);
  bumpChain();
  return true;
}

bool MockBackend::switchModel(const std::string& blockId, int modelId, const juce::var& model) {
  auto* block = findBlock(blockId);
  if (block == nullptr) return false;
  remember();
  block = findBlock(blockId);
  block->setProperty("activeModelId", modelId);
  if (auto* models = block->getProperty("tone")["models"].getArray(); models != nullptr && model.isObject())
    if (std::none_of(models->begin(), models->end(), [&](const juce::var& m) { return static_cast<int>(m["id"]) == modelId; }))
      models->add(model);
  bumpChain();
  return true;
}

// Cabinet microphones (ProcessorCabinet.cpp)
namespace {
juce::var newMic(const juce::var& tone) {
  return obj({{"tone", tone}, {"loaded", true}, {"loading", false}, {"failed", false}, {"name", ""}, {"position", ""},
              {"level", 0.0}, {"pan", 0.5}, {"delay", 0.0}, {"lowCut", 0.0}, {"highCut", 0.0},
              {"invert", false}, {"on", true}, {"solo", false}});
}
}  // namespace

juce::Array<juce::var>* MockBackend::mics(const std::string& blockId) {
  auto* block = findBlock(blockId);
  if (block == nullptr || !block->getProperty("tone")["format"].toString().equalsIgnoreCase("ir")) return nullptr;
  if (!block->getProperty("mics").isArray())
    block->setProperty("mics", juce::Array<juce::var>{newMic(block->getProperty("tone"))});
  return block->getProperty("mics").getArray();
}

juce::var MockBackend::loadCabMic(const std::string& blockId, int slot, const juce::String& toneJson) {
  auto* all = mics(blockId);
  const auto tone = juce::JSON::parse(toneJson);
  if (all == nullptr) return obj({{"error", "The cabinet is gone"}});
  if (!tone["format"].toString().equalsIgnoreCase("ir"))
    return obj({{"error", "Only an impulse response fits a microphone"}});
  if (slot < 0) slot = all->size();
  if (slot >= kMaxCabMics) return obj({{"error", "A cabinet holds four microphones"}});
  remember();
  if (slot == all->size()) all->add(newMic(tone));
  else (*all)[slot].getDynamicObject()->setProperty("tone", tone);
  bumpChain();
  return obj({{"slot", slot}});
}

juce::var MockBackend::loadCabMicFile(const std::string& blockId, int slot, const juce::File& file) {
  if (!file.hasFileExtension("wav")) return obj({{"error", "Only .wav files are impulse responses"}});
  const auto name = file.getFileNameWithoutExtension();
  const auto tone = obj({{"id", 0}, {"title", name}, {"format", "ir"}, {"gear", "cab"}, {"local", true},
                         {"models", juce::Array<juce::var>{obj({{"id", name.hashCode()}, {"name", name}, {"model_url", "file:///" + name}})}}});
  return loadCabMic(blockId, slot, juce::JSON::toString(tone));
}

bool MockBackend::removeCabMic(const std::string& blockId, int slot) {
  auto* all = mics(blockId);
  if (all == nullptr || all->size() < 2 || !juce::isPositiveAndBelow(slot, all->size())) return false;
  remember();
  mics(blockId)->remove(slot);
  bumpChain();
  return true;
}

bool MockBackend::setCabMicParam(const std::string& blockId, int slot, const juce::String& param, const juce::var& value) {
  auto* all = mics(blockId);
  if (all == nullptr || !juce::isPositiveAndBelow(slot, all->size()) || !(*all)[slot].hasProperty(param)) return false;
  (*all)[slot].getDynamicObject()->setProperty(param, value);
  bumpChain();
  return true;
}

bool MockBackend::setCabMicTimings(const std::string& blockId, const std::vector<std::pair<double, bool>>& timings) {
  auto* all = mics(blockId);
  if (all == nullptr || static_cast<int>(timings.size()) != all->size()) return false;
  remember();
  all = mics(blockId);
  for (int i = 0; i < all->size(); ++i) {
    (*all)[i].getDynamicObject()->setProperty("delay", timings[static_cast<size_t>(i)].first);
    (*all)[i].getDynamicObject()->setProperty("invert", timings[static_cast<size_t>(i)].second);
  }
  bumpChain();
  return true;
}

std::vector<juce::AudioBuffer<float>> MockBackend::getCabMicIrs(const std::string& blockId) {
  std::vector<juce::AudioBuffer<float>> irs;
  const auto* all = mics(blockId);
  for (int m = 0; all != nullptr && m < all->size(); ++m) {
    juce::AudioBuffer<float> ir(1, 4096);
    ir.clear();
    // Ringing at the frequencies a speaker rings at, a little different for each.
    juce::Random random((*all)[m]["tone"]["title"].toString().hashCode() + m);
    for (int k = 0; k < 40; ++k) {
      const double hz = 70.0 * std::pow(2.0, k * 0.17) * (1.0 + 0.04 * random.nextDouble());
      const double shape = -9.0 * std::pow(std::log2(hz / 110.0), 2.0) * (hz < 110 ? 1.0 : 0.06) + (hz > 1800 && hz < 4200 ? 9.0 : 0.0) -
                           (hz > 4500 ? 22.0 * std::log2(hz / 4500.0) : 0.0) + 5.0 * (random.nextDouble() - 0.5) - m * 0.9 * std::log2(hz / 400.0);
      const double gain = 0.03 * std::pow(10.0, shape / 20.0) * std::sqrt(hz / 400.0), decay = 9.0 / hz;
      for (int n = 23 * m; n < ir.getNumSamples(); ++n) {
        const double t = (n - 23 * m) / 48000.0;
        ir.addSample(0, n, static_cast<float>(gain * std::exp(-t / decay) * std::cos(juce::MathConstants<double>::twoPi * hz * t)));
      }
    }
    irs.push_back(std::move(ir));
  }
  return irs;
}

// Groups (ProcessorGroups.cpp)
juce::var MockBackend::getGroups() {
  juce::Array<juce::var> list;
  for (const auto& g : groups_) list.add(obj({{"id", g.id}, {"name", g.name}}));
  return list;
}

juce::var MockBackend::saveGroup(const juce::String& name, const std::string& first, const std::string& last) {
  static int serial = 0;
  Group group{"user:group-" + juce::String(++serial), name, {}};
  for (const auto& g : groups_)
    if (g.name == name) group.id = g.id;
  for (const auto* key : kLaneKeys)
    if (const auto* blocks = chain_[key].getArray()) {
      int from = -1, to = -1;
      for (int i = 0; i < blocks->size(); ++i) {
        if ((*blocks)[i]["blockId"].toString().toStdString() == first) from = i;
        if ((*blocks)[i]["blockId"].toString().toStdString() == last) to = i;
      }
      if (from < 0 || to < 0) continue;
      for (int i = std::min(from, to); i <= std::max(from, to); ++i)
        if (!isInsert((*blocks)[i])) group.blocks.add((*blocks)[i].clone());
    }
  if (name.isEmpty() || group.blocks.isEmpty()) return {};
  groups_.erase(std::remove_if(groups_.begin(), groups_.end(), [&](const Group& g) { return g.id == group.id; }), groups_.end());
  groups_.push_back(group);
  return obj({{"id", group.id}, {"name", name}});
}

bool MockBackend::insertGroup(const juce::String& groupId, const juce::String& side, int index) {
  auto* lane = chain_[laneKey(side)].getArray();
  for (const auto& g : groups_)
    if (g.id == groupId && lane != nullptr) {
      remember();
      index = juce::jlimit(0, lane->size(), index);
      static int serial = 0;
      for (const auto& block : g.blocks) {
        const auto copy = block.clone();
        copy.getDynamicObject()->setProperty("blockId", "blk-group-" + juce::String(++serial));
        if (index < lane->size() && isInsert((*lane)[index])) lane->set(index, copy);
        else lane->insert(index, copy);
        ++index;
      }
      if (!isInsert(lane->getLast())) lane->add(makeInsert());
      bumpChain();
      return true;
    }
  return false;
}

bool MockBackend::renameGroup(const juce::String& groupId, const juce::String& newName) {
  for (const auto& g : groups_)
    if (g.name == newName) return false;
  for (auto& g : groups_)
    if (g.id == groupId) {
      g.name = newName;  // the id stays, as in the engine
      return true;
    }
  return false;
}

bool MockBackend::deleteGroup(const juce::String& groupId) {
  const auto size = groups_.size();
  groups_.erase(std::remove_if(groups_.begin(), groups_.end(), [&](const Group& g) { return g.id == groupId; }), groups_.end());
  return groups_.size() != size;
}

// Macros and morph (ProcessorMacros.cpp, ProcessorMorph.cpp)
juce::DynamicObject* MockBackend::macro(int index) {
  if (!juce::isPositiveAndBelow(index, kNumMacros)) return nullptr;
  if (!chain_["macros"].isArray()) {
    juce::Array<juce::var> all;
    for (int i = 0; i < kNumMacros; ++i) all.add(obj({{"name", ""}, {"value", 0.0}, {"assignments", juce::Array<juce::var>()}}));
    chain_.getDynamicObject()->setProperty("macros", all);
  }
  return (*chain_["macros"].getArray())[index].getDynamicObject();
}

bool MockBackend::renameMacro(int index, const juce::String& name) {
  auto* m = macro(index);
  if (m == nullptr) return false;
  remember();
  macro(index)->setProperty("name", name.trim().substring(0, 24));
  bumpChain();
  return true;
}

bool MockBackend::setMacroAssignment(int index, const std::string& blockId, const juce::String& target, double min, double max,
                                     const juce::String& curve) {
  if (macro(index) == nullptr) return false;
  remember();
  auto* held = macro(index)->getProperty("assignments").getArray();
  const auto next = obj({{"blockId", juce::String(blockId)}, {"target", target}, {"min", min}, {"max", max}, {"curve", curve}});
  for (auto& a : *held)
    if (a["blockId"].toString().toStdString() == blockId && a["target"].toString() == target) {
      a = next;
      bumpChain();
      return true;
    }
  if (held->size() >= kMaxMacroTargets) return false;
  held->add(next);
  bumpChain();
  return true;
}

bool MockBackend::removeMacroAssignment(int index, const std::string& blockId, const juce::String& target) {
  if (macro(index) == nullptr) return false;
  remember();
  auto* held = macro(index)->getProperty("assignments").getArray();
  const int before = held->size();
  held->removeIf([&](const juce::var& a) { return a["blockId"].toString().toStdString() == blockId && a["target"].toString() == target; });
  bumpChain();
  return held->size() != before;
}

bool MockBackend::clearMacro(int index) {
  if (macro(index) == nullptr) return false;
  remember();
  macro(index)->setProperty("name", "");
  macro(index)->setProperty("assignments", juce::Array<juce::var>());
  bumpChain();
  return true;
}

juce::var MockBackend::getMacroTargets() {
  juce::Array<juce::var> targets;
  const auto add = [&](const juce::String& block, const juce::String& target, double min, double max, double value, bool isSwitch, bool isLog) {
    targets.add(obj({{"blockId", block}, {"target", target}, {"min", min}, {"max", max}, {"value", value}, {"isSwitch", isSwitch}, {"isLog", isLog}}));
  };
  for (const auto* block : ChainState::parse(chain_).toneBlocks()) {
    const juce::String id(block->blockId);
    add(id, "enabled", 0, 1, block->params.enabled, true, false);
    add(id, "inputGain", 0, 1, block->params.inputGain, false, false);
    add(id, "outputGain", 0, 1, block->params.outputGain, false, false);
    add(id, "mix", 0, 1, block->params.mix, false, false);
    for (int band = 0; band < static_cast<int>(block->params.eq.bands.size()); ++band) {
      add(id, "eq" + juce::String(band) + ".freq", kEqMinFreqHz, kEqMaxFreqHz, block->params.eq.bands[static_cast<size_t>(band)].freqHz, false, true);
      add(id, "eq" + juce::String(band) + ".gain", -kEqMaxAbsGainDb, kEqMaxAbsGainDb, block->params.eq.bands[static_cast<size_t>(band)].gainDb, false, false);
    }
    if (block->fx)
      for (int i = 0; i < block->fx->spec->numParams; ++i) {
        const auto& param = block->fx->spec->params[static_cast<size_t>(i)];
        add(id, "fx." + juce::String(param.id), static_cast<double>(param.min), static_cast<double>(param.max),
            static_cast<double>(block->fx->values[static_cast<size_t>(i)]), param.isSwitch, param.centre != 0.0f);
      }
  }
  for (const auto* id : {"inputLevel", "outputLevel", "toneBass", "toneMid", "toneTreble", "gateThreshold", "spreadOffset"})
    add({}, id, 0, 1, static_cast<double>(parameter(id)->getValue()), false, false);
  return targets;
}

bool MockBackend::startMorph(int from, int to) {
  if (from == to || !juce::isPositiveAndBelow(from, kNumSnapshots) || !juce::isPositiveAndBelow(to, kNumSnapshots)) return false;
  // It starts at the end that plays, as the engine's does.
  const bool atTo = !chain_["morph"].isObject() && static_cast<int>(chain_["activeScene"]) == to;
  parameter("morph")->setValueNotifyingHost(atTo ? 1.0f : 0.0f);
  chain_.getDynamicObject()->setProperty("morph", obj({{"from", from}, {"to", to}, {"position", atTo ? 1.0 : 0.0}}));
  bumpChain();
  return true;
}

bool MockBackend::stopMorph() {
  if (!chain_["morph"].isObject()) return false;
  chain_.getDynamicObject()->removeProperty("morph");
  bumpChain();
  return true;
}

juce::var MockBackend::getMorphReport() {
  if (!chain_["morph"].isObject()) return juce::Array<juce::var>();
  // A scenario's own, or a rig whose first pedal is a switch apart.
  if (chain_["mockMorphReport"].isArray()) return chain_["mockMorphReport"];
  juce::Array<juce::var> report;
  for (const auto* block : ChainState::parse(chain_).toneBlocks()) {
    report.add(obj({{"blockId", juce::String(block->blockId)}, {"target", "outputGain"}, {"from", 0.4}, {"to", 0.6}, {"motion", "morphs"}}));
    if (block->fx)
      for (int i = 0; i < block->fx->spec->numParams; ++i)
        if (block->fx->spec->params[static_cast<size_t>(i)].isSwitch)
          report.add(obj({{"blockId", juce::String(block->blockId)}, {"target", "fx." + juce::String(block->fx->spec->params[static_cast<size_t>(i)].id)},
                          {"from", 0}, {"to", 1}, {"motion", "switches"}}));
  }
  return report;
}

}  // namespace t3k::ui::testbed
